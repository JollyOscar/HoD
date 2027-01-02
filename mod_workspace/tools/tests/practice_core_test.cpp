// The practice room's options, boss rules and damage readout (src/practice_core.h). No game files needed.
#include <cstdio>
#include <string>

#include "practice_core.h"

using namespace harmony::practice;
using harmony::curses_page::Page;
using harmony::curses_page::Sound;

namespace {
int g_failed = 0;
void Check(bool ok, const char* what) {
  if (ok) return;
  std::printf("FAIL %s\n", what);
  ++g_failed;
}
}  // namespace

int main() {
  constexpr uint32_t kAll = 0xFFEu, kSome = 1u << 2 | 1u << 5 | 1u << 11;
  Check(NextChapter(kAll, 11, 1) == 1 && NextChapter(kAll, 1, -1) == 11, "the chapters go round");
  Check(NextChapter(kSome, 2, 1) == 5 && NextChapter(kSome, 2, -1) == 11, "and leave out what isn't there");
  Check(NextChapter(1u << 4, 4, 1) == 4 && NextChapter(0, 3, 1) == 3, "nothing else to pick");
  Check(ChapterFor(kSome, 5) == 5 && ChapterFor(kSome, 1) == 2 && ChapterFor(kSome, 6) == 11, "the wanted one or the next");

  Page page;
  Result r = Step(page, {.left = true, .ok = true}, {}, kAll);
  Check(!page.open && r.options == Options{} && r.sound == Sound::kNone, "closed: the buttons are the game's");
  page.row = 3;
  r = Step(page, {.open = true}, {}, kAll);
  Check(page.open && page.row == kBoss, "X opens it at the top");
  r = Step(page, {.right = true}, r.options, kAll);
  Check(r.options.chapter == 2 && r.sound == Sound::kMove, "right: the next boss");
  r = Step(page, {.left = true}, r.options, kAll);
  Check(r.options.chapter == 1, "left: back");
  r = Step(page, {.left = true, .right = true}, r.options, kAll);
  Check(r.options.chapter == 1 && r.sound == Sound::kNone, "both: nothing");
  r = Step(page, {.ok = true}, r.options, kAll);
  Check(r.options.chapter == 2 && r.sound == Sound::kConfirm, "A: the next boss too");
  for (int row = kEndlessHp; row < kRows; ++row) {
    Step(page, {.down = true}, r.options, kAll);
    const bool before = *Switch(r.options, row);
    const Options untouched = Step(page, {.right = true}, r.options, kAll).options;
    Check(page.row == row && untouched == r.options, "left and right only pick the boss");
    r = Step(page, {.ok = true}, r.options, kAll);
    Check(*Switch(r.options, row) != before && r.options.chapter == 2, "A turns a switch round");
  }
  Step(page, {.down = true}, r.options, kAll);
  Check(page.row == kBoss, "round again");
  Step(page, {.up = true}, r.options, kAll);
  Check(page.row == kFullMp, "and up");
  r = Step(page, {.back = true}, r.options, kAll);
  Check(!page.open && r.sound == Sound::kBack, "B closes it");

  Options o;
  Check(Refills(o, false) && Refills(o, true), "endless HP: every form");
  o.endless_hp = false;
  Check(!Refills(o, false) && Refills(o, true), "without: only the last form can't be beaten");
  Check(EnemyClock(o, 1.0) == 1.0f, "it moves unless asked not to");
  o.stands_still = true;
  Check(EnemyClock(o, -1.0) == 1.0f && EnemyClock(o, 1.0) == kHoldClock && EnemyClock(o, 6.0) == 1.0f, "stands still after a hit only");

  Readout d;
  Check(d.SinceHit(5.0) < 0.0 && d.PerSecond() == 0.0f, "no hit yet");
  d.Add(10.0, 100.0f);
  Check(d.PerSecond() == 100.0f && d.best_per_second == 0.0f, "one hit is no string to compare");
  d.Add(12.0, 300.0f);
  Check(d.hits == 2 && d.sum == 400.0f && d.PerSecond() == 200.0f && d.best_per_second == 200.0f, "a string of hits");
  d.Add(20.0, 50.0f);
  Check(d.hits == 1 && d.sum == 50.0f && d.best == 300.0f && d.last == 50.0f && d.total == 450.0 && d.best_per_second == 200.0f, "a new string");
  d.Add(20.5, 0.0f);
  Check(d.hits == 1, "no damage is no hit");
  Check(Number(0) == "0" && Number(999.6) == "1,000" && Number(1234567) == "1,234,567" && Number(-4) == "0", "numbers");
  std::printf(g_failed ? "%d FAILED\n" : "ALL PASS\n", g_failed);
  return g_failed ? 1 : 0;
}
