// Sorin Valcrest (character 12): which items he can use.
//
// sub_823C98B0(r3 gid, r4 char id) -> 1 / 0 is the game's only "can this character use it" test.
// Chest rolls, enemy drops, the equipment menus and equipping all call it. It tests bit (id - 1)
// of the item's character mask, and vanilla items have no bit for a 12th character, so without
// this hook he could wear nothing but his own gear. The item tables stay as they are: the rule
// lives in sorin_gear_core.h (same rule as sorin_can_use() in patchers/sorin_gear.py, which the
// data build and verify_mod use to work out his drops). Every other character id goes straight
// to the game's code.
//
// Existing swords (IsBorrowedSword) have no picture in his slot of the weapon record, and the
// one-handed swords swing with Soma's sword attack, which Sorin has no picture for. So:
//  * sub_8246E108 (r3 held weapon) loads the pictures its record lists for the holder: before it
//    runs, his unused slot of the record in memory gets one of his own swords' files. Nobody else
//    reads that slot;
//  * sub_8246C3E8 (r3 held weapon) reports the weapon's class: in his hands a sword or a mace is a
//    katana, so he uses the same swing, timing and attack boxes with all of them.

#include "generated/default/harmonyrecomp_init.h"

#include <rex/hook.h>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "guest_mem.h"
#include "notice.h"
#include "rafe.h"
#include "rafe_core.h"
#include "sorin_gear_core.h"
#include "sorin_slot.h"

extern "C" REX_FUNC(__imp__sub_823C98B0);
extern "C" REX_FUNC(__imp__sub_8246C3E8);
extern "C" REX_FUNC(__imp__sub_8246E108);
extern "C" REX_FUNC(sub_8246D8E8);

namespace {
using namespace harmony::sorin;

constexpr uint32_t kSaveGear = 0x82933588u + 4160u + (kCharId - 1u) * 60u;  // SaveManager: his 15 equipped items
constexpr uint32_t kObjectTablePtr = 0x8291D9F0u;  // -> +172: 16-byte entries {handle, object}
constexpr uint32_t kWeaponTablePtr = 0x8291D970u;  // -> +4 record data, +12 table list
constexpr uint32_t kWeaponRecordSize = 150u;
constexpr uint32_t kRecordElements = 8u;
constexpr uint32_t kRecordGraphics = 80u + 4u * (kCharId - 1u);
constexpr uint32_t kPlayerDllOff = 2340u, kPlayerGearOff = 2504u;  // the second: -> the ids of what the player wears
constexpr uint32_t kGetCharIdSlot = 576u;

bool Ok(uint32_t p) { return harmony::guest::IsGuestPtr(p); }
using harmony::guest::raw::At;   // unchecked, after Ok()
using harmony::guest::raw::U32;

// The player's own answer (the call the game makes for the same question): it is there before the
// id field of the player is filled in.
uint32_t HolderId(PPCContext& ctx, uint8_t* base, uint32_t handle, uint32_t* holder = nullptr) {
  const uint32_t table = U32(kObjectTablePtr);
  const uint32_t list = Ok(table) ? U32(table + 172u) : 0u;
  if (!Ok(list)) return 0u;
  const uint32_t entry = list + ((handle & 0xFFFFu) << 4);
  if (U32(entry) != handle) return 0u;
  const uint32_t player = U32(entry + 4u);
  if (holder) *holder = player;
  const uint32_t dll = Ok(player) ? U32(player + kPlayerDllOff) : 0u;
  const uint32_t vt = Ok(dll) ? U32(dll) : 0u;
  const uint32_t fn = Ok(vt) ? U32(vt + kGetCharIdSlot) : 0u;
  if (!Ok(fn)) return 0u;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const uint32_t id = ctx.r3.u32;
  ctx = saved;
  return id;
}
bool HeldBySorin(PPCContext& ctx, uint8_t* base, uint32_t handle) { return HolderId(ctx, base, handle) == kCharId; }

// The record of a weapon in the game's memory, or 0.
uint32_t WeaponRecord(PPCContext& ctx, uint8_t* base, uint32_t id) {
  const uint32_t table = U32(kWeaponTablePtr);
  const uint32_t data = Ok(table) ? U32(table + 4u) : 0u;
  if (!Ok(data)) return 0u;
  const PPCContext saved = ctx;
  ctx.r3.u64 = data;
  ctx.r4.u64 = table + 12u;
  ctx.r5.u64 = id;
  ctx.r6.u64 = kWeaponRecordSize;
  sub_8246D8E8(ctx, base);
  const uint32_t rec = ctx.r3.u32;
  ctx = saved;
  return Ok(rec) ? rec : 0u;
}
}  // namespace

bool harmony::sorin_slot::IsSorinHandle(PPCContext& ctx, uint8_t* base, uint32_t handle) {
  return HeldBySorin(ctx, base, handle);
}

void harmony::sorin_slot::OnMainLoopTick(uint8_t* base) {
  // Every frame and not once at the start: the game reads the save late, and again when another profile is picked.
  const auto at = [](uint32_t slot) { return kSaveGear + slot * 4u; };
  const bool emptied = EmptyYHand([&](uint32_t slot) { return REX_LOAD_U32(at(slot)); },
                                  [&](uint32_t slot, uint32_t gid) { REX_STORE_U32(at(slot), gid); });
  if (!emptied) return;
  REXLOG_INFO("[mod] Sorin's Y hand is empty now: the sword in it is back among his items");
  harmony::notice::Post("Sorin no longer holds a sword in his Y hand. You still own it.", 8.0);
}

REX_HOOK_RAW(sub_8246C3E8) {
  const uint32_t weapon = ctx.r3.u32;
  __imp__sub_8246C3E8(ctx, base);
  if ((ctx.r3.u32 != kClassSword && ctx.r3.u32 != kClassMace) || !IsBorrowedSword(U32(weapon + 136u))) return;
  if (HeldBySorin(ctx, base, U32(weapon + 44u))) ctx.r3.u64 = kClassKatana;
}

REX_HOOK_RAW(sub_8246E108) {
  const uint32_t id = U32(ctx.r3.u32 + 388u);
  uint32_t player = 0;
  const uint32_t holder = HolderId(ctx, base, U32(ctx.r3.u32 + 392u), &player);
  if (holder == harmony::rafe::kCharId) {
    // The object of each of his whips says it is the one they are made from (custom_gear_moves.cpp): the picture is that of the whip he wears.
    const uint32_t gear = U32(player + kPlayerGearOff), gid = Ok(gear) ? U32(gear) : 0u;
    harmony::rafe::SetWeaponPicture(WeaponRecord(ctx, base, id), harmony::rafe::ShownWhip(id, gid));
  }
  if (holder == kCharId && IsBorrowedSword(id)) {
    if (const uint32_t rec = WeaponRecord(ctx, base, id)) {
      const uint32_t look = BorrowedLook(id, U32(rec + kRecordElements));
      // vanilla records hold 0 here (= the plain sword wp00, four times), not "none"
      const uint32_t picture = 0xFFFFFF00u | BorrowedPicture(look);  // four pictures of one byte each, FF = none
      if (U32(rec + kRecordGraphics) != picture) {
        rex::memory::store_and_swap<uint32_t>(At(rec + kRecordGraphics), picture);
        REXLOG_INFO("[mod] Sorin holds weapon {}: drawn as his sword {}", id, look);
      }
    }
  }
  __imp__sub_8246E108(ctx, base);
}

REX_HOOK_RAW(sub_823C98B0) {
  const uint32_t char_id = ctx.r4.u32, gid = ctx.r3.u32;
  if (char_id != harmony::sorin::kCharId && char_id != harmony::rafe::kCharId) {
    __imp__sub_823C98B0(ctx, base);
    return;
  }
  const auto game_check = [&](uint32_t id) {
    ctx.r3.u64 = gid;
    ctx.r4.u64 = id;
    __imp__sub_823C98B0(ctx, base);
    return ctx.r3.u32 != 0u;
  };
  const bool ok = char_id == harmony::rafe::kCharId ? harmony::rafe::CanUse(gid, game_check) : harmony::sorin::CanUse(gid, game_check);
  ctx.r3.u64 = ok ? 1u : 0u;
}
