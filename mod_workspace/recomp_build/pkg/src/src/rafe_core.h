// Rafe Harrow, the mod's own whip hunter (character 13): numbers and rules, no game needed.
#pragma once

#include <cmath>
#include <cstdint>

namespace harmony::rafe {

inline constexpr uint32_t kCharId = 13u;
inline constexpr uint32_t kBaseCharId = 3u;  // Jonathan: his code module, his whips' pictures

// Which items he can use. game_check(char id) is the game's own mask test. His own bit, else what Jonathan can.
template <typename GameCheck>
bool CanUse(GameCheck&& game_check) {
  return game_check(kCharId) || game_check(kBaseCharId);
}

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
