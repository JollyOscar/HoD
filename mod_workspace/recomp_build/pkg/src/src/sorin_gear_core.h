// Sorin Valcrest's gear rules without the engine, so they can be tested offline
// (tools/tests/sorin_gear_core_test.cpp). Items and numbers: mod_workspace/patchers/sorin_gear.py.

#pragma once

#include <cstddef>
#include <cstdint>

namespace harmony::sorin {

constexpr uint32_t kCharId = 12u;

// Global item ids (gid): weapons are 51 + id, armour and accessories 551 + id.
constexpr uint32_t kWeaponGidBase = 51u;
constexpr uint32_t kGuardGidBase = 551u;
constexpr uint32_t kGuardGidEnd = 1551u;
constexpr uint32_t kFirstWeaponId = 165u;  // 165..174
constexpr uint32_t kWeaponCount = 10u;
constexpr uint32_t kBareKnucklesId = 121u;  // what an empty hand holds: "Unequip" equips it

// Can Sorin use this item? game_check(char_id) is the game's own mask test for the item.
//  * weapons: only his own, and Bare Knuckles for an empty hand (vanilla's Badelaire happens to carry a 12th character's bit);
//  * armour and accessories: his own, plus what both Alucard (2) and Jonathan (3) can wear;
//  * everything else: the game's answer for id 12 (consumables and gold yes, skills no).
template <typename GameCheck>
bool CanUse(uint32_t gid, GameCheck&& game_check) {
  if (gid >= kWeaponGidBase && gid < kGuardGidBase) {
    if (gid == kWeaponGidBase + kBareKnucklesId) return true;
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

inline constexpr DrawTraits kDrawTraits[kWeaponCount] = {
    {100, 100, 100, 1},  // 165 Threadbare Edge
    {95, 85, 100, 2},    // 166 Ashen Reed: light and quick
    {120, 125, 100, 2},  // 167 Widow's Hour: slow, heavy
    {100, 90, 105, 2},   // 168 Cold Courtesy: even
    {105, 105, 125, 2},  // 169 Last Argument: long
    {105, 95, 115, 2},   // 170 Valcrest Unbowed
    {105, 85, 110, 2},   // 171 Cold Courtesy +1
    {110, 100, 130, 2},  // 172 Last Argument +1
    {108, 90, 120, 2},   // 173 Valcrest Unbowed +1
    {110, 85, 125, 3},   // 174 Valcrest Unbowed +2
};

// Traits by weapon id; anything that is not one of his swords counts as the starting sword.
inline constexpr const DrawTraits& TraitsForWeapon(uint32_t weapon_id) {
  return (weapon_id >= kFirstWeaponId && weapon_id < kFirstWeaponId + kWeaponCount)
             ? kDrawTraits[weapon_id - kFirstWeaponId]
             : kDrawTraits[0];
}

}  // namespace harmony::sorin
