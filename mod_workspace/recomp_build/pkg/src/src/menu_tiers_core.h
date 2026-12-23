// harmonyrecomp - which difficulty LB / RB picks next on chapter select. No game code in here
// (tools/tests/menu_tiers_core_test.cpp).

#pragma once

namespace harmony::menu_tiers {

// 0 Normal, 1 Hard, 2 Hard+, 3 Legend: "is hard" in the game plus the mod's tier (HardTier + 1).
constexpr int kNormal = 0, kHard = 1, kHardPlus = 2, kLegend = 3, kSteps = 4;

constexpr int StepOf(bool game_is_hard, int hard_tier) {
  return !game_is_hard ? kNormal : hard_tier <= 0 ? kHard : hard_tier >= 2 ? kLegend : kHardPlus;
}

// The next one that can be picked, round and round like the game's own switch. Normal and Hard always can.
constexpr int NextStep(int step, bool forward, bool hardplus_open, bool legend_open) {
  for (int i = 0; i < kSteps; ++i) {
    step = (step + (forward ? 1 : kSteps - 1)) % kSteps;
    if (step <= kHard || (step == kHardPlus && hardplus_open) || (step == kLegend && legend_open)) return step;
  }
  return step;
}

}  // namespace harmony::menu_tiers
