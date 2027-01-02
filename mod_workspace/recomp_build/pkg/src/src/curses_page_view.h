// Draws the curses page and the practice room's options over the book of chapter select, as a copy of the game's Shop page: its paper, frames, letters, pen and
// tick from the player's files, its texts in the places the Shop page has them. Dear ImGui only, no engine (looked at headless
// with mod_workspace/tools/imgui_checks/run_database_view.py ... curses:<set>:<row> practice:<row>).
#pragma once

#include <string>

#include "book_canvas.h"
#include "curses_core.h"
#include "practice_core.h"

namespace harmony::curses_page {

struct View {
  curses::Set set = 0;
  int row = 0;
  bool god_mode = false;
};
void DrawPage(book::Art& art, ImDrawList* draw, ImVec2 screen, const View& view);
void DrawPractice(book::Art& art, ImDrawList* draw, ImVec2 screen, practice::Options options, int row, const std::string& boss);
// "X Curses" on chapter select, where the game has its third button on other pages.
void DrawButton(book::Art& art, ImDrawList* draw, ImVec2 screen, const std::string& words);
// A button and what it does, printed on the book of the preparation menus: x its left, line where the words stand (1280 x 720 units).
void DrawPrompt(book::Art& art, ImDrawList* draw, ImVec2 screen, char button, float x, float line, const std::string& words);

}  // namespace harmony::curses_page
