// Saved loadouts (F6 > Character) at the grimoires in a stage: X on the grimoire's first page opens the list, A puts one on through the
// game's own equip calls, as if every slot had been changed by hand in the book. Nothing new is sent, so not host-synced.
#pragma once

namespace harmony::book_loadouts {

bool BookOpen();   // any thread: the first page of a grimoire in a stage is on screen
void DrawPanel();  // UI thread: the list, inside a window of menu_pages
void TestPick(int row);

}  // namespace harmony::book_loadouts
