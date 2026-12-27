// What Sorin's skills gain at level 9, as the game's own skills do (the knife throws a third one, the kunai a fifth:
// docs/research/skill_levels_5_and_9.md). One more hit each, slipped in between the others: same place, same reach, and the
// skill is over when it always was. Numbers only, no engine: offline test tools/tests/sorin_level9_core_test.cpp.
//
// BALANCE: a skill may gain no more than kMostGain of its power here; its levels raise the damage anyway (sorin_skills_core.h).
#pragma once

#include <cstddef>
#include <span>

#include "sorin_moves_core.h"
#include "sorin_rise_core.h"

namespace harmony::sorin::level9 {

inline constexpr int kLevel = 9;
inline constexpr float kMostGain = 0.25f;  // one blade more on four, as the fifth kunai: the smallest such step the game has
constexpr bool Has(int level) { return level >= kLevel; }

// The usual cuts and one light one before the last, in the same time.
inline constexpr Beat kDashBeats[] = {{0.0f, 0.28f}, {0.055f, 0.28f}, {0.11f, 0.12f}, {0.16f, 0.52f}};
inline constexpr Beat kFarBeats[] = {{0.0f, 0.20f}, {0.05f, 0.20f}, {0.10f, 0.20f}, {0.15f, 0.12f}, {0.20f, 0.50f}};
inline constexpr Beat kFarBigBeats[] = {{0.0f, 0.12f},  {0.055f, 0.12f}, {0.11f, 0.12f}, {0.165f, 0.12f},
                                        {0.22f, 0.12f}, {0.275f, 0.12f}, {0.33f, 0.12f}, {0.40f, 0.38f}};
inline constexpr Beat kCounterBeats[] = {{0.10f, 0.53f}, {0.20f, 0.12f}, {0.30f, 0.53f}};

// The cut beside him lands twice, in the same ticks of the animation: no pixel higher or wider.
inline constexpr rise::Cut kRiseCuts[] = {{6, 11, 0.40f}, {11, 13, 0.20f}, {13, 16, 0.20f}, {16, 20, 0.40f}};

inline constexpr int kBlades = 5;        // on the same circle, each as strong as before
inline constexpr int kAwakenBright = 1;  // bright diamonds the awakened form starts with

// The numbers of a skill, with or without level 9.
inline std::span<const Beat> Dash(bool nine) { return nine ? std::span<const Beat>(kDashBeats) : std::span<const Beat>(sorin::kDashBeats); }
inline std::span<const Beat> Far(bool nine, bool big) {
  if (big) return nine ? std::span<const Beat>(kFarBigBeats) : std::span<const Beat>(sorin::kFarBigBeats);
  return nine ? std::span<const Beat>(kFarBeats) : std::span<const Beat>(sorin::kFarBeats);
}
inline std::span<const Beat> Counter(bool nine) { return nine ? std::span<const Beat>(kCounterBeats) : std::span<const Beat>(sorin::kCounterBeats); }
inline std::span<const rise::Cut> Rise(bool nine) { return nine ? std::span<const rise::Cut>(kRiseCuts) : std::span<const rise::Cut>(rise::kCuts); }
constexpr int Blades(bool nine) { return nine ? kBlades : sorin::kBlades; }

}  // namespace harmony::sorin::level9
