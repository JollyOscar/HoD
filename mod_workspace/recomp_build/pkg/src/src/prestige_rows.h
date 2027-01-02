// The Prestige row in the main menu (under Database) and in the lobby, the host's and a guest's (under Shop), with the player's orb beside
// it. The game has no such row: the texts are ours, and the hand stops there between two of the game's own rows (database_row_core.h).
#pragma once

#include <cstdint>

struct PPCContext;
struct ImGuiIO;

namespace harmony::prestige_rows {

inline constexpr int kMainMenu = 39, kHostLobby = 12, kGuestLobby = 13;  // the game's page numbers

// Around the game's step of such a page, on the game thread. skip: leave the game's step out this once, the press was ours.
class Step {
 public:
  Step(PPCContext& ctx, uint8_t* base, uint32_t screen, int page);
  ~Step();
  Step(const Step&) = delete;
  Step& operator=(const Step&) = delete;
  bool skip = false;

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  uint32_t screen_;
  int page_;
};
bool HandOnRow();     // test bed: the hand is on the row of a menu that is open
bool HidesButtons();  // during such a step: the page over the menu has the buttons

// Main menu, called by menu_pages.cpp: before and after the game makes its texts.
void BeforeMainMenuTexts(uint8_t* base);
void OnMainMenuTexts(PPCContext& ctx, uint8_t* base, uint32_t menu);

void OnFrame(uint8_t* base);              // once per frame
void OnTextDestroyed(uint32_t object);    // any thread

void Draw(ImGuiIO& io);  // UI thread: the orb beside the row

}  // namespace harmony::prestige_rows
