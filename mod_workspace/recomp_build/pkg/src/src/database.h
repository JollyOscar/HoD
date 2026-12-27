// The in-game database (F6 > Database, and Customization > Database in the main menu): every character, item, skill, enemy
// and chapter, and how the game works, for somebody who is new to it.
//
// Files: database_core.h reads the player's own game files (nothing of theirs is in this repo), database_text.h is what was
// written by hand, database_pages.h makes the pages, database_view.cpp draws them. Display only: not host-synced.
// Offline test: mod_workspace/tools/tests/database_core_test.cpp.
#pragma once

#include <filesystem>

namespace harmony::database {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void DrawPanel();  // UI thread

}  // namespace harmony::database
