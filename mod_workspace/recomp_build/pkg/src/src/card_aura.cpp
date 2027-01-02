// Card auras in the game: see card_aura.h. The pictures are in card_aura_core.h.

#include "generated/default/harmonyrecomp_init.h"

#include "card_aura.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#include <imgui.h>
#include <toml++/toml.hpp>

#include <rex/hook.h>
#include <rex/graphics/command_processor.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>

#include "achievements.h"
#include "card_aura_core.h"
#include "card_aura_eyes.h"
#include "cards.h"
#include "cards_core.h"
#include "guest_mem.h"
#include "mod_extras.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "stage_flow.h"
#include "testbot.h"
#include "widescreen.h"

// Draws a player and all they hold (r3 = player)
extern "C" REX_FUNC(__imp__sub_824476B8);
// Draws the weapon a player holds (r3 = weapon object)
extern "C" REX_FUNC(__imp__sub_824699B8);
// Hands the finished picture to the graphics side (the only caller of VdSwap)
extern "C" REX_FUNC(__imp__sub_82644C20);
// Draws one picture of a 2D animation file: (OPD, picture, x, y, mirror bits: 1 = y, 2 = x, colour, 0)
extern "C" REX_FUNC(__imp__sub_823D2648);
// Moves a player's visibility (r3 = player) towards what it should be. Once they are fully there it starts the afterimage
// of those who have one.
extern "C" REX_FUNC(__imp__sub_82452F48);

namespace harmony::card_aura {
namespace {

using Clock = std::chrono::steady_clock;

using harmony::guest::At;
using harmony::guest::F32;
using harmony::guest::PlayerInSlot;
using harmony::guest::U16;
using harmony::guest::U32;
int S16(uint32_t a) { return static_cast<int16_t>(U16(a)); }
bool Ok(uint32_t p) { return harmony::guest::IsGuestPtr(p); }

constexpr uint32_t kOpdLayer = 120u, kOpd = 44u, kSkeletonOpd = 52u, kPlayerCharacter = 2328u, kPlayerIsLocal = 2352u, kPlayerControl = 2380u;
constexpr uint32_t kCameraPtr = 0x8291D9B8u, kViewW = 0x8291CFB8u, kViewH = 0x8291CFACu;
constexpr uint32_t kSlots = harmony::guest::kPlayerSlots;

// Layers 7 to 10 are drawn at a place on the screen instead of in the stage (sub_823D69E0). A player who is off the
// screen is drawn there: the small picture in the game's pointer to them.
bool InStage(uint32_t opd) {
  const uint32_t layer = U32(opd + kOpdLayer);
  return layer < 7u || layer > 10u;
}

// How far a character's feet are below the point their pictures hang on. Most stand right on it.
int FeetBelow(uint32_t character) {
  switch (character) {
    case 2u: return 25;  // Alucard
    case 5u: return 24;  // Richter
    case 9u: return 22;  // Maria
    default: return 0;
  }
}

// ---- Settings --------------------------------------------------------------------

struct Settings {
  bool on = true, show_team = true;
  int id = static_cast<int>(Id::kCards);
  std::map<int, Colours> colours;  // only the auras whose colours were changed
  std::map<int, bool> rainbow;
};
struct Worn {  // what one player wears
  int id = 0;  // 0 = none
  Colours colours{};
  bool rainbow = false;
  bool operator==(const Worn&) const = default;
};

std::mutex g_mutex;  // guards everything below up to the atomics
Settings g_set;
std::filesystem::path g_path;
Worn g_test;
bool g_testing = false;

std::atomic<uint32_t> g_swaps{0};  // pictures the game has finished

uint32_t SwapsShown() {  // pictures that have reached the screen
  auto* rt = rex::Runtime::instance();
  auto* gs = rt ? static_cast<rex::graphics::GraphicsSystem*>(rt->graphics_system()) : nullptr;
  auto* cp = gs ? gs->command_processor() : nullptr;
  return cp ? cp->swap_count() : 0u;
}

struct Body {  // one player as the game drew them in one picture
  uint32_t swap = 0;  // which picture
  Shape shape;
  int x = 0, y = 0;  // their feet in the stage
  double height = 0.0;
  float solid = 1.0f;  // 0 = see-through
  bool local = false, visible = false;
  Clock::time_point at{};
};
struct Seen {  // where an eye was in the stage
  Clock::time_point at{};
  double x = 0.0, y = 0.0;
};
struct Player {
  std::array<Body, kHistory> bodies;
  uint32_t last = 0;  // the newest one's place
  std::deque<Seen> eyes;  // of the last half second, newest first
  art::Work work;
};
std::array<Player, kSlots> g_players;
struct View {
  uint32_t swap = 0;
  float zoom = 1.0f, off_x = 0.0f, off_y = 0.0f, w = 0.0f, h = 0.0f;
};
std::array<View, kHistory> g_views;
bool g_in_menu = false;  // the local player has one of the stage's menus open

struct Mate {
  Worn worn;
  uint32_t from = 0;
  Clock::time_point at{};
};
std::array<Mate, kSlots> g_mates;
Clock::time_point g_sent_at{};
Worn g_sent;
std::string g_last_draw;  // for the test bed
int g_last_lead = 0;      // how many pictures the game was ahead of it

const Colours* PickedColours(const Settings& s, int id) {
  const auto it = s.colours.find(id);
  return it == s.colours.end() ? nullptr : &it->second;
}
Worn Chosen(const Settings& s, int id) {
  const Look* look = FindLook(id);
  if (!look) return {};
  Worn w;
  w.id = id;
  const Colours* own = PickedColours(s, id);
  w.colours = own ? *own : DefaultColours(*look);
  const auto r = s.rainbow.find(id);
  w.rainbow = r != s.rainbow.end() && r->second;
  return w;
}
bool Unlocked(int id) { return harmony::cards::OwnsAll() || harmony::achievements::UnlocksAura(id); }

Worn WornNowLocked() {
  if (g_testing) return g_test;
  return g_set.on && Unlocked(g_set.id) ? Chosen(g_set, g_set.id) : Worn{};
}

std::string HexColour(uint32_t c) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "\"%06X\"", c & 0xFFFFFFu);
  return buf;
}

// Temp file + rename, so the file on disk is always a complete one.
void SaveLocked() {
  if (g_path.empty()) return;
  auto tmp = g_path;
  tmp += ".tmp";
  bool ok = false;
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << "# F6 > Character > Aura\n"
        << "enabled = " << (g_set.on ? "true" : "false") << "\nshow_teammates = " << (g_set.show_team ? "true" : "false")
        << "\naura = " << g_set.id << "\n";
    out << "\n[colours]\n";
    for (const auto& [id, c] : g_set.colours) {
      const Look* look = FindLook(id);
      out << id << " = [";
      for (int i = 0; look && i < look->picks; ++i) out << (i ? ", " : "") << HexColour(c[static_cast<size_t>(i)]);
      out << "]\n";
    }
    out << "\n[rainbow]\n";
    for (const auto& [id, on] : g_set.rainbow) {
      if (on) out << id << " = true\n";
    }
    out.flush();
    ok = out.good();
  }
  std::error_code ec;
  if (ok) std::filesystem::rename(tmp, g_path, ec);
  if (ok && !ec) return;
  REXLOG_ERROR("[aura] could not save {} ({})", g_path.string(), ec ? ec.message() : "write failed");
  std::filesystem::remove(tmp, ec);
}

void LoadLocked() {
  std::ifstream in(g_path, std::ios::binary);
  if (!in) return;  // nothing changed yet
  try {
    const auto tbl = toml::parse(in, std::string_view("mod_aura.toml"));
    g_set.on = tbl["enabled"].value_or(true);
    g_set.show_team = tbl["show_teammates"].value_or(true);
    if (const int id = tbl["aura"].value_or(g_set.id); FindLook(id)) g_set.id = id;
    for (const Look& look : kLooks) {
      const int id = static_cast<int>(look.id);
      const std::string key = std::to_string(id);
      if (tbl["rainbow"][key].value_or(false)) g_set.rainbow[id] = true;
      const auto* list = tbl["colours"][key].as_array();
      if (!list) continue;
      Colours c = DefaultColours(look);
      for (size_t i = 0; i < list->size() && i < static_cast<size_t>(look.picks); ++i) {
        const auto text = (*list)[i].value<std::string>();
        if (text && text->size() == 6 && text->find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) {
          c[i] = static_cast<uint32_t>(std::stoul(*text, nullptr, 16));
        }
      }
      if (c != DefaultColours(look)) g_set.colours[id] = c;
    }
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[aura] mod_aura.toml can't be read, using defaults: {}", err.what());
  }
}

// ---- The character's shape, from the game's drawing ---------------------------------

struct Sprite {
  uint32_t opd = 0, frame = 0;
  int x = 0, y = 0;
  uint32_t mirror = 0;
  bool held = false;
  uint32_t colour = ~0u;  // what the game draws it in: red, green, blue, opacity
};
// Set while the game draws a player. The game's worker threads take turns at that, so each has its own.
thread_local uint32_t t_player = 0, t_player_opd = 0;
thread_local bool t_held = false;
thread_local std::vector<Sprite> t_sprites;

// The pixels of one picture, as sub_823D42B0 puts it together and sub_823D2648 places it. `x`, `y` = where the
// picture's origin is, from the character's.
void AddSprite(const Sprite& s, int x, int y, Shape* shape) {
  const uint32_t data = U32(s.opd + 12u);
  if (!Ok(data)) return;
  const uint32_t count = U32(data + 56u), heads = U32(data + 68u), lists = U32(data + 76u);
  const uint32_t sheet_count = U32(data + 52u), sheets = U32(data + 40u);
  if (!Ok(count) || !Ok(heads) || !Ok(lists) || !Ok(sheet_count) || !Ok(sheets) || s.frame >= U16(count)) return;
  const uint32_t head = U32(heads + s.frame * 4u), parts = U32(lists + s.frame * 4u);
  if (!Ok(head) || !Ok(parts)) return;
  const int ox = S16(head + 33u) + S16(s.opd + 116u), oy = S16(head + 35u) - S16(s.opd + 118u);
  const uint32_t n = std::min<uint32_t>(U16(head + 41u), 64u), n_sheets = U16(sheet_count);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t p = parts + i * 22u;
    const int px = S16(p), py = S16(p + 2u), w = std::min<int>(static_cast<int>(U16(p + 10u)), 128),
              h = std::min<int>(static_cast<int>(U16(p + 12u)), 128);
    const uint32_t u = U16(p + 6u), v = U16(p + 8u), flip = *At(p + 15u);
    if (u + static_cast<uint32_t>(w) > 128u || v + static_cast<uint32_t>(h) > 128u) continue;
    // Which 128x128 cell: counted through all the sheets
    uint32_t cell = U16(p + 4u), image = 0, across = 1;
    for (uint32_t k = 0; k < n_sheets && !image; ++k) {
      const uint32_t entry = U32(sheets + k * 4u), img = Ok(entry) ? U32(entry + 8u) : 0u;
      if (!Ok(img)) break;
      across = std::max(1u, U16(img) >> 7);
      const uint32_t cells = across * std::max(1u, U16(img + 2u) >> 7);
      if (cell < cells) image = img;
      else cell -= cells;
    }
    if (!image || *At(image + 4u) != 0u) continue;  // 0 = 4 bits per pixel, as in every player and weapon file
    const uint32_t cells = U32(image + 8u), pixels = Ok(cells) ? U32(cells + (cell / across * 2u + cell % across) * 4u) : 0u;
    const uint8_t* px4 = Ok(pixels) ? At(pixels) : nullptr;
    if (!px4) continue;
    for (int yy = 0; yy < h; ++yy) {
      const uint32_t sy = v + static_cast<uint32_t>((flip & 1u) ? h - 1 - yy : yy);
      for (int xx = 0; xx < w; ++xx) {
        const uint32_t sx = u + static_cast<uint32_t>((flip & 2u) ? w - 1 - xx : xx);
        const uint8_t two = px4[sy * 64u + sx / 2u];
        if (((sx & 1u) ? two & 15u : two >> 4) == 0u) continue;
        const int dx = px + xx - ox, dy = py + yy - oy;
        shape->Set(x + ((s.mirror & 2u) ? -1 - dx : dx), y + ((s.mirror & 1u) ? -1 - dy : dy), s.held);
      }
    }
  }
}

uint32_t SlotOf(uint32_t player) {
  uint32_t slot = 0;
  while (slot < kSlots && PlayerInSlot(slot) != player) ++slot;
  return slot;
}

// The eye and where it has been. Without a place for this picture (the face is hidden) it goes out.
void FollowEye(Player& p, Body& b, uint32_t character, const Sprite& s, Clock::time_point now) {
  constexpr double kStep = 1.0 / 60.0, kGap = 0.2, kWarp = 48.0;
  const auto age = [&](const Seen& e) { return std::chrono::duration<double>(now - e.at).count(); };
  Shape::Eye& eye = b.shape.eye;
  eye.ok = false;
  const uint32_t data = U32(s.opd + 12u), count = Ok(data) ? U32(data + 56u) : 0u;
  const eyes::Place place = Ok(count) ? eyes::At(character, U16(count), s.frame) : eyes::Place{};
  if (!place.ok) return;
  const int x = place.x - S16(s.opd + 116u), y = place.y + S16(s.opd + 118u);
  eye.ok = true;
  eye.left = place.left != ((s.mirror & 2u) != 0u);
  eye.x = s.x - b.x + ((s.mirror & 2u) ? -1 - x : x);
  eye.y = s.y - b.y + ((s.mirror & 1u) ? -1 - y : y);
  const Seen here{now, b.x + eye.x, b.y + eye.y};
  if (!p.eyes.empty() && (age(p.eyes.front()) > kGap || std::hypot(p.eyes.front().x - here.x, p.eyes.front().y - here.y) > kWarp)) p.eyes.clear();
  p.eyes.push_front(here);
  while (age(p.eyes.back()) > kStep * (Shape::kTrail + 4)) p.eyes.pop_back();
  size_t k = 0;
  for (int i = 0; i < Shape::kTrail; ++i) {
    const double want = i * kStep;
    while (k + 1 < p.eyes.size() && age(p.eyes[k + 1]) <= want) ++k;
    Seen at = p.eyes[k];
    if (k + 1 < p.eyes.size()) {  // between two pictures
      const Seen& older = p.eyes[k + 1];
      const double a = age(at), u = std::clamp((want - a) / std::max(1e-6, age(older) - a), 0.0, 1.0);
      at.x += (older.x - at.x) * u;
      at.y += (older.y - at.y) * u;
    }
    eye.trail[static_cast<size_t>(i)] = {at.x - here.x, at.y - here.y};
  }
}

uint64_t Hash(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }

void OnPlayerDrawn(uint32_t player) {
  if (!harmony::stage_flow::IsInStage()) return;
  const bool local = U32(player + kPlayerIsLocal) == 1u;
  const uint32_t slot = SlotOf(player), swap = g_swaps.load(std::memory_order_relaxed) + 1u;
  std::lock_guard lock(g_mutex);
  if (local) {
    g_in_menu = U32(player + kPlayerControl) == 1u;
    if (const uint32_t cam = U32(kCameraPtr); Ok(cam)) {
      // In 1920x1080 view units: x on screen = world x * zoom + (+720), y = world y * zoom - (+724).
      g_views[swap % kHistory] = {swap, F32(cam + 664u), F32(cam + 720u), -F32(cam + 724u), static_cast<float>(U32(kViewW)), static_cast<float>(U32(kViewH))};
    }
  }
  if (slot >= kSlots) return;
  Player& p = g_players[slot];
  if (p.bodies[p.last].swap != swap) {  // a new picture: goes on from the last one
    const uint32_t next = swap % kHistory;
    if (next != p.last) p.bodies[next] = p.bodies[p.last];
    p.last = next;
    p.bodies[next].swap = swap;
  }
  Body& b = p.bodies[p.last];
  const auto body = std::find_if(t_sprites.begin(), t_sprites.end(), [](const Sprite& s) { return !s.held; });
  // A skeleton wears no aura.
  b.visible = body != t_sprites.end() && U32(player + kOpd) != U32(player + kSkeletonOpd);
  b.local = local;
  if (!b.visible) return;
  const auto now = Clock::now();
  const double dt = std::chrono::duration<double>(now - b.at).count();
  b.at = now;
  b.solid = Solidity(body->colour);
  b.x = body->x;
  b.y = body->y + FeetBelow(U32(player + kPlayerCharacter));
  uint64_t key = 14695981039346656037ull;
  for (const Sprite& s : t_sprites) {
    key = Hash(Hash(Hash(Hash(Hash(key, U32(s.opd + 12u)), s.frame), static_cast<uint32_t>(s.x - b.x)),
                    static_cast<uint32_t>(s.y - b.y)), s.mirror | (s.held ? 4u : 0u));
  }
  key |= 1u;  // never 0
  if (b.shape.key != key) {
    b.shape.Clear();
    for (const Sprite& s : t_sprites) AddSprite(s, s.x - b.x, s.y - b.y, &b.shape);
    b.shape.key = key;
    b.height = b.shape.MeasureHeight();
  }
  FollowEye(p, b, U32(player + kPlayerCharacter), *body, now);
  // What sits over the head follows it smoothly (crouching, jumping).
  if (b.height > 0.0) b.shape.height = dt > 0.5 ? b.height : b.shape.height + (b.height - b.shape.height) * std::min(1.0, dt * 9.0);
}

// ---- Teammates -------------------------------------------------------------------

#pragma pack(push, 1)
struct AuraPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t slot;  // the sender's place in the game's player list
  uint8_t aura;  // 0 = none
  uint8_t flags;  // bit 0 = rainbow
  uint8_t reserved[3];
  uint32_t colours[kMaxPicks];
  uint64_t session_id;  // other parties' packets are dropped
};
#pragma pack(pop)

constexpr double kResend = 2.0, kForget = 7.0;  // seconds

Worn WornByLocked(uint32_t slot, bool local) {
  if (local) return WornNowLocked();
  const Mate& m = g_mates[slot];
  return g_set.show_team && Clock::now() - m.at < std::chrono::duration<double>(kForget) ? m.worn : Worn{};
}

// The Afterimage aura: the game can draw a trail of pictures behind anybody, but does so only for characters with the mark
// for it, a bit of the character's object. Soma, Alucard and Sorin have it; with the aura on the others get it too. Just before
// the game looks: with the fade a hair above 0 it finds the player arriving at fully there again and starts the trail by its
// own rules, so nothing else (death, possession, fading out) has to be handled here.
constexpr uint32_t kObject = 2340u, kObjectMarks = 528u, kTrailMark = 2u, kFade = 108u, kEffects = 2528u, kTrailEffect = 1u;
// The game starts the trail itself when the player has just finished fading in (0 = fully there). It won't while one of
// these four says yes (possessed, gone and the like), so this waits for that.
bool StartTrail(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t object, uint32_t slot) {
  for (const uint32_t method : {156u, 160u, 168u, 948u}) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = object;
    REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(object) + method));
    const bool yes = (ctx.r3.u32 & 0xFFu) != 0u;
    ctx = saved;
    if (yes) return false;
  }
  if (F32(player + kFade) == 0.0f) REX_STORE_U32(player + kFade, 0x3727C5ACu);  // 0.00001: done fading in the next moment
  if (harmony::testbot::Active()) REXLOG_INFO("[test] afterimage place {} starts", slot);
  return true;
}

void GiveAfterimage(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const uint32_t character = Ok(player) ? U32(player + kPlayerCharacter) : 0u, object = character ? U32(player + kObject) : 0u;
  if (!Ok(object) || OwnAfterimage(character)) return;
  const uint32_t slot = SlotOf(player), marks = U32(object + kObjectMarks);
  bool want = false;
  if (slot < kSlots && harmony::stage_flow::IsInStage()) {
    std::lock_guard lock(g_mutex);
    want = WornByLocked(slot, U32(player + kPlayerIsLocal) == 1u).id == static_cast<int>(Id::kEcho);
  }
  if (slot >= kSlots) return;
  static std::atomic<bool> waiting[kSlots];
  if (want == ((marks & kTrailMark) != 0u)) {
    if (want && waiting[slot].load(std::memory_order_relaxed)) waiting[slot] = !StartTrail(ctx, base, player, object, slot);
    return;
  }
  REX_STORE_U32(object + kObjectMarks, marks ^ kTrailMark);
  waiting[slot] = want && !StartTrail(ctx, base, player, object, slot);
  if (const uint32_t effects = U32(player + kEffects); !want && Ok(effects)) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = effects;
    ctx.r4.u64 = kTrailEffect;
    ctx.r5.u64 = ctx.r6.u64 = ctx.r7.u64 = 0u;  // off
    sub_82464870(ctx, base);
    ctx = saved;
  }
  if (harmony::testbot::Active()) REXLOG_INFO("[test] afterimage place {} character {} {}", slot, character, want ? "on" : "off");
}

// One aura on the screen or in the preview. Returns the number of strips drawn.
int Paint(ImDrawList* dl, const Worn& worn, const Shape& shape, art::Work* work, float left, float top, float px, float solid = 1.0f) {
  static Canvas canvas;  // UI thread only
  const Look* look = FindLook(worn.id);
  if (!look) return 0;
  const double now = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
  Colours colours = worn.colours;
  if (worn.rainbow) {
    for (int i = 0; i < look->picks; ++i) {
      const auto k = static_cast<size_t>(i);
      colours[k] = Rainbow(colours[k], now);
      if (colours[k] == look->pick[k].Default()) colours[k] ^= 1u;  // the default has shades of its own: no jump to them
    }
  }
  Render(*look, colours, now, shape, work, &canvas);
  int n = 0;
  // Edges on whole screen pixels, so neighbours neither overlap nor leave gaps.
  const auto ex = [&](int x) { return std::round(left + px * static_cast<float>(x)); };
  const auto ey = [&](int y) { return std::round(top + px * static_cast<float>(y)); };
  Strips(canvas, [&](int x0, int x1, int y, int r, int g, int b, int a) {
    dl->AddRectFilled(ImVec2(ex(x0), ey(y)), ImVec2(ex(x1), ey(y + 1)), IM_COL32(r, g, b, static_cast<int>(std::lround(static_cast<float>(a) * solid))));
    ++n;
  });
  return n;
}

}  // namespace

// ---- Interface -------------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_aura.toml";
  LoadLocked();
}

void OnLocalPlayerTick(uint32_t game_player) {
  if (!harmony::netplay::online::Connected()) return;
  AuraPacket pkt{};
  pkt.session_id = harmony::netplay::sessions::CurrentSessionId();
  if (pkt.session_id == 0u) return;
  {
    std::lock_guard lock(g_mutex);
    const Worn worn = WornNowLocked();
    const auto now = Clock::now();
    const double since = std::chrono::duration<double>(now - g_sent_at).count();
    // Again every 2 s, for players who join late; "none" only needs to be said while someone may still draw it.
    if (since < (worn == g_sent ? kResend : 0.2) || (worn.id == 0 && g_sent.id == 0)) return;
    const uint32_t slot = SlotOf(game_player);
    if (slot >= kSlots) return;
    g_sent_at = now;
    g_sent = worn;
    pkt.slot = static_cast<uint8_t>(slot);
    pkt.aura = static_cast<uint8_t>(worn.id);
    pkt.flags = worn.rainbow ? 1u : 0u;
    std::copy(worn.colours.begin(), worn.colours.end(), pkt.colours);
  }
  pkt.magic = harmony::extras::ExtrasNetMagic();
  pkt.version = harmony::extras::ExtrasNetWireVersion();
  pkt.type = kPktAura;
  harmony::extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  AuraPacket pkt{};
  if (!data || len < sizeof(pkt)) return;
  std::memcpy(&pkt, data, sizeof(pkt));
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u || pkt.session_id != session || pkt.slot >= kSlots) return;
  Worn worn;
  if (FindLook(pkt.aura)) {  // an aura of a newer build: none
    worn.id = pkt.aura;
    worn.rainbow = (pkt.flags & 1u) != 0u;
    for (int i = 0; i < kMaxPicks; ++i) worn.colours[static_cast<size_t>(i)] = pkt.colours[i] & 0xFFFFFFu;
  }
  std::lock_guard lock(g_mutex);
  for (Mate& m : g_mates) {
    if (m.from == from_vip) m = {};  // they may have changed places
  }
  g_mates[pkt.slot] = {worn, from_vip, Clock::now()};
}

Shown OnScreen() {
  static_assert(std::size(Shown{}.at) == kSlots);
  Shown out;
  std::lock_guard lock(g_mutex);
  const uint32_t shown = SwapsShown();
  const View* v = AtSwap(g_views, shown);
  if (!v || !StillThere(v->swap, shown) || !(v->zoom > 0.01f)) return out;
  out.swap = shown;
  out.zoom = v->zoom;
  out.cam_x = -v->off_x / v->zoom;
  out.cam_y = -v->off_y / v->zoom;
  out.view_w = v->w;
  out.view_h = v->h;
  for (uint32_t slot = 0; slot < kSlots; ++slot) {
    const Body* b = AtSwap(g_players[slot].bodies, shown);
    if (!b || !b->visible || !StillThere(b->swap, shown)) continue;
    out.at[slot] = {true, static_cast<float>(b->x), static_cast<float>(b->y)};
    if (b->local) out.own = static_cast<int>(slot);
  }
  return out;
}

void Draw(ImGuiIO& io) {
  if (!harmony::stage_flow::IsInStage() || io.DisplaySize.x <= 0.0f) return;
  std::lock_guard lock(g_mutex);
  const uint32_t shown = SwapsShown();
  const View* view = AtSwap(g_views, shown);
  if (!view) return;
  const View v = *view;
  if (g_in_menu || !(v.w > 0.0f) || !(v.h > 0.0f) || !(v.zoom > 0.0f) || !(v.zoom < 100.0f)) return;
  // The view inside the game's picture (src/widescreen_core.h). At 16:9 the picture's own shape
  // and the window's are the same, and this is the window fit it always was.
  harmony::widescreen::NoteWorldView(v.w, v.h, v.zoom);
  const harmony::widescreen::core::ViewMap map = harmony::widescreen::core::FitView(
      harmony::widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y).picture, v.w, v.h);
  if (!map.area.Valid()) return;
  const float fit = map.fit;
  const ImVec2 org(map.org_x, map.org_y);
  auto* dl = ImGui::GetBackgroundDrawList();  // over the game, under the mod's own windows
  g_last_draw.clear();
  dl->PushClipRect(org, ImVec2(org.x + v.w * fit, org.y + v.h * fit), true);
  for (int pass = 0; pass < 2; ++pass) {  // the player's own on top
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
      const Body* at = AtSwap(g_players[slot].bodies, shown);
      if (!at) continue;
      const Body& b = *at;
      if (b.local != (pass == 1) || !b.visible || !StillThere(b.swap, shown)) continue;
      const Worn worn = WornByLocked(slot, b.local);
      if (!worn.id) continue;
      const float px = v.zoom * fit, left = org.x + (static_cast<float>(b.x) * v.zoom + v.off_x) * fit,
                  top = org.y + (static_cast<float>(b.y) * v.zoom + v.off_y) * fit;
      const float reach = px * static_cast<float>(kW);
      if (left < -reach || left > io.DisplaySize.x + reach || top < -reach || top > io.DisplaySize.y + reach) continue;
      const int strips = Paint(dl, worn, b.shape, &g_players[slot].work, left, top, px, b.solid);
      if (harmony::testbot::Active()) {
        char buf[144];
        std::snprintf(buf, sizeof(buf), "%splace %u%s aura %d strips %d at (%.0f, %.0f) height %.0f solid %.2f", g_last_draw.empty() ? "" : "; ", slot,
                      b.local ? " own" : "", worn.id, strips, left, top, b.shape.height, b.solid);
        g_last_draw += buf;
        g_last_lead = static_cast<int>(g_swaps.load(std::memory_order_relaxed) - b.swap);
      }
    }
  }
  dl->PopClipRect();
}

// ---- F6 > Character > Aura -----------------------------------------------------------

namespace {

void DrawPreview(const Worn& worn, bool shown) {
  constexpr int kHalf = 50, kUp = 78, kDown = 14;
  static Shape shape;  // UI thread only
  static art::Work work;
  static uint64_t drawn = 0;
  const float avail = ImGui::GetContentRegionAvail().x;
  const float px = std::clamp(std::floor(avail * 0.5f / (2 * kHalf)), 2.0f, 4.0f);
  const ImVec2 p0 = ImGui::GetCursorScreenPos(), size(px * 2 * kHalf, px * (kUp + kDown));
  const ImVec2 at(p0.x + px * kHalf, p0.y + px * kUp);
  auto* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(24, 24, 32, 255), 4.0f);
  dl->AddRectFilled(ImVec2(p0.x, at.y), ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(34, 33, 40, 255), 4.0f);
  ImGui::Dummy(size);
  harmony::extras::StandingPicture pic;
  const bool known = harmony::extras::GetStandingPicture(ImGui::GetTime(), &pic);
  if (!known) {
    // That character's files are missing: a plain figure
    pic.w = 16;
    pic.h = 44;
    pic.rgb.assign(static_cast<size_t>(pic.w * pic.h), 0u);
    for (int y = 0; y < pic.h; ++y) {
      const int half = y < 10 ? 4 : y < 26 ? 8 : 6;
      for (int x = 8 - half; x < 8 + half; ++x) {
        if (y < 26 || (x != 7 && x != 8)) pic.rgb[static_cast<size_t>(y * pic.w + x)] = 0xFF6E6E82u;
      }
    }
  }
  uint64_t key = 14695981039346656037ull;
  for (const uint32_t c : pic.rgb) key = Hash(key, c ? 1u : 0u);
  key = Hash(key, static_cast<uint64_t>(pic.w)) | 1u;
  if (drawn != key) {
    shape.Clear();
    for (int y = 0; y < pic.h; ++y) {
      for (int x = 0; x < pic.w; ++x) {
        if (pic.rgb[static_cast<size_t>(y * pic.w + x)]) shape.Set(x - pic.w / 2, y - pic.h, false);
      }
    }
    shape.key = drawn = key;
    shape.height = shape.MeasureHeight();
  }
  dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
  if (shown && worn.id == static_cast<int>(Id::kEcho)) {  // as if they had just run in from the left
    for (int k = 4; k > 0; --k) {
      for (int y = 0; y < pic.h; ++y) {
        for (int x = 0; x < pic.w;) {
          const bool on = pic.rgb[static_cast<size_t>(y * pic.w + x)] != 0u;
          int end = x + 1;
          while (end < pic.w && (pic.rgb[static_cast<size_t>(y * pic.w + end)] != 0u) == on) ++end;
          const float left = at.x + px * static_cast<float>(-pic.w / 2 - k * 9);
          if (on) dl->AddRectFilled(ImVec2(left + px * static_cast<float>(x), at.y + px * static_cast<float>(y - pic.h)),
                                    ImVec2(left + px * static_cast<float>(end), at.y + px * static_cast<float>(y + 1 - pic.h)), IM_COL32(40, 60, 255, 150 - k * 30));
          x = end;
        }
      }
    }
  }
  for (int y = 0; y < pic.h; ++y) {
    for (int x = 0; x < pic.w;) {
      const uint32_t c = pic.rgb[static_cast<size_t>(y * pic.w + x)];
      int end = x + 1;
      while (end < pic.w && pic.rgb[static_cast<size_t>(y * pic.w + end)] == c) ++end;
      if (c) {
        dl->AddRectFilled(ImVec2(at.x + px * static_cast<float>(x - pic.w / 2), at.y + px * static_cast<float>(y - pic.h)),
                          ImVec2(at.x + px * static_cast<float>(end - pic.w / 2), at.y + px * static_cast<float>(y + 1 - pic.h)),
                          IM_COL32((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, 255));
      }
      x = end;
    }
  }
  shape.eye = {};
  if (const eyes::Place eye = eyes::OfStanding(static_cast<uint32_t>(harmony::extras::ActiveCharId())); eye.ok && known) {
    shape.eye.ok = true;
    shape.eye.left = eye.left;
    shape.eye.x = eye.x - pic.w / 2;
    shape.eye.y = eye.y - pic.h;
  }
  if (shown) Paint(dl, worn, shape, &work, at.x, at.y, px);
  dl->PopClipRect();
}

// The achievement that unlocks this aura and how far the player is, then the cards, which unlock them all.
void DrawHowToGet(const Look& look) {
  namespace ach = harmony::achievements;
  constexpr ImVec4 kLockedText(1.0f, 0.78f, 0.35f, 1.0f), kOpenText(0.55f, 0.95f, 0.65f, 1.0f);
  constexpr int kAll = static_cast<int>(std::size(harmony::cards::kCards));
  const int id = static_cast<int>(look.id), owned = harmony::cards::OwnedCount();
  const bool open = Unlocked(id);
  const float bar = std::min(260.0f, ImGui::GetContentRegionAvail().x);
  ImGui::BeginGroup();
  ImGui::PushTextWrapPos(0.0f);
  ImGui::Text("%s", look.name);
  if (open) ImGui::TextColored(kOpenText, "Unlocked");
  else ImGui::TextColored(kLockedText, "Locked. How to get it:");
  if (const ach::Info* info = ach::ForAura(id)) {
    const ach::Row row = ach::RowOf(info->id);
    ImGui::TextWrapped("%s: %s", row.name.c_str(), row.goal.c_str());
    if (!open && !row.progress.empty()) {
      ImGui::ProgressBar(row.part, ImVec2(bar, ImGui::GetTextLineHeight() * 0.5f), "");
      ImGui::TextWrapped("%s", row.progress.c_str());
    }
  }
  if (!open) {
    ImGui::Spacing();
    ImGui::TextWrapped("Or collect all %d enemy cards: that unlocks every aura. You have %d.", kAll, owned);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Cards drop on Hard+ (%.0f%%) and Legend (%.0f%%). The Monster Compendium shows which you still need.",
                       harmony::cards::kDropRateHardPlus * 100.0, harmony::cards::kDropRateLegend * 100.0);
    ImGui::PopStyleColor();
  }
  ImGui::PopTextWrapPos();
  ImGui::EndGroup();
}

}  // namespace

void DrawPanel() {
  static bool unsaved = false;  // a colour is being dragged: saved once it is let go
  std::lock_guard lock(g_mutex);
  bool changed = false;
  changed |= ImGui::Checkbox("Wear my aura", &g_set.on);
  ImGui::SameLine(0.0f, 24.0f);
  changed |= ImGui::Checkbox("Show teammates' auras", &g_set.show_team);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off hides them on your screen only. The others still see yours.");
  ImGui::Separator();

  static int viewed = 0;  // UI thread only: a locked aura can be looked at, but not worn
  const uint32_t own_character = static_cast<uint32_t>(std::max(0, harmony::extras::ActiveCharId()));
  const Look* look = FindLook(viewed ? viewed : g_set.id);
  if (!look) look = &kLooks[0];
  const float list_w = std::max(170.0f, ImGui::GetFontSize() * 13.0f), list_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - 6.0f);
  const float scale = ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase;  // a child starts at the normal size
  if (ImGui::BeginChild("##aura_list", ImVec2(list_w, list_h), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
    ImGui::SetWindowFontScale(scale);
    for (const Look& l : kLooks) {
      const int id = static_cast<int>(l.id);
      const bool open = Unlocked(id);
      const std::string label = std::string(l.name) + (open && id == g_set.id ? "  (yours)" : "") + "##aura" + std::to_string(id);
      if (!open) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      if (ImGui::Selectable(label.c_str(), l.id == look->id)) {
        viewed = id;
        look = &l;
        if (open && g_set.id != id && !(l.id == Id::kEcho && OwnAfterimage(own_character))) {
          g_set.id = id;
          changed = true;
        }
      }
      if (!open) ImGui::PopStyleColor();
    }
  }
  ImGui::EndChild();
  ImGui::SameLine();
  ImGui::BeginGroup();
  const int id = static_cast<int>(look->id);
  Worn worn = Chosen(g_set, id);
  DrawPreview(worn, true);
  // Beside the preview, or below it in a narrow window
  ImGui::SameLine(0.0f, 14.0f);
  if (ImGui::GetContentRegionAvail().x < 200.0f) ImGui::NewLine();
  DrawHowToGet(*look);
  if (look->id == Id::kEcho) {
    ImGui::TextWrapped("The trail Soma, Alucard and Sorin always have, for everybody else.");
    if (OwnAfterimage(own_character)) ImGui::TextWrapped("%s already has one, so this aura does nothing for them.", harmony::extras::CharacterName(static_cast<int>(own_character)));
  }
  if (look->picks > 0) {
  if (worn.rainbow) ImGui::BeginDisabled();
  for (int i = 0; i < look->picks; ++i) {
    const auto k = static_cast<size_t>(i);
    const Rgb c = Unpack(worn.colours[k]);
    float f[3] = {static_cast<float>(c.r / 255.0), static_cast<float>(c.g / 255.0), static_cast<float>(c.b / 255.0)};
    if (i % 3) ImGui::SameLine(0.0f, 16.0f);
    ImGui::PushID(id * 8 + i);
    if (ImGui::ColorEdit3(look->pick[k].name, f, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoOptions)) {
      const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
      worn.colours[k] = (byte(f[0]) << 16) | (byte(f[1]) << 8) | byte(f[2]);
      g_set.colours[id] = worn.colours;
      unsaved = true;
    }
    ImGui::PopID();
  }
  if (worn.rainbow) ImGui::EndDisabled();
  if (ImGui::Checkbox("Rainbow", &worn.rainbow)) {
    g_set.rainbow[id] = worn.rainbow;
    changed = true;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("The colours go round by themselves.");
  ImGui::SameLine(0.0f, 24.0f);
  const bool standard = !worn.rainbow && worn.colours == DefaultColours(*look);
  if (standard) ImGui::BeginDisabled();
  if (ImGui::Button("Reset colours")) {
    g_set.colours.erase(id);
    g_set.rainbow.erase(id);
    changed = true;
  }
  if (standard) ImGui::EndDisabled();
  ImGui::TextDisabled("Every aura keeps its own colours. Teammates see yours as you set it.");
  }
  ImGui::EndGroup();
  if (unsaved && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) changed = true;
  if (changed) {
    unsaved = false;
    SaveLocked();
  }
}

// ---- Test bed ----------------------------------------------------------------------

void TestSet(int id, bool on, bool show_team, uint32_t colour, bool rainbow) {
  std::lock_guard lock(g_mutex);
  g_testing = true;
  g_set.show_team = show_team;
  g_test = on ? Chosen(Settings{}, id ? id : static_cast<int>(Id::kCards)) : Worn{};
  if (colour) g_test.colours[0] = colour;
  g_test.rainbow = rainbow;
}

std::string DescribeForTest() {
  std::lock_guard lock(g_mutex);
  return g_last_draw.empty() ? "nothing drawn" : g_last_draw + " lead " + std::to_string(g_last_lead);
}

}  // namespace harmony::card_aura

REX_HOOK_RAW(sub_824476B8) {
  using namespace harmony::card_aura;
  const uint32_t player = ctx.r3.u32;
  t_sprites.clear();
  t_player = player;
  t_player_opd = Ok(player) ? U32(player + kOpd) : 0u;
  t_held = false;
  __imp__sub_824476B8(ctx, base);
  t_player = 0;
  if (Ok(player)) OnPlayerDrawn(player);
}

REX_HOOK_RAW(sub_82452F48) {
  harmony::card_aura::GiveAfterimage(ctx, base, ctx.r3.u32);
  __imp__sub_82452F48(ctx, base);
}

REX_HOOK_RAW(sub_82644C20) {
  using namespace harmony::card_aura;
  __imp__sub_82644C20(ctx, base);
  // In step with the graphics side's own count; out of step (never seen to be) it starts again from there.
  const uint32_t swaps = g_swaps.load(std::memory_order_relaxed) + 1u, shown = SwapsShown();
  g_swaps.store(swaps - shown < kHistory - 1u ? swaps : shown, std::memory_order_relaxed);
}

REX_HOOK_RAW(sub_824699B8) {
  using namespace harmony::card_aura;
  const bool was = t_held;
  t_held = true;
  __imp__sub_824699B8(ctx, base);
  t_held = was;
}

REX_HOOK_RAW(sub_823D2648) {
  using namespace harmony::card_aura;
  if (t_player && (t_held || ctx.r3.u32 == t_player_opd) && InStage(ctx.r3.u32) && t_sprites.size() < 8) {
    t_sprites.push_back({ctx.r3.u32, ctx.r4.u32 & 0xFFFFu, ctx.r5.s32, ctx.r6.s32, ctx.r7.u32 & 3u, t_held, ctx.r8.u32});
  }
  __imp__sub_823D2648(ctx, base);
}
