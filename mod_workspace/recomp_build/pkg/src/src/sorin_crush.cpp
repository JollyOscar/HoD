// Sorin's dual crush: see sorin_crush.h; timeline, damage and glass in sorin_crush_core.h.
//
// How the game does it (TU2): sub_8244FD40 starts the pair's crush; the object comes from
// sub_82488880(.., crush id). Id 8 = Aura Blast, vtable 0x821EDF60:
//   sub_8250A1A8 its sprites and sound, sub_8250A450 sends out the shockwaves (they do the damage),
//   sub_8250A690 its clock (+368, seconds) and end (state +376: 1 = done spawning, ends at 1.7 s),
//   sub_8244FD40 reads how long the pair is held (record +26, ticks) and tells both player modules,
//   sub_824844B8 the step in which objects hand in their hit boxes (shared by many objects).
// For a pair with Sorin the first two are replaced and the last one adds the boxes of the cuts. The
// object, its owners (+164 / +168), kind and id stay, so MP, halving between the two, kill credit and
// crush_scale.cpp work as for every other crush.

#include "generated/default/harmonyrecomp_init.h"

#include "sorin_crush.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/presenter.h>

#include "sorin_crush_core.h"
#include "sorin_moves.h"
#include "sorin_sound.h"
#include "stage_flow.h"
#include "testbot.h"
#include "weapon_sound.h"
#include "widescreen.h"

extern "C" REX_FUNC(__imp__sub_8250A1A8);  // Aura Blast: sprites and sound
extern "C" REX_FUNC(__imp__sub_8244FD40);  // starts a pair's crush
extern "C" REX_FUNC(__imp__sub_8250A450);  // Aura Blast: shockwaves
extern "C" REX_FUNC(__imp__sub_82598150);  // SetCameraCorner(float xy[2])
extern "C" REX_FUNC(__imp__sub_824844B8);  // hit boxes of an object's sprites

namespace harmony::sorin_crush {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSorinId = 12u;
constexpr uint32_t kAuraVtable = 0x821EDF60u, kCrushKind = 9u, kAuraId = 8u;
// Crush object
constexpr uint32_t kHandle = 4u, kX = 44u, kY = 48u, kOwner = 164u, kPartner = 168u, kFlags = 176u, kPower = 272u,
                   kId = 356u, kKind = 360u, kAge = 368u, kState = 376u, kHasSprites = 397u, kColour = 404u;
// Player object
constexpr uint32_t kCharId = 2328u, kDll = 2340u, kLocal = 2352u, kPairWith = 2672u;
constexpr uint32_t kDllHeld = 484u;  // Soma's module: how much longer the crush holds him, seconds
constexpr uint32_t kWorldPtr = 0x8291D9F0u;  // *(this)+172: handle table
constexpr uint32_t kMapPtr = 0x8291D918u, kRectVtable = 0x821E10C0u, kRectType = 1u;
constexpr uint32_t kViewHeight = 0x8291CFACu;
constexpr uint32_t kSeCut = 45u, kSeHeavy = 172u;
constexpr uint32_t kAttackId = 0x7000u;

bool Ok(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }
uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }
void PutU32(uint32_t a, uint32_t v) { rex::memory::store_and_swap<uint32_t>(At(a), v); }
float F32(uint32_t a) { return rex::memory::load_and_swap<float>(At(a)); }
void PutF32(uint32_t a, float v) { rex::memory::store_and_swap<float>(At(a), v); }

uint32_t ObjectOf(uint32_t handle) {
  const uint32_t world = U32(kWorldPtr);
  const uint32_t table = Ok(world) && handle ? U32(world + 172u) : 0u;
  if (!Ok(table)) return 0u;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  const uint32_t obj = U32(entry) == handle ? U32(entry + 4u) : 0u;
  return Ok(obj) ? obj : 0u;
}

template <typename Fn>
void Guest(PPCContext& ctx, Fn&& fn) {
  const PPCContext saved = ctx;
  fn();
  ctx = saved;
}

float Stat(PPCContext& ctx, uint8_t* base, uint32_t player, bool strength) {
  double v = 0;
  Guest(ctx, [&] {
    ctx.r3.u64 = player;
    strength ? sub_82452658(ctx, base) : sub_824526D0(ctx, base);
    v = ctx.f1.f64;
  });
  return std::isfinite(v) ? static_cast<float>(v) : 0.0f;
}

// Test bed: his HP, from the character object as run_stats does.
float Hp(PPCContext& ctx, uint8_t* base, uint32_t player) {
  const uint32_t dll = U32(player + kDll), vt = Ok(dll) ? U32(dll) : 0u, fn = Ok(vt) ? U32(vt + 660u) : 0u;
  double v = -1;
  if (Ok(fn)) {
    Guest(ctx, [&] {
      ctx.r3.u64 = dll;
      REX_CALL_INDIRECT_FUNC(fn);
      v = ctx.f1.f64;
    });
  }
  return static_cast<float>(v);
}

void PlaySe(PPCContext& ctx, uint8_t* base, uint32_t se, float x, float y) {
  Guest(ctx, [&] {
    ctx.r3.u64 = se;
    ctx.r4.s64 = static_cast<int32_t>(x);
    ctx.r5.s64 = static_cast<int32_t>(y);
    sub_82250AD8(ctx, base);
  });
}

// --- game thread --------------------------------------------------------------------------------

struct Crush {
  uint32_t handle = 0;
  int beats_heard = 0;
  int steps[core::kBeats]{};  // how many steps each beat's box was live
  float avg_int = 0, avg_stat = 0;
  float hp_first = -1, hp_last = -1;  // test bed: this PC's player during the crush
  bool here = false, over = false, freed = false;
};
Crush g_crushes[4];  // six players: three pairs at most
size_t g_next = 0;
uint32_t g_scratch = 0;

bool IsSorin(uint32_t player) { return player && U32(player + kCharId) == kSorinId; }
bool IsLocal(uint32_t player) { return player && U32(player + kLocal) == 1u; }

// This object's crush, when it is one of Sorin's. Decided once: a partner may leave half way.
Crush* Find(uint32_t obj) {
  if (U32(obj) != kAuraVtable) return nullptr;
  const uint32_t handle = U32(obj + kHandle);
  for (Crush& c : g_crushes) {
    if (handle && c.handle == handle) return &c;
  }
  return nullptr;
}

// Test log: how many steps the game's update loop made in the last second.
std::atomic<uint32_t> g_steps{0}, g_step_rate{0};
void CountStep() {
  static Clock::time_point from = Clock::now();
  g_steps.fetch_add(1, std::memory_order_relaxed);
  if (const auto now = Clock::now(); now - from >= std::chrono::seconds(1)) {
    g_step_rate.store(g_steps.exchange(0), std::memory_order_relaxed);
    from = now;
  }
}

Crush* Adopt(PPCContext& ctx, uint8_t* base, uint32_t obj) {
  if (Crush* c = Find(obj)) return c;
  if (U32(obj) != kAuraVtable || U32(obj + kKind) != kCrushKind || U32(obj + kId) != kAuraId) return nullptr;
  const uint32_t a = ObjectOf(U32(obj + kOwner)), b = ObjectOf(U32(obj + kPartner));
  if (!IsSorin(a) && !IsSorin(b)) return nullptr;
  Crush& c = g_crushes[g_next++ % std::size(g_crushes)];
  c = {};
  c.handle = U32(obj + kHandle);
  int n = 0;
  for (const uint32_t p : {a, b}) {
    if (!p) continue;
    const float i = Stat(ctx, base, p, false);
    c.avg_int += i;
    c.avg_stat += IsSorin(p) ? std::max(i, Stat(ctx, base, p, true)) : i;
    ++n;
  }
  c.avg_int /= static_cast<float>(n);
  c.avg_stat /= static_cast<float>(n);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin crush {:#x}: characters {} + {}, power {:.1f}, INT {:.1f}, counted {:.1f}, cut {:.1f}, "
                "break {:.1f}, local in it {}, {} steps/s",
                c.handle, a ? U32(a + kCharId) : 0u, b ? U32(b + kCharId) : 0u, F32(obj + kPower), c.avg_int,
                c.avg_stat, core::HitPower(F32(obj + kPower), c.avg_int, c.avg_stat, core::kCutPower),
                core::HitPower(F32(obj + kPower), c.avg_int, c.avg_stat, core::kBreakPower),
                IsLocal(a) || IsLocal(b), g_step_rate.load());
  }
  return &c;
}

// As the shockwaves hand in theirs (sub_8250BB38), so the hit is the pair's crush.
void AddBox(PPCContext& ctx, uint8_t* base, uint32_t obj, int beat, float power) {
  if (!g_scratch) g_scratch = REX_KERNEL_MEMORY()->SystemHeapAlloc(64);
  const uint32_t map = U32(kMapPtr);
  const float x = F32(obj + kX), y = F32(obj + kY);
  if (!g_scratch || !Ok(map) || !std::isfinite(x) || !std::isfinite(y)) return;
  const uint32_t shape = g_scratch, push = g_scratch + 32u;
  PutU32(shape, kRectVtable);
  PutU32(shape + 4u, kRectType);
  PutF32(shape + 8u, x - core::kHalfW);
  PutF32(shape + 12u, y - core::kHalfH);
  PutF32(shape + 16u, x + core::kHalfW);
  PutF32(shape + 20u, y + core::kHalfH);
  PutF32(push, 0.0f);
  PutF32(push + 4u, 0.0f);
  Guest(ctx, [&] {
    ctx.r1.u64 = ctx.r1.u32 - 160u;  // our own frame: the last argument goes on the stack
    PutU32(ctx.r1.u32 + 84u, kAttackId + static_cast<uint32_t>(beat));
    ctx.r3.u64 = shape;
    ctx.r4.u64 = U32(obj + kFlags);
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = U32(obj + kHandle);
    ctx.r7.u64 = U32(obj + kOwner);
    ctx.r8.s64 = static_cast<int32_t>(power);
    ctx.r10.u64 = push;
    ctx.f1.f64 = core::kBeatRehit;
    sub_823C4C40(ctx, base);
  });
}

// --- shared with the drawing and the capture thread ----------------------------------------------

struct Shared {
  std::mutex mutex;
  std::condition_variable cv;
  bool active = false;
  Clock::time_point start{}, seen{};
  uint32_t handle = 0;    // the crush object the show belongs to, 0 = none
  bool driven = false;    // `start` follows the crush object's age, last at `seen`
  bool preview = false;
  uint32_t serial = 0;     // one per show
  uint32_t captured = 0;   // the show whose picture was asked for
  bool want = false, stop = false;
  uint32_t ready = 0;      // the show `pixels` belong to
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> pixels;
};
Shared& S() {
  static Shared s;
  return s;
}
std::atomic<int> g_look{0};
std::atomic<float> g_shield_left{0.0f};  // seconds of game time, counted down in OnStep
std::atomic<float> g_shaken{0.0f};  // test bed: the furthest the camera went, screen pixels
std::atomic<bool> g_broke{false};  // test bed: the last show broke the game's own picture
std::thread g_worker;
rex::ui::ImmediateDrawer* g_drawer = nullptr;
rex::ui::Presenter* g_presenter = nullptr;
// Drawing thread only
std::unique_ptr<rex::ui::ImmediateTexture> g_texture;
uint32_t g_texture_of = 0, g_glass_of = 0;
core::Glass g_glass;

core::Look LookNow() { return static_cast<core::Look>(std::clamp(g_look.load(std::memory_order_relaxed), 0, 2)); }

void Begin(bool preview, float age, uint32_t handle = 0) {
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  ++s.serial;
  s.active = true;
  s.preview = preview;
  s.handle = handle;
  s.driven = false;
  s.seen = Clock::now();
  s.start = s.seen - std::chrono::microseconds(static_cast<int64_t>(age * 1e6f));
  if (preview) return;
  g_shield_left.store(core::ShieldLeft(age), std::memory_order_relaxed);
}

// With s.mutex held: how far the show is. When the game stutters it waits for the crush instead of running
// ahead of it; an object that is gone for good (the stage was left) ends it after a second.
float ShowTime(const Shared& s) {
  auto now = Clock::now();
  if (s.driven) {
    if (now - s.seen > std::chrono::seconds(1)) return core::kPicture + 1.0f;
    now = std::min(now, s.seen + std::chrono::milliseconds(50));
  }
  return std::chrono::duration<float>(now - s.start).count();
}


// With s.mutex held: ask for the game's picture once per show, if this player will see it stand still.
void MaybeCapture(Shared& s, float t, bool still) {
  if (!still || t < core::kCapture || t >= core::kFreeze || s.captured == s.serial) return;
  s.captured = s.serial;
  s.want = true;
  s.cv.notify_one();
}

void Worker() {
  Shared& s = S();
  std::unique_lock lock(s.mutex);
  for (;;) {
    s.cv.wait(lock, [&] { return s.stop || s.want; });
    if (s.stop) return;
    s.want = false;
    const uint32_t show = s.captured;
    lock.unlock();
    rex::ui::RawImage raw;
    std::vector<uint8_t> out;
    uint32_t w = 0, h = 0;
    if (g_presenter->CaptureGuestOutput(raw) && raw.width && raw.height &&
        raw.data.size() >= raw.stride * (raw.height - 1u) + raw.width * 4u) {
      // High render scales: every n-th pixel is enough for a picture shown for half a second.
      const uint32_t step = std::max(1u, (raw.width + 1919u) / 1920u);
      w = raw.width / step;
      h = raw.height / step;
      out.resize(static_cast<size_t>(w) * h * 4u);
      for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* from = raw.data.data() + raw.stride * y * step;
        uint8_t* to = out.data() + static_cast<size_t>(w) * y * 4u;
        for (uint32_t x = 0; x < w; ++x, from += 4u * step, to += 4) {
          std::memcpy(to, from, 3);
          to[3] = 255;
        }
      }
    } else {
      REXLOG_WARN("[mod] sorin crush: no picture of the game, clear glass instead");
    }
    lock.lock();
    s.pixels = std::move(out);
    s.width = w;
    s.height = h;
    s.ready = show;
  }
}

void Tick(PPCContext& ctx, uint8_t* base, uint32_t obj, Crush& c) {
  const float age = F32(obj + kAge), x = F32(obj + kX), y = F32(obj + kY);
  uint32_t mine = 0;
  for (const uint32_t off : {kOwner, kPartner}) {
    if (const uint32_t p = ObjectOf(U32(obj + off)); IsLocal(p)) mine = p;
  }
  const bool here = mine != 0u;
  if (harmony::testbot::Active() && !c.freed) {
    for (const uint32_t off : {kOwner, kPartner}) {
      const uint32_t p = ObjectOf(U32(obj + off)), dll = IsSorin(p) ? U32(p + kDll) : 0u;
      if (!Ok(dll)) continue;
      const float held = F32(dll + kDllHeld);
      if (age < 0.07f) REXLOG_INFO("[test] sorin crush at {:.2f} s: the pair is held {:.2f} s more", age, held);
      if (held <= 0.0f) {
        c.freed = true;
        REXLOG_INFO("[test] sorin crush lets the pair go at {:.2f} s", age);
      }
    }
  }
  if (harmony::testbot::Active() && !c.over) {
    if (here) {
      c.here = true;
      c.hp_last = Hp(ctx, base, mine);
      if (c.hp_first < 0.0f) c.hp_first = c.hp_last;
    }
    if (age > core::kPicture) {
      c.over = true;
      std::string boxes;
      for (const int n : c.steps) boxes += fmt::format(" {}", n);
      REXLOG_INFO("[test] sorin crush {:#x} over: boxes{}, HP {:.1f} -> {:.1f}, picture {}", c.handle, boxes,
                  std::max(0.0f, c.hp_first), std::max(0.0f, c.hp_last),
                  g_broke.exchange(false) ? "still" : "clear");
    }
  }
  while (c.beats_heard < core::kBeats && age >= core::BeatAt(c.beats_heard) - core::kCutDraw) {
    if (c.beats_heard == core::kCuts) {
      if (age < core::kBreak) break;
      if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin crush breaks: {}, {} steps/s", DescribeForTest(), g_step_rate.load());
      if (harmony::weapon_sound::Ready(harmony::weapon_sound::kSorinShatter)) {
        harmony::weapon_sound::PlayAt(harmony::weapon_sound::kSorinShatter, U32(obj + kOwner), x, y);
      } else {
        PlaySe(ctx, base, kSeHeavy, x, y);
      }
    } else if (!harmony::weapon_sound::Ready(harmony::weapon_sound::kSorinCuts)) {
      PlaySe(ctx, base, c.beats_heard + 1 == core::kCuts ? kSeHeavy : kSeCut, x, y);
    }
    if (++c.beats_heard == core::kCuts) {  // the last, heavy cut
      for (const uint32_t off : {kOwner, kPartner}) harmony::sorin_sound::CrushShout(ObjectOf(U32(obj + off)));
    }
  }
  // By the crush's own clock, like its hits. Two pairs at once: the longer one counts.
  g_shield_left.store(std::max(g_shield_left.load(), core::ShieldLeft(age)), std::memory_order_relaxed);
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  if (s.preview || !s.active || s.handle != c.handle) return;  // the screen shows the newest crush
  s.driven = true;
  const auto now = Clock::now();
  s.seen = now;
  s.start = now - std::chrono::microseconds(static_cast<int64_t>(age * 1e6f));
}

// Game thread: how far the camera is shaken now, for this player's setting.
core::P CameraShake() {
  Shared& s = S();
  float t;
  uint32_t show;
  {
    std::lock_guard lock(s.mutex);
    if (!s.active || s.preview) return {};
    t = ShowTime(s);
    show = s.serial;
  }
  static uint32_t glass_of = 0;
  static core::Glass glass;
  if (glass_of != show) {
    glass_of = show;
    glass = core::Break(show, 16.0f / 9.0f);
  }
  const float k = core::StrengthFor(LookNow(), true).shake;
  core::P p = core::ShakeAt(glass, t);
  return {p.x * k, p.y * k};
}

// --- drawing ------------------------------------------------------------------------------------

ImU32 White(float a, int r = 255, int g = 255, int b = 255) {
  return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f));
}

struct Frame {
  ImVec2 at, size;  // the game's picture in the window
  float aspect = 1;
  ImVec2 Pos(core::P p) const { return {at.x + p.x / aspect * size.x, at.y + p.y * size.y}; }
};

void DrawCuts(ImDrawList* draw, const Frame& f, float t, float strength, float extras) {
  for (int i = 0; i < core::kCuts; ++i) {
    const float a = t - core::CutAt(i);
    if (a < 0.0f || t > core::kBreak) continue;
    const float head = std::min(1.0f, a / core::kCutDraw);
    const bool last = i + 1 == core::kCuts;
    // The old cuts stay as thin lines, fainter the more there are.
    const float fade = a < core::kCutDraw ? 1.0f : std::max(0.18f, 1.0f - (a - core::kCutDraw) / (last ? 0.26f : 0.18f));
    const core::Line& l = g_glass.cuts[static_cast<size_t>(i)];
    const ImVec2 p = f.Pos(l.a), end = f.Pos(l.b);
    const ImVec2 q{p.x + (end.x - p.x) * head, p.y + (end.y - p.y) * head};
    const float dx = q.x - p.x, dy = q.y - p.y, len = std::hypot(dx, dy);
    if (len < 1.0f) continue;
    const float nx = -dy / len, ny = dx / len;
    const auto blade = [&](float half, ImU32 col, float off = 0.0f) {
      const ImVec2 o{nx * off, ny * off}, m{p.x + dx * 0.6f + o.x, p.y + dy * 0.6f + o.y};
      const ImVec2 v[4] = {{p.x + o.x, p.y + o.y}, {m.x + nx * half, m.y + ny * half}, {q.x + o.x, q.y + o.y},
                           {m.x - nx * half, m.y - ny * half}};
      draw->AddConvexPolyFilled(v, 4, col);
    };
    const float px = f.size.y / 1080.0f, w = px * (0.25f + 0.75f * fade) * strength * (last ? 1.9f : 1.0f);
    // Afterimages of the sword: two paler blades drift away from the cut.
    if (const float g = 1.0f - a / 0.30f; extras > 0.0f && g > 0.0f) {
      const float off = px * (16.0f + 150.0f * a) * (last ? 1.6f : 1.0f);
      blade(9.0f * px * g, White(0.34f * g * extras, 130, 150, 255), off);
      blade(6.0f * px * g, White(0.22f * g * extras, 170, 130, 255), -1.7f * off);
    }
    blade(34.0f * w, White(0.24f * fade * strength, 120, 180, 255));
    blade(15.0f * w, White(0.50f * fade * strength, 190, 220, 255));
    blade(5.5f * w, White(fade * strength));
  }
}

// Cracks creep out of every cut, and grow a little further while the picture stands still.
void DrawCracks(ImDrawList* draw, const Frame& f, float t, float strength) {
  if (t >= core::kBreak) return;
  const float px = f.size.y / 1080.0f;
  const auto run = [&](const core::P* p, size_t n, float grown, float a) {
    for (size_t i = 0; i + 1 < n && grown > 0.0f; ++i, grown -= 1.0f) {
      const float k = std::min(1.0f, grown);
      const core::P to{p[i].x + (p[i + 1].x - p[i].x) * k, p[i].y + (p[i + 1].y - p[i].y) * k};
      const float thin = 1.0f - 0.18f * static_cast<float>(i);
      draw->AddLine(f.Pos(p[i]), f.Pos(to), White(0.30f * a, 120, 180, 255), std::max(1.0f, 4.0f * px * thin));
      draw->AddLine(f.Pos(p[i]), f.Pos(to), White(0.80f * a, 230, 242, 255), std::max(1.0f, 1.5f * px * thin));
    }
  };
  for (const core::Crack& c : g_glass.cracks) {
    const float since = t - c.start;
    if (since <= 0.0f) continue;
    const float late = std::clamp((t - core::kFreeze) / (core::kBreak - core::kFreeze), 0.0f, 1.0f);
    const float grown = std::min(2.6f, since / 0.05f) + 1.4f * late;
    run(c.main.data(), c.main.size(), grown, strength);
    run(c.fork.data(), c.fork.size(), grown - 2.0f, strength);
  }
}

// The break: one ring of pressure runs outwards, and glass dust glitters behind it.
void DrawBreak(ImDrawList* draw, const Frame& f, float t, float strength) {
  const float since = t - core::kBreak, px = f.size.y / 1080.0f;
  if (since < 0.0f) return;
  if (const float k = since / 0.42f; k < 1.0f) {
    const ImVec2 mid = f.Pos({f.aspect * 0.5f, 0.5f});
    const float r = f.size.y * (0.08f + 1.10f * (1.0f - (1.0f - k) * (1.0f - k))), a = (1.0f - k) * strength;
    draw->AddCircle(mid, r, White(0.16f * a, 120, 180, 255), 96, 70.0f * px * (1.0f - 0.5f * k));
    draw->AddCircle(mid, r, White(0.45f * a, 200, 225, 255), 96, 14.0f * px * (1.0f - 0.5f * k));
    draw->AddCircle(mid, r * 0.93f, White(0.30f * a), 96, 3.0f * px);
  }
  core::Rng rng(g_glass_of ^ 0x5EEDu);
  for (int i = 0; i < 150; ++i) {
    const float turn = rng.Range(0.0f, 6.283f), speed = rng.Range(0.25f, 1.5f), life = rng.Range(0.35f, 0.72f);
    const float size = rng.Range(1.5f, 5.0f) * px, phase = rng.Range(0.0f, 6.283f), from = rng.Range(0.02f, 0.45f);
    if (since > life) continue;
    const float out = from + speed * since * (1.0f - 0.45f * since / life);
    const ImVec2 c = f.Pos({f.aspect * 0.5f + std::cos(turn) * out * 1.5f, 0.5f + std::sin(turn) * out + 0.9f * since * since});
    // It turns in the light: slowly enough to glitter, never the whole screen.
    const float a = (1.0f - since / life) * (0.45f + 0.55f * std::fabs(std::sin(phase + since * 11.0f))) * strength;
    const ImVec2 v[4] = {{c.x, c.y - size * 1.7f}, {c.x + size, c.y}, {c.x, c.y + size * 1.7f}, {c.x - size, c.y}};
    draw->AddConvexPolyFilled(v, 4, White(0.9f * a, 215, 235, 255));
  }
}

void DrawShards(ImDrawList* draw, const Frame& f, float t, const core::Strength& k, ImTextureID tex) {
  const float px = f.size.y / 1080.0f;
  std::vector<ImVec2> v;
  for (const core::Shard& s : g_glass.shards) {
    const core::Pose p = core::PoseAt(s, t);
    if (p.alpha <= 0.0f) continue;
    const float c = std::cos(p.turn), sn = std::sin(p.turn);
    v.clear();
    for (const core::P& q : s.poly) {
      const float x = (q.x - s.c.x) * p.squash, y = q.y - s.c.y;
      v.push_back(f.Pos({s.c.x + p.dx + x * c - y * sn, s.c.y + p.dy + x * sn + y * c}));
    }
    const int n = static_cast<int>(v.size());
    const float a = p.alpha * k.glass;
    if (tex) {
      draw->PushTexture(ImTextureRef(tex));
      draw->PrimReserve((n - 2) * 3, n);
      const auto first = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
      for (int i = 2; i < n; ++i) {
        draw->PrimWriteIdx(first);
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + i - 1));
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + i));
      }
      for (int i = 0; i < n; ++i) {
        const core::P& q = s.poly[static_cast<size_t>(i)];
        draw->PrimWriteVtx(v[static_cast<size_t>(i)], {q.x / g_glass.aspect, q.y}, White(a));
      }
      draw->PopTexture();
    }
    // The light on a turning piece of glass; without a picture that is all there is.
    const float turn = t > core::kBreak ? std::fabs(std::sin(p.turn * 2.0f + s.glint * 6.28f)) : s.glint * 0.4f;
    draw->AddConvexPolyFilled(v.data(), n, White(a * (tex ? 0.22f : 0.30f) * turn, 215, 235, 255));
    draw->AddPolyline(v.data(), n, White(a * (tex ? 0.55f : 0.85f), 225, 240, 255), ImDrawFlags_Closed,
                      std::max(1.0f, 1.4f * px));
  }
}

}  // namespace

void InitUi(rex::ui::ImmediateDrawer* drawer, rex::ui::Presenter* presenter) {
  if (!drawer || !presenter || g_worker.joinable()) return;
  REXLOG_INFO("[mod] Sorin's dual crush: ready to break the picture");
  g_drawer = drawer;
  g_presenter = presenter;
  g_worker = std::thread(Worker);
}

void Shutdown() {
  {
    std::lock_guard lock(S().mutex);
    S().stop = true;
    S().active = false;
  }
  S().cv.notify_one();
  if (g_worker.joinable()) g_worker.join();
  g_texture.reset();
  g_drawer = nullptr;
}

int ScreenEffect() { return g_look.load(std::memory_order_relaxed); }
void SetScreenEffect(int look) { g_look.store(std::clamp(look, 0, 2), std::memory_order_relaxed); }
void Preview() { Begin(true, 0.0f); }
float EnemyClock() { return g_shield_left.load(std::memory_order_relaxed) > core::kGrace ? core::kEnemyClock : 1.0f; }
bool Shielded() { return g_shield_left.load(std::memory_order_relaxed) > 0.0f; }
void OnStep(float dt) {
  if (harmony::testbot::Active()) CountStep();
  const float left = g_shield_left.load(std::memory_order_relaxed);
  if (left > 0.0f && dt > 0.0f) g_shield_left.store(std::max(0.0f, left - dt), std::memory_order_relaxed);
}
void TestShow() {
  g_broke.store(false);
  g_shaken.store(0.0f);
  Begin(false, 0.0f);
}
std::string DescribeForTest() {
  return fmt::format("effect {} picture {} camera shake {:.1f} px enemies x{:.2f} shield {}", ScreenEffect(),
                     g_broke.load() ? "still" : "clear", g_shaken.load(), EnemyClock(), Shielded() ? "on" : "off");
}

void Draw(ImGuiIO& io) {
  Shared& s = S();
  std::unique_lock lock(s.mutex);
  const float t = ShowTime(s);
  if (!s.active || !(t >= 0.0f) || t > core::kPicture) {
    s.active = false;
    lock.unlock();
    g_texture.reset();  // last used by an earlier frame
    return;
  }
  // Solid and still only while the game itself keeps this player safe, and said so just now.
  const bool safe = s.preview ? !harmony::stage_flow::IsInStage() : Shielded();
  const core::Strength k = core::StrengthFor(LookNow(), safe);
  if (g_worker.joinable()) MaybeCapture(s, t, k.still);
  const uint32_t show = s.serial;
  if (s.ready == show && g_texture_of != show && g_drawer) {
    g_texture_of = show;
    g_texture.reset();
    if (!s.pixels.empty()) {
      g_texture = g_drawer->CreateTexture(s.width, s.height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                          s.pixels.data());
    }
    s.pixels = {};
  }
  lock.unlock();

  // The game's picture in the window: 16:9, or the aspect_ratio setting's shape (src/widescreen.cpp),
  // letterboxed or pillarboxed. The picture's shape is set once at startup, so the cached glass keeps it.
  Frame f;
  const ImVec2 win = io.DisplaySize;
  if (win.x < 16.0f || win.y < 16.0f) return;
  const harmony::widescreen::core::Frame frame = harmony::widescreen::FrameFor(win.x, win.y);
  f.size = ImVec2(frame.picture.w, frame.picture.h);
  f.at = {frame.picture.x, frame.picture.y};
  f.aspect = frame.picture_aspect;
  if (g_glass_of != show) {
    g_glass_of = show;
    g_glass = core::Break(show, f.aspect);
  }
  auto* draw = ImGui::GetBackgroundDrawList();
  const ImVec2 end{f.at.x + f.size.x, f.at.y + f.size.y};
  draw->PushClipRect(f.at, end, true);
  // The still picture shakes here, a bit larger so its edge never shows; the live one through the game's camera.
  Frame moved = f;
  if (k.still) {
    const core::P s = core::ShakeAt(g_glass, t);
    const float grow = t < core::kBreak ? core::kMaxShake * 0.5f : 0.0f;
    moved.at.x += (s.x - grow * f.aspect) * f.size.y;
    moved.at.y += (s.y - grow) * f.size.y;
    moved.size = {f.size.x * (1.0f + 2.0f * grow), f.size.y * (1.0f + 2.0f * grow)};
  }
  const bool picture = k.still && g_texture && g_texture_of == show;
  if (picture && t >= core::kBreak) g_broke.store(true, std::memory_order_relaxed);
  if (k.still && t < core::kFreeze) {
    draw->AddRectFilled(f.at, end, White(0.30f * std::min(1.0f, t / 0.25f), 4, 6, 18));
  }
  if (t >= (picture ? core::kFreeze : core::kBreak) && k.glass > 0.0f) {
    DrawShards(draw, moved, t, k, picture ? reinterpret_cast<ImTextureID>(g_texture.get()) : ImTextureID{});
  }
  if (k.extras > 0.0f) DrawCracks(draw, moved, t, k.extras);
  DrawCuts(draw, moved, t, k.cuts, k.extras);
  if (k.extras > 0.0f) DrawBreak(draw, f, t, k.extras);
  if (k.still && t >= core::kBreak) {
    draw->AddRectFilled(f.at, end, White(0.40f * (1.0f - (t - core::kBreak) / 0.14f), 230, 242, 255));
  }
  draw->PopClipRect();
}

}  // namespace harmony::sorin_crush

namespace sc = harmony::sorin_crush;

// The pair is held as long as by most other crushes. The game's record is only different during this call.
REX_HOOK_RAW(sub_8244FD40) {
  const uint32_t self = ctx.r3.u32, mate = sc::ObjectOf(sc::U32(self + sc::kPairWith));
  uint32_t rec = 0;
  if (mate && (sc::IsSorin(self) || sc::IsSorin(mate))) {
    sc::Guest(ctx, [&] {
      ctx.r3.u64 = sc::kAuraId;
      sub_8246EF10(ctx, base);
      rec = ctx.r3.u32;
    });
    harmony::sorin_sound::OnCrush(self, mate);
  }
  // Players are updated on several threads, and every network update of a waiting player comes through here.
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  uint8_t* ticks = sc::Ok(rec) ? sc::At(rec + 26u) : nullptr;
  uint16_t was = 0;
  if (ticks) {
    was = rex::memory::load_and_swap<uint16_t>(ticks);
    rex::memory::store_and_swap<uint16_t>(ticks, static_cast<uint16_t>(sc::core::kHoldTicks));
  }
  __imp__sub_8244FD40(ctx, base);
  if (ticks) rex::memory::store_and_swap<uint16_t>(ticks, was);
}

REX_HOOK_RAW(sub_8250A1A8) {
  const uint32_t obj = ctx.r3.u32;
  // A new object: an entry with its handle is left over from an earlier one (handles are used again).
  if (sc::Crush* old = sc::Find(obj)) *old = {};
  if (!sc::Adopt(ctx, base, obj)) {
    __imp__sub_8250A1A8(ctx, base);
    return;
  }
  // No aura: its sprites take this colour every step. (+328 is not "visible" but "already set up": cleared, the
  // game sets the object up again on every step, and its clock and hit boxes never run.)
  sc::PutU32(obj + sc::kColour, 0u);
  *sc::At(obj + sc::kHasSprites) = 0;  // and its clock leaves the unused sprites alone
  sc::Begin(false, sc::F32(obj + sc::kAge), sc::U32(obj + sc::kHandle));
  // One clip for all the cuts, up to the moment it breaks.
  harmony::weapon_sound::PlayAt(harmony::weapon_sound::kSorinCuts, sc::U32(obj + sc::kOwner), sc::F32(obj + sc::kX),
                                sc::F32(obj + sc::kY));
}

// The game's own picture shakes with the cuts.
REX_HOOK_RAW(sub_82598150) {
  const uint32_t at = ctx.r3.u32;
  sc::core::P s;
  if (sc::Shielded()) s = sc::CameraShake();
  else harmony::sorin_moves::UltimateShake(&s.x, &s.y);
  if (s.x == 0.0f && s.y == 0.0f) {
    __imp__sub_82598150(ctx, base);
    return;
  }
  const uint32_t x = sc::U32(at), y = sc::U32(at + 4u);
  const float h = static_cast<float>(sc::U32(sc::kViewHeight));
  sc::g_shaken.store(std::max(sc::g_shaken.load(), std::hypot(s.x, s.y) * h), std::memory_order_relaxed);
  sc::PutF32(at, sc::F32(at) - s.x * h);
  sc::PutF32(at + 4u, sc::F32(at + 4u) - s.y * h);
  __imp__sub_82598150(ctx, base);
  sc::PutU32(at, x);
  sc::PutU32(at + 4u, y);
}

REX_HOOK_RAW(sub_8250A450) {
  const uint32_t obj = ctx.r3.u32;
  sc::Crush* c = sc::Find(obj);
  if (!c) {
    __imp__sub_8250A450(ctx, base);
    return;
  }
  if (sc::U32(obj + sc::kState) == 0u && sc::F32(obj + sc::kAge) >= sc::core::kObjectEnd) {
    sc::PutU32(obj + sc::kState, 1u);
  }
  sc::Tick(ctx, base, obj, *c);
}

REX_HOOK_RAW(sub_824844B8) {
  const uint32_t obj = ctx.r3.u32;
  __imp__sub_824844B8(ctx, base);
  sc::Crush* c = sc::Find(obj);
  if (!c) return;
  const float age = sc::F32(obj + sc::kAge);
  for (int i = 0; i < sc::core::kBeats; ++i) {
    const float since = age - sc::core::BeatAt(i);
    if (since < 0.0f || (since > sc::core::kBeatLive && c->steps[i] >= 2)) continue;
    ++c->steps[i];
    sc::AddBox(ctx, base, obj, i,
               sc::core::HitPower(sc::F32(obj + sc::kPower), c->avg_int, c->avg_stat, sc::core::BeatPower(i)));
  }
}
