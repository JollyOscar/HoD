// Miser Ring +1: its gold bonus grows up to 20 million gold, the plain Miser Ring's up to 10 million.
// Pure math, no game memory. Offline test: tools/tests/miser_ring_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::miser_ring {

constexpr uint32_t kRingPlus1 = 250;     // guard id in mod_workspace/patchers/gear.py
constexpr float kPerGold = 1e-6f;        // the game's rate: +1 attack per million gold (x the ring's value, 1)
constexpr float kVanillaCap = 10.0f;     // the game's cap, 10 million gold
constexpr float kPlus1Cap = 20.0f;       // the +1's cap, 20 million gold

// The game adds up a player's "attack from gold" values in one float and drops the fraction when it
// uses it. All of them are whole numbers, so half a point on top marks that the ring worn is the +1.
constexpr float kMark = 0.5f;

constexpr bool Marked(float value) {
  if (!(value > 0.0f && value < 1000.0f)) return false;
  const float part = value - static_cast<float>(static_cast<int>(value));
  return part > 0.25f && part < 0.75f;
}

// Attack added to each hand, as the game works it out, with the cap of the ring worn.
constexpr float Bonus(float value, uint32_t gold) {
  const float cap = Marked(value) ? kPlus1Cap : kVanillaCap;
  const float millions = static_cast<float>(gold) * kPerGold;
  return static_cast<float>(static_cast<int>(value)) * (millions > cap ? cap : millions);
}

}  // namespace harmony::miser_ring
