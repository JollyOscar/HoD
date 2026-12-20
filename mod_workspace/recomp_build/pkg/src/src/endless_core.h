// Endless mode: the scaling math, kept free of game and engine headers so it can be tested
// offline (mod_workspace/tools/tests/endless_core_test.cpp, plain g++).
//
// A wave is one boss. Wave 1 is the route's first boss at the tier's own numbers; every boss
// beaten makes everything that follows stronger, on top of the tier (Normal..Legend):
//   enemy HP      x (1 + 0.15 * (wave - 1))
//   enemy damage  x (1 + 0.08 * (wave - 1))
//   enemy speed   x (1 + 0.02 * (wave - 1)), at most x1.30
// For scale: vanilla Hard is boss HP x2..2.75 over Normal (Dennis's datamine,
// difficulty_multipliers.tsv), which endless reaches at wave 8..13.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harmony::endless::core {

constexpr float kHpPerWave = 0.15f;
constexpr float kAtkPerWave = 0.08f;
constexpr float kSpeedPerWave = 0.02f;
constexpr float kSpeedCap = 1.30f;
constexpr int kMaxWave = 9999;

inline int ClampWave(int wave) { return std::clamp(wave, 0, kMaxWave); }

// wave 0 = endless is off: every multiplier is 1.
inline float HpMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f : 1.0f + kHpPerWave * static_cast<float>(wave - 1);
}
inline float AtkMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f : 1.0f + kAtkPerWave * static_cast<float>(wave - 1);
}
inline float SpeedMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f : std::min(kSpeedCap, 1.0f + kSpeedPerWave * static_cast<float>(wave - 1));
}

// The route loops: after its last chapter comes its first again.
inline int NextChapter(int chapter, int start_ch, int end_ch) {
  return chapter >= end_ch ? start_ch : chapter + 1;
}
// Which pass over the route wave `wave` is on (1-based).
inline int LoopOf(int wave, int start_ch, int end_ch) {
  const int n = std::max(1, end_ch - start_ch + 1);
  return wave <= 0 ? 0 : (wave - 1) / n + 1;
}

// Per enemy object: what its max HP was before scaling and which multiplier is applied now.
struct HpTrack {
  float base_max = 0.0f;     // the game's own max HP
  float applied = 1.0f;      // multiplier currently in the object
  float written_max = 0.0f;  // the max HP we wrote (a different value = new enemy or reset)
  bool valid = false;
};

// One enemy update. hp / max_hp are the object's current values; returns true when they must
// be written back (both updated in place). target = HpMult(wave).
//  * A new object (or one whose max HP the game changed: a reused slot, a reset) starts over
//    from its own max HP.
//  * When the multiplier changes while the enemy lives (the wave moved on, endless was turned
//    off), its HP keeps the same fraction of the new max.
//  * Dead (hp <= 0) or odd values (hp above max, not finite) are left alone.
inline bool Rescale(HpTrack& t, float& hp, float& max_hp, float target) {
  if (!std::isfinite(hp) || !std::isfinite(max_hp) || !std::isfinite(target)) return false;
  if (max_hp <= 0.0f || max_hp > 1e7f || hp <= 0.0f || hp > max_hp * 1.01f) return false;
  if (target <= 0.0f) target = 1.0f;
  if (!t.valid || max_hp != t.written_max) {
    t.base_max = max_hp;
    t.applied = 1.0f;
    t.written_max = max_hp;
    t.valid = true;
  }
  if (target == t.applied) return false;
  const bool full = hp >= max_hp;
  const float new_max = t.base_max * target;
  float new_hp = full ? new_max : hp * (target / t.applied);
  new_hp = std::clamp(new_hp, 1.0f, new_max);
  hp = new_hp;
  max_hp = new_max;
  t.applied = target;
  t.written_max = new_max;
  return true;
}

}  // namespace harmony::endless::core
