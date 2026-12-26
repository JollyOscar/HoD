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

#include "achievements.h"
#include "asset_patch.h"
#include "card_art.h"
#include "card_rewards.h"
#include "card_sound.h"
#include "cards_core.h"
#include "extras_packet.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "sorin_skills_core.h"
#include "stage_flow.h"
#include "yamato_look_core.h"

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
// (player, 2 floats out): the middle of the box that can be hit; where a soul flies to
extern "C" REX_FUNC(__imp__sub_82448730);
// The bubble over a player's head, as sub_82460F40 opens it for an item: (guest address of the player's bubble
// key) -> bubble window or 0; (window, x, y) place it; (its text part, text, item id) one more line, up to three
// at a time; item id -> cell of the icon sheet
extern "C" REX_FUNC(__imp__sub_825A6AF8);
extern "C" REX_FUNC(__imp__sub_825A0128);
extern "C" REX_FUNC(__imp__sub_825A1AC8);
extern "C" REX_FUNC(__imp__sub_823C9448);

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
constexpr uint32_t kPlayerIsLocal = 2352, kPlayerBox = 2432, kPlayerBubble = 2972;  // box: 4 floats from kPlayerX/Y
constexpr uint32_t kPlayerControl = 2380;  // 0 = playing, 1 = in one of the menus of the stage, 3 = event
constexpr uint32_t kPlayerListPtr = 0x8291D968u, kObjectsPtr = 0x8291D9F0u;
constexpr uint32_t kCameraPtr = 0x8291D9B8u, kViewW = 0x8291CFB8u, kViewH = 0x8291CFACu;
constexpr uint32_t kMapPtr = 0x8291D918u;

// ---- State -----------------------------------------------------------------------

struct Drop {
  const Card* card = nullptr;
  double x = 0.0, y = 0.0, vy = 0.0, floor_y = 0.0, age = 0.0;  // (x, y) = its lower corner
  double rest = 0.0;  // seconds on the ground
  bool dying = false;  // given to a player without a body
  bool now = false;    // the stage is over: at the player's next step
  Clock::time_point at = Clock::now();
  Flight flight;
};
struct TeamPickup {  // a teammate's card, waiting for the game thread
  uint16_t enemy_id = 0;
  uint8_t slot = 0;
  float x = 0.0f, y = 0.0f;
  Clock::time_point at{};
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
std::vector<TeamPickup> g_team;
View g_view;
Clock::time_point g_player_at{};  // the local player's last step
Clock::time_point g_ended_at{};   // the stage ended with cards still around

std::array<std::atomic<bool>, 256> g_owns{};
std::atomic<int> g_luck{0}, g_count{0};
std::atomic<float> g_regen{1.0f};

struct RegenBoost {
  uint32_t stats = 0;
  uint32_t was[3] = {}, wrote[3] = {};
};

constexpr double kHalfCard = 6.0;         // from its lower corner up to its middle
constexpr double kPickupDelay = 0.6;      // the card is seen before a player standing there takes it

// ---- mod_cards.toml --------------------------------------------------------------

void PublishLocked(bool at_start = false) {
  for (size_t i = 0; i < g_owns.size(); ++i) g_owns[i].store(g_owned.test(i), std::memory_order_relaxed);
  g_luck.store(LuckBonus(g_owned), std::memory_order_relaxed);
  harmony::card_rewards::SetOwned(CountOwned(g_owned, Kind::kRegular), at_start);
  g_count.store(CountOwned(g_owned, Kind::kRegular) + CountOwned(g_owned, Kind::kMiniBoss) + CountOwned(g_owned, Kind::kBoss),
                std::memory_order_relaxed);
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
  if (!CanDrop(g_owned, enemy_id, tier) || !Roll(g_rng, DropRate(tier))) return;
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

void Middle(PPCContext& ctx, uint8_t* base, uint32_t game_player, double* x, double* y) {
  const PPCContext saved = ctx;
  ctx.r1.u64 = (ctx.r1.u32 - 256u) & ~15u;
  const uint32_t out = ctx.r1.u32 + 128u;
  ctx.r3.u64 = game_player;
  ctx.r4.u64 = out;
  __imp__sub_82448730(ctx, base);
  *x = F32(out);
  *y = F32(out + 4u);
  ctx = saved;
}

thread_local uint32_t t_icon_cell = 0;  // for sub_823C9448, 0 = the item's own

// The same steps as for an item (sub_82460F40, event 260). Any weapon's id picks the sheet the card icons are on.
bool ShowBubble(PPCContext& ctx, uint8_t* base, uint32_t game_player, const Card& card) {
  const PPCContext saved = ctx;
  ctx.r1.u64 = (ctx.r1.u32 - 512u) & ~15u;
  const uint32_t text = ctx.r1.u32 + 128u;
  ctx.r3.u64 = game_player + kPlayerBubble;
  __imp__sub_825A6AF8(ctx, base);
  const uint32_t window = ctx.r3.u32;
  const uint32_t frame = window ? U32(window + 12u) : 0u, lines = window ? U32(window + 16u) : 0u;
  const bool ok = IsGuestPtr(frame) && IsGuestPtr(lines);
  if (ok) {
    ctx.r3.u64 = window;
    ctx.f1.f64 = F32(game_player + kPlayerX) + 0.5f * (F32(game_player + kPlayerBox) + F32(game_player + kPlayerBox + 8u));
    ctx.f2.f64 = F32(game_player + kPlayerY) + F32(game_player + kPlayerBox + 12u) - 36.0f;
    __imp__sub_825A0128(ctx, base);
    SetU32(frame, AsBits(-60.0f));
    SetU32(frame + 4u, AsBits(48.0f));
    SetU32(frame + 364u, 1u);
    *At(frame + 360u) = 1;
    const std::string s = BubbleText(card);
    std::memcpy(At(text), s.c_str(), s.size() + 1);
    ctx.r3.u64 = lines;
    ctx.r4.u64 = text;
    ctx.r5.u64 = harmony::extras::ItemGlobalId(3, 1);
    const uint32_t cell = IconCell(card.kind);
    t_icon_cell = harmony::asset_patch::HasIcon(cell) ? cell : 0u;
    __imp__sub_825A1AC8(ctx, base);
    t_icon_cell = 0;
  }
  ctx = saved;
  return ok;
}

// ---- Teammates -------------------------------------------------------------------

#pragma pack(push, 1)
struct CardPickupPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t slot;  // the sender's place in the game's player list
  uint8_t chapter;
  uint16_t enemy_id;
  uint16_t reserved;
  float x, y;           // where the sender stands
  uint64_t session_id;  // pickups from another party are dropped
};
#pragma pack(pop)
static_assert(sizeof(CardPickupPacket) == 28, "extras packets are on the wire: their size must not change");
constexpr uint32_t kSlots = 6;

// The player object in a place of the game's player list, or 0 (sub_8245CD58).
uint32_t PlayerInSlot(uint32_t slot) {
  const uint32_t list = U32(kPlayerListPtr), objects = U32(kObjectsPtr);
  const uint32_t handles = list ? U32(list + 20u) : 0u, table = objects ? U32(objects + 172u) : 0u;
  const uint32_t handle = handles && slot < kSlots ? U32(handles + 4u * slot) : 0u;
  if (!handle || !table) return 0;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  return U32(entry) == handle ? U32(entry + 4u) : 0u;
}

// There is a party, and everybody in it but the local player is a skeleton.
bool AmongSkeletons() {
  const auto skeleton = [](uint32_t p) { return U32(p + 44u) != 0u && U32(p + 44u) == U32(p + 52u); };  // looks like one
  int others = 0;
  bool here = false;
  for (uint32_t i = 0; i < kSlots; ++i) {
    const uint32_t p = PlayerInSlot(i);
    if (!IsGuestPtr(p)) continue;
    const bool local = U32(p + kPlayerIsLocal) == 1u;
    if (skeleton(p) == local) return false;
    here = here || local;
    others += local ? 0 : 1;
  }
  return here && others > 0;
}

void TellTeam(uint32_t game_player, const Card& card) {
  if (!harmony::netplay::online::Connected()) return;
  CardPickupPacket pkt{};
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  if (pkt.session_id == 0u) return;
  harmony::extras_packet::Stamp(pkt, harmony::extras_packet::kPktCardPickup);
  while (pkt.slot < kSlots && PlayerInSlot(pkt.slot) != game_player) ++pkt.slot;
  pkt.chapter = static_cast<uint8_t>(std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255));
  pkt.enemy_id = card.enemy_id;
  pkt.x = F32(game_player + kPlayerX);
  pkt.y = F32(game_player + kPlayerY);
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

// The sender's character here: the one in the same place of the list, else the teammate nearest to the sender.
uint32_t FindTeammate(const TeamPickup& t) {
  const auto is_mate = [](uint32_t p) { return IsGuestPtr(p) && U32(p + kPlayerIsLocal) != 1u; };
  if (const uint32_t p = PlayerInSlot(t.slot); is_mate(p)) return p;
  uint32_t best = 0;
  double nearest = 1.0e9;
  for (uint32_t i = 0; i < kSlots; ++i) {
    const uint32_t p = PlayerInSlot(i);
    if (!is_mate(p)) continue;
    const double d = std::hypot(F32(p + kPlayerX) - t.x, F32(p + kPlayerY) - t.y);
    if (d < nearest) {
      nearest = d;
      best = p;
    }
  }
  return best;
}

void ShowTeamPickups(PPCContext& ctx, uint8_t* base) {
  std::vector<TeamPickup> team;
  {
    std::lock_guard lock(g_mutex);
    team.swap(g_team);
  }
  for (const auto& t : team) {
    if (Clock::now() - t.at > std::chrono::seconds(3)) continue;  // came while this player was not in the stage
    const Card* card = Find(t.enemy_id);
    const uint32_t mate = FindTeammate(t);
    const bool shown = card && mate && ShowBubble(ctx, base, mate, *card);
    REXLOG_INFO("[cards] a teammate picked up {} (place {}): bubble {}", card ? card->name : "?", t.slot,
                shown ? "shown" : "not shown");
  }
}

/// ---- Each step -------------------------------------------------------------------

void MoveDropsLocked(PPCContext& ctx, uint8_t* base, uint32_t game_player, float dt, bool skeleton,
                     std::vector<Drop>* got) {
  g_view.sprites.clear();
  if (g_drops.empty()) return;
  const double px = F32(game_player + kPlayerX), py = F32(game_player + kPlayerY);
  const bool in_menu = U32(game_player + kPlayerControl) == 1u;
  double tx = 0.0, ty = 0.0;
  Middle(ctx, base, game_player, &tx, &ty);
  // Alive or a skeleton. Else (dying) there is nobody to fly to, and the card only takes its time.
  const bool body = (skeleton || PlayerHp(ctx, base, game_player) > 0.0f) && std::isfinite(tx) && std::isfinite(ty);
  const auto edge = [&](uint32_t i) { return F32(game_player + kPlayerBox + 4u * i); };
  const double left = px + std::min(edge(0), edge(2)), right = px + std::max(edge(0), edge(2));
  const double top = py + std::min(edge(1), edge(3)), bottom = py + std::max(edge(1), edge(3));
  for (auto it = g_drops.begin(); it != g_drops.end();) {
    Drop& d = *it;
    d.age += dt;
    bool touched = d.now;
    if (!d.flight.started) {
      Fall(dt, d.floor_y, &d.y, &d.vy);
      if (d.y == d.floor_y && d.vy == 0.0) d.rest += dt;
      touched = touched || (body && d.age >= kPickupDelay && std::fabs(d.x - px) <= 18.0 && d.y >= py - 40.0 &&
                            d.y - 12.0 <= py + 24.0);
    }
    if (!body) {
      d.dying = d.rest >= kRestSeconds;
      touched = touched || d.dying;
    } else if (!touched && d.rest >= kRestSeconds) {
      const auto reaches = [&](double x, double y) {
        return x + kFlyReach >= left && x - kFlyReach <= right && y + kFlyReach >= top && y - kFlyReach <= bottom;
      };
      if (!d.flight.started) {
        REXLOG_INFO("[cards] {} card leaves for the player: ({:.0f}, {:.0f}) -> ({:.0f}, {:.0f})", d.card->name, d.x, d.y, tx, ty);
      }
      double y = d.y - kHalfCard;
      touched = reaches(d.x, y);
      if (!touched) Fly(dt, tx, ty, std::uniform_real_distribution<double>(-1.0, 1.0)(g_rng), &d.flight, &d.x, &y);
      d.y = y + kHalfCard;
      touched = touched || reaches(d.x, y);
    }
    if (touched) {
      got->push_back(d);
      it = g_drops.erase(it);
      continue;
    }
    // The stage goes on behind the game's menus, so the card does too, but it is not drawn over them.
    if (!in_menu) {
      g_view.sprites.push_back({static_cast<float>(d.x), static_cast<float>(d.y),
                                static_cast<int>(d.age * 10.0) % kSpinFrames, d.card->kind});
    }
    ++it;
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

// ---- Pickup ----------------------------------------------------------------------

// The blue cards the player has seen come in: all but the ones still on their way.
int BlueCollected() {
  std::lock_guard lock(g_mutex);
  int n = CountOwned(g_owned, Kind::kRegular);
  for (const Drop& d : g_drops) n -= d.card->kind == Kind::kRegular ? 1 : 0;
  return n;
}

// Cards of a player who has no step to show them in any more: only the jingle of the rarest.
void Collect(const std::vector<Drop>& drops, const char* why) {
  const Card* best = nullptr;
  for (const Drop& d : drops) {
    if (!best || d.card->kind > best->kind) best = d.card;
    REXLOG_INFO("[cards] {} card collected: {}", d.card->name, why);
  }
  if (!best) return;
  harmony::card_sound::Play(static_cast<uint32_t>(best->kind));
  harmony::card_rewards::OnCardsShown(BlueCollected());
}

void PickUp(PPCContext& ctx, uint8_t* base, uint32_t game_player, const Drop& d) {
  const uint32_t kind = static_cast<uint32_t>(d.card->kind);
  if (harmony::card_sound::Ready(kind)) harmony::card_sound::Play(kind);
  else PlayPickupSound(ctx, base);
  const bool shown = ShowBubble(ctx, base, game_player, *d.card);
  TellTeam(game_player, *d.card);
  harmony::card_rewards::OnCardsShown(BlueCollected());
  REXLOG_INFO("[cards] {} card picked up {}{}", d.card->name,
              d.now              ? "as the stage ended"
              : d.dying          ? "while the player was dying"
              : d.flight.started ? "after flying to the player"
                                 : "from the ground", shown ? "" : " (no bubble)");
}

thread_local bool g_in_dracula_death = false;

}  // namespace

// ---- Interface -------------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_cards.toml";
  LoadLocked();
  PublishLocked(true);
  char line[160];
  std::snprintf(line, sizeof(line), "%d owned (%d gold: +%d luck, %d green: MP regen x%.4f), drop rate Hard+ %g%%, Legend %g%%",
                static_cast<int>(g_owned.count()), static_cast<int>(CountOwned(g_owned, Kind::kBoss)), LuckBonus(g_owned),
                static_cast<int>(CountOwned(g_owned, Kind::kMiniBoss)), MpRegenMult(g_owned), kDropRateHardPlus * 100.0,
                kDropRateLegend * 100.0);
  g_boot_log.push_back(line);
}

bool Owns(uint32_t enemy_id) {
  return enemy_id < g_owns.size() && g_owns[enemy_id].load(std::memory_order_relaxed);
}

int OwnedCount() { return g_count.load(std::memory_order_relaxed); }
bool OwnsAll() { return OwnedCount() == static_cast<int>(std::size(kCards)); }

int LuckBonusNow() { return g_luck.load(std::memory_order_relaxed); }

namespace {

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

}  // namespace

void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, float dt, bool skeleton) {
  ShowTeamPickups(ctx, base);
  harmony::card_rewards::OnLocalPlayerTick(ctx, base, game_player, skeleton);
  std::vector<Drop> got;
  {
    std::lock_guard lock(g_mutex);
    g_player_at = Clock::now();
    MoveDropsLocked(ctx, base, game_player, dt, skeleton, &got);
  }
  for (const Drop& d : got) PickUp(ctx, base, game_player, d);
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  CardPickupPacket pkt{};
  if (!data || len < sizeof(pkt)) return;
  std::memcpy(&pkt, data, sizeof(pkt));
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u || pkt.session_id != session || !Find(pkt.enemy_id) || !std::isfinite(pkt.x) || !std::isfinite(pkt.y) ||
      !harmony::stage_flow::IsInStage() || pkt.chapter != harmony::stage_flow::CurrentStageChapter()) {
    return;
  }
  REXLOG_DEBUG("[cards] pickup {} from {:08X}", pkt.enemy_id, from_vip);
  std::lock_guard lock(g_mutex);
  if (g_team.size() < 16) g_team.push_back({pkt.enemy_id, pkt.slot, pkt.x, pkt.y, Clock::now()});
}

void OnStageChange(bool ended) {
  std::vector<Drop> left;
  {
    std::lock_guard lock(g_mutex);
    if (g_unsaved) SaveLocked();
    if (ended && !g_drops.empty()) {
      for (Drop& d : g_drops) d.now = true;
      if (g_ended_at == Clock::time_point{}) g_ended_at = Clock::now();
      return;
    }
    left.swap(g_drops);
    g_ended_at = {};
    g_view.sprites.clear();
  }
  Collect(left, "the stage is over");
}

void OnMainLoopTick() {
  bool ended = false;
  std::vector<Drop> left;
  {
    std::lock_guard lock(g_mutex);
    for (const auto& line : g_boot_log) REXLOG_INFO("[cards] {}", line);
    g_boot_log.clear();
    if (g_drops.empty()) {
      g_ended_at = {};
      return;
    }
    // The player gets a moment to take a step after the end; without any step nobody can fetch a card.
    const auto now = Clock::now();
    ended = g_ended_at != Clock::time_point{};
    const bool over = ended && now - g_ended_at > std::chrono::seconds(1);
    std::erase_if(g_drops, [&](const Drop& d) {
      const bool gone = now - std::max(g_player_at, d.at) > std::chrono::duration<double>(kRestSeconds + 1.0);
      if (over || gone) left.push_back(d);
      return over || gone;
    });
    if (over) g_ended_at = {};
    if (g_drops.empty()) g_view.sprites.clear();
  }
  if (!left.empty()) Collect(left, ended ? "the stage is over" : "the player is gone");
  else if (!ended && !harmony::stage_flow::IsInStage()) OnStageChange(true);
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
  const uint8_t* counted = cards::IsGuestPtr(record) ? cards::At(enemy + cards::kEnemyCounted) : nullptr;
  const uint8_t* id_at = cards::IsGuestPtr(record) ? cards::At(record + 2u) : nullptr;
  const bool fresh = counted && *counted == 0;
  uint32_t id = id_at ? rex::memory::load_and_swap<uint16_t>(id_at) : 0xFFFFu;
  __imp__sub_82247990(ctx, base);
  if (!fresh || *counted == 0) return;
  // Dracula has one card, for his last form's death.
  if (cards::g_in_dracula_death) id = cards::kDraculaId;
  else if (id == cards::kDraculaId) return;
  cards::OnKill(ctx, base, enemy, id);
  const cards::Card* card = cards::Find(id);
  if (card && card->kind == cards::Kind::kBoss && cards::AmongSkeletons()) harmony::achievements::OnBossDownAmongSkeletons();
  if (card && card->kind == cards::Kind::kBoss) harmony::achievements::OnBossDown(enemy);  // Sorin's One Draw
}

REX_HOOK_RAW(sub_82285218) {
  cards::g_in_dracula_death = true;
  __imp__sub_82285218(ctx, base);
  cards::g_in_dracula_death = false;
}

// sub_823C9448(item id) -> its cell on the icon sheet
REX_HOOK_RAW(sub_823C9448) {
  if (cards::t_icon_cell != 0) {
    ctx.r3.u64 = cards::t_icon_cell;
    return;
  }
  if (const auto skill = harmony::sorin_skills::SkillOfGid(ctx.r3.u32); skill != harmony::sorin_skills::kNone) {
    ctx.r3.u64 = harmony::sorin_skills::CellOf(skill);
    return;
  }
  __imp__sub_823C9448(ctx, base);
  if (ctx.r3.u32 == harmony::yamato_look::kIconCell && !harmony::asset_patch::HasIcon(ctx.r3.u32)) {
    ctx.r3.u64 = harmony::yamato_look::kMuramasaIconCell;
  }
}

// Green cards: the local player's own MP regen.
REX_HOOK_RAW(sub_82447D40) {
  const uint32_t player = ctx.r3.u32;
  const bool own = cards::U32(player + cards::kPlayerIsLocal) == 1u;
  const auto boost = cards::BeginRegen(own ? cards::U32(player + cards::kPlayerDll) : 0u);
  __imp__sub_82447D40(ctx, base);
  cards::EndRegen(boost);
}

REX_HOOK_RAW(sub_8245D9A0) {
  const uint32_t out = ctx.r4.u32;
  const bool in_stage = ctx.r3.s32 == 0;  // else a character in the menus, whose HP (+0) is shown full
  __imp__sub_8245D9A0(ctx, base);
  if (const int hp = harmony::card_rewards::MaxHpNow(); hp > 0 && out) {
    for (const uint32_t at : {out, out + 8u}) {
      if (at == out && in_stage) continue;
      cards::SetU32(at, cards::AsBits(cards::F32(at) + static_cast<float>(hp)));
    }
  }
  if (const int luck = cards::LuckBonusNow(); luck > 0 && out) {
    cards::SetU32(out + 44u, cards::AsBits(cards::F32(out + 44u) + static_cast<float>(luck)));
  }
}
