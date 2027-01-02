// Offline unit test for the daily challenge (src/daily_core.h). No game files needed.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/daily_core_test.cpp -o daily_core_test

#include "daily_core.h"

#include <cstdio>
#include <set>

using namespace harmony::daily;
using harmony::tier_records::kNoScore;
using harmony::tier_records::kNoTime;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

constexpr int kKnown = 492483;  // of 44 days from 2026 on

int main() {
  CHECK(DayOfUnix(0) == 0 && DayOfUnix(86399) == 0 && DayOfUnix(86400) == 1, "the day changes at midnight UTC");

  // Ten years: every eleven days each chapter once, never twice in a row, always two known curses, every pair in use.
  int curse_days[8] = {};
  const int first = 20615 / kChapters * kChapters;  // 2026
  for (int day = first; day < first + 330 * kChapters; ++day) {
    const Challenge c = Of(day);
    CHECK(c.chapter >= 1 && c.chapter <= 11, "a real chapter");
    CHECK(c.chapter != Of(day + 1).chapter, "not the same chapter two days in a row");
    CHECK(harmony::curses::LootSteps(c.curses) == 2 && harmony::curses::Known(c.curses) == c.curses, "two curses");
    ++curse_days[c.curses & 7];
    if (day % kChapters == 0) {
      std::set<int> seen;
      for (int i = 0; i < kChapters; ++i) seen.insert(Of(day + i).chapter);
      CHECK(seen.size() == 11, "every chapter once in eleven days");
    }
  }
  for (int pair : {3, 5, 6}) CHECK(curse_days[pair] > 330 * 11 / 4, "every pair of curses about equally often");
  // A day's challenge may only change on purpose (friends would play different ones).
  int print = 0;
  for (int day = first; day < first + 44; ++day) print = (print * 31 + Of(day).chapter * 8 + Of(day).curses) % 1000003;
  CHECK(print == kKnown, "the challenges of the days have changed");
  if (print != kKnown) std::printf("  now %d\n", print);

  CHECK(Title(5) == "Daily: Ch. 5" && Lines(5) == "Swift Foes,\nNo Healing", "words");

  std::vector<Best> all;
  CHECK(Find(all, 9, 1, false).time == kNoTime && Find(all, 9, 1, false).score == kNoScore, "nothing yet");
  CHECK(Add(all, 9, 1, false, {500, 9000}), "the first one");
  CHECK(!Add(all, 9, 1, false, {400, 9500}), "worse");
  CHECK(Add(all, 9, 1, false, {400, 8000}) && Find(all, 9, 1, false).score == 500 && Find(all, 9, 1, false).time == 8000, "each for itself");
  CHECK(Find(all, 9, 1, true).time == kNoTime && Find(all, 9, 2, false).time == kNoTime && Find(all, 10, 1, false).time == kNoTime, "own place");
  CHECK(Add(all, 9 + kDaysKept - 1, 1, false, {1, 1}) && all.size() == 2, "kept for a while");
  CHECK(Add(all, 9 + kDaysKept, 1, false, {1, 1}) && all.size() == 2, "then dropped");
  CHECK(FileText(all).find("[[best]]\nday = 68\nstep = 1\ncoop = false\nscore = 1\ntime = 1\n") != std::string::npos, "file");

  if (g_fail == 0) std::printf("daily_core_test: all passed\n");
  return g_fail ? 1 : 0;
}
