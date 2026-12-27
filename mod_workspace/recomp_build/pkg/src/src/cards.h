#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

struct ImGuiIO;
struct PPCContext;

// Enemy cards (rules and numbers: cards_core.h). Any enemy with a compendium page, bosses included, can
// drop its own card on Hard+ and Legend. Every client rolls for itself when the enemy dies on its machine and keeps its
// own collection in <user_data>/mod_cards.toml. Each player only sees and gets their own cards. The card is
// owned the moment it drops: picking it up only shows it, so ending the stage never loses it. One that nobody
// touches flies to its player like an enemy soul, skeletons included; a dying player gets it without the flight.
// The pickup shows in the game's own item bubble; a small message (extras type 12) lets teammates see that bubble
// too, older builds ignore it.
namespace harmony::cards {

void Init(const std::filesystem::path& user_data_root);

bool Owns(uint32_t enemy_id);  // any thread
int OwnedCount();              // cards owned of all there are, any thread
bool OwnsAll();
bool IsBoss(uint32_t enemy);   // game thread: this enemy object has a gold card, or is another form of Dracula
int LuckBonusNow();            // gold cards: for the local player's own character only

// Game thread, every frame of the local player in a stage (stands still while the game is paused).
void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, float dt, bool skeleton);
void OnMainLoopTick();
// A stage starts, or ends with cards still around: they are owned already and are shown at the player's last steps
// or, without any, get the jingle only.
void OnStageChange(bool ended);

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);  // extras type 12

void Draw(ImGuiIO& io);

}  // namespace harmony::cards
