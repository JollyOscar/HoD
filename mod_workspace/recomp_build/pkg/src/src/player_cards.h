// Player cards: 30 styles for a player's card in the lobby, each unlocked by an achievement, and seen by the friends in it.
//
// The list, the unlock rules, the packet, the saved choice and how a card is found in the game's picture: player_cards_core.h.
// What it looks like: player_cards_view.cpp. This file is the part with the game in it: it looks at the game's own picture a few times a
// second while a lobby may be up (as Sorin's crush does, on a thread of its own), finds out whose card lies where, and draws over it.
// Setting: user_data/mod_player_cards.toml. Display only: not host-synced, and a player without this feature just sees the paper cards.
// Art: mod_assets/player_cards -> hrmod/player_cards. Offline test: mod_workspace/tools/tests/player_cards_core_test.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

struct ImGuiIO;
namespace rex::ui {
class ImmediateDrawer;
class Presenter;
}  // namespace rex::ui

namespace harmony::player_cards {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void InitUi(rex::ui::ImmediateDrawer* drawer, rex::ui::Presenter* presenter);
void Shutdown();  // before the drawer goes

void OnMainLoopTick();  // game thread
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);
// The game writes `text` (guest address) on a text object, draws it, or throws it away. Any game thread.
void OnSetText(uint32_t object, uint32_t text);
void OnTextDrawn(uint32_t object);
void OnTextGone(uint32_t object);

// UI thread
void Draw(ImGuiIO& io);  // over the game's cards
void DrawPanel();        // the tab

// Test bed: wears this card as if it were unlocked (0 = the plain one, -1 = the player's own choice again).
void TestSet(int card);
std::string DescribeForTest();

}  // namespace harmony::player_cards
