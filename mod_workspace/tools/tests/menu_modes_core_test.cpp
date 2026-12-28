// Offline unit test for the Boss Rush and Endless rows of chapter select (src/menu_modes_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/menu_modes_core_test.cpp -o menu_modes_core_test   (one line)
//   ./menu_modes_core_test

#include "menu_modes_core.h"

#include <cstdio>

using namespace harmony::menu_modes;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

static bool Same(Route r, int start, int end) { return r.start == start && r.end == end; }

int main() {
  constexpr uint32_t kAll = 0xFFEu, kBase = 0x7Eu;  // chapters 1-11, 1-6
  CHECK(ModeOfRow(29) == Mode::kBossRush && ModeOfRow(30) == Mode::kEndless && ModeOfRow(31) == Mode::kDaily && ModeOfRow(32) == Mode::kPractice, "our rows");
  for (Mode m : {Mode::kBossRush, Mode::kEndless, Mode::kDaily, Mode::kPractice}) CHECK(ModeOfRow(RowOf(m)) == m, "and back");
  for (uint32_t c = 0; c <= 28; ++c) CHECK(ModeOfRow(c) == Mode::kNone, "a chapter is not ours");

  for (Mode m : {Mode::kDaily, Mode::kPractice}) {
    CHECK(StaysPicked(m, 3, 3, false) && StaysPicked(m, 3, 0, false), "its own chapter, again or not known yet");
    CHECK(!StaysPicked(m, 3, 4, false), "another chapter ends it");
    CHECK(!StaysPicked(m, 3, 3, true) && !StaysPicked(m, 3, 0, true), "so does a run, also one that starts in the same chapter");
  }
  CHECK(!StaysPicked(Mode::kBossRush, 3, 3, false) && !StaysPicked(Mode::kNone, 0, 0, false), "a run is only marked until it starts");

  CHECK(Same(InstalledRoute(kAll, 1, 11), 1, 11), "everything installed");
  CHECK(Same(InstalledRoute(kBase, 1, 11), 1, 6), "no DLC: stops at 6");
  CHECK(Same(InstalledRoute(kBase, 7, 11), 0, 0), "no DLC: no DLC route");
  CHECK(Same(InstalledRoute(kAll & ~(1u << 9), 7, 11), 7, 8), "a gap ends the route");
  CHECK(Same(InstalledRoute(kAll & ~(1u << 7), 7, 11), 8, 11), "starts at the first one there is");

  bool seen[12] = {};
  for (uint32_t r = 0; r < 100; ++r) {
    const int c = EndlessChapter(r, {3, 8}, 0x1Au | 1u << 7, 0);  // offered: 1, 3, 4, 7
    CHECK(c == 3 || c == 4 || c == 7, "only offered chapters of the route");
    seen[c] = true;
  }
  CHECK(seen[3] && seen[4] && seen[7], "every one of them can come up");
  CHECK(EndlessChapter(5, {1, 11}, kAll, 9) == 9, "keeps the chapter it had");
  CHECK(EndlessChapter(0, {1, 6}, kAll, 9) == 1, "not one outside the route");
  CHECK(EndlessChapter(0, {7, 11}, kBase, 0) == 0, "none offered");
  CHECK(EndlessChapter(0, {}, kAll, 0) == 0, "no route");

  CHECK(RouteText({1, 11}) == "Chapters 1 - 11" && RouteText({4, 4}) == "Chapter 4", "route");
  CHECK(TimeText(0) == "--:--.--" && TimeText(754329) == "12:34.32" && TimeText(6000000) == "--:--.--", "time");
  CHECK(TimeText(81300) == "1:21.30" && TimeText(5999999) == "99:59.99", "no zero in front, like the game");
  CHECK(BossesText(0) == "---------" && BossesText(1) == "1 boss" && BossesText(12) == "12 bosses", "bosses");

  if (g_fail == 0) std::printf("menu_modes_core_test: all passed\n");
  return g_fail ? 1 : 0;
}
