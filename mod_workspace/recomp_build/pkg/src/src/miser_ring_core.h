// Miser Ring +1: its gold bonus grows up to 20 million gold, the plain Miser Ring's up to 10 million.
// Pure math, no game memory. Offline test: tools/tests/miser_ring_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::miser_ring {

constexpr uint32_t kRingPlus1 = 250;     // guard id in mod_workspace/patchers/gear.py
constexpr float kPerGold = 1e-6f;        // the game's rate: +1 attack per million gold (x the ring's value, 1)
constexpr float kVanillaCap = 10.0f;     // the game's cap, 10 million gold
constexpr float kPlus1Cap = 20.0f;       // the +1's cap, 20 million gold

// The game adds the "attack from gold" values of everything worn (there are two accessory slots) in one
// float and drops the fraction when it uses it. All of them are whole numbers, so the fraction can count
// the +1 rings: an eighth of a point each. Every ring keeps its own cap.
constexpr float kMark = 0.125f;

constexpr int Plus1Rings(float value) {
  if (!(value > 0.0f && value < 1000.0f)) return 0;
  return static_cast<int>((value - static_cast<float>(static_cast<int>(value))) / kMark + 0.5f);
}

// Attack added to each hand by all rings worn.
constexpr float Bonus(float value, uint32_t gold) {
  const int plus1 = Plus1Rings(value), plain = static_cast<int>(value) - plus1;
  const float millions = static_cast<float>(gold) * kPerGold;
  return static_cast<float>(plain) * (millions > kVanillaCap ? kVanillaCap : millions) +
         static_cast<float>(plus1) * (millions > kPlus1Cap ? kPlus1Cap : millions);
}

}  // namespace harmony::miser_ring
