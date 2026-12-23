// Which touch each sword adds to Sorin's slashes. No game code (offline test: tools/tests/sorin_voice_core_test.cpp).
#pragma once

#include <cstdint>

#include "sorin_gear_core.h"

namespace harmony::sorin {

// 0..24 = weapons 165..189 (tools/gen_sorin_sounds.py), then the wooden sword, the iron ones and the Yamato.
inline constexpr uint32_t kSlashSounds = 30u;
// `look` = the picture a sword of Soma or Alucard has in his hands (BorrowedLook): it sounds like that sword.
inline constexpr uint32_t SlashOf(uint32_t weapon_id, uint32_t look) {
  if (weapon_id == kYamatoWeaponId) return 29u;
  if (IsOwnSword(weapon_id)) {
    if (weapon_id < kFirstBluntId) return weapon_id - kFirstWeaponId;
    if (weapon_id == kFirstBluntId) return 25u;
    return weapon_id == 193u ? 27u : weapon_id == 194u ? 28u : 26u;
  }
  return look == kIronLook ? 26u : look == kYamatoLook ? 29u : look < kIronLook ? look : 0u;
}

}  // namespace harmony::sorin
