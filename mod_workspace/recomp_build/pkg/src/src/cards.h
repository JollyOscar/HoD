#pragma once

#include <cstdint>
#include <filesystem>

struct ImGuiIO;
struct PPCContext;

// Enemy cards (rules and numbers: cards_core.h). Any enemy with a compendium page, bosses included, can
// drop its own card on Legend. Every client rolls for itself when the enemy dies on its machine and keeps its
// own collection in <user_data>/mod_cards.toml; nothing is sent. The card is owned the moment it drops:
// walking over it only shows it, so ending the stage never loses it.
namespace harmony::cards {

void Init(const std::filesystem::path& user_data_root);

bool Owns(uint32_t enemy_id);  // any thread
int LuckBonusNow();            // gold cards: for the local player's own character only

// Game thread, every frame of the local player in a stage (stands still while the game is paused).
void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, float dt, bool skeleton);
void OnMainLoopTick();
void OnStageChange();  // a stage starts or ends: drops still lying around are shown as collected

void Draw(ImGuiIO& io);

}  // namespace harmony::cards
