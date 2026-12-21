// Mastery level-up popup (local only: no packets, nothing host-synced).
//
// Use-based mastery (Jonathan / Julius / Richter / Simon subweapons, Shanoa's glyphs, Yoko's
// spells, Maria's beasts: item categories 5, 9, 10, 11) gains XP only in sub_8245D008, which
// mod_tiers hooks. The hook reads the item's level before and after the game adds the XP and
// calls OnMasteryLevelUp when it rose, so a level gained from a duplicate copy (a chest, a drop,
// the shop) never shows: those go through other code. Copy-based items (Soma's souls, Alucard's
// dark magic, Charlotte's spells) have no XP and never show either.
//
// The game only adds XP for this client's own player (the save it writes is local), so teammates'
// level ups are not shown.

#pragma once

#include <cstdint>
#include <filesystem>

struct ImGuiIO;
struct PPCContext;

namespace harmony::level_up {

// Startup: remembers user_data/hrmod/ for the custom jingle file and the game's data/hrmod/
// for the bundled "What!?" jingle (level_up_what.mp3, shipped in the release package, not in git).
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void Shutdown();
// Startup, once logging is up (OnPostSetup): which jingle files were found. Init runs before
// the log file exists, so anything it logged would be lost.
void LogStatus();

// Game thread: the use-based item with global id `gid` reached `level` (2..9) through XP.
// Queues the jingle (custom file, or the game's SE_SYS_LEVELUP on the next main loop tick).
void OnMasteryLevelUp(uint32_t gid, int level);

// Game thread, every frame (jukebox main loop hook): plays a queued game-sound jingle, outside
// the hit code that raised the level. Several level ups in one frame play it once.
void OnMainLoopTick(PPCContext& ctx, uint8_t* base);

// Settings (persisted by mod_extras in its extras TOML, F6 > HUD). Atomic.
bool Enabled();
void SetEnabled(bool on);
// The jingle, first found: user_data/hrmod/level_up.wav|.ogg|.mp3|.flac (the player's own),
// the bundled "What!?" clip when WhatEnabled() and the file was shipped (both own volume slider),
// otherwise the game's own SE_SYS_LEVELUP sound effect (follows the game's SFX volume).
bool SoundEnabled();
void SetSoundEnabled(bool on);
bool WhatEnabled();  // use the bundled "What!?" clip (default on)
void SetWhatEnabled(bool on);
int SoundVolume();  // 0..100, custom file / "What!?" clip only
void SetSoundVolume(int pct);
// F6 > HUD: the checkboxes, the volume slider and a Test button. Returns true when changed.
bool DrawSettings();

// ImGui thread, outside the extras mutex: draws the popup ("##hrmod_level_up" in ui_layout).
void Draw(ImGuiIO& io);

// Test bed: level ups seen since start (counted even when the popup is off).
int TestCount();

}  // namespace harmony::level_up
