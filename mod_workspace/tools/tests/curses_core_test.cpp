// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/curses_core_test.cpp
#include <cstdio>

#include "curses_core.h"

using namespace harmony::curses;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

int main() {
  constexpr Set kSwift = Bit(Curse::kSwiftFoes), kCruel = Bit(Curse::kCruelFoes), kNoHeal = Bit(Curse::kNoHealing);
  Check(kSwift == 1 && kCruel == 2 && kNoHeal == 4, "the bits on the wire stay what they are");
  Check(EnemySpeed(0) == 1.0f && DamageTaken(0) == 1.0f && LuckBonus(0, false) == 0 && LootSteps(0) == 0, "no curse changes nothing");
  Check(!RefusesHeal(0, 50.0, 100.0f, false), "no curse: healing works");
  Check(EnemySpeed(kSwift) > 1.0f && DamageTaken(kSwift) == 1.0f && !RefusesHeal(kSwift, 50.0, 100.0f, false), "Swift Foes is only speed");
  Check(DamageTaken(kCruel) > 1.0f && EnemySpeed(kCruel) == 1.0f && !RefusesHeal(kCruel, 50.0, 100.0f, false), "Cruel Foes is only damage");
  Check(EnemySpeed(kNoHeal) == 1.0f && DamageTaken(kNoHeal) == 1.0f, "No Healing is only healing");
  Check(RefusesHeal(kNoHeal, 0.1, 1.0f, false), "No Healing: not even a little");
  Check(!RefusesHeal(kNoHeal, -50.0, 100.0f, false), "No Healing: losing HP goes on");
  Check(!RefusesHeal(kNoHeal, 300.0, 0.0f, false) && !RefusesHeal(kNoHeal, 300.0, 20.0f, true), "No Healing: the dead and skeletons can be revived");
  Check(LuckBonus(kSwift, false) == 5 && LuckBonus(kAll, false) == 20 && Bit(Curse::kHunted) == 8, "each curse adds a step of LCK");
  Check(LuckBonus(0xFF, false) <= kMostLuck, "never more than the most");
  Check(LuckBonus(kAll, true) == 0, "God Mode earns nothing");
  Check(Known(0xFF) == kAll && Known(kCruel) == kCruel, "curses of a newer build are dropped");
  Check(Names(0).empty() && Names(kSwift | kNoHeal) == "Swift Foes, No Healing", "names");
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
