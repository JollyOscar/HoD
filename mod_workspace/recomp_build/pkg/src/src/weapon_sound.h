// Own sounds for a weapon's command special (weapon_special.cpp says when they play) and for Sorin's
// perfect draw (sorin_moves.cpp; our own clip from tools/gen_sorin_perfect.py, in git).
//
// The clips of the weapons are third-party audio: they are never in git. The owner keeps them in
// mod_workspace/local_assets/, build_mod.py copies them to <game data>/data/hrmod/. A file of the same
// name in user_data/hrmod/ wins. Without the file, Ready() is false and the game's own sounds play.
#pragma once

#include <cstdint>
#include <filesystem>

namespace harmony::weapon_sound {

// Not a weapon id: the clip of Sorin's perfect draw.
inline constexpr uint32_t kSorinPerfect = 0x10000u;
// Clips that belong to no weapon: numbers above every weapon id.
inline constexpr uint32_t kSorinShatter = 0x10001u;  // his dual crush (sorin_crush.cpp); ours, tools/gen_sorin_crush.py
inline constexpr uint32_t kSorinCuts = 0x10002u;     // and its eight cuts before that

// Startup: a worker thread decodes the clips and opens the audio device, so that playing one later
// reads no file and allocates nothing.
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void Shutdown();

// Any thread: this weapon has a clip and it can be played.
bool Ready(uint32_t weapon);

// Game thread: plays the weapon's clip as if it sounded at (x, y) in the stage, with the distance
// and the sound effect volume the game would use. The clip `player` started before fades out, so that a
// chain of specials does not pile up.
void PlayAt(uint32_t weapon, uint32_t player, float x, float y);

// Game thread: the game set the volume (0..127) of one of its sound categories.
void OnCategoryVolume(uint32_t category, uint32_t volume);

}  // namespace harmony::weapon_sound
