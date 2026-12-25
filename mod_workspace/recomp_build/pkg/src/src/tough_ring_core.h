// Tough Ring +1: armour effect 23 with a value below 0 makes the stun after a hit shorter.
// Pure math, no game memory. Offline test: tools/tests/tough_ring_core_test.cpp.
#pragma once

namespace harmony::tough_ring {

// The game's stun: 0.2 s x (1 + 0.01 x total). At -100 it is 0 and never ends, so the total stops at -80 (0.04 s).
constexpr float kLowest = -80.0f;

// total: effect 23 of everything counted so far, this piece included if the game counted it (value above 0).
constexpr float WithPiece(float total, int value) {
  if (value >= 0) return total;
  const float sum = total + static_cast<float>(value);
  return sum < kLowest ? kLowest : sum;
}

}  // namespace harmony::tough_ring
