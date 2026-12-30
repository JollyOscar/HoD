// Draws the player cards: over the game's own cards in the lobby, and the "Player Cards" tab (Customization in the main menu and
// F6 > Character). Dear ImGui only, no engine: the caller says what is unlocked and makes the textures, so the pictures can be looked at
// without the game (tools/imgui_checks/run_player_cards_view.py).
#pragma once

#include <functional>
#include <string>

#include <imgui.h>

#include "book_canvas.h"
#include "player_cards_core.h"

namespace harmony::player_cards {

// One card over the game's picture. `at` = the top left corner of its paper on the screen, `unit` = how big one menu unit is there.
struct OverGame {
  ImTextureID art{};   // of the style
  ImTextureID text{};  // Paint()
  float text_high = kInkBottom;  // how far down it goes, in units
  const Card* card = nullptr;
  bool box_empty = false;
  float light = 1.0f;  // as bright as the game's
  float alpha = 1.0f;
};
void DrawOverGame(ImDrawList* draw, ImVec2 at, ImVec2 unit, const OverGame& o);

// What the tab needs to know.
struct Tab {
  Choice choice;
  std::string name, hero;  // on the sample cards
  std::function<bool(achievements::Id)> has;
  struct Goal {
    std::string name, goal, progress;
    float part = 0.0f;
  };
  std::function<Goal(achievements::Id)> goal;
  std::function<ImTextureID(const Card&)> art;  // smooth; none = the file is missing
  book::Art* game = nullptr;                    // letters and paper from the player's game files, may be null
  ImTextureID figure{};                         // the player's character as they stand
  ImVec2 figure_size{};
};
// In the current window. True = `choice` was changed.
bool DrawTab(Tab& tab);

}  // namespace harmony::player_cards
