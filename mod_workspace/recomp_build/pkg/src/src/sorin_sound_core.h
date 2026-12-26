// Which touch each sword adds to Sorin's slashes, and how far a teammate's Sorin is heard. No game code (offline test: tools/tests/sorin_voice_core_test.cpp).
#pragma once

#include <algorithm>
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

// How loud a teammate's Sorin is, by the distance between the two players (world units). The game's own curve for its
// second closest camera: full for about a screen, silent from three. The game measures from the camera with a curve
// per zoom, and with the map zoomed out everything is loud everywhere, so this limits it.
inline float FriendDecibel(float distance) {
  if (!(distance > 360.0f)) return 0.0f;
  if (distance < 650.0f) return -6.0f * (distance - 360.0f) / 290.0f;
  return std::max(-96.0f, -6.0f - 90.0f * (distance - 650.0f) / 950.0f);
}

}  // namespace harmony::sorin
