// What Sorin's skills gain at level 9, as the game's own skills do (the knife throws a third one, the kunai a fifth: docs/research/
// skill_levels_5_and_9.md). More cuts in the same place, never more reach. Numbers only, no engine: offline test tools/tests/sorin_level9_core_test.cpp.
//
// BALANCE: a skill may gain no more than kMostGain of its power here; its levels raise the damage anyway (sorin_skills_core.h).
#pragma once

#include "sorin_moves_core.h"
#include "sorin_rise_core.h"

namespace harmony::sorin::level9 {

inline constexpr int kLevel = 9;
inline constexpr float kMostGain = 0.25f;  // one blade more on four, as the fifth kunai: the smallest such step the game has
constexpr bool Has(int level) { return level >= kLevel; }

// The usual beats, then one more, fainter cut in the same box.
inline constexpr Beat kDashBeats[] = {{0.0f, 0.28f}, {0.07f, 0.28f}, {0.16f, 0.52f}, {0.26f, 0.12f}};
inline constexpr Beat kFarBeats[] = {{0.0f, 0.20f}, {0.06f, 0.20f}, {0.12f, 0.20f}, {0.20f, 0.50f}, {0.32f, 0.12f}};
inline constexpr Beat kFarBigBeats[] = {{0.0f, 0.12f},  {0.06f, 0.12f}, {0.12f, 0.12f}, {0.18f, 0.12f},
                                        {0.24f, 0.12f}, {0.30f, 0.12f}, {0.40f, 0.38f}, {0.52f, 0.12f}};
inline constexpr Beat kCounterBeats[] = {{0.10f, 0.53f}, {0.30f, 0.53f}, {0.50f, 0.12f}};

// The cut beside him lands twice, in the same ticks of the animation: no pixel higher or wider.
inline constexpr rise::Cut kRiseCuts[] = {{4, 8, 0.40f}, {8, 11, 0.20f}, {11, 14, 0.20f}, {14, 19, 0.40f}};

inline constexpr int kBlades = 5;       // on the same circle, each as strong as before
inline constexpr int kAwakenBright = 1; // bright diamonds the awakened form starts with

template <typename T, size_t N>
constexpr float Sum(const T (&list)[N]) {
  float sum = 0.0f;
  for (const T& b : list) sum += b.share;
  return sum;
}

}  // namespace harmony::sorin::level9
