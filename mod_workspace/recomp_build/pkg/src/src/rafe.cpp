// Rafe Harrow, the mod's own whip hunter, character 13. He gets into the roster the way Sorin does (see
// sorin_slot.cpp): a record in player_default.def and an empty dllRafe.dll (patchers/rafe.py), and the
// loader is given Jonathan's module for it. His object gets a copy of the module's method table in which
// "which character am I" (+576) answers 13.
//
// The whip while running: the module's swing (state 23) sets his speed to 0, and the game doesn't use that
// speed while a swing is out (setting it moved him nowhere). So he is pushed instead, like Sorin in his dash:
// the displacement the engine adds to a player's place, up to the first wall.

#include "generated/default/harmonyrecomp_init.h"

#include "damage_meter.h"
#include "guest_mem.h"
#include "rafe.h"
#include "rafe_cards.h"
#include "rafe_core.h"
#include "sorin_moves.h"
#include "testbot.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_826565F0);
extern "C" REX_FUNC(__imp__sub_824451B0);
extern "C" REX_FUNC(sub_82445318);
extern "C" REX_FUNC(sub_823C2D80);

namespace {
using harmony::guest::IsGuestPtr;
using namespace harmony::guest::raw;

constexpr char kModule[] = "dllRafe.dll";
constexpr char kBaseModule[] = "dllJonathan.dll";  // longer than kModule: needs a string of its own
constexpr size_t kMaxPath = 256;
constexpr uint32_t kVtableHead = 16u, kVtableBytes = 2048u, kVtableGetId = 576u;
constexpr uint32_t kVtableSpritePath = 608u;  // (this, u8* flag, variant) -> const char* path
constexpr char kBaseSprite[] = "tpm/p_tpm", kSprite[] = "rafe/p_rafe";
constexpr uint32_t kPlayerAttackFlags = 0x80000001u;
constexpr uint32_t kOpdOff = 44u, kOpdSeconds = 104u, kOpdTicks = 20u;  // his sprite animation: how far into it
constexpr uint32_t kOpdData = 12u, kOpdDataCounts = 60u, kSkeletonOpdOff = 52u, kAnimStartedOff = 113u;
constexpr uint32_t kLocalOff = 2352u, kIdOff = 2328u, kObjectOff = 2340u, kPadOff = 2356u, kPosOff = 2260u;
constexpr uint32_t kPhysicsOff = 88u, kSwingKindOff = 308u, kGroundOff = 556u, kFrozenOff = 2932u, kStateOff = 572u, kFacingLeftOff = 592u;
constexpr uint32_t kShoveOff = 2520u, kFeetOff = 2444u, kAnimOff = 56u;
constexpr float kUphill = 0.7f;  // the game runs him up stairs (45 degrees) at 0.7 of his speed
constexpr uint32_t kVx = 336u, kVy = 340u;
constexpr uint32_t kGraphics = 80u;  // weapon record: 4 bytes of picture numbers per character
constexpr uint32_t kDpadLeft = 3u, kDpadRight = 4u;

uint32_t g_path = 0, g_vtable = 0, g_id_thunk = 0, g_sprite_path = 0, g_sprite_thunk = 0, g_base_sprite_method = 0;
float g_run = 0.0f, g_last_vx = 0.0f;  // his running speed, as the game last ran him
struct WhipEnd {
  bool seen = false, told = false;  // a box in this step; the cards were told it is out
  float x = 0.0f, y = 0.0f;         // its far end, from his place
};
WhipEnd g_whip;                             // of this PC's player
constexpr uint32_t kWeaponBox = 0x824843A4u;  // where the held weapon adds its boxes (return address)
std::atomic<uint32_t> g_lashing{0u};         // this PC's player while his whip is out
bool g_ran_on = false;                 // the last swing moved him

// What each Rafe in the room shows, by his player object. Players are stepped on several threads.
struct Shown {
  uint32_t player = 0;
  bool pose = false, runs_on = false;  // one of his own animations is on; his whip is out while he moves
  float x = 0.0f, speed = 0.0f;        // a friend's: how fast he moves here
};
Shown g_shown[6];
std::mutex g_shown_mutex;
Shown& ShownLocked(uint32_t player) {
  Shown* free = &g_shown[0];
  for (auto& s : g_shown) {
    if (s.player == player) return s;
    if (s.player == 0u) free = &s;
  }
  *free = {.player = player};
  return *free;
}

// False in a build without his art, or while he is a skeleton.
bool HasOwnAnims(uint32_t player) {
  const uint32_t opd = U32(player + kOpdOff);
  if (!IsGuestPtr(opd) || opd == U32(player + kSkeletonOpdOff)) return false;
  const uint32_t data = U32(opd + kOpdData), counts = IsGuestPtr(data) ? U32(data + kOpdDataCounts) : 0u;
  return IsGuestPtr(counts) && rex::memory::load_and_swap<uint16_t>(At(counts)) >= harmony::rafe::kAnimCount;
}

// Method +608 of his table: the base character's answer with his own folder and file name.
void AnswersSpritePath(PPCContext& ctx, uint8_t* base) {
  auto* fn = REX_KERNEL_STATE()->function_dispatcher()->GetFunction(g_base_sprite_method);
  if (!fn) return;
  fn(ctx, base);
  if (!ctx.r3.u32 || !g_sprite_path) return;
  const char* text = reinterpret_cast<const char*>(At(ctx.r3.u32));
  std::string path(text, strnlen(text, kMaxPath)), low = path;
  for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  static std::string last;
  const size_t at = low.find(kBaseSprite);
  if (path != last) REXLOG_INFO("[rafe] sprite path '{}': {}", path, at == std::string::npos ? "left as it is" : "his own instead");
  last = path;
  if (at == std::string::npos) return;
  path.replace(at, sizeof(kBaseSprite) - 1, kSprite);
  if (path.size() >= kMaxPath) return;
  std::memcpy(At(g_sprite_path), path.c_str(), path.size() + 1);
  ctx.r3.u64 = g_sprite_path;
}

void AnswersId(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = harmony::rafe::kCharId; }

bool EndsWithModule(const char* path, size_t* at) {
  const size_t len = path ? strnlen(path, kMaxPath) : kMaxPath;
  if (len >= kMaxPath || len + 1 < sizeof(kModule)) return false;
  *at = len + 1 - sizeof(kModule);
  return std::memcmp(path + *at, kModule, sizeof(kModule)) == 0;
}

// -1 left, 1 right, 0 none or both.
int HeldSide(PPCContext& ctx, uint8_t* base, uint32_t pad) {
  const PPCContext saved = ctx;
  const auto held = [&](uint32_t button) {
    ctx.r3.u64 = button;
    ctx.r4.u64 = pad;
    __imp__sub_824451B0(ctx, base);
    return (ctx.r3.u32 & 0xFFu) != 0u;
  };
  int side = (held(kDpadRight) ? 1 : 0) - (held(kDpadLeft) ? 1 : 0);
  if (side == 0) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445318(ctx, base);
    side = ctx.f1.f64 < -0.5 ? -1 : ctx.f1.f64 > 0.5 ? 1 : 0;
  }
  ctx = saved;
  return side;
}

// How far below (x, y) the ground is, in whole pixels; less than 0 = the point is in the ground (the game's own question).
int GroundBelow(PPCContext& ctx, uint8_t* base, float x, float y) {
  const PPCContext saved = ctx;
  ctx.r3.s64 = static_cast<int>(x);
  ctx.r4.s64 = static_cast<int>(y);
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0u;
  sub_823C2D80(ctx, base);
  const int below = ctx.r3.s32;
  ctx = saved;
  return below;
}

// Moves him along the ground by dx. The engine's wall test lets him into the foot of a slope, and the game then holds
// him there for good, also when he only runs. So where the ground ahead rises, he is lifted onto it.
void Walk(PPCContext& ctx, uint8_t* base, uint32_t player, float dx) {
  using harmony::sorin_moves::Reach;
  const float x = F32(player + kPosOff), y = F32(player + kPosOff + 4u), feet = y + F32(player + kFeetOff);
  const float hill = dx * kUphill;
  const int rise = GroundBelow(ctx, base, x, feet) - GroundBelow(ctx, base, x + hill, feet);
  float go = 0.0f, up = 0.0f;
  if (rise > 0 && static_cast<float>(rise) <= 1.5f * std::fabs(hill) + 2.0f) {
    up = static_cast<float>(rise);
    go = Reach(ctx, base, player, hill, up);
  } else {
    go = Reach(ctx, base, player, dx);
  }
  PutF32(player + kShoveOff, F32(player + kShoveOff) + go);
  PutF32(player + kShoveOff + 4u, F32(player + kShoveOff + 4u) - up);
}
}  // namespace

namespace harmony::rafe {

bool LoadModule(PPCContext& ctx, uint8_t* base) {
  size_t at = 0;
  const char* path = ctx.r3.u32 ? reinterpret_cast<const char*>(At(ctx.r3.u32)) : nullptr;
  if (!EndsWithModule(path, &at) || at + sizeof(kBaseModule) > kMaxPath) return false;
  if (!g_path) g_path = REX_KERNEL_MEMORY()->SystemHeapAlloc(kMaxPath);
  if (!g_path) return false;
  char* out = reinterpret_cast<char*>(At(g_path));
  std::memcpy(out, path, at);
  std::memcpy(out + at, kBaseModule, sizeof(kBaseModule));
  ctx.r3.u64 = g_path;
  __imp__sub_826565F0(ctx, base);
  REXLOG_INFO("[rafe] character module: {} (handle {:08X})", kBaseModule, ctx.r3.u32);
  return true;
}

bool IsHisModule(uint32_t path) {
  size_t at = 0;
  return path && EndsWithModule(reinterpret_cast<const char*>(At(path)), &at);
}

void AfterConstruct(uint32_t player) {
  const uint32_t object = player ? U32(player + kObjectOff) : 0u;
  if (!IsGuestPtr(object)) return;
  if (!g_vtable) g_vtable = REX_KERNEL_MEMORY()->SystemHeapAlloc(kVtableHead + kVtableBytes);
  if (!g_id_thunk) g_id_thunk = REX_KERNEL_STATE()->function_dispatcher()->AllocateThunk(&AnswersId, 0);
  if (!g_vtable || !g_id_thunk) {
    REXLOG_WARN("[rafe] no room for his method table: he plays as his base character");
    return;
  }
  const uint32_t from = U32(object);
  std::memcpy(At(g_vtable), At(from - kVtableHead), kVtableHead + kVtableBytes);
  PutU32(g_vtable + kVtableHead + kVtableGetId, g_id_thunk);
  if (!g_sprite_path) g_sprite_path = REX_KERNEL_MEMORY()->SystemHeapAlloc(kMaxPath);
  if (!g_sprite_thunk) g_sprite_thunk = REX_KERNEL_STATE()->function_dispatcher()->AllocateThunk(&AnswersSpritePath, 0);
  g_base_sprite_method = U32(from + kVtableSpritePath);
  if (g_sprite_path && g_sprite_thunk) PutU32(g_vtable + kVtableHead + kVtableSpritePath, g_sprite_thunk);
  PutU32(object, g_vtable + kVtableHead);
  PutU32(player + kIdOff, kCharId);
  REXLOG_INFO("[rafe] character object {:08X}: method table {:08X} -> {:08X}, ID {}", object, from,
              g_vtable + kVtableHead, kCharId);
}

void SetWeaponPicture(uint32_t record, uint32_t weapon_id) {
  if (!IsGuestPtr(record)) return;
  const uint32_t his = record + kGraphics + 4u * (kCharId - 1u), theirs = record + kGraphics + 4u * (kBaseCharId - 1u);
  const uint32_t own = WhipPicture(weapon_id), want = own ? (U32(theirs) & 0xFFFFFF00u) | own : U32(theirs);
  if (U32(his) == want) return;
  REXLOG_INFO("[rafe] pictures of weapon {} in his hand: {:08X} -> {:08X} (Jonathan's {:08X})", weapon_id, U32(his), want, U32(theirs));
  PutU32(his, want);
}

void BeforePlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t object, bool is_local, float dt) {
  if (U32(player + kIdOff) != kCharId) return;
  // A slower lash (Frost): his animation, which also times the hits and the end of the swing, gets less time, on friends' PCs too.
  if (U32(object + kStateOff) == kStateSwing && U32(player + kFrozenOff) == 0u && dt > 0.0f && dt < 0.25f) {
    const uint32_t opd = U32(player + kOpdOff);
    const float less = (1.0f - rafe_cards::WhipOf(player).speed) * dt;
    if (less > 0.0f && IsGuestPtr(opd) && F32(opd + kOpdSeconds) > less) PutF32(opd + kOpdSeconds, F32(opd + kOpdSeconds) - less);
  }
  if (!is_local) {  // a friend's game moves him; here he only arrives at new places
    std::lock_guard lock(g_shown_mutex);
    Shown& s = ShownLocked(player);
    const float x = F32(player + kPosOff);
    if (dt > 0.0f) s.speed += (std::min(std::fabs(x - s.x) / dt, 200.0f) - s.speed) * std::min(dt * 12.0f, 1.0f);
    s.x = x;
    s.runs_on = s.speed > 45.0f && U32(object + kStateOff) == kStateSwing && U32(object + kSwingKindOff) == kSwingStanding && U32(object + kGroundOff) == 1u;
    return;
  }
  const uint32_t physics = U32(object + kPhysicsOff), state = U32(object + kStateOff);
  if (!IsGuestPtr(physics)) return;
  const bool ground = U32(object + kGroundOff) == 1u;
  const int side = HeldSide(ctx, base, U32(player + kPadOff));
  const float vx = F32(physics + kVx);
  // running = a direction held on the ground and the same speed two steps in a row
  if (state != kStateSwing && ground && side != 0 && std::fabs(vx) > 30.0f && vx == g_last_vx && state < 6u) g_run = std::fabs(vx);
  g_last_vx = vx;
  // The game stands him still for a step or two between the swing and the next running step: he keeps going there too.
  const uint32_t as = state == kStateIdle && g_ran_on ? kStateSwing : state;
  const float speed = RunningSwingSpeed(as, U32(object + kSwingKindOff), ground, U32(object + kFacingLeftOff) == 1u, side, g_run);
  g_ran_on = speed != 0.0f;
  {
    std::lock_guard lock(g_shown_mutex);
    ShownLocked(player).runs_on = g_ran_on;
  }
  const bool pause = U32(player + kFrozenOff) != 0u;  // the short stop of a hit
  if (speed != 0.0f && !pause && dt > 0.0f && dt < 0.25f) Walk(ctx, base, player, speed * dt);
}

void BeforeHitboxes(uint32_t player) {
  if (!player || U32(player + kIdOff) != kCharId || U32(player + kLocalOff) != 1u) return;
  // The box of the last step, moved to where he is now: 1/60 s late, which the cards don't notice.
  const uint32_t object = U32(player + kObjectOff);
  const bool live = g_whip.seen && IsGuestPtr(object) && U32(object + kStateOff) == kStateSwing;
  if (live || g_whip.told) rafe_cards::OnWhip({live, F32(player + kPosOff) + g_whip.x, F32(player + kPosOff + 4u) + g_whip.y});
  g_whip = {.told = live};
  g_lashing.store(IsGuestPtr(object) && U32(object + kStateOff) == kStateSwing ? player : 0u, std::memory_order_relaxed);
}

void OnBox(uint8_t* base, uint32_t shape, uint32_t flags, uint32_t owner, uint32_t from) {
  const uint32_t player = g_lashing.load(std::memory_order_relaxed);
  if (!player || from != kWeaponBox || !damage_meter::TestIsLocalAttack(base, owner) || (flags & kPlayerAttackFlags) != kPlayerAttackFlags || !IsGuestPtr(shape) || U32(shape + 4u) != 1u) return;
  const float x = F32(player + kPosOff), y = F32(player + kPosOff + 4u);
  const float x0 = F32(shape + 8u) - x, y0 = F32(shape + 12u) - y, x1 = F32(shape + 16u) - x, y1 = F32(shape + 20u) - y;
  const float far_x = std::fabs(x0) > std::fabs(x1) ? x0 : x1;
  if (!g_whip.seen || std::fabs(far_x) > std::fabs(g_whip.x)) g_whip = {true, g_whip.told, far_x, 0.5f * (y0 + y1)};
}

void AfterPlayerStep(uint32_t player, uint32_t object, bool is_local, float dt) {
  if (!testbot::Active() || !is_local || U32(player + kIdOff) != kCharId) return;
  const uint32_t physics = U32(object + kPhysicsOff);
  if (!IsGuestPtr(physics)) return;
  REXLOG_INFO("[test] rafe st={} kind={} ground={} left={} x={:.1f} y={:.1f} vx={:.1f} vy={:.1f} run={:.1f} dt={:.4f} anim={}", U32(object + kStateOff),
              U32(object + kSwingKindOff), U32(object + kGroundOff), U32(object + kFacingLeftOff), F32(player + kPosOff),
              F32(player + kPosOff + 4u), F32(physics + kVx), F32(physics + kVy), g_run, dt, U32(player + kAnimOff));
}

uint32_t PoseAnim(uint32_t player, uint32_t anim) {
  if (!player || U32(player + kIdOff) != kCharId || anim >= kAnimWhipRunning || !HasOwnAnims(player)) return anim;
  const uint32_t object = U32(player + kObjectOff);
  if (!IsGuestPtr(object)) return anim;
  const uint32_t state = U32(object + kStateOff);
  const bool ground = U32(object + kGroundOff) == 1u, low = state >= 7u && state <= 10u;
  const auto move = state < kStateSwing ? rafe_cards::MoveOf(player) : rafe_cards::Move{};  // from the swing on (hurt, held...) the game's own
  uint32_t own = 0u, length = 1u;
  bool loops = true;
  switch (move.pose) {
    case rafe_cards::Pose::kRush: own = kAnimRush, length = kRushTicks; break;
    case rafe_cards::Pose::kSlide: own = kAnimRushIce, length = kRushIceTicks; break;
    case rafe_cards::Pose::kCast: own = low ? kAnimCardLow : ground ? kAnimCard : kAnimCardAir, length = kCardTicks, loops = false; break;
    default: break;
  }
  std::lock_guard lock(g_shown_mutex);
  Shown& s = ShownLocked(player);
  if (!own) {
    if (std::exchange(s.pose, false)) *At(player + kAnimStartedOff) = 0;  // the game's animation starts from its top
    return anim == kAnimWhip && s.runs_on ? kAnimWhipRunning : anim;      // tick for tick the same swing
  }
  s.pose = true;
  const uint32_t opd = U32(player + kOpdOff), t = static_cast<uint32_t>(std::max(move.t, 0.0f) * 59.94f);
  // The game goes on by one tick before it draws: past the last one the first picture would come again.
  const uint32_t ticks = loops ? t % length : std::min(t, length - 2u);
  PutU32(opd + kOpdTicks, ticks);
  PutF32(opd + kOpdSeconds, static_cast<float>(ticks) / 59.94f);
  return own;
}

void OnAnim(uint32_t player, uint32_t anim) {
  if (!testbot::Active() || !player || U32(player + kIdOff) != kCharId || U32(player + kLocalOff) != 1u) return;
  const uint32_t object = U32(player + kObjectOff), state = IsGuestPtr(object) ? U32(object + kStateOff) : 0u;
  static uint32_t s_anim = ~0u, s_state = ~0u;
  if (anim == s_anim && state == s_state) return;
  s_anim = anim;
  s_state = state;
  REXLOG_INFO("[test] rafe anim {} logical {} state {}", anim, U32(player + kAnimOff), state);
}

}  // namespace harmony::rafe
