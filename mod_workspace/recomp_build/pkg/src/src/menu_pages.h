// Two pages of the mod's own over the game's main menu. Its Achievements row (which does nothing on PC) opens the list of
// achievements, and its Storage Device row (a PC has one place for the save) is now called Customization: auras and
// colour palettes, and the database, which is a book over the whole screen. While a page is open the game gets no input. Display and local settings only.
#pragma once

#include <cstdint>

struct PPCContext;
namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::menu_pages {

enum class Page : uint8_t { kAchievements, kCustomization, kDatabase, kLoadouts };  // kLoadouts: at a grimoire in a stage (book_loadouts.h)

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
void Shutdown();

void Open(Page page);  // any thread. The database also opens over another page, and leaving it goes back there
void Close();
bool IsOpen();

// Game thread, each step of the main menu. True = a page has the player's attention, so the menu must not take this step.
bool OnMainMenu(PPCContext& ctx, uint8_t* base);

void TestTab(int tab);  // test driver: the tab of the Customization page

}  // namespace harmony::menu_pages
