// Sorin Valcrest (character 12): which items he can use.
//
// sub_823C98B0(r3 gid, r4 char id) -> 1 / 0 is the game's only "can this character use it" test.
// Chest rolls, enemy drops, the equipment menus and equipping all call it. It tests bit (id - 1)
// of the item's character mask, and vanilla items have no bit for a 12th character, so without
// this hook he could wear nothing but his own gear. The item tables stay as they are: the rule
// lives in sorin_gear_core.h (same rule as sorin_can_use() in patchers/sorin_gear.py, which the
// data build and verify_mod use to work out his drops). Every other character id goes straight
// to the game's code.

#include "generated/default/harmonyrecomp_init.h"

#include <rex/hook.h>

#include "sorin_gear_core.h"

extern "C" REX_FUNC(__imp__sub_823C98B0);

REX_HOOK_RAW(sub_823C98B0) {
  if (ctx.r4.u32 != harmony::sorin::kCharId) {
    __imp__sub_823C98B0(ctx, base);
    return;
  }
  const uint32_t gid = ctx.r3.u32;
  const bool ok = harmony::sorin::CanUse(gid, [&](uint32_t char_id) {
    ctx.r3.u64 = gid;
    ctx.r4.u64 = char_id;
    __imp__sub_823C98B0(ctx, base);
    return ctx.r3.u32 != 0u;
  });
  ctx.r3.u64 = ok ? 1u : 0u;
}
