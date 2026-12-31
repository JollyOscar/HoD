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

// A picture on the graphics card, or a part of one.
struct Picture {
  ImTextureID id{};
  ImVec2 from{0.0f, 0.0f}, to{1.0f, 1.0f};
};

// One card over the game's picture. `at` = the top left corner of its paper on the screen, `unit` = how big one menu unit is there.
struct OverGame {
  Picture art;  // of the style
  ImTextureID letters{};  // Paint(): the names, and the art round what the game shows in kThings
  const Card* card = nullptr;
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
  std::function<Picture(const Card&)> art;      // smooth; none = the file is missing or not read yet
  int prestige = 0;                             // the player's level
  std::function<void(ImDrawList*, int level, ImVec2 middle, float high)> orb;
  std::function<void()> seals;                  // shows the Prestige seals; none = no button here
  book::Art* game = nullptr;                    // letters and paper from the player's game files, may be null
  ImTextureID figure{};                         // the player's character as they stand
  ImVec2 figure_size{};
};
// In the current window. True = `choice` was changed.
bool DrawTab(Tab& tab);

}  // namespace harmony::player_cards
