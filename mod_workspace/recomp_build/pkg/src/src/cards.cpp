// Enemy card drops, the collection and its bonuses: see cards.h and cards_core.h.

#include "generated/default/harmonyrecomp_init.h"

#include "cards.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "card_art.h"
#include "cards_core.h"
#include "mod_tiers.h"
#include "notice.h"
#include "stage_flow.h"

// Enemy death: item and soul roll, then the compendium's kill count (once per enemy, see the hook)
extern "C" REX_FUNC(__imp__sub_82247990);
// Dracula's last form dies: sub_82247990 for that form, then the kill count of his compendium entry
extern "C" REX_FUNC(__imp__sub_82285218);
// Status numbers shown in the menus (r3 = character, 0 = the one in the stage; r4 = result, +44 LCK)
extern "C" REX_FUNC(__imp__sub_8245D9A0);
// (x, y, 0, 0) -> how far to move a point up to get out of the floor (0 = in the air, else negative)
extern "C" REX_FUNC(__imp__sub_823C2D80);
// A player's timers and stats for one step (r3 = player), MP regen included
extern "C" REX_FUNC(__imp__sub_82447D40);
// PlayCue(guest name, 0)
extern "C" REX_FUNC(__imp__sub_82591818);

namespace harmony::cards {
namespace {

using Clock = std::chrono::steady_clock;

// ---- Guest memory ----------------------------------------------------------------

uint8_t* At(uint32_t address) {
  auto* mem = REX_KERNEL_MEMORY();
  return mem && address ? mem->TranslateVirtual<uint8_t*>(address) : nullptr;
}
uint32_t U32(uint32_t address) {
  const uint8_t* p = At(address);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}
void SetU32(uint32_t address, uint32_t v) {
  if (uint8_t* p = At(address)) rex::memory::store_and_swap<uint32_t>(p, v);
}
float AsFloat(uint32_t bits) {
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}
uint32_t AsBits(float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  return bits;
}
float F32(uint32_t address) { return AsFloat(U32(address)); }
bool IsGuestPtr(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }

constexpr uint32_t kEnemyX = 88, kEnemyY = 92, kEnemyRecord = 192, kEnemyCounted = 62369;
constexpr uint32_t kPlayerX = 2260, kPlayerY = 2264, kPlayerDll = 2340, kGetHpVtable = 660;
constexpr uint32_t kCameraPtr = 0x8291D9B8u, kViewW = 0x8291CFB8u, kViewH = 0x8291CFACu;
constexpr uint32_t kMapPtr = 0x8291D918u;

// ---- State -----------------------------------------------------------------------

struct Drop {
  const Card* card = nullptr;
  double x = 0.0, y = 0.0, vy = 0.0, floor_y = 0.0, age = 0.0;
};
struct Sprite {
  float x = 0.0f, y = 0.0f;
  int frame = 0;
  Kind kind = Kind::kRegular;
};
struct View {  // what Draw needs, from the game's last step
  std::vector<Sprite> sprites;
  float zoom = 1.0f, off_x = 0.0f, off_y = 0.0f, w = 0.0f, h = 0.0f;
  Clock::time_point at{};
};

std::mutex g_mutex;
Owned g_owned;                 // everything below up to g_view: guarded by g_mutex
std::filesystem::path g_path;  // empty = keep the cards in memory only
bool g_unsaved = false, g_save_warned = false;
std::vector<std::string> g_boot_log;  // Init runs before the log file is open: written at the first tick
std::mt19937_64 g_rng{std::random_device{}()};
std::vector<Drop> g_drops;
View g_view;

std::array<std::atomic<bool>, 256> g_owns{};
std::atomic<int> g_luck{0};
std::atomic<float> g_regen{1.0f};

struct RegenBoost {
  uint32_t stats = 0;
  uint32_t was[3] = {}, wrote[3] = {};
};

constexpr double kCollectSeconds = 30.0;  // not touched for this long: shown as collected anyway
constexpr double kPickupDelay = 0.6;      // the card is seen before a player standing there takes it

// ---- mod_cards.toml --------------------------------------------------------------

void PublishLocked() {
  for (size_t i = 0; i < g_owns.size(); ++i) g_owns[i].store(g_owned.test(i), std::memory_order_relaxed);
  g_luck.store(LuckBonus(g_owned), std::memory_order_relaxed);
  g_regen.store(static_cast<float>(MpRegenMult(g_owned)), std::memory_order_relaxed);
}

// Temp file + rename, so the file on disk is always a complete one.
void SaveLocked() {
  g_unsaved = true;
  if (g_path.empty()) return;
  auto tmp = g_path;
  tmp += ".tmp";
  bool ok = false;
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << ToText(g_owned);
    out.flush();
    ok = out.good();
  }
  std::error_code ec;
  if (ok) std::filesystem::rename(tmp, g_path, ec);
  if (ok && !ec) {
    g_unsaved = false;
    return;
  }
  REXLOG_ERROR("[cards] could not save {} ({}); trying again at the next card or stage", g_path.string(),
               ec ? ec.message() : "write failed");
  std::filesystem::remove(tmp, ec);
  if (!g_save_warned) {
    g_save_warned = true;
    harmony::notice::Post("Your cards could not be saved: is mod_cards.toml read-only?", 10.0);
  }
}

// A file that is not a card list is kept as .bak (.bak2, ...) and never written over.
void LoadLocked() {
  std::error_code ec;
  if (!std::filesystem::exists(g_path, ec) && !ec) return;  // no cards yet
  std::string text;
  bool read = false;
  if (std::ifstream in(g_path, std::ios::binary); in) {
    text.assign(std::istreambuf_iterator<char>(in), {});
    read = !in.bad();
  }
  if (const auto owned = read ? FromText(text) : std::nullopt) {
    g_owned = *owned;
    return;
  }
  bool kept = false;
  for (int i = 1; i < 100 && !kept; ++i) {
    auto bak = g_path;
    bak += i == 1 ? ".bak" : ".bak" + std::to_string(i);
    if (std::filesystem::exists(bak, ec)) continue;
    kept = std::filesystem::copy_file(g_path, bak, ec) && !ec;
    if (!kept) break;
    g_boot_log.push_back(g_path.string() + " is damaged: kept as " + bak.filename().string() + ", starting with no cards");
  }
  if (!kept) {
    g_boot_log.push_back(g_path.string() + " can't be read or backed up: cards won now are not saved");
    g_path.clear();
  }
}

// ---- Drops -----------------------------------------------------------------------

int FloorPush(PPCContext& ctx, uint8_t* base, double x, double y) {
  const PPCContext saved = ctx;
  ctx.r3.s64 = static_cast<int32_t>(std::floor(x));
  ctx.r4.s64 = static_cast<int32_t>(std::floor(y));
  ctx.r5.u64 = 0;
  ctx.r6.u64 = 0;
  __imp__sub_823C2D80(ctx, base);
  const int r = ctx.r3.s32;
  ctx = saved;
  return r;
}

// The floor under (x, y) by the map's own collision, or y itself when there is none near enough.
double FindFloor(PPCContext& ctx, uint8_t* base, double x, double y) {
  constexpr int kStep = 8, kFar = 480, kDeep = 160;
  if (!U32(kMapPtr)) return y;
  double top = std::floor(y);  // an enemy's position can be a little inside the floor it stood on
  for (int i = 0; i < 4; ++i) {
    const int up = FloorPush(ctx, base, x, top);
    if (up >= 0) break;
    top += up;
    if (i < 3) continue;
    // Deep in a wall or ceiling (a flying boss): from the first free spot below.
    int d = kStep;
    while (d <= kDeep && FloorPush(ctx, base, x, std::floor(y) + d) < 0) d += kStep;
    if (d > kDeep) return y;
    top = std::floor(y) + d;
  }
  for (int d = 0; d <= kFar; d += kStep) {
    const int up = FloorPush(ctx, base, x, top + d);
    if (up < 0) return top + d + up + 1;  // the last free line + 1 = the surface
  }
  return y;
}

void OnKill(PPCContext& ctx, uint8_t* base, uint32_t enemy, uint32_t enemy_id) {
  const int tier = harmony::mod_tiers::ActiveHardTierLevel();
  const Card* card = Find(enemy_id);
  const double x = F32(enemy + kEnemyX), y = F32(enemy + kEnemyY);
  std::lock_guard lock(g_mutex);
  if (!CanDrop(g_owned, enemy_id, tier) || !Roll(g_rng, kDropRate)) return;
  g_owned.set(enemy_id);
  PublishLocked();
  SaveLocked();
  Drop d;
  d.card = card;
  d.x = x;
  d.y = y;
  d.vy = -kPopSpeed;
  d.floor_y = FindFloor(ctx, base, x, y);
  g_drops.push_back(d);
  REXLOG_INFO("[cards] {} dropped its card at ({:.0f}, {:.0f}), ground at {:.0f}; {} owned", card->name, x, y,
              d.floor_y, g_owned.count());
}

void Announce(const Drop& d, const char* why) {
  REXLOG_INFO("[cards] {} {}", d.card->name, why);
  harmony::notice::Post(NoticeText(*d.card), 6.0);
}

// The game's sound names: 5763 of 128 bytes each. Game thread only.
void PlayPickupSound(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t kNames = 0x820E9C40u, kCount = 5763u, kSize = 128u;
  static const uint32_t name = [] {
    for (uint32_t i = 0; i < kCount; ++i) {
      const auto* p = reinterpret_cast<const char*>(At(kNames + i * kSize));
      if (p && std::strncmp(p, "SE_SYS_GET_ITEM", kSize) == 0) return kNames + i * kSize;
    }
    REXLOG_WARN("[cards] pickup sound not found");
    return 0u;
  }();
  if (!name) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = name;
  ctx.r4.u64 = 0;
  __imp__sub_82591818(ctx, base);
  ctx = saved;
}

float PlayerHp(PPCContext& ctx, uint8_t* base, uint32_t game_player) {
  const uint32_t dll = U32(game_player + kPlayerDll);
  const uint32_t vt = IsGuestPtr(dll) ? U32(dll) : 0u;
  const uint32_t fn = IsGuestPtr(vt) ? U32(vt + kGetHpVtable) : 0u;
  if (!IsGuestPtr(fn)) return 0.0f;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const double hp = ctx.f1.f64;
  ctx = saved;
  return static_cast<float>(hp);
}

thread_local bool g_in_dracula_death = false;

}  // namespace

// ---- Interface -------------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_cards.toml";
  LoadLocked();
  PublishLocked();
  char line[160];
  std::snprintf(line, sizeof(line), "%d owned (%d gold: +%d luck, %d green: MP regen x%.4f), drop rate %g%%",
                static_cast<int>(g_owned.count()), static_cast<int>(CountOwned(g_owned, Kind::kBoss)), LuckBonus(g_owned),
                static_cast<int>(CountOwned(g_owned, Kind::kMiniBoss)), MpRegenMult(g_owned), kDropRate * 100.0);
  g_boot_log.push_back(line);
}

bool Owns(uint32_t enemy_id) {
  return enemy_id < g_owns.size() && g_owns[enemy_id].load(std::memory_order_relaxed);
}

int LuckBonusNow() { return g_luck.load(std::memory_order_relaxed); }

// Every character's update adds (base +44, gear +56 and, in some states, +68) x dt to the MP (+8) of its
// stats object. All three are raised for this one step and put back, so nothing else sees them.
RegenBoost BeginRegen(uint32_t player_dll) {
  RegenBoost b;
  const float mult = g_regen.load(std::memory_order_relaxed);
  const uint32_t stats = mult > 1.0f && IsGuestPtr(player_dll) ? U32(player_dll + 88u) : 0u;
  if (!IsGuestPtr(stats)) return b;
  b.stats = stats;
  for (uint32_t i = 0; i < 3; ++i) {
    b.was[i] = b.wrote[i] = U32(stats + 44u + 12u * i);
    const float v = AsFloat(b.was[i]);
    if (!std::isfinite(v) || v <= 0.0f || v > 1.0e4f) continue;
    b.wrote[i] = AsBits(v * mult);
    SetU32(stats + 44u + 12u * i, b.wrote[i]);
  }
  return b;
}

void EndRegen(const RegenBoost& b) {
  if (!b.stats) return;
  for (uint32_t i = 0; i < 3; ++i) {
    // A new value set during the step (gear changed) stays.
    if (b.wrote[i] != b.was[i] && U32(b.stats + 44u + 12u * i) == b.wrote[i]) {
      SetU32(b.stats + 44u + 12u * i, b.was[i]);
    }
  }
}

void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, float dt, bool skeleton) {
  std::lock_guard lock(g_mutex);
  g_view.sprites.clear();
  if (g_drops.empty()) return;
  const double px = F32(game_player + kPlayerX), py = F32(game_player + kPlayerY);
  for (auto it = g_drops.begin(); it != g_drops.end();) {
    Drop& d = *it;
    d.age += dt;
    Fall(dt, d.floor_y, &d.y, &d.vy);
    const bool touched = d.age >= kPickupDelay && std::fabs(d.x - px) <= 18.0 && d.y >= py - 40.0 && d.y - 12.0 <= py + 24.0;
    if (touched && !skeleton && PlayerHp(ctx, base, game_player) > 0.0f) {
      PlayPickupSound(ctx, base);
      Announce(d, "card picked up");
    } else if (d.age >= kCollectSeconds) {
      Announce(d, "card not touched, owned anyway");
    } else {
      g_view.sprites.push_back({static_cast<float>(d.x), static_cast<float>(d.y),
                                static_cast<int>(d.age * 10.0) % kSpinFrames, d.card->kind});
      ++it;
      continue;
    }
    it = g_drops.erase(it);
  }
  const uint32_t cam = U32(kCameraPtr);
  if (!IsGuestPtr(cam)) return;
  // In 1920x1080 view units, measured: x on screen = world x * zoom + (+720), y = world y * zoom - (+724).
  g_view.zoom = F32(cam + 664u);
  g_view.off_x = F32(cam + 720u);
  g_view.off_y = -F32(cam + 724u);
  g_view.w = static_cast<float>(U32(kViewW));
  g_view.h = static_cast<float>(U32(kViewH));
  g_view.at = Clock::now();
}

void OnStageChange() {
  std::vector<Drop> left;
  {
    std::lock_guard lock(g_mutex);
    left.swap(g_drops);
    g_view.sprites.clear();
    if (g_unsaved) SaveLocked();
  }
  if (left.size() <= 3) {
    for (const auto& d : left) Announce(d, "card not touched before the stage ended, owned anyway");
    return;
  }
  std::string names;
  for (const auto& d : left) names += (names.empty() ? "Cards: " : ", ") + std::string(d.card->name);
  harmony::notice::Post(names, 8.0);
}

void OnMainLoopTick() {
  {
    std::lock_guard lock(g_mutex);
    for (const auto& line : g_boot_log) REXLOG_INFO("[cards] {}", line);
    g_boot_log.clear();
    if (g_drops.empty()) return;
  }
  if (!harmony::stage_flow::IsInStage()) OnStageChange();
}

void Draw(ImGuiIO& io) {
  View v;
  {
    std::lock_guard lock(g_mutex);
    if (g_view.sprites.empty() || Clock::now() - g_view.at > std::chrono::milliseconds(150)) return;
    v = g_view;
  }
  if (!(v.w > 0.0f) || !(v.h > 0.0f) || !(v.zoom > 0.0f) || !(v.zoom < 100.0f) || io.DisplaySize.x <= 0.0f) return;
  const float fit = std::min(io.DisplaySize.x / v.w, io.DisplaySize.y / v.h);
  const ImVec2 org((io.DisplaySize.x - v.w * fit) * 0.5f, (io.DisplaySize.y - v.h * fit) * 0.5f);
  const float px = v.zoom * fit;                // one art pixel = one world unit
  auto* dl = ImGui::GetBackgroundDrawList();    // over the game, under the mod's own windows
  dl->PushClipRect(org, ImVec2(org.x + v.w * fit, org.y + v.h * fit), true);
  for (const auto& s : v.sprites) {
    // Its lower corner (between columns 6 and 7, bottom of row 12) stands on the drop's position.
    const float left = org.x + (s.x * v.zoom + v.off_x) * fit - 7.0f * px;
    const float top = org.y + (s.y * v.zoom + v.off_y) * fit - 13.0f * px;
    // Edges on whole screen pixels, so neighbours neither overlap nor leave gaps.
    const auto ex = [&](int c) { return std::round(left + px * static_cast<float>(c)); };
    const auto ey = [&](int r) { return std::round(top + px * static_cast<float>(r)); };
    for (int r = 0; r < kSpinSize; ++r) {
      const char* row = kSpin[s.frame][r];
      for (int from = 0; from < kSpinSize;) {
        int to = from + 1;
        while (to < kSpinSize && row[to] == row[from]) ++to;
        if (row[from] != '.') {
          const unsigned c = kSpinPalette[static_cast<int>(s.kind)][row[from] - 'a'];
          dl->AddRectFilled(ImVec2(ex(from), ey(r)), ImVec2(ex(to), ey(r + 1)),
                            IM_COL32(c >> 16, (c >> 8) & 0xFF, c & 0xFF, 255));
        }
        from = to;
      }
    }
  }
  dl->PopClipRect();
}

}  // namespace harmony::cards

namespace cards = harmony::cards;

// The game counts a kill for the compendium once per enemy (byte +62369); that is the roll.
REX_HOOK_RAW(sub_82247990) {
  const uint32_t enemy = ctx.r3.u32;
  const uint32_t record = cards::U32(enemy + cards::kEnemyRecord);
  const uint8_t* counted = record ? cards::At(enemy + cards::kEnemyCounted) : nullptr;
  const uint8_t* id_at = record ? cards::At(record + 2u) : nullptr;
  const bool fresh = counted && *counted == 0;
  uint32_t id = id_at ? rex::memory::load_and_swap<uint16_t>(id_at) : 0xFFFFu;
  __imp__sub_82247990(ctx, base);
  if (!fresh || *counted == 0) return;
  // Dracula has one card, for his last form's death.
  if (cards::g_in_dracula_death) id = cards::kDraculaId;
  else if (id == cards::kDraculaId) return;
  cards::OnKill(ctx, base, enemy, id);
}

REX_HOOK_RAW(sub_82285218) {
  cards::g_in_dracula_death = true;
  __imp__sub_82285218(ctx, base);
  cards::g_in_dracula_death = false;
}

// Green cards: the local player's own MP regen.
REX_HOOK_RAW(sub_82447D40) {
  const uint32_t player = ctx.r3.u32;
  const bool own = cards::U32(player + 2352u) == 1u;
  const auto boost = cards::BeginRegen(own ? cards::U32(player + cards::kPlayerDll) : 0u);
  __imp__sub_82447D40(ctx, base);
  cards::EndRegen(boost);
}

REX_HOOK_RAW(sub_8245D9A0) {
  const uint32_t out = ctx.r4.u32;
  __imp__sub_8245D9A0(ctx, base);
  if (const int luck = cards::LuckBonusNow(); luck > 0 && out) {
    cards::SetU32(out + 44u, cards::AsBits(cards::F32(out + 44u) + static_cast<float>(luck)));
  }
}
