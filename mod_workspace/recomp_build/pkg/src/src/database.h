// The in-game database (Database in the main menu, under the compendiums in the lobby's menu and at a grimoire, or F6 > Collection > Database): an open book like the game's own, with every character, item, skill, enemy
// and chapter, and how the game works, for somebody who is new to it.
//
// Files: database_core.h reads the player's own game files (nothing of theirs is in this repo), database_text.h is what was
// written by hand, database_pages.h makes the pages, database_view.cpp draws them with book_canvas.cpp (paper, letters and
// pictures, from the player's files too: game_art_core.h). Display only: not host-synced.
// Offline test: mod_workspace/tools/tests/database_core_test.cpp.
#pragma once

#include <filesystem>
#include <string>

#include "game_art_core.h"

namespace rex::ui {
class ImmediateDrawer;
}

namespace harmony::book {
class Art;
}

namespace harmony::database {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
// UI thread, all of these
void InitUi(rex::ui::ImmediateDrawer* drawer);
void Shutdown();
void DrawPanel();  // the tab: what it is, and the button that opens the book
book::Art* GameArt();  // the game's pictures and letters, for other pages in its look (curses_page.cpp); null while there is no screen
game_art::Bytes GameFile(const std::string& path);  // any thread: a file below the game's or a DLC's data folder
bool DrawBook();   // over the whole screen, inside a window of menu_pages. True: the player wants to leave
void TestOpen(const std::string& key);  // test driver, any thread: that page ("item:3:6"), and the book if it is closed

}  // namespace harmony::database
