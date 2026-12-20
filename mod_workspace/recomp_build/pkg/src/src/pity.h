// Rare-drop pity protection (v3.1): a long dry streak of chest rolls without a 4-star+ item
// eventually pays out. Rules and numbers: pity_core.h. Host-synced mode (ModSettings::pity_mode,
// F6 > Expansion > Loot & Economy); each player's own streak per character is local and kept in
// <user_data>/mod_pity.toml. Every client rolls chests for its own player only, so the streak
// and any conversion only ever touch the local player's drop.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace rex::memory {
class Memory;
}

namespace harmony::pity {

void Init(const std::filesystem::path& user_data_root);

// Game thread, right after the game's chest roll (sub_823AA6D8) returned `rolled_gid` for the
// local player. Returns the item to give instead (the rolled one unless pity converts it).
uint32_t OnChestRoll(rex::memory::Memory* mem, uint32_t chest, uint32_t rolled_gid);

// UI: the active character's current dry streak and the mode's cap (0 = Off).
int CurrentDryStreak();
int CurrentCap();
int TotalConversions();

// Test bed: set the active character's streak (e.g. cap - 1 to force the next eligible roll).
void TestSetDryStreak(int dry);

}  // namespace harmony::pity
