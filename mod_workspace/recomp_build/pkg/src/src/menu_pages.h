// The mod's own pages over the game's main menu, on rows that do nothing on PC: Achievements opens the list of achievements, the Storage Device
// row (a PC has one place for the save) is called Customization (auras and colour palettes), and "Download additional content" (a shop that is
// gone) is the Database, a book over the whole screen. While a page is open the game gets no input. Display and local settings only.
#pragma once

#include <cstdint>

struct PPCContext;
namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::menu_pages {

enum class Page : uint8_t { kAchievements, kCustomization, kDatabase, kLoadouts, kPrestige };  // kLoadouts: at a grimoire in a stage (book_loadouts.h)

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
void Shutdown();

void Open(Page page);  // any thread; nothing if one is open
void Close();
bool IsOpen();
void OnStageLoading();  // game thread: a stage begins, so no page stays over it, wherever it was opened

// Game thread, each step of the main menu. True = a page has the player's attention, so the menu must not take this step.
bool OnMainMenu(PPCContext& ctx, uint8_t* base);

void TestTab(int tab);  // test driver: the tab of the Customization page

}  // namespace harmony::menu_pages
