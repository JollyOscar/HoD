// Rafe Harrow, the mod's own whip hunter (character 13): numbers and rules, no game needed.
#pragma once

#include <cmath>
#include <cstdint>

namespace harmony::rafe {

inline constexpr uint32_t kCharId = 13u;
inline constexpr uint32_t kBaseCharId = 3u;  // Jonathan: his code module, his whips' pictures

// Global item ids: weapons from 51, armour and accessories from 551, subweapons from 1551; 1701 + 551 .. = see mod_extras.cpp.
inline constexpr uint32_t kWeaponGids = 51u, kGuardGids = 551u, kSubweaponGids = 1551u;
inline constexpr uint32_t kBaseWhip = kWeaponGids + 123u;       // the Vampire Killer, which his whips are made from
inline constexpr uint32_t kBareKnuckles = kWeaponGids + 121u;   // what the game puts into an empty hand

// Which items he can use, the same rule as rafe_can_use() in patchers/rafe_gear.py. game_check(char id) is the game's own mask test.
// Whips: his own and the one they are made from. Armour: his own and everything Jonathan can wear. Consumables: as everybody. No
// subweapon and no martial art: his skills are his cards.
template <typename GameCheck>
bool CanUse(uint32_t gid, bool consumable, GameCheck&& game_check) {
  if (gid >= kWeaponGids && gid < kGuardGids) return gid == kBaseWhip || game_check(kCharId);
  if (gid >= kGuardGids && gid < kSubweaponGids) return game_check(kCharId) || game_check(kBaseCharId);
  return consumable && game_check(kBaseCharId);
}

// Taking his whip off leaves bare hands, and the code he runs on has no attack with those.
inline constexpr bool NeedsWhip(uint32_t weapon_gid) { return weapon_gid == kBareKnuckles; }

// States of the character object (+572) and kinds of a swing (+308) in Jonathan's module.
inline constexpr uint32_t kStateSwing = 23u;
inline constexpr uint32_t kSwingStanding = 0u;

// The whip doesn't stop him: while the swing he does on his feet is out, he keeps going at his running
// speed for as long as the direction he faces is held. Returns the speed to give him, 0 = leave him alone.
inline float RunningSwingSpeed(uint32_t state, uint32_t kind, bool on_ground, bool faces_left, int held, float run) {
  if (state != kStateSwing || kind != kSwingStanding || !on_ground || held == 0) return 0.0f;
  if ((held < 0) != faces_left) return 0.0f;  // the other way: he stands and whips
  return held < 0 ? -std::fabs(run) : std::fabs(run);
}

}  // namespace harmony::rafe
