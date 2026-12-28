// The curses page on chapter select: its buttons and words (src/curses_page_core.h).
#include <cstdio>
#include <string>

#include "curses_page_core.h"

using namespace harmony::curses_page;
namespace curses = harmony::curses;

namespace {
int g_failed = 0;
void Check(bool ok, const char* what) {
  if (ok) return;
  std::printf("FAIL %s\n", what);
  ++g_failed;
}
}  // namespace

int main() {
  Page page;
  Result r = Step(page, {.up = true, .down = true, .ok = true, .back = true}, 2);
  Check(!page.open && r.sound == Sound::kNone && r.set == 2, "closed: every other button is the game's");
  r = Step(page, {.ok = true, .open = true}, 0);
  Check(page.open && page.row == 0 && r.sound == Sound::kConfirm && r.set == 0, "X opens it and changes nothing");
  r = Step(page, {.ok = true}, 0);
  Check(r.set == curses::Bit(curses::Curse::kSwiftFoes) && r.sound == Sound::kConfirm, "A puts the first one on");
  r = Step(page, {.ok = true}, r.set);
  Check(r.set == 0, "A again takes it off");
  r = Step(page, {.up = true}, r.set);
  Check(page.row == kRows - 1 && r.sound == Sound::kMove, "up from the first row goes to the last");
  r = Step(page, {.down = true}, r.set);
  Check(page.row == 0, "down from the last row goes to the first");
  r = Step(page, {.up = true, .down = true}, r.set);
  Check(page.row == 0 && r.sound == Sound::kNone, "both ways at once: nothing");
  for (int i = 0; i < kRows; ++i) {
    r = Step(page, {.ok = true}, r.set);
    Step(page, {.down = true}, r.set);
  }
  Check(r.set == curses::kAll, "all of them can be on");
  r = Step(page, {.ok = true, .back = true}, r.set);
  Check(!page.open && r.sound == Sound::kBack && r.set == curses::kAll, "B closes it and keeps them");
  Check(ButtonText(0) == "Curses" && ButtonText(5) == "Curses (2)", "the button tells how many");
  Check(LuckText(5, false) == "+10" && LuckText(5, true) == "+0", "no luck with God Mode");
  Check(std::string(HintText(true)) != HintText(false), "and the line at the top says so");
  std::printf(g_failed ? "%d FAILED\n" : "ALL PASS\n", g_failed);
  return g_failed ? 1 : 0;
}
