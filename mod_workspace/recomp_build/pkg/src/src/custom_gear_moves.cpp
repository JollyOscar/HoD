// Custom +1/+2 weapons (ids 145..164) attack exactly like the vanilla weapon they are made from.
//
// The game does not keep a weapon's special attack in its record: the character modules and the shot
// code compare the weapon's id. Nebula (72) homes, RPG (68) fires a rocket, Mjollnjr, Gungner,
// Heaven's Sword (120) and Valmanway (17/139) have their own slashes, knuckles (136) their own pose,
// and Shanoa's Lapiste/Pneuma/Custos (133/134/137/138) have no attack at all besides that. A new id
// matches none of these, so the custom ones lost the special attack or did nothing.
//
// sub_8246C4B0(r3 owner list, r4 flag, r5 weapon id, r6 kind, r7) creates the object for the weapon in
// a hand. Everything about the attack (sprite path, preloaded shots, the id the character module gets)
// reads the id from that object, so it is created with the base weapon's id. What the player wears
// stays the custom item: stats, menus and the damage of a normal swing use the equipped item.
//
// Shots ask for their damage by the id they were made with (sub_82533878 -> sub_824519C8), which is
// now the base weapon's: the hook on those turns it back into the weapon really held.
//
// Both players need the fix to see each other's special attacks. Each client works out its own hits.

#include "generated/default/harmonyrecomp_init.h"

#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "crush_scale.h"
#include "custom_gear_core.h"
#include "custom_skills.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8246C4B0);
extern "C" REX_FUNC(__imp__sub_824519C8);
extern "C" REX_FUNC(__imp__sub_82533878);

namespace {

constexpr uint32_t kFirstWeaponGid = 51u;    // global item id of weapon 0
constexpr uint32_t kLastWeaponGid = 550u;    // armour starts at 551
constexpr uint32_t kPlayerGearOff = 2504u;   // player -> {gid hand 0, gid hand 1, ...}
constexpr uint32_t kPlayerHandOff = 2476u;   // hand of the attack going on (0, 1; 6 = none)
constexpr uint32_t kShotFromWeapon = 10u;    // sub_82533878 category
constexpr uint32_t kNoWeapon = 0xFFFFFFFFu;

uint32_t HandWeapon(uint8_t* base, uint32_t gear, uint32_t hand) {
  const uint32_t gid = REX_LOAD_U32(gear + hand * 4u);
  return gid >= kFirstWeaponGid && gid <= kLastWeaponGid ? gid - kFirstWeaponGid : kNoWeapon;
}

uint32_t Held(uint8_t* base, uint32_t player, uint32_t id, bool use_hand) {
  if (player == 0u || id >= harmony::custom_gear::kFirstWeapon) return id;
  const uint32_t gear = REX_LOAD_U32(player + kPlayerGearOff);
  if (gear == 0u) return id;
  const uint32_t hand = REX_LOAD_U32(player + kPlayerHandOff);
  return harmony::custom_gear::HeldFor(id, HandWeapon(base, gear, 0u), HandWeapon(base, gear, 1u),
                                       use_hand && hand < 2u ? static_cast<int>(hand) : -1);
}

}  // namespace

REX_HOOK_RAW(sub_8246C4B0) {
  const uint32_t id = ctx.r5.u32;
  const uint32_t base_id = harmony::custom_gear::BaseOf(id);
  if (base_id != id) {
    ctx.r5.u64 = base_id;
    if (harmony::testbot::Active()) {
      REXLOG_INFO("[test] custom weapon {} attacks as weapon {}", id, base_id);
    }
  }
  __imp__sub_8246C4B0(ctx, base);
}

// sub_824519C8(r3 player, r4 weapon id) -> f1 attack. A normal swing passes the equipped id, so when
// the other hand holds the vanilla weapon itself the id is left alone here.
REX_HOOK_RAW(sub_824519C8) {
  ctx.r4.u64 = Held(base, ctx.r3.u32, ctx.r4.u32, false);
  __imp__sub_824519C8(ctx, base);
}

// sub_82533878(r3 category, r4 id, r5 owner handle, r6) -> f1 power of a shot or skill. Also the hook
// for the power of dual crushes (category 9, crush_scale.cpp) and of +1 / +2 subweapons and spells
// (custom_skills.cpp): a function can only be hooked once.
REX_HOOK_RAW(sub_82533878) {
  const uint32_t category = ctx.r3.u32, owner_handle = ctx.r5.u32;
  if (category == kShotFromWeapon) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = saved.r5.u32;
    sub_8245CD58(ctx, base);  // owner handle -> player
    const uint32_t player = ctx.r3.u32;
    ctx = saved;
    ctx.r4.u64 = Held(base, player, ctx.r4.u32, true);
  }
  harmony::custom_skills::BeforeSkillPower(ctx, base);
  __imp__sub_82533878(ctx, base);
  harmony::custom_skills::AfterSkillPower();
  harmony::crush_scale::OnSkillPower(ctx, base, category, owner_handle);
}
