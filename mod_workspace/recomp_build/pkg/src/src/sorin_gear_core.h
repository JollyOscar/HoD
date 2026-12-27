// Sorin Valcrest's gear rules without the engine, so they can be tested offline
// (tools/tests/sorin_gear_core_test.cpp). Items and numbers: mod_workspace/patchers/sorin_gear.py.

#pragma once

#include <cstddef>
#include <cstdint>

#include "yamato_id.h"

namespace harmony::sorin {

constexpr uint32_t kCharId = 12u;

// Global item ids (gid): weapons are 51 + id, armour and accessories 551 + id.
constexpr uint32_t kWeaponGidBase = 51u;
constexpr uint32_t kGuardGidBase = 551u;
constexpr uint32_t kGuardGidEnd = 1551u;
constexpr uint32_t kFirstWeaponId = 165u;  // 165..194
constexpr uint32_t kWeaponCount = 30u;
constexpr uint32_t kSwordLooks = 17u;  // pictures and traits; at most 64: sorin_moves sends the look in 6 bits
constexpr uint32_t kUniqueLook = 10u, kUniques = 5u;  // 175..179, then their +1 (180..184) and +2 (185..189)
constexpr uint32_t kFirstBluntId = 190u;  // 190 a wooden sword, 191..194 iron without an edge
constexpr uint32_t kIronLook = 15u;
constexpr uint32_t kYamatoLook = 16u;  // the one weapon outside his ids that is drawn as his own
constexpr uint32_t kBareKnucklesId = 121u;  // what an empty hand holds: "Unequip" equips it

// Existing weapons he can hold too: the one-handed swords and katanas of Soma and Alucard (weapon
// class 4 or 8 with the one-handed flag) and, for enemies that shrug off a blade, their maces (class
// 11). The rule is is_borrowed_sword in patchers/sorin_gear.py; verify_mod checks
// this list against it. Inclusive id ranges. Left out: Valmanway, Vorpal Blade and Tyrfing with
// their upgrades (no one-handed flag, their attack is not a sword swing).
struct IdRange {
  uint32_t first, last;
};
inline constexpr IdRange kBorrowedSwords[] = {
    {6, 14}, {16, 16}, {18, 33}, {35, 49}, {60, 65}, {135, 135}, {141, 142}, {147, 147}, {149, 149}, {161, 163},
};

// What a held weapon of these classes does with the attack button.
constexpr uint32_t kClassSword = 4u, kClassKatana = 8u, kClassMace = 11u;

inline constexpr bool IsOwnSword(uint32_t weapon_id) {
  return (weapon_id >= kFirstWeaponId && weapon_id < kFirstWeaponId + kWeaponCount) || weapon_id == kYamatoWeaponId;
}

// Which of the looks (picture, colours, traits) one of his own swords has: the +1 and +2 of the
// legendary blades share their blade's.
inline constexpr uint32_t OwnLook(uint32_t weapon_id) {
  if (weapon_id == kYamatoWeaponId) return kYamatoLook;
  if (weapon_id >= kFirstBluntId) return weapon_id == kFirstBluntId ? 0u : kIronLook;
  const uint32_t n = weapon_id - kFirstWeaponId;
  return n < kUniqueLook + kUniques ? n : kUniqueLook + (n - kUniqueLook) % kUniques;
}

inline constexpr bool IsBorrowedSword(uint32_t weapon_id) {
  for (const IdRange& r : kBorrowedSwords) {
    if (weapon_id >= r.first && weapon_id <= r.last) return true;
  }
  return false;
}

// The picture an existing weapon has in his hands: one of his own swords (0..15), by the element bits
// of the weapon record (u32 at +8) and, for the famous ones, by id. Only the look: attack, element
// and stats stay the weapon's own.
inline constexpr uint32_t BorrowedLook(uint32_t weapon_id, uint32_t elements) {
  switch (weapon_id) {
    case 6: case 142: case 162: return 4u;  // Muramasa: blood red
    case 10: return 6u;                     // Masamune: clear blue
    case 16: case 135: case 163: return 9u; // Alucard Sword: gold
    default: break;
  }
  if (elements & 0x08u) return 7u;                       // fire
  if (elements & 0x10u) return 10u;                      // ice: Murasame
  if (elements & 0x20u) return 13u;                      // lightning: Kusanagi
  if (elements & 0x40u) return 11u;                      // holy: Onimaru
  if (elements & (0x80u | 0x200u | 0x400u | 0x800u)) return 2u;  // dark, curse, poison, stone
  if (elements & 0x02u) return kIronLook;                // blunt
  return (weapon_id >= 6u && weapon_id <= 14u) || weapon_id == 141u || weapon_id == 161u ? 1u : 0u;  // plain steel: katana, sword
}

// The picture file (graphic byte) for that look. Plain steel has a clean blade of its own: his Threadbare Edge is chipped.
inline constexpr uint32_t BorrowedPicture(uint32_t look) { return look == 0u ? 0xD1u : 0xB0u + look; }

// Can Sorin use this item? game_check(char_id) is the game's own mask test for the item.
//  * weapons: his own (the Yamato has his bit too), the existing swords above, and Bare Knuckles for an empty hand;
//  * armour and accessories: his own, plus what both Alucard (2) and Jonathan (3) can wear;
//  * everything else: the game's answer for id 12 (consumables and gold yes, skills no).
template <typename GameCheck>
bool CanUse(uint32_t gid, GameCheck&& game_check) {
  if (gid >= kWeaponGidBase && gid < kGuardGidBase) {
    if (gid == kWeaponGidBase + kBareKnucklesId) return true;
    if (IsBorrowedSword(gid - kWeaponGidBase)) return true;
    return gid >= kWeaponGidBase + kFirstWeaponId && game_check(kCharId);
  }
  if (gid >= kGuardGidBase && gid < kGuardGidEnd) {
    return game_check(kCharId) || (game_check(2u) && game_check(3u));
  }
  return game_check(kCharId);
}

// How each sword changes his quickdraw, for the skills code. Percentages are relative to the
// starting sword. Attack power itself comes from the weapon record, not from here.
struct DrawTraits {
  int power_pct;   // damage of the draw
  int charge_pct;  // time until the timed release (lower = sooner)
  int reach_pct;   // length of the cut
  int perfect_mp;  // MP returned by a perfectly timed release
};

inline constexpr DrawTraits kDrawTraits[kSwordLooks] = {
    {100, 100, 100, 6},  // 165 Threadbare Edge
    {95, 85, 100, 8},    // 166 Ashen Reed: light and quick
    {120, 125, 100, 8},  // 167 Widow's Hour: slow, heavy
    {100, 90, 105, 8},   // 168 Cold Courtesy: even
    {105, 105, 125, 8},  // 169 Last Argument: long
    {100, 95, 115, 8},   // 170 Valcrest Unbowed
    {105, 85, 110, 8},   // 171 Cold Courtesy +1
    {110, 100, 130, 8},  // 172 Last Argument +1
    {96, 95, 120, 8},    // 173 Valcrest Unbowed +1
    {94, 95, 125, 8},    // 174 Valcrest Unbowed +2
    {95, 85, 105, 10},    // 175 Murasame: quick, gives MP back
    {110, 105, 105, 8},  // 176 Onimaru
    {122, 120, 110, 8},  // 177 Dojigiri: the heaviest cut
    {100, 90, 115, 10},   // 178 Kusanagi
    {105, 105, 135, 10},  // 179 Starless Meridian: the longest reach
    {118, 115, 100, 8},  // 191 the iron ones: heavy, no extra reach
    {62, 95, 125, 8},    // 240 Yamato: long; its own attack is far above his swords, so the draw adds less
};

// Swords borrowed from Soma and Alucard: their draw is weaker, or their +1 / +2 would beat everything of his own.
inline constexpr DrawTraits kBorrowedTraits = {76, 105, 100, 6};

// Traits by weapon id. No weapon known (yet) counts as the starting sword.
inline constexpr const DrawTraits& TraitsForWeapon(uint32_t weapon_id) {
  return IsOwnSword(weapon_id)
             ? kDrawTraits[OwnLook(weapon_id)]
             : IsBorrowedSword(weapon_id) ? kBorrowedTraits : kDrawTraits[0];
}

// His Y hand: the equipment menu skips it (Y_HAND_SLOT in patchers/sorin_gear.py), because Y is his distant cut. A sword left there by an
// older save or loadout would still add its stats with no way to take it off, so it comes off by itself. True = there was one; it stays
// owned. Bare hands are what the game itself may write into an empty hand.
constexpr uint32_t kYHandSlot = 1u;
template <typename Get, typename Set>
constexpr bool EmptyYHand(Get get, Set set) {
  const uint32_t gid = get(kYHandSlot);
  if (gid == 0u || gid == kWeaponGidBase + kBareKnucklesId) return false;
  set(kYHandSlot, 0u);
  return true;
}

}  // namespace harmony::sorin
