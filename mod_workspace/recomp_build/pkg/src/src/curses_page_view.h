// Draws the curses page over the book of chapter select, as a copy of the game's Shop page: its paper, frames, letters, pen and
// tick from the player's files, its texts in the places the Shop page has them. Dear ImGui only, no engine (looked at headless
// with mod_workspace/tools/imgui_checks/run_database_view.py ... curses:<set>:<row>).
#pragma once

#include "book_canvas.h"
#include "curses_core.h"

namespace harmony::curses_page {

struct View {
  curses::Set set = 0;
  int row = 0;
  bool god_mode = false;
};
void DrawPage(book::Art& art, ImDrawList* draw, ImVec2 screen, const View& view);
// "X Curses" on chapter select, where the game has its third button on other pages.
void DrawButton(book::Art& art, ImDrawList* draw, ImVec2 screen, curses::Set set);

}  // namespace harmony::curses_page
