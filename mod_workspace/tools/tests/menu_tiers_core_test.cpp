// Offline unit test for the difficulty switch on chapter select (src/menu_tiers_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/menu_tiers_core_test.cpp -o menu_tiers_core_test   (one line)
//   ./menu_tiers_core_test

#include "menu_tiers_core.h"

#include <cstdio>

using namespace harmony::menu_tiers;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

int main() {
  CHECK(StepOf(false, 2) == kNormal, "Normal in the game is Normal whatever tier is saved");
  CHECK(StepOf(true, 0) == kHard && StepOf(true, 1) == kHardPlus && StepOf(true, 2) == kLegend, "tiers on Hard");

  int step = kNormal;
  const int up[] = {kHard, kHardPlus, kLegend, kNormal};
  for (int want : up) CHECK((step = NextStep(step, true, true, true)) == want, "RB with everything open");
  const int down[] = {kLegend, kHardPlus, kHard, kNormal};
  for (int want : down) CHECK((step = NextStep(step, false, true, true)) == want, "LB with everything open");

  CHECK(NextStep(kNormal, false, false, false) == kHard, "nothing unlocked: LB is the game's own switch");
  CHECK(NextStep(kHard, true, false, false) == kNormal, "nothing unlocked: RB is the game's own switch");
  CHECK(NextStep(kHardPlus, true, true, false) == kNormal, "Legend locked: skipped going up");
  CHECK(NextStep(kNormal, false, true, false) == kHardPlus, "Legend locked: skipped going down");
  CHECK(NextStep(kHard, true, false, true) == kLegend, "Hard+ locked: skipped");
  CHECK(NextStep(kLegend, true, false, false) == kNormal, "a tier that got locked again still leads out");

  std::printf(g_fail ? "%d FAILED\n" : "menu_tiers_core: all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
