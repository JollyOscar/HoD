#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

struct ImGuiIO;

// The reward for owning every enemy card: an aura round the player (the pictures: card_aura_core.h). Drawn by the
// mod over the game's picture, in a stage only. The character's exact shape and place come from the game's own
// drawing of that frame, so what belongs behind them is left out where they, or the weapon they hold, are.
// Look and colours are picked in F6 > Character > Aura and kept in <user_data>/mod_aura.toml. Teammates see it through
// extras type 13 (display only, older builds ignore it); each player can hide the auras of the others.
namespace harmony::card_aura {

inline constexpr uint8_t kPktAura = 13;  // extras sideband packet type

void Init(const std::filesystem::path& user_data_root);

void OnLocalPlayerTick(uint32_t game_player);  // game thread, every frame of the local player in a stage
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

void Draw(ImGuiIO& io);
void DrawTab();  // inside the tab bar of F6 > Character

// Test driver only: picks an aura (0 = keep) and colours, as if every card were owned; nothing is saved.
void TestSet(int id, bool on, bool show_team, uint32_t colour, bool rainbow);
std::string DescribeForTest();

}  // namespace harmony::card_aura
