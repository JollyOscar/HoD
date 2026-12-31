// The Prestige pages in the game: opened by the row in the main menu and the lobby (prestige_rows.h) and, to look only, from F6. What they
// look like: prestige_view.h. This file reads our pictures and the game's sprites, plays the sounds and passes the reset on (prestige.h).
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "game_art_core.h"

struct PPCContext;
namespace rex::ui {
class ImmediateDrawer;
}

namespace harmony::prestige_page {

void Init(const std::filesystem::path& game_data_root);
void InitUi(rex::ui::ImmediateDrawer* drawer);
void Shutdown();  // before the drawer goes

void Reset();        // any thread: the page will open from a menu, where the player can prestige
void OpenToLook();   // any thread: opens it to look only

// UI thread
bool DrawBook();     // over the whole screen, inside a window of menu_pages. True: the player wants to leave
void DrawOrb(ImDrawList* draw, int level, ImVec2 at, float high, float alpha);
void DrawFriendMessage(ImGuiIO& io);
void DrawStamps(ImGuiIO& io);  // the seal of the chapter under the hand on chapter select, and of the one just beaten on the results

void OnSelect(int chapter);  // game thread: chapter select shows Legend with the hand on this one

void OnMainLoopTick(PPCContext& ctx, uint8_t* base);  // game thread: the sounds

// The frames of a Prestige level's card beside each other, `columns` to a line. Read and put together on a thread of its own, so null at first.
struct CardSheet {
  game_art::Picture picture;
  int columns = 1, frames = 0;
};
std::shared_ptr<const CardSheet> Card(int level);

void TestJump(int page, double at);  // test bed
void TestHoldA(bool down);
std::string TestDescribe();

}  // namespace harmony::prestige_page
