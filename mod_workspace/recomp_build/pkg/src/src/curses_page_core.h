// The curses page on chapter select: what its buttons do and what it says. No engine, no drawing.
// Offline test tools/tests/curses_page_core_test.cpp.
#pragma once

#include <string>

#include "curses_core.h"

namespace harmony::curses_page {

inline constexpr int kRows = static_cast<int>(curses::Curse::kCount);

struct Buttons {
  bool up = false, down = false, left = false, right = false, ok = false, back = false, open = false;
};
enum class Sound { kNone, kMove, kConfirm, kBack };

struct Page {
  bool open = false;
  int row = 0;
};
struct Result {
  Sound sound = Sound::kNone;
  curses::Set set = 0;  // the curses that are on now
};

constexpr curses::Curse At(int row) { return static_cast<curses::Curse>(row); }

// One step of chapter select. While the page is open (before or after the step) the game must not see the buttons.
constexpr Result Step(Page& page, const Buttons& b, curses::Set set) {
  if (!page.open) {
    if (!b.open) return {Sound::kNone, set};
    page.open = true;
    return {Sound::kConfirm, set};
  }
  if (b.back) {
    page.open = false;
    return {Sound::kBack, set};
  }
  if (b.ok) return {Sound::kConfirm, static_cast<curses::Set>(set ^ curses::Bit(At(page.row)))};
  if (b.up == b.down) return {Sound::kNone, set};
  page.row = (page.row + (b.down ? 1 : kRows - 1)) % kRows;
  return {Sound::kMove, set};
}

inline std::string LuckText(curses::Set set, bool god_mode) { return "+" + std::to_string(curses::LuckBonus(set, god_mode)); }
inline std::string ButtonText(curses::Set set) {
  int on = 0;
  for (int i = 0; i < kRows; ++i) on += curses::Has(set, At(i)) ? 1 : 0;
  return on == 0 ? "Curses" : "Curses (" + std::to_string(on) + ")";
}
// The line at the top of the screen
inline const char* HintText(bool god_mode) {
  return god_mode ? "With God Mode on, curses don't improve your loot." : "Curses make the stage harder and the loot better.";
}

}  // namespace harmony::curses_page
