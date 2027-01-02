// harmonyrecomp - which chapters the Boss Rush, Endless, daily challenge and practice rows of chapter select stand for, and what the
// rows say. No game code in here (tools/tests/menu_modes_core_test.cpp).

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace harmony::menu_modes {

enum class Mode : uint8_t { kNone = 0, kBossRush = 1, kEndless = 2, kDaily = 3, kPractice = 4 };

// The rows' chapter numbers in the game's list: after every real one (the list is sorted by them), and
// still inside the 32 chapters its score table has room for.
constexpr uint32_t kBossRushRow = 29, kEndlessRow = 30, kDailyRow = 31, kPracticeRow = 32;

constexpr Mode ModeOfRow(uint32_t chapter) {
  return chapter >= kBossRushRow && chapter <= kPracticeRow ? static_cast<Mode>(chapter - kBossRushRow + 1u) : Mode::kNone;
}
constexpr uint32_t RowOf(Mode mode) { return kBossRushRow + static_cast<uint32_t>(mode) - 1u; }
constexpr const char* NameOf(Mode mode) {
  constexpr const char* kNames[] = {"", "Boss Rush", "Endless", "Daily Challenge", "Practice"};
  return kNames[static_cast<size_t>(mode)];
}

// The daily challenge and practice are an ordinary stage of their chapter and stay picked for the next try. They end when another
// stage starts or a Boss Rush / Endless run is on. `chapter` = the one that starts or is on, 0 = not known yet.
constexpr bool StaysPicked(Mode mode, int picked, int chapter, bool rush) {
  return (mode == Mode::kDaily || mode == Mode::kPractice) && !rush && (chapter == 0 || chapter == picked);
}

// Sets of chapters: bit n = chapter n.
constexpr bool Has(uint32_t chapters, int chapter) { return (chapters >> chapter & 1u) != 0u; }

struct Route {
  int start = 0, end = 0;  // 0 = no such chapters
  constexpr bool Contains(int chapter) const { return start != 0 && chapter >= start && chapter <= end; }
};

// The F6 route without chapters that aren't installed: a run goes through every number from start to end.
constexpr Route InstalledRoute(uint32_t installed, int start, int end) {
  while (start <= end && !Has(installed, start)) ++start;
  if (start > end) return {};
  int last = start;
  while (last < end && Has(installed, last + 1)) ++last;
  return {start, last};
}

// Endless starts at a random chapter of the route that chapter select offers. `keep` stays if it can
// (the chapter doesn't change while the row is only looked at). 0 = none.
constexpr int EndlessChapter(uint32_t random, Route route, uint32_t offered, int keep) {
  if (route.Contains(keep) && Has(offered, keep)) return keep;
  int count = 0;
  for (int c = route.start; c != 0 && c <= route.end; ++c) count += Has(offered, c);
  if (count == 0) return 0;
  int pick = static_cast<int>(random % static_cast<uint32_t>(count));
  for (int c = route.start; c <= route.end; ++c) {
    if (Has(offered, c) && pick-- == 0) return c;
  }
  return 0;
}

inline std::string RouteText(Route route) {
  if (route.start == route.end) return "Chapter " + std::to_string(route.start);
  return "Chapters " + std::to_string(route.start) + " - " + std::to_string(route.end);
}

// The two values of a row, in the game's own format and dashes. 0 = nothing yet.
inline std::string TimeText(uint32_t ms) {
  if (ms == 0u || ms >= 6000000u) return "--:--.--";
  char text[16];
  std::snprintf(text, sizeof(text), "%u:%02u.%02u", ms / 60000u, ms / 1000u % 60u, ms / 10u % 100u);
  return text;
}
inline std::string BossesText(int beaten) {
  if (beaten <= 0) return "---------";
  return std::to_string(beaten) + (beaten == 1 ? " boss" : " bosses");
}

}  // namespace harmony::menu_modes
