// Rafe Harrow, the mod's own whip hunter (character 13): numbers and rules, no game needed.
#pragma once

#include <cmath>
#include <cstdint>

namespace harmony::rafe {

inline constexpr uint32_t kCharId = 13u;
inline constexpr uint32_t kBaseCharId = 3u;  // Jonathan: his code module, his whips' pictures

// Global item ids: weapons from 51, armour and accessories from 551, subweapons from 1551.
inline constexpr uint32_t kWeaponGids = 51u, kGuardGids = 551u, kSubweaponGids = 1551u, kSubweaponEnd = 1651u;
inline constexpr bool IsSubweapon(uint32_t gid) { return gid >= kSubweaponGids && gid < kSubweaponEnd; }
// The slot he wears his subweapon in: the one the game throws with Up + B. His cards leave it alone, they are in no slot.
inline constexpr uint32_t kSubweaponSlot = 9u;
inline constexpr uint32_t kBaseWhip = kWeaponGids + 123u;       // the Vampire Killer, which his whips are made from
inline constexpr uint32_t kBareKnuckles = kWeaponGids + 121u;   // what the game puts into an empty hand

// The picture of a weapon in his hand (the last of the four picture bytes of its record), 0 = its own. Same as "gfx" in rafe_gear.py.
inline constexpr uint32_t WhipPicture(uint32_t weapon_id) {
  constexpr uint32_t kSteel = 0xD2u, kBlue = 0xD5u, kGold = 0xD6u;
  if (weapon_id == kBaseWhip - kWeaponGids || weapon_id == 225u) return kSteel;
  return weapon_id == 226u ? kBlue : weapon_id >= 227u && weapon_id <= 229u ? kGold : 0u;
}

// Whose picture a weapon object of his shows. `object_id` is the base whip's for all his whips, `worn_gid` the item in his first hand.
inline constexpr uint32_t ShownWhip(uint32_t object_id, uint32_t worn_gid) {
  const uint32_t worn = worn_gid >= kWeaponGids && worn_gid < kGuardGids ? worn_gid - kWeaponGids : 0u;
  return object_id == kBaseWhip - kWeaponGids && worn >= 225u && worn <= 229u ? worn : object_id;
}

// His own animations (tools/rafe_art/poses.py), after the 83 of his base character, and their lengths in ticks of 1/60 s.
inline constexpr uint32_t kAnimCount = 99u;
inline constexpr uint32_t kAnimWhip = 34u, kAnimWhipRunning = 83u, kAnimCard = 84u, kAnimCardLow = 85u, kAnimCardAir = 86u, kAnimRush = 87u, kAnimRushIce = 88u;
inline constexpr uint32_t kCardTicks = 18u, kRushTicks = 28u, kRushIceTicks = 34u;

// Which items he can use, the same rule as rafe_can_use() in patchers/rafe_gear.py. game_check(char id) is the game's own mask test.
// Whips: his own and the one they are made from. Armour: his own and everything Jonathan can wear. Subweapons: Jonathan's, as every
// whip user's. The rest is the game's answer for a character no table names: consumables yes, everybody's other skills no.
template <typename GameCheck>
bool CanUse(uint32_t gid, GameCheck&& game_check) {
  if (gid >= kWeaponGids && gid < kGuardGids) return gid == kBaseWhip || game_check(kCharId);
  if (gid >= kGuardGids && gid < kSubweaponGids) return game_check(kCharId) || game_check(kBaseCharId);
  if (IsSubweapon(gid)) return game_check(kBaseCharId);
  return game_check(kCharId);
}

// Taking his whip off leaves bare hands, and the code he runs on has no attack with those.
inline constexpr bool NeedsWhip(uint32_t weapon_gid) { return weapon_gid == kBareKnuckles; }

// States of the character object (+572) and kinds of a swing (+308) in Jonathan's module.
inline constexpr uint32_t kStateIdle = 1u, kStateSwing = 23u;
inline constexpr uint32_t kSwingStanding = 0u;

// The whip doesn't stop him: while the swing he does on his feet is out, he keeps going at his running
// speed for as long as the direction he faces is held. Returns the speed to give him, 0 = leave him alone.
inline float RunningSwingSpeed(uint32_t state, uint32_t kind, bool on_ground, bool faces_left, int held, float run) {
  if (state != kStateSwing || kind != kSwingStanding || !on_ground || held == 0) return 0.0f;
  if ((held < 0) != faces_left) return 0.0f;  // the other way: he stands and whips
  return held < 0 ? -std::fabs(run) : std::fabs(run);
}

}  // namespace harmony::rafe
