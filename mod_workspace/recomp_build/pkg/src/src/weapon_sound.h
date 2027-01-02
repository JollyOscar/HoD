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
inline constexpr uint32_t kSorinCuts = 0x10002u;     // and its cuts before that
// His perfect draw again (tools/gen_sorin_perfect.py): + 0..2 = its first, second and last cut hits; one of them misses.
inline constexpr uint32_t kSorinCutHit = 0x10004u;
inline constexpr uint32_t kSorinCutMiss = 0x10007u;
inline constexpr uint32_t kCrit = 0x10008u;          // a critical hit (crits.cpp), anybody's
// The rest of his sounds (sorin_sound.cpp says when), ours too: tools/gen_sorin_sounds.py.
inline constexpr uint32_t kSorinReady = 0x10010u;    // the charge is full
inline constexpr uint32_t kSorinSheathe = 0x10011u;
inline constexpr uint32_t kSorinDash = 0x10012u;
inline constexpr uint32_t kSorinFar = 0x10013u;
inline constexpr uint32_t kSorinBlades = 0x10014u;
inline constexpr uint32_t kSorinShot = 0x10015u;
inline constexpr uint32_t kSorinAwaken = 0x10016u;
inline constexpr uint32_t kSorinAwakenEnd = 0x10017u;
inline constexpr uint32_t kSorinAura = 0x10019u;     // loop: the fire while he is awakened
inline constexpr uint32_t kSorinClub = 0x1001Au;     // loop: what his ghost dances to
inline constexpr uint32_t kSorinUltimate = 0x1001Bu;  // tools/gen_sorin_ultimate.py
inline constexpr uint32_t kSorinUltReady = 0x1001Cu;  // the fifth bright diamond
inline constexpr uint32_t kSorinSlash = 0x10100u;    // + SlashOf (sorin_sound_core.h): the touch of each sword
// + a line of sorin_voice_core.h: his voice, made at startup from the player's own game files (Alucard's
// wave bank). Never written to disk. Not Ready() without that bank: then the game's voice stays.
inline constexpr uint32_t kSorinVoice = 0x10200u;

// Game thread, every step of this PC's player: where Sorins of others are heard from.
void Listener(uint32_t player, float x, float y);

// Startup: a worker thread decodes the clips and opens the audio device, so that playing one later
// reads no file and allocates nothing.
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void Shutdown();

// Any thread: this weapon has a clip and it can be played.
bool Ready(uint32_t weapon);

// Game thread: plays the weapon's clip as if it sounded at (x, y) in the stage, with the distance
// and the sound effect volume the game would use. The clip `player` started before fades out, so that a
// chain of specials does not pile up. `delay` in seconds.
void PlayAt(uint32_t weapon, uint32_t player, float x, float y, float volume = 1.0f, float delay = 0.0f);

// Game thread, every frame for as long as the loop should be heard: fades it in from `seconds` into the
// loop, follows (x, y), and fades it out when the calls stop. One loop per clip and `player`.
void KeepLoop(uint32_t weapon, uint32_t player, float x, float y, float volume, float seconds);

// Game thread: the game set the volume (0..127) of one of its sound categories.
void OnCategoryVolume(uint32_t category, uint32_t volume);

}  // namespace harmony::weapon_sound
