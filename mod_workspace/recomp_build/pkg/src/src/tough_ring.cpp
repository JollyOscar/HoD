// Tough Ring +1 (guard 324): the player is stunned for a shorter time after a hit.
//
// Every character module works out the stun from the total of armour effect 23: 0.2 s x (1 + 0.01 x total). The
// game's own Tough Ring has +30, so it makes the stun longer. sub_8245E2B0 (adds one worn armour piece to the stat
// totals) leaves out an effect 23 value below 0, so it is added here (tough_ring_core.h).
// Each client works out its own player's stun.

#include "generated/default/harmonyrecomp_init.h"

#include <rex/hook.h>

#include "tough_ring_core.h"

extern "C" REX_FUNC(__imp__sub_8245E2B0);

namespace {

constexpr uint32_t kGuardTable = 0x8291D984u;  // -> armour table
constexpr uint32_t kGuardRecordSize = 78u;
constexpr uint32_t kRecordEffect = 14u, kRecordEffectValue = 44u;
constexpr uint32_t kEffectStun = 23u;
constexpr uint32_t kTotalStun = 232u;  // stat totals -> effect 23

}  // namespace

// r3 armour id, r5 stat totals
REX_HOOK_RAW(sub_8245E2B0) {
  const uint32_t id = ctx.r3.u32, totals = ctx.r5.u32;
  __imp__sub_8245E2B0(ctx, base);
  const uint32_t table = REX_LOAD_U32(kGuardTable);
  if (totals == 0u || table == 0u || REX_LOAD_U32(table + 4u) == 0u) return;
  ctx.r3.u64 = REX_LOAD_U32(table + 4u);
  ctx.r4.u64 = table + 12u;
  ctx.r5.u64 = id;
  ctx.r6.u64 = kGuardRecordSize;
  sub_8246D8E8(ctx, base);  // the game's record lookup
  const uint32_t record = ctx.r3.u32;
  if (record == 0u || REX_LOAD_U16(record + kRecordEffect) != kEffectStun) return;
  const int value = static_cast<int16_t>(REX_LOAD_U16(record + kRecordEffectValue));
  if (value >= 0) return;
  PPCRegister total;
  total.u32 = REX_LOAD_U32(totals + kTotalStun);
  total.f32 = harmony::tough_ring::WithPiece(total.f32, value);
  REX_STORE_U32(totals + kTotalStun, total.u32);
}
