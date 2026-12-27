#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

struct ImGuiIO;

// Auras round the player. Each is unlocked by an achievement of its own (achievements_core.h), and owning every enemy
// card unlocks them all. Drawn by the mod over the game's picture, in a stage only. The character's exact shape and place
// come from the game's own drawing of that frame, so what belongs behind them is left out where they, or the weapon they
// hold, are. Look and colours are picked in F6 > Character > Aura or in Customization in the main menu and kept in
// <user_data>/mod_aura.toml. Teammates see it through extras type 13 (display only, older builds ignore it); each player
// can hide the auras of the others.
namespace harmony::card_aura {

inline constexpr uint8_t kPktAura = 13;  // extras sideband packet type

void Init(const std::filesystem::path& user_data_root);

void OnLocalPlayerTick(uint32_t game_player);  // game thread, every frame of the local player in a stage
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

void Draw(ImGuiIO& io);

// Where the picture that is on the screen now has the players. The game is up to a few pictures ahead of it, so anything
// drawn at a player's newest place, or with the newest camera, slides against the picture when the camera moves.
struct Shown {
  uint32_t swap = 0;  // which picture, 0 = not known
  float cam_x = 0, cam_y = 0, zoom = 1, view_w = 0, view_h = 0;  // its camera: the corner in the stage
  int own = -1;       // the local player's slot
  struct Place {
    bool ok = false;
    float x = 0, feet = 0;  // in the stage
  } at[6];
};
Shown OnScreen();
void DrawPanel();  // choice, preview, colours and how to get them: F6 > Character > Aura and the main menu's Customization

// Test driver only: picks an aura (0 = keep) and colours, as if every card were owned; nothing is saved.
void TestSet(int id, bool on, bool show_team, uint32_t colour, bool rainbow);
std::string DescribeForTest();

}  // namespace harmony::card_aura
