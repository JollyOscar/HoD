// Boss Rush exclusives: items that only drop in a Boss Rush. One table for the roll (mod_extras.cpp
// RollBossRushExclusive) and for F6 > Collection > Boss Rush Loot. No engine, no globals: unit-tested offline
// (tools/tests/rush_loot_core_test.cpp).
//
// Each client rolls once per run for its own player when the boss chest of that chapter opens, on
// top of the chest's own item. The chance is flat: LCK, pity and the randomizer don't touch it.

#pragma once

#include <cstdint>

#include "yamato_id.h"

namespace harmony::rush_loot {

struct Exclusive {
  int item_type;       // 3 = weapon
  int item_id;
  uint32_t char_mask;  // who can use it (and so get it): bit (character id - 1), as in patchers/gear.py
  int chapter;         // the boss whose chest gives it
  int min_tier;        // 0 Normal, 1 Hard, 2 Hard+, 3 Legend
  int per_10000;       // chance
};

inline constexpr Exclusive kExclusives[] = {
    {3, kYamatoWeaponId, 0x803u, 11, 3, 50},  // Yamato: Soma, Alucard and Sorin, Ryukotsuki, Legend, 0.5%
};
inline constexpr int kExclusiveCount = sizeof(kExclusives) / sizeof(kExclusives[0]);
inline constexpr int kMaxOwned = 9;

inline bool CanUse(const Exclusive& x, int char_id) {
  return char_id >= 1 && char_id <= 32 && ((x.char_mask >> (char_id - 1)) & 1u) != 0u;
}

struct Situation {
  bool rush = false;     // a Boss Rush is on
  bool endless = false;  // ...as an Endless run (which has no exclusives)
  int chapter = 0;       // the stage being played
  int tier = 0;          // what that stage really runs on, 0 Normal .. 3 Legend
  int char_id = 0;
  int owned = 0;
};

inline bool Eligible(const Exclusive& x, const Situation& s) {
  return s.rush && !s.endless && s.chapter == x.chapter && s.tier >= x.min_tier && CanUse(x, s.char_id) &&
         s.owned < kMaxOwned;
}

// roll: uniform in 0..9999
inline bool Hits(const Exclusive& x, uint32_t roll) { return roll < static_cast<uint32_t>(x.per_10000); }

}  // namespace harmony::rush_loot
