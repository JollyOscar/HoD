// Rafe Harrow, the mod's own whip hunter, character 13. He gets into the roster the way Sorin does (see
// sorin_slot.cpp): a record in player_default.def and an empty dllRafe.dll (patchers/rafe.py), and the
// loader is given Jonathan's module for it. His object gets a copy of the module's method table in which
// "which character am I" (+576) answers 13.
//
// The whip while running: the module's swing (state 23) sets his speed to 0 when it starts and never
// touches it again, so giving him his running speed back every step is enough. The game's own physics
// then moves him, with its walls and ledges, and the whip's picture and hit boxes go with him.

#include "generated/default/harmonyrecomp_init.h"

#include "guest_mem.h"
#include "rafe.h"
#include "rafe_core.h"
#include "testbot.h"

#include <cmath>
#include <cstring>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_826565F0);
extern "C" REX_FUNC(__imp__sub_824451B0);
extern "C" REX_FUNC(sub_82445318);

namespace {
using harmony::guest::IsGuestPtr;
using namespace harmony::guest::raw;

constexpr char kModule[] = "dllRafe.dll";
constexpr char kBaseModule[] = "dllJonathan.dll";  // longer than kModule: needs a string of its own
constexpr size_t kMaxPath = 256;
constexpr uint32_t kVtableHead = 16u, kVtableBytes = 2048u, kVtableGetId = 576u;
constexpr uint32_t kIdOff = 2328u, kObjectOff = 2340u, kPadOff = 2356u, kPosOff = 2260u;
constexpr uint32_t kPhysicsOff = 88u, kSwingKindOff = 308u, kGroundOff = 556u, kStateOff = 572u, kFacingLeftOff = 592u;
constexpr uint32_t kVx = 336u, kVy = 340u;
constexpr uint32_t kGraphics = 80u;  // weapon record: 4 bytes of picture numbers per character
constexpr uint32_t kDpadLeft = 3u, kDpadRight = 4u;

uint32_t g_path = 0, g_vtable = 0, g_id_thunk = 0;
float g_run = 0.0f, g_last_vx = 0.0f;  // his running speed, as the game last ran him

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
  PutU32(object, g_vtable + kVtableHead);
  PutU32(player + kIdOff, kCharId);
  REXLOG_INFO("[rafe] character object {:08X}: method table {:08X} -> {:08X}, ID {}", object, from,
              g_vtable + kVtableHead, kCharId);
}

void BorrowWeaponPicture(uint32_t record) {
  if (!IsGuestPtr(record)) return;
  const uint32_t his = record + kGraphics + 4u * (kCharId - 1u), theirs = record + kGraphics + 4u * (kBaseCharId - 1u);
  if (U32(his) != U32(theirs)) PutU32(his, U32(theirs));
}

void BeforePlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t object, bool is_local) {
  if (!is_local || U32(player + kIdOff) != kCharId) return;
  const uint32_t physics = U32(object + kPhysicsOff), state = U32(object + kStateOff);
  if (!IsGuestPtr(physics)) return;
  const bool ground = U32(object + kGroundOff) == 1u;
  const int side = HeldSide(ctx, base, U32(player + kPadOff));
  const float vx = F32(physics + kVx);
  // running = a direction held on the ground and the same speed two steps in a row
  if (state != kStateSwing && ground && side != 0 && std::fabs(vx) > 30.0f && vx == g_last_vx && state < 6u) g_run = std::fabs(vx);
  g_last_vx = vx;
  const float want = RunningSwingSpeed(state, U32(object + kSwingKindOff), ground, U32(object + kFacingLeftOff) == 1u, side, g_run);
  if (want != 0.0f) PutF32(physics + kVx, want);
}

void AfterPlayerStep(uint32_t player, uint32_t object, bool is_local, float dt) {
  if (!testbot::Active() || !is_local || U32(player + kIdOff) != kCharId) return;
  const uint32_t physics = U32(object + kPhysicsOff);
  if (!IsGuestPtr(physics)) return;
  REXLOG_INFO("[test] rafe st={} kind={} ground={} left={} x={:.1f} y={:.1f} vx={:.1f} vy={:.1f} run={:.1f} dt={:.4f}", U32(object + kStateOff),
              U32(object + kSwingKindOff), U32(object + kGroundOff), U32(object + kFacingLeftOff), F32(player + kPosOff),
              F32(player + kPosOff + 4u), F32(physics + kVx), F32(physics + kVy), g_run, dt);
}

}  // namespace harmony::rafe
