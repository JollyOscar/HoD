// Sorin Valcrest's skills: see sorin_moves.h.

#include "generated/default/harmonyrecomp_init.h"

#include "sorin_moves.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "mod_extras.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#if __has_include("sorin_gear_core.h")
#include "sorin_gear_core.h"
#define SORIN_HAS_GEAR 1
#endif
#include "sorin_moves_core.h"
#include "stage_flow.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_824495E8);  // ReadPlayerInput(player, dt)
extern "C" REX_FUNC(__imp__sub_824451B0);  // ButtonHeld(button, pad)
extern "C" REX_FUNC(__imp__sub_82445228);  // ButtonPressed(button, pad)

namespace harmony::sorin_moves {
namespace {

using namespace harmony::sorin;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kSorinId = 12u;

// Player object
constexpr uint32_t kHandleOff = 4u, kOpdOff = 44u, kSkeletonOpdOff = 52u, kFeetOff = 2260u,
                   kCentreOff = 2284u, kActiveOff = 2321u, kIdOff = 2328u, kDllOff = 2340u,
                   kLocalOff = 2352u, kPadOff = 2356u, kScriptedOff = 2364u, kLoadoutOff = 2504u,
                   kFrozenOff = 2932u, kPosOff = 2260u, kShoveOff = 2520u;
// Character object
constexpr uint32_t kPhysicsOff = 88u, kGroundOff = 556u, kStateOff = 572u, kFacingLeftOff = 592u;
constexpr uint32_t kStateIdle = 1u;
constexpr uint32_t kAnimOff = 56u, kAnimStartedOff = 113u;  // player: logical animation, 0 = restart it
constexpr uint32_t kLogicalCrouch = 21u;
// Sprite animation object (OPD): file data, ticks and seconds into the animation
constexpr uint32_t kOpdData = 12u, kOpdTicks = 20u, kOpdSeconds = 104u, kOpdDataCounts = 60u;
constexpr uint32_t kPhysX = 328u, kPhysVx = 336u, kPhysVy = 340u;
constexpr uint32_t kGetMpSlot = 664u;
constexpr uint32_t kHurtFirst = 26u, kHurtLast = 31u;
// Enemy object
constexpr uint32_t kEnemyPosOff = 88u, kEnemyHpOff = 152u;

// Engine globals
constexpr uint32_t kMapPtr = 0x8291D918u, kCameraPtr = 0x8291D9B8u;
constexpr uint32_t kViewHeight = 0x8291CFACu, kViewWidth = 0x8291CFB8u;
constexpr uint32_t kCamZoom = 664u, kCamX = 736u, kCamY = 740u;
constexpr uint32_t kRectVtable = 0x821E10C0u, kRectType = 1u;
constexpr uint32_t kElementFlags = 0x821CA1E4u;  // 12 hit-flag words, one per element bit
constexpr uint32_t kPlayerAttackFlags = 0x80000001u;

// Buttons as the game numbers them, and where the save keeps the remapping (sub_824495E8)
constexpr uint32_t kRemapOff = 4120u;
constexpr uint32_t kPhysical[9] = {13, 14, 15, 16, 7, 8, 9, 10, 6};
constexpr uint32_t kActAttack = 0u, kActSub = 1u, kActSkill = 3u;
constexpr uint32_t kDefaultAttack = 15u, kDefaultSub = 16u, kDefaultSkill = 14u;
constexpr uint32_t kDpadUp = 1u;

// The game's own sound effects
enum Se : uint32_t {
  kSeDash = 3,
  kSeSwing = 29,
  kSeCut = 45,
  kSeHeavy = 172,
  kSeReady = 217,
  kSeNo = 220,
  kSeThrow = 374,
  kSeBlades = 376,
  kSeAwaken = 386,
};

enum class Fx : uint8_t { kDraw, kPerfect, kFar, kDash, kShot, kAwaken, kState, kCount };

struct FxItem {
  Fx kind = Fx::kDraw;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int dir = 1;
  Clock::time_point at{};
  float ox = 0, oy = 0;  // where he stood
  int pose = 0;
};

// One damage box, live for a short time after a delay.
struct Hit {
  Rect box;
  float delay = 0, left = 0, rehit = 2.0f;
  int damage = 1;
  uint32_t attack_id = 0;
  float vx = 0, vy = 0;  // blades in flight
};

struct Enemy {
  float x = 0, y = 0, hp = 0;
  Clock::time_point at{};
};

struct RemoteState {
  float x = 0, y = 0;
  bool blades = false, awake = false;
  uint32_t seq = 0;
  float blade_age = 0;
  Clock::time_point at{};
};

#pragma pack(push, 1)
struct SorinPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t kind;  // Fx
  uint64_t session_id;
  uint32_t seq;
  int8_t dir;
  uint8_t flags;  // kState: bit 0 blades, bit 1 awake
  uint16_t pose;  // his sprite animation for this move, 0 = none
  float x0, y0, x1, y1;  // kState: x0, y0 = where he is, x1 = blade age
  float ox, oy;          // where he stands
};
#pragma pack(pop)

// The local player's moves: game thread only.
struct Local {
  uint32_t player = 0;
  float x = 0, y = 0;
  float dt = 1.0f / 60.0f;  // the last step's game time
  DrawCharge draw;
  Focus focus;
  std::vector<Hit> hits;
  bool attack_pressed = false, attack_held = false, sub_pressed = false, skill_pressed = false;
  bool up = false;
  int swing_frames = 0;  // press attack for the game: the swing pose of a skill
  float far_wait = 0, dash_wait = 0;
  float dash_left = 0, dash_from = 0;
  int dash_dir = 1;
  bool blades = false;
  float blade_age = 0;
  uint32_t blade_id = 0;
  uint32_t next_id = 0;
  float mp_debt = 0;
  float state_send = 0;
  bool state_was_live = false;
};
Local L;

// Poses by player object (this client's own Sorin and friends' ones): game thread only.
struct PoseSlot {
  uint32_t player = 0;
  Pose pose;
};
PoseSlot g_poses[6];

Pose* PoseOf(uint32_t player, bool add) {
  for (auto& p : g_poses) {
    if (p.player == player) return &p.pose;
  }
  if (!add) return nullptr;
  for (auto& p : g_poses) {
    if (p.player == 0u) {
      p = {player, {}};
      return &p.pose;
    }
  }
  g_poses[0] = {player, {}};  // stale objects from earlier stages: start over
  for (size_t i = 1; i < std::size(g_poses); ++i) g_poses[i] = {};
  return &g_poses[0].pose;
}

// Shared with the drawing and network threads.
struct Shared {
  std::mutex mutex;
  std::vector<FxItem> fx;
  std::vector<FxItem> remote_sounds;
  std::unordered_map<uint32_t, RemoteState> remotes;
  std::unordered_map<uint32_t, std::pair<ImVec2, Clock::time_point>> remote_bodies;
  std::unordered_map<uint32_t, Enemy> enemies;
  View view;
  // what the local overlay shows
  bool show = false, blades = false, awake = false, ready = false;
  float cx = 0, cy = 0, feet = 0, charge = 0, blade_age = 0;
  int pips = 0;
  Clock::time_point at{};
  // test counters
  int n_draw = 0, n_perfect = 0, n_far = 0, n_dash = 0, n_blades = 0, n_shots = 0, n_awake = 0,
      n_boxes = 0, n_iframes = 0;
  float dash_moved = 0, atk = 0, mp = 0, held = 0;
};
Shared& S() {
  static Shared s;
  return s;
}

std::atomic<bool> g_test_act_as{false};
std::atomic<int> g_test_focus{-1};
std::atomic<bool> g_local_sorin{false};
std::atomic<uint32_t> g_seq{0};
uint32_t g_scratch = 0;  // guest memory for the hit shape

struct InputRead {
  uint32_t attack = kDefaultAttack, sub = kDefaultSub, skill = kDefaultSkill;
  bool attack_pressed = false, attack_held = false, sub_pressed = false, skill_pressed = false;
  bool up = false, swing = false;
};
thread_local InputRead* t_read = nullptr;

bool Ok(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }
uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }
uint8_t U8(uint32_t a) { return *At(a); }
void PutU32(uint32_t a, uint32_t v) { rex::memory::store_and_swap<uint32_t>(At(a), v); }
float F32(uint32_t a) {
  const uint32_t bits = U32(a);
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}
void PutF32(uint32_t a, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  PutU32(a, bits);
}

bool IsLocal(uint32_t player) {
  return U32(player + kLocalOff) == 1u && U8(player + kActiveOff) != 0u;
}
bool IsSorin(uint32_t player) {
  if (U32(player + kIdOff) == kSorinId) return true;
  return g_test_act_as.load(std::memory_order_relaxed) && IsLocal(player);
}

// Does his sprite file hold his own animations? (Not in the test bed's stand-in.)
bool HasOwnAnims(uint32_t player) {
  if (U32(player + kIdOff) != kSorinId) return false;
  const uint32_t opd = U32(player + kOpdOff);
  if (!Ok(opd) || opd == U32(player + kSkeletonOpdOff)) return false;
  const uint32_t data = U32(opd + kOpdData);
  const uint32_t counts = Ok(data) ? U32(data + kOpdDataCounts) : 0u;
  return Ok(counts) && rex::memory::load_and_swap<uint16_t>(At(counts)) >= kAnimCount;
}

void PlayPose(uint32_t player, int anim) {
  if (!HasOwnAnims(player)) return;
  if (Pose* p = PoseOf(player, true)) p->Play(anim);
}

void StepPose(uint32_t player, uint32_t dll, float dt) {
  Pose* p = PoseOf(player, false);
  if (!p || p->id == 0) return;
  const uint32_t state = U32(dll + kStateOff);
  if ((state >= kHurtFirst && state <= kHurtLast) || !HasOwnAnims(player)) {
    p->Stop();
  } else {
    p->Step(dt, state == kStateIdle);
  }
  if (p->id == 0) *At(player + kAnimStartedOff) = 0;  // the game's animation starts from its top
}

// Runs guest functions with the caller's registers put back afterwards.
template <typename Fn>
void Guest(PPCContext& ctx, Fn&& fn) {
  const PPCContext saved = ctx;
  fn();
  ctx = saved;
}

float PlayerMp(PPCContext& ctx, uint8_t* base, uint32_t dll) {
  const uint32_t vt = U32(dll);
  const uint32_t fn = Ok(vt) ? U32(vt + kGetMpSlot) : 0u;
  if (!Ok(fn)) return 0.0f;
  double mp = 0;
  Guest(ctx, [&] {
    ctx.r3.u64 = dll;
    REX_CALL_INDIRECT_FUNC(fn);
    mp = ctx.f1.f64;
  });
  return std::isfinite(mp) ? static_cast<float>(mp) : 0.0f;
}
void AddMp(PPCContext& ctx, uint8_t* base, uint32_t player, float delta) {
  Guest(ctx, [&] {
    ctx.r3.u64 = player;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;  // no floating number
    ctx.r6.u64 = 1u;  // no sound
    ctx.f1.f64 = delta;
    sub_8244E3C8(ctx, base);
  });
}
void PlayAt(PPCContext& ctx, uint8_t* base, uint32_t se, float x, float y) {
  Guest(ctx, [&] {
    ctx.r3.u64 = se;
    ctx.r4.s64 = static_cast<int32_t>(x);
    ctx.r5.s64 = static_cast<int32_t>(y);
    sub_82250AD8(ctx, base);
  });
}
uint32_t FxSound(Fx kind) {
  switch (kind) {
    case Fx::kDraw: return kSeSwing;
    case Fx::kPerfect: return kSeHeavy;
    case Fx::kFar: return kSeCut;
    case Fx::kDash: return kSeDash;
    case Fx::kShot: return kSeThrow;
    case Fx::kAwaken: return kSeAwaken;
    default: return 0;
  }
}

struct Weapon {
  float atk = 1.0f;  // the game's ATK for it: STR, gear and mastery included
  uint32_t flags = kPlayerAttackFlags;
  SwordTraits traits;
};

Weapon ReadWeapon(PPCContext& ctx, uint8_t* base, uint32_t player) {
  Weapon w;
  const uint32_t loadout = U32(player + kLoadoutOff);
  if (!Ok(loadout)) return w;
  const uint32_t gid = U32(loadout);
  double power = 0;
  uint32_t elements = 0, id = 0xFFFFFFFFu;
  Guest(ctx, [&] {
    ctx.r3.u64 = gid;
    sub_823C8BE8(ctx, base);
    id = ctx.r3.u32;
    if (id == 0xFFFFFFFFu) return;
    ctx.r3.u64 = player;
    ctx.r4.u64 = id;
    sub_824519C8(ctx, base);
    power = ctx.f1.f64;
    ctx.r3.u64 = id;
    sub_8246C768(ctx, base);
    elements = ctx.r3.u32;
  });
  if (std::isfinite(power) && power > 0) w.atk = static_cast<float>(power);
  for (uint32_t i = 0; i < 12u; ++i) {
    if (elements & (1u << i)) w.flags |= U32(kElementFlags + i * 4u);
  }
#ifdef SORIN_HAS_GEAR
  const DrawTraits& d = TraitsForWeapon(id);
  w.traits = {d.power_pct / 100.0f, d.charge_pct / 100.0f, d.reach_pct / 100.0f,
              static_cast<float>(d.perfect_mp)};
#endif
  return w;
}

// Puts one hit box into this frame's collision, like the game's own sword boxes.
void AddBox(PPCContext& ctx, uint8_t* base, uint32_t player, const Hit& h, uint32_t flags) {
  if (!g_scratch) g_scratch = REX_KERNEL_MEMORY()->SystemHeapAlloc(64);
  const uint32_t map = U32(kMapPtr);
  if (!g_scratch || !Ok(map)) return;
  const float cx = (h.box.x0 + h.box.x1) * 0.5f, cy = (h.box.y0 + h.box.y1) * 0.5f;
  if (!std::isfinite(cx) || !std::isfinite(cy)) return;
  const uint32_t shape = g_scratch, push = g_scratch + 32u;
  PutU32(shape, kRectVtable);
  PutU32(shape + 4u, kRectType);
  PutF32(shape + 8u, h.box.x0);
  PutF32(shape + 12u, h.box.y0);
  PutF32(shape + 16u, h.box.x1);
  PutF32(shape + 20u, h.box.y1);
  PutF32(push, 0.0f);
  PutF32(push + 4u, 0.0f);
  Guest(ctx, [&] {
    ctx.r3.u64 = map;
    ctx.r4.s64 = static_cast<int32_t>(cx);
    ctx.r5.s64 = static_cast<int32_t>(cy);
    sub_823C3150(ctx, base);
    const uint32_t room = ctx.r3.u32 & 0xFFu;
    ctx.r1.u64 = ctx.r1.u32 - 160u;  // our own frame: the last argument goes on the stack
    PutU32(ctx.r1.u32 + 84u, h.attack_id);
    ctx.r3.u64 = shape;
    ctx.r4.u64 = flags;
    ctx.r5.u64 = room;
    ctx.r6.u64 = U32(player + kHandleOff);
    ctx.r7.u64 = 0u;
    ctx.r8.s64 = h.damage;
    ctx.r10.u64 = push;
    ctx.f1.f64 = h.rehit;
    sub_823C4C40(ctx, base);
  });
}

uint32_t NewAttackId() { return 0x6000u + (L.next_id++ & 0xFFFu); }

void Send(Fx kind, float x0, float y0, float x1, float y1, int dir, uint8_t flags = 0, int pose = 0) {
  if (!harmony::netplay::online::Connected()) return;
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u) return;
  SorinPacket p{};
  p.magic = harmony::extras::ExtrasNetMagic();
  p.version = harmony::extras::ExtrasNetWireVersion();
  p.type = kPktSorin;
  p.chapter = static_cast<uint8_t>(std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255));
  p.kind = static_cast<uint8_t>(kind);
  p.session_id = session;
  p.seq = ++g_seq;
  p.dir = static_cast<int8_t>(dir);
  p.flags = flags;
  p.x0 = x0;
  p.y0 = y0;
  p.x1 = x1;
  p.y1 = y1;
  p.ox = L.x;
  p.oy = L.y;
  p.pose = static_cast<uint16_t>(pose);
  harmony::extras::BroadcastExtrasPacket(&p, sizeof(p));
}

// `pose` = his sprite animation for the move; without his sprites the game's own swing stands in.
void Show(PPCContext& ctx, uint8_t* base, Fx kind, float x0, float y0, float x1, float y1, int dir,
          int pose) {
  if (pose) {
    if (HasOwnAnims(L.player)) {
      PlayPose(L.player, pose);
    } else if (kind != Fx::kAwaken) {
      L.swing_frames = 1;
    }
  }
  if (const uint32_t se = FxSound(kind)) PlayAt(ctx, base, se, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
  {
    std::lock_guard lock(S().mutex);
    S().fx.push_back({kind, x0, y0, x1, y1, dir, Clock::now()});
  }
  Send(kind, x0, y0, x1, y1, dir, 0, pose);
}

// Nearest living enemy ahead (or on either side), or false.
bool FindTarget(float cx, float cy, int dir, bool both_sides, float* tx, float* ty) {
  float best = -1.0f;
  const auto now = Clock::now();
  std::lock_guard lock(S().mutex);
  for (const auto& [obj, e] : S().enemies) {
    if (e.hp <= 0.0f || now - e.at > std::chrono::milliseconds(150)) continue;
    float score = TargetScore(e.x - cx, e.y - cy, dir);
    if (score < 0.0f && both_sides) score = TargetScore(e.x - cx, e.y - cy, -dir);
    if (score < 0.0f || (best >= 0.0f && score >= best)) continue;
    best = score;
    *tx = e.x;
    *ty = e.y;
  }
  return best >= 0.0f;
}

void ResetLocal(uint32_t player) {
  const uint32_t id = L.next_id;
  L = Local{};
  L.player = player;
  L.next_id = id;
}

void FireBlades(PPCContext& ctx, uint8_t* base, float cx, float cy, int dir, float atk, bool send_pose) {
  float tx = cx + dir * kTune.far_default, ty = cy;
  FindTarget(cx, cy, dir, true, &tx, &ty);
  for (int i = 0; i < kBlades; ++i) {
    float bx, by;
    BladePos(cx, cy, L.blade_age, i, &bx, &by);
    const float d = std::max(std::hypot(tx - bx, ty - by), 1.0f);
    Hit h;
    h.box = CentredRect(bx, by, kTune.blade_size, kTune.blade_size);
    h.delay = kTune.blade_shot_gap * static_cast<float>(i);
    h.left = kTune.blade_shot_time;
    h.vx = (tx - bx) / d * kTune.blade_shot_speed;
    h.vy = (ty - by) / d * kTune.blade_shot_speed;
    h.damage = MoveDamage(atk, kTune.blade_shot_power, {}, L.focus);
    h.attack_id = NewAttackId();
    L.hits.push_back(h);
    const float reach = kTune.blade_shot_speed * kTune.blade_shot_time;
    Show(ctx, base, Fx::kShot, bx, by, bx + (tx - bx) / d * reach, by + (ty - by) / d * reach, dir,
         i == 0 && send_pose ? 120 : 0);
  }
  L.blades = false;
  std::lock_guard lock(S().mutex);
  S().n_shots += kBlades;
}

void SnapshotView() {
  View v;
  const uint32_t cam = U32(kCameraPtr);
  if (Ok(cam)) {
    v.cam_x = F32(cam + kCamX);
    v.cam_y = F32(cam + kCamY);
    v.zoom = F32(cam + kCamZoom);
  } else {
    v.zoom = 0.0f;
  }
  v.view_w = static_cast<float>(U32(kViewWidth));
  v.view_h = static_cast<float>(U32(kViewHeight));
  std::lock_guard lock(S().mutex);
  S().view = v;
}

void PlayRemoteSounds(PPCContext& ctx, uint8_t* base) {
  std::vector<FxItem> list;
  {
    std::lock_guard lock(S().mutex);
    list.swap(S().remote_sounds);
  }
  for (const auto& f : list) {
    if (f.pose) {  // the friend's Sorin this came from is the body nearest to where he stood
      uint32_t who = 0;
      float best = 300.0f;
      {
        std::lock_guard lock(S().mutex);
        for (const auto& [obj, b] : S().remote_bodies) {
          const float d = std::hypot(b.first.x - f.ox, b.first.y - f.oy);
          if (Clock::now() - b.second < std::chrono::milliseconds(200) && d < best) {
            best = d;
            who = obj;
          }
        }
      }
      if (who) PlayPose(who, f.pose);
    }
    if (const uint32_t se = FxSound(f.kind)) {
      PlayAt(ctx, base, se, (f.x0 + f.x1) * 0.5f, (f.y0 + f.y1) * 0.5f);
    }
  }
}

void Count(int Shared::*counter) {
  std::lock_guard lock(S().mutex);
  ++(S().*counter);
}

}  // namespace

// Moves him sideways on the engine's next step, up to the first wall: +2520 is the displacement
// the engine adds to a player's position (a boss pushing him, a moving floor), and the two probes
// give back the x where his body still fits. Small steps, so a thin wall is never skipped.
static void Shove(PPCContext& ctx, uint8_t* base, uint32_t player, float dx) {
  const float from = F32(player + kPosOff) + F32(player + kShoveOff);
  const float y = F32(player + kPosOff + 4u);
  const float side = dx < 0.0f ? -1.0f : 1.0f;
  float x = from, left = std::fabs(dx);
  Guest(ctx, [&] {
    while (left > 0.0f) {
      const float piece = std::min(left, 12.0f);
      left -= piece;
      ctx.r3.u64 = player;
      ctx.r6.u64 = 1u;
      ctx.r7.u64 = 0u;
      ctx.f1.f64 = x + side * piece;
      ctx.f2.f64 = y;
      (side < 0.0f ? sub_82456668 : sub_82456280)(ctx, base);
      const float to = static_cast<float>(ctx.f1.f64);
      const float gain = (to - x) * side;
      if (!std::isfinite(to) || gain <= 0.0f || gain > piece + 0.5f) break;
      x = to;
      if (gain < piece - 0.5f) break;
    }
  });
  PutF32(player + kShoveOff, F32(player + kShoveOff) + (x - from));
}

// Test bed only: what the engine does with him while he charges or dashes.
static void TraceStep(uint32_t player, uint32_t dll, float dt, uint32_t state, bool hit_stop, bool scripted) {
  if (!harmony::testbot::Active()) return;
  static int frames = 0;
  static bool was = false;
  const bool on = L.dash_left > 0.0f || L.skill_pressed || L.attack_pressed;
  if (on && !was) frames = 24;
  was = on;
  if (frames <= 0) return;
  --frames;
  const uint32_t phys = U32(dll + kPhysicsOff);
  REXLOG_INFO("[test] sorin step dt {:.4f} state {} ground {} stop {} script {} held {} pressed {} charge {:.2f} "
              "dash {:.2f} centre {:.1f} phys {:.1f} vx {:.1f}",
              dt, state, U32(dll + kGroundOff), hit_stop, scripted, L.attack_held, L.attack_pressed, L.draw.held,
              L.dash_left, F32(player + kCentreOff), Ok(phys) ? F32(phys + kPhysX) : 0.0f,
              Ok(phys) ? F32(phys + kPhysVx) : 0.0f);
}

bool OnButtonPressed(PPCContext& ctx, uint8_t* base) {
  InputRead* r = t_read;
  if (!r) return false;
  const uint32_t button = ctx.r3.u32;
  if (button != r->attack && button != r->sub && button != r->skill) return false;
  __imp__sub_82445228(ctx, base);
  const bool on = (ctx.r3.u32 & 0xFFu) != 0u;
  if (button == r->attack) {
    r->attack_pressed |= on;
    if (r->swing) ctx.r3.u64 = 1u;
  } else {
    (button == r->sub ? r->sub_pressed : r->skill_pressed) |= on;
    ctx.r3.u64 = 0u;
  }
  return true;
}

void AfterPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool is_local,
                     float dt) {
  if (!player || !dll || !REX_KERNEL_MEMORY()) return;
  if (!IsSorin(player)) {
    if (is_local) {
      g_local_sorin.store(false, std::memory_order_relaxed);
      SnapshotView();
      PlayRemoteSounds(ctx, base);
    }
    return;
  }
  const float cx = F32(player + kCentreOff), cy = F32(player + kCentreOff + 4u);
  if (!is_local) {
    if (std::isfinite(dt) && dt > 0.0f && dt < 0.25f) StepPose(player, dll, dt);
    std::lock_guard lock(S().mutex);
    if (S().remote_bodies.size() > 16) S().remote_bodies.clear();
    S().remote_bodies[player] = {ImVec2(cx, cy), Clock::now()};
    return;
  }
  SnapshotView();
  PlayRemoteSounds(ctx, base);
  if (L.player != player) ResetLocal(player);
  const bool in_stage = harmony::stage_flow::IsInStage();
  g_local_sorin.store(in_stage, std::memory_order_relaxed);
  if (!std::isfinite(dt) || dt <= 0.0f || dt > 0.25f) return;
  if (const int f = g_test_focus.exchange(-1); f >= 0) L.focus.pips = std::min(f, kTune.focus_max);

  const uint32_t opd = U32(player + kOpdOff);
  const bool down = opd != 0u && opd == U32(player + kSkeletonOpdOff);
  if (!in_stage || down) {  // his powers and focus end when he falls
    ResetLocal(player);
    std::lock_guard lock(S().mutex);
    S().show = false;
    return;
  }
  L.x = cx;
  L.y = cy;
  L.dt = dt;
  StepPose(player, dll, dt);
  const uint32_t state = U32(dll + kStateOff);
  const bool grounded = U32(dll + kGroundOff) == 1u;
  const bool crouching = grounded && U32(player + kAnimOff) == kLogicalCrouch;
  const bool hurt = state >= kHurtFirst && state <= kHurtLast;
  const bool scripted = U8(player + kScriptedOff) != 0u;
  const bool hit_stop = U32(player + kFrozenOff) != 0u;  // the pause when a swing lands
  const int dir = U32(dll + kFacingLeftOff) == 1u ? -1 : 1;
  const bool can_act = !hurt && !scripted && L.dash_left <= 0.0f;
  if (hurt || scripted) L.draw.Cancel();
  TraceStep(player, dll, dt, state, hit_stop, scripted);
  L.far_wait = std::max(0.0f, L.far_wait - dt);
  L.dash_wait = std::max(0.0f, L.dash_wait - dt);
  L.focus.Step(dt);

  const Weapon w = ReadWeapon(ctx, base, player);
  const auto spend = [&](float cost) {
    if (PlayerMp(ctx, base, dll) < cost) {
      PlayAt(ctx, base, kSeNo, cx, cy);
      return false;
    }
    AddMp(ctx, base, player, -cost);
    return true;
  };

  // Quickdraw
  const DrawResult d =
      L.draw.Step(L.attack_pressed && can_act, L.attack_held, dt, w.traits, L.focus.awake);
  if (d == DrawResult::kReady) {
    PlayAt(ctx, base, kSeReady, cx, cy);
  } else if (d != DrawResult::kNone && can_act) {
    const bool perfect = d == DrawResult::kPerfect;
    const float reach = (perfect ? kTune.draw_perfect_reach : kTune.draw_reach) * w.traits.reach;
    Hit h;
    h.box = AheadRect(cx - dir * 20.0f, cy, dir, reach + 20.0f, kTune.draw_height);
    h.left = kTune.draw_active;
    h.damage = MoveDamage(w.atk, perfect ? kTune.draw_perfect_power : kTune.draw_power, w.traits, L.focus);
    h.attack_id = NewAttackId();
    L.hits.push_back(h);
    if (perfect) {
      L.focus.OnPerfect();
      if (w.traits.perfect_mp > 0.0f && !L.focus.awake) AddMp(ctx, base, player, w.traits.perfect_mp);
    }
    Show(ctx, base, perfect ? Fx::kPerfect : Fx::kDraw, cx, cy, cx + dir * reach, cy, dir,
         !grounded ? 112 : crouching ? 114 : perfect ? 109 : 107);
    Count(perfect ? &Shared::n_perfect : &Shared::n_draw);
  }

  // Y: distant cut, Up + Y: blades
  if (L.sub_pressed && can_act) {
    if (L.up) {
      if (L.blades) {
        FireBlades(ctx, base, cx, cy, dir, w.atk, true);
      } else if (spend(kTune.blade_mp)) {
        L.blades = true;
        L.blade_age = 0.0f;
        L.blade_id = NewAttackId();
        L.next_id += kBlades;
        PlayAt(ctx, base, kSeBlades, cx, cy);
        PlayPose(player, 119);
        Count(&Shared::n_blades);
      }
    } else if (L.far_wait <= 0.0f && spend(kTune.far_mp)) {
      float tx = cx + dir * kTune.far_default, ty = cy;
      const bool aimed = FindTarget(cx, cy, dir, false, &tx, &ty);
      if (harmony::testbot::Active()) {
        REXLOG_INFO("[test] sorin far target {} at ({:.0f}, {:.0f}) from ({:.0f}, {:.0f}) dir {}", aimed, tx, ty,
                    cx, cy, dir);
        std::lock_guard lock(S().mutex);
        for (const auto& [obj, e] : S().enemies) {
          if (Clock::now() - e.at > std::chrono::milliseconds(150) || std::fabs(e.x - cx) > 900.0f) continue;
          REXLOG_INFO("[test] sorin candidate {:#x} hp {:.0f} at ({:.0f}, {:.0f})", obj, e.hp, e.x, e.y);
        }
      }
      Hit h;
      h.box = CentredRect(tx, ty, kTune.far_width, kTune.far_height);
      h.delay = kTune.far_delay;
      h.left = kTune.far_active;
      h.damage = MoveDamage(w.atk, kTune.far_power, {}, L.focus);
      h.attack_id = NewAttackId();
      L.hits.push_back(h);
      L.far_wait = kTune.far_cooldown;
      Show(ctx, base, Fx::kFar, tx - kTune.far_width * 0.5f, ty, tx + kTune.far_width * 0.5f, ty, dir,
           118);
      Count(&Shared::n_far);
    }
  }

  // B: dash cut, Up + B: awakened form
  if (L.skill_pressed && can_act) {
    if (L.up) {
      if (L.focus.awake) {
        L.focus.awake = false;
        PlayPose(player, 123);
      } else if (L.focus.Awaken()) {
        Show(ctx, base, Fx::kAwaken, cx, cy, cx, cy, dir, 121);
        Count(&Shared::n_awake);
      } else {
        PlayAt(ctx, base, kSeNo, cx, cy);
      }
    } else if (L.dash_wait <= 0.0f && spend(kTune.dash_mp)) {
      L.draw.Cancel();
      L.dash_left = kTune.dash_time;
      L.dash_dir = dir;
      L.dash_from = cx;
      L.dash_wait = kTune.dash_cooldown;
      PlayPose(player, 116);
    }
  }
  L.attack_pressed = L.sub_pressed = L.skill_pressed = false;

  if (L.dash_left > 0.0f && !hit_stop) {
    const uint32_t phys = U32(dll + kPhysicsOff);
    const float step = std::min(dt, L.dash_left);
    L.dash_left -= dt;
    if (Ok(phys) && !hurt && !scripted) {
      Shove(ctx, base, player, L.dash_dir * kTune.dash_speed * step);
      PutF32(phys + kPhysVx, 0.0f);
      PutF32(phys + kPhysVy, 0.0f);
    } else {
      L.dash_left = 0.0f;
    }
    if (L.dash_left <= 0.0f) {
      const float to = cx + L.dash_dir * kTune.dash_speed * step;
      Hit h;
      h.box = {std::min(L.dash_from, to) - 30.0f, cy - kTune.dash_height * 0.5f,
               std::max(L.dash_from, to) + 30.0f, cy + kTune.dash_height * 0.5f};
      h.delay = kTune.dash_delay;
      h.left = kTune.dash_active;
      h.damage = MoveDamage(w.atk, kTune.dash_power, {}, L.focus);
      h.attack_id = NewAttackId();
      L.hits.push_back(h);
      Show(ctx, base, Fx::kDash, L.dash_from, cy, to, cy, L.dash_dir, 117);
      Count(&Shared::n_dash);
      std::lock_guard lock(S().mutex);
      S().dash_moved = std::fabs(cx - L.dash_from);
    }
  }

  // Standing poses: sheathed while charging, burning while awakened.
  if (HasOwnAnims(player)) {
    Pose* pose = PoseOf(player, true);
    const bool stance = L.draw.charging && L.draw.held > 0.2f;
    int want = 0;
    if (stance && crouching) want = 113;
    else if (stance && !grounded) want = 111;
    else if (stance && state == kStateIdle) want = 105;
    else if (L.focus.awake && state == kStateIdle) want = 122;
    const Anim* now_playing = FindAnim(pose->id);
    const bool standing_pose = now_playing && now_playing->loop && pose->id != 116;
    if (want && (pose->id == 0 || standing_pose) && pose->id != want) {
      pose->Play(want);
    } else if (!want && standing_pose) {
      pose->Stop();
      *At(player + kAnimStartedOff) = 0;
    }
  }

  if (L.blades) {
    L.blade_age += dt;
    if (L.blade_age >= kTune.blade_time) FireBlades(ctx, base, cx, cy, dir, w.atk, false);
  }
  if (L.focus.awake) {
    L.mp_debt += kTune.awake_mp_per_s * dt;
    if (L.mp_debt >= 1.0f) {
      const float whole = std::floor(L.mp_debt);
      L.mp_debt -= whole;
      if (PlayerMp(ctx, base, dll) < whole) {
        L.focus.awake = false;
      } else {
        AddMp(ctx, base, player, -whole);
      }
    }
  }

  // Friends see the lasting effects (blades, aura) from a small state packet, 10 times a second.
  const bool live = L.blades || L.focus.awake;
  L.state_send -= dt;
  if ((live && L.state_send <= 0.0f) || live != L.state_was_live) {
    L.state_send = 0.1f;
    L.state_was_live = live;
    Send(Fx::kState, cx, cy, L.blade_age, 0.0f, dir,
         static_cast<uint8_t>((L.blades ? 1 : 0) | (L.focus.awake ? 2 : 0)));
  }

  const float mp = harmony::testbot::Active() ? PlayerMp(ctx, base, dll) : 0.0f;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  s.show = true;
  s.mp = mp;
  s.held = L.draw.charging ? L.draw.held : 0.0f;
  s.atk = w.atk;
  s.cx = cx;
  s.cy = cy;
  s.feet = F32(player + kFeetOff + 4u);
  s.blades = L.blades;
  s.blade_age = L.blade_age;
  s.awake = L.focus.awake;
  s.pips = L.focus.pips;
  s.ready = L.draw.ready;
  s.charge = L.draw.charging
                 ? std::min(1.0f, L.draw.held / DrawCharge::ChargeTime(w.traits, L.focus.awake))
                 : 0.0f;
  s.at = Clock::now();
}

void AfterHitboxes(PPCContext& ctx, uint8_t* base, uint32_t player) {
  if (!player || player != L.player || (L.hits.empty() && !L.blades)) return;
  if (!IsSorin(player) || !IsLocal(player)) return;
  const float dt = L.dt;
  const Weapon w = ReadWeapon(ctx, base, player);
  int boxes = 0;
  for (auto& h : L.hits) {
    if (h.delay > 0.0f) {
      h.delay -= dt;
      continue;
    }
    AddBox(ctx, base, player, h, w.flags);
    ++boxes;
    h.left -= dt;
    h.box.x0 += h.vx * dt;
    h.box.x1 += h.vx * dt;
    h.box.y0 += h.vy * dt;
    h.box.y1 += h.vy * dt;
  }
  std::erase_if(L.hits, [](const Hit& h) { return h.left <= 0.0f; });
  if (L.blades) {
    const float cx = F32(player + kCentreOff), cy = F32(player + kCentreOff + 4u);
    for (int i = 0; i < kBlades; ++i) {
      float bx, by;
      BladePos(cx, cy, L.blade_age, i, &bx, &by);
      Hit h;
      h.box = CentredRect(bx, by, kTune.blade_size, kTune.blade_size);
      h.rehit = kTune.blade_rehit;
      h.damage = MoveDamage(w.atk, kTune.blade_power, {}, L.focus);
      h.attack_id = L.blade_id + static_cast<uint32_t>(i);
      AddBox(ctx, base, player, h, w.flags);
      ++boxes;
    }
  }
  std::lock_guard lock(S().mutex);
  S().n_boxes += boxes;
}

uint32_t PoseAnim(uint32_t player, uint32_t anim) {
  if (!player || !REX_KERNEL_MEMORY()) return anim;
  const Pose* p = PoseOf(player, false);
  if (!p || p->id == 0 || !HasOwnAnims(player)) return anim;
  const uint32_t opd = U32(player + kOpdOff);
  const uint32_t ticks = static_cast<uint32_t>(std::max(p->t, 0.0f));
  PutU32(opd + kOpdTicks, ticks);
  PutF32(opd + kOpdSeconds, static_cast<float>(ticks) / 59.94f);
  return static_cast<uint32_t>(p->id);
}

bool OnlyBodyBox(uint32_t player) { return PoseAnim(player, 0xFFFFFFFFu) != 0xFFFFFFFFu; }

bool OnTakeDamage(uint32_t player, double damage) {
  if (damage < 0.0 || !player || player != L.player) return false;
  if (!IsSorin(player) || !IsLocal(player)) return false;
  if (L.dash_left > 0.0f) {
    Count(&Shared::n_iframes);
    return true;
  }
  if (damage > 0.0) {
    L.draw.Cancel();
    L.focus.OnHurt();
  }
  return false;
}

bool WantsEnemies() { return g_local_sorin.load(std::memory_order_relaxed); }

void OnEnemyUpdate(uint32_t obj) {
  Enemy e;
  e.x = F32(obj + kEnemyPosOff);
  e.y = F32(obj + kEnemyPosOff + 4u);
  e.hp = F32(obj + kEnemyHpOff);
  e.at = Clock::now();
  if (!std::isfinite(e.x) || !std::isfinite(e.y) || !std::isfinite(e.hp)) return;
  std::lock_guard lock(S().mutex);
  auto& all = S().enemies;
  if (all.size() > 256) {
    std::erase_if(all, [&](const auto& kv) { return e.at - kv.second.at > std::chrono::seconds(1); });
  }
  all[obj] = e;
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(SorinPacket)) return;
  SorinPacket p{};
  std::memcpy(&p, data, sizeof(p));
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u || p.session_id != session || p.kind >= static_cast<uint8_t>(Fx::kCount)) return;
  if (p.chapter != std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255)) return;
  const float coords[] = {p.x0, p.y0, p.x1, p.y1};
  if (!std::isfinite(p.ox) || !std::isfinite(p.oy)) return;
  for (float v : coords) {
    if (!std::isfinite(v) || std::fabs(v) > 1e6f) return;
  }
  const auto now = Clock::now();
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (p.kind == static_cast<uint8_t>(Fx::kState)) {
    auto& r = s.remotes[from_vip];
    if (r.at != Clock::time_point{} && now - r.at < std::chrono::seconds(3) && p.seq <= r.seq) return;
    r = {p.x0, p.y0, (p.flags & 1) != 0, (p.flags & 2) != 0, p.seq, p.x1, now};
    return;
  }
  if (s.fx.size() > 64 || s.remote_sounds.size() > 64) return;
  const FxItem f{static_cast<Fx>(p.kind), p.x0, p.y0, p.x1, p.y1, p.dir < 0 ? -1 : 1, now,
                 p.ox, p.oy, FindAnim(p.pose) ? p.pose : 0};
  s.fx.push_back(f);
  s.remote_sounds.push_back(f);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin effect {} received", p.kind);
}

// ---- Drawing (ImGui thread): pale gold steel over deep green ----------------------------------
namespace {

ImU32 Gold(float a) { return ImGui::GetColorU32(ImVec4(1.00f, 0.90f, 0.62f, a)); }
ImU32 Green(float a) { return ImGui::GetColorU32(ImVec4(0.18f, 0.62f, 0.42f, a)); }
ImU32 White(float a) { return ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 0.96f, a)); }
ImU32 Shade(float a) { return ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, a)); }

// A thin crescent from a to b that bulges by `bow` pixels; `w` = thickness in the middle.
void Crescent(ImDrawList* dl, ImVec2 a, ImVec2 b, float bow, float w, ImU32 col) {
  constexpr int kSteps = 14;
  const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(std::hypot(dx, dy), 1.0f);
  const float nx = -dy / len, ny = dx / len;
  ImVec2 p0 = a, q0 = a;
  for (int i = 1; i <= kSteps; ++i) {
    const float t = static_cast<float>(i) / kSteps, k = 4.0f * t * (1.0f - t);
    const ImVec2 p(a.x + dx * t + nx * (bow * k), a.y + dy * t + ny * (bow * k));
    const ImVec2 q(p.x + nx * (w * k), p.y + ny * (w * k));
    dl->AddTriangleFilled(p0, p, q, col);
    dl->AddTriangleFilled(p0, q, q0, col);
    p0 = p;
    q0 = q;
  }
}

void Blade(ImDrawList* dl, ImVec2 c, float ang, float len, float a) {
  const float cs = std::cos(ang), sn = std::sin(ang), w = len * 0.13f;
  const ImVec2 tip(c.x + cs * len * 0.6f, c.y + sn * len * 0.6f);
  const ImVec2 tail(c.x - cs * len * 0.4f, c.y - sn * len * 0.4f);
  const ImVec2 l(c.x - sn * w, c.y + cs * w), r(c.x + sn * w, c.y - cs * w);
  dl->AddQuadFilled(tip, l, tail, r, Green(0.55f * a));
  dl->AddLine(tail, tip, Gold(a), std::max(1.5f, w * 0.5f));
}

float FxLife(Fx k) {
  switch (k) {
    case Fx::kFar: return kTune.far_delay + 0.25f;
    case Fx::kDash: return kTune.dash_delay + 0.25f;
    case Fx::kShot: return kTune.blade_shot_time;
    case Fx::kAwaken: return 0.6f;
    default: return 0.24f;
  }
}

void DrawFx(ImDrawList* dl, const View& v, const FxItem& f, float age) {
  const float t = std::clamp(age / FxLife(f.kind), 0.0f, 1.0f), a = 1.0f - t * t;
  const float k = v.Scale();
  const ImVec2 p(v.X(f.x0), v.Y(f.y0)), q(v.X(f.x1), v.Y(f.y1));
  switch (f.kind) {
    case Fx::kDraw:
    case Fx::kPerfect: {
      const float d = static_cast<float>(f.dir), h = (f.kind == Fx::kPerfect ? 62.0f : 45.0f) * k;
      // His sprite swings the sword; this is the edge of the cut flying on to its full reach.
      const float reach = std::fabs(q.x - p.x), back = p.x + d * reach * (0.45f + 0.2f * t);
      const ImVec2 top(back - d * 8 * k, p.y - h), low(back + d * 8 * k, p.y + h * 0.7f);
      const float bow = -d * reach * 0.35f;
      Crescent(dl, top, low, bow, d * 26 * k * a, Green(0.55f * a));
      Crescent(dl, top, low, bow, d * 10 * k * a, White(0.9f * a));
      if (f.kind == Fx::kPerfect) {
        dl->AddLine(p, ImVec2(q.x + d * 60 * k * t, q.y), Gold(a), 3.0f * k);
      }
      break;
    }
    case Fx::kFar: {
      const ImVec2 c((p.x + q.x) * 0.5f, p.y);
      const float half = (q.x - p.x) * 0.5f;
      if (age < kTune.far_delay) {  // a closing ring: where the cut will open
        const float g = age / kTune.far_delay;
        dl->AddCircle(c, half * (1.0f - 0.7f * g), Gold(0.25f + 0.5f * g), 32, 2.0f * k);
        break;
      }
      for (int i = 0; i < 3; ++i) {
        const float ang = -0.5f + static_cast<float>(i) * 0.55f;
        const float ex = std::cos(ang) * half, ey = std::sin(ang) * half;
        const ImVec2 from(c.x - ex, c.y - ey), to(c.x + ex, c.y + ey);
        Crescent(dl, from, to, 14 * k, 12 * k * a, Green(0.5f * a));
        dl->AddLine(from, to, White(a), 2.5f * k);
      }
      break;
    }
    case Fx::kDash:
      for (int i = -1; i <= 1; ++i) {  // three streaks, thin at both ends
        const float y = static_cast<float>(i) * 13 * k, w = (i ? 5.0f : 9.0f) * k * (1.0f - t);
        const float in = i ? (q.x - p.x) * 0.12f : 0.0f;
        const ImVec2 from(p.x + in, p.y + y), to(q.x - in * 0.5f, q.y + y);
        Crescent(dl, from, to, 0.0f, w, Green(0.6f * a));
        Crescent(dl, from, to, 0.0f, -w * 0.5f, Gold(0.5f * a));
      }
      if (age >= kTune.dash_delay) {
        dl->AddLine(ImVec2(p.x, p.y - 16 * k), ImVec2(q.x, q.y + 10 * k), White(a), 3 * k);
        dl->AddLine(ImVec2(p.x, p.y + 14 * k), ImVec2(q.x, q.y - 12 * k), Gold(a), 2 * k);
      }
      break;
    case Fx::kShot:
      Blade(dl, ImVec2(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t),
            std::atan2(q.y - p.y, q.x - p.x), 60 * k, a);
      break;
    case Fx::kAwaken:
      dl->AddCircle(p, (30 + 130 * t) * k, Gold(a), 48, 5 * k * a + 1);
      dl->AddCircle(p, (20 + 90 * t) * k, Green(a), 48, 8 * k * a + 1);
      break;
    default:
      break;
  }
}

void DrawLasting(ImDrawList* dl, const View& v, float x, float y, bool blades, float blade_age,
                 bool awake, float now_s) {
  const float k = v.Scale();
  if (awake) {
    for (int i = 0; i < 6; ++i) {  // rising motes
      const float n = static_cast<float>(i);
      const float ph = std::fmod(now_s * 0.9f + n * 0.167f, 1.0f);
      const float mx = x + std::sin(n * 2.4f + now_s * 2.0f) * 30.0f, my = y + 40.0f - ph * 100.0f;
      dl->AddCircleFilled(ImVec2(v.X(mx), v.Y(my)), (4.0f - 3.0f * ph) * k,
                          i % 2 ? Gold(1 - ph) : Green(1 - ph));
    }
  }
  if (!blades) return;
  for (int i = 0; i < kBlades; ++i) {
    float bx, by;
    BladePos(x, y, blade_age, i, &bx, &by);
    Blade(dl, ImVec2(v.X(bx), v.Y(by)), std::atan2(by - y, bx - x), 56 * k, 0.95f);
  }
}

}  // namespace

void Draw(ImGuiIO& io) {
  if (!harmony::stage_flow::IsInStage()) return;
  const auto now = Clock::now();
  const float now_s = static_cast<float>(
      std::fmod(std::chrono::duration<double>(now.time_since_epoch()).count(), 1000.0));
  const auto age = [&](Clock::time_point at) { return std::chrono::duration<float>(now - at).count(); };
  auto& s = S();
  std::lock_guard lock(s.mutex);
  std::erase_if(s.fx, [&](const FxItem& f) { return age(f.at) > FxLife(f.kind); });
  View v = s.view;
  v.win_w = io.DisplaySize.x;
  v.win_h = io.DisplaySize.y;
  if (!v.Valid()) return;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();  // under the F6 menu and the mod's own overlays
  for (const auto& f : s.fx) DrawFx(dl, v, f, age(f.at));

  for (const auto& [vip, r] : s.remotes) {
    if ((!r.blades && !r.awake) || age(r.at) > 0.6f) continue;
    float x = r.x, y = r.y, best = 250.0f;  // follow his body here: smoother than the packets
    for (const auto& [obj, b] : s.remote_bodies) {
      const float d = std::hypot(b.first.x - r.x, b.first.y - r.y);
      if (age(b.second) < 0.2f && d < best) {
        best = d;
        x = b.first.x;
        y = b.first.y;
      }
    }
    DrawLasting(dl, v, x, y, r.blades, r.blade_age + age(r.at), r.awake, now_s);
  }

  if (!s.show || age(s.at) > 0.25f) return;
  DrawLasting(dl, v, s.cx, s.cy, s.blades, s.blade_age, s.awake, now_s);
  const float k = v.Scale();
  // Focus pips under his feet, the charge as a line that fills above them.
  if (s.pips > 0 || s.charge > 0.15f || s.awake) {
    const float y = v.Y(s.feet) + 10 * k, x = v.X(s.cx), r = 4.5f * k;
    for (int i = 0; i < kTune.focus_max; ++i) {
      const float px = x + (static_cast<float>(i) - (kTune.focus_max - 1) * 0.5f) * 13 * k;
      const float py = y + 8 * k;
      const ImVec2 up(px, py - r), rt(px + r, py), dn(px, py + r), lt(px - r, py);
      dl->AddQuadFilled(up, rt, dn, lt, i < s.pips ? Gold(0.95f) : Shade(0.45f));
      dl->AddQuad(up, rt, dn, lt, Green(0.9f), 1.0f);
    }
    if (s.charge > 0.15f) {
      const float w = 34 * k;
      dl->AddLine(ImVec2(x - w, y), ImVec2(x + w, y), Shade(0.5f), 4 * k);
      dl->AddLine(ImVec2(x - w, y), ImVec2(x - w + 2 * w * s.charge, y),
                  s.ready ? White(1.0f) : Gold(0.9f), 3 * k);
    }
  }
  if (s.ready) {  // the glint: release now
    const ImVec2 c(v.X(s.cx), v.Y(s.cy));
    const float g = 16 * k;
    dl->AddLine(ImVec2(c.x - g, c.y), ImVec2(c.x + g, c.y), White(0.95f), 2 * k);
    dl->AddLine(ImVec2(c.x, c.y - g), ImVec2(c.x, c.y + g), White(0.95f), 2 * k);
  }
}

void TestActAs(bool on) { g_test_act_as.store(on && harmony::testbot::Active()); }
void TestSetFocus(int pips) { g_test_focus.store(pips); }
float TestCharge() {
  std::lock_guard lock(S().mutex);
  return S().held;
}

std::string DescribeForTest() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  char b[512];
  std::snprintf(b, sizeof(b),
                "draws %d perfect %d far %d dash %d moved %.0f blades %d shots %d awakened %d "
                "boxes %d iframes %d pips %d awake %d enemies %zu atk %.1f mp %.0f cam (%.0f, %.0f) "
                "zoom %.3f view %.0fx%.0f player (%.0f, %.0f) screen (%.2f, %.2f)",
                s.n_draw, s.n_perfect, s.n_far, s.n_dash, s.dash_moved, s.n_blades, s.n_shots,
                s.n_awake, s.n_boxes, s.n_iframes, s.pips, s.awake ? 1 : 0, s.enemies.size(), s.atk, s.mp,
                s.view.cam_x, s.view.cam_y, s.view.zoom, s.view.view_w, s.view.view_h, s.cx, s.cy,
                (s.cx - s.view.cam_x) * s.view.zoom / std::max(s.view.view_w, 1.0f),
                (s.cy - s.view.cam_y) * s.view.zoom / std::max(s.view.view_h, 1.0f));
  s.n_draw = s.n_perfect = s.n_far = s.n_dash = s.n_blades = s.n_shots = s.n_awake = 0;
  s.n_boxes = s.n_iframes = 0;
  return b;
}

}  // namespace harmony::sorin_moves

// sub_824495E8(player, dt): turns the pad into the player's action masks. For the local Sorin,
// his skill buttons are read on the way (sub_824451B0 / sub_82445228) and hidden from the game.
REX_HOOK_RAW(sub_824495E8) {
  using namespace harmony::sorin_moves;
  const uint32_t player = ctx.r3.u32;
  if (!player || !REX_KERNEL_MEMORY() || !IsLocal(player) || !IsSorin(player) ||
      !harmony::stage_flow::IsInStage()) {
    __imp__sub_824495E8(ctx, base);
    return;
  }
  InputRead read;
  uint32_t save = 0;
  const uint32_t pad = U32(player + kPadOff);
  Guest(ctx, [&] {
    sub_82223348(ctx, base);
    save = ctx.r3.u32;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445380(ctx, base);
    read.up = ctx.f1.f64 > 0.5;
    ctx.r3.u64 = kDpadUp;
    ctx.r4.u64 = pad;
    __imp__sub_824451B0(ctx, base);
    read.up |= (ctx.r3.u32 & 0xFFu) != 0u;
  });
  if (Ok(save)) {
    const auto physical = [&](uint32_t action, uint32_t fallback) {
      const uint8_t i = U8(save + kRemapOff + action);
      return i < 9u ? kPhysical[i] : fallback;
    };
    read.attack = physical(kActAttack, kDefaultAttack);
    read.sub = physical(kActSub, kDefaultSub);
    read.skill = physical(kActSkill, kDefaultSkill);
  }
  read.swing = L.player == player && L.swing_frames > 0;
  if (read.swing) --L.swing_frames;
  t_read = &read;
  __imp__sub_824495E8(ctx, base);
  t_read = nullptr;
  if (L.player != player) return;
  L.attack_pressed |= read.attack_pressed;
  L.sub_pressed |= read.sub_pressed;
  L.skill_pressed |= read.skill_pressed;
  L.attack_held = read.attack_held;
  L.up = read.up;
}

// sub_824451B0(button, pad) -> is it held
REX_HOOK_RAW(sub_824451B0) {
  using namespace harmony::sorin_moves;
  const uint32_t button = ctx.r3.u32;
  __imp__sub_824451B0(ctx, base);
  InputRead* r = t_read;
  if (!r) return;
  if (button == r->attack) {
    r->attack_held |= (ctx.r3.u32 & 0xFFu) != 0u;
    if (r->swing) ctx.r3.u64 = 1u;
  } else if (button == r->sub || button == r->skill) {
    ctx.r3.u64 = 0u;
  }
}
