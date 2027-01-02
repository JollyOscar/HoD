#pragma once

// Loot Randomizer (v3.1): one seeded permutation of the game's items, applied wherever the game
// hands out an item (chest rolls, enemy item drops, Soma's soul drops). The classes come from
// hrmod/rando_classes.tsv, written by the data build (mod_workspace/patchers/randomizer.py, which
// also holds the reference shuffle this file mirrors). Mode and seed are host-synced settings in
// mod_tiers (ModSettings::rando_mode / rando_seed).

#include <cstdint>
#include <filesystem>
#include <string>

namespace harmony::rando {

// Loads the class table (game data hrmod/rando_classes.tsv) and runs the self-test. Runs in
// OnConfigurePaths, before the log file is open, so it logs nothing itself.
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);

// Logs the self-test fingerprint (or why the randomizer is unavailable) and the startup map.
// Called from OnPostSetup, once the log file is open.
void LogStatus();

// The item the randomizer hands out instead of `gid` (global item id), or `gid` itself when the
// randomizer is off or the item is not shuffled. `source` is only for the log line.
uint32_t RemapGid(uint32_t gid, const char* source);

// F6 > Gameplay section (mode, seed, map code). A guest sees the host's, greyed out.
void DrawMenuSection(bool is_guest);

// Map code of the effective mode / seed (first 8 hex digits of the fingerprint), "" when off.
std::string EffectiveMapCode();

}  // namespace harmony::rando
