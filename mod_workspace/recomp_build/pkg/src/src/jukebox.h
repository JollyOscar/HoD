// harmonyrecomp - In-Game Jukebox (Built-in HoD/DLC + Local Custom Music + Opt-in Lobby Sync)
//
// Provides:
//   - Live playback & switching of all installed base + DLC HoD BGM tracks
//     (auto-discovered from BgmManager in guest memory).
//   - Native local custom music playback (.mp3, .wav, .flac, .ogg) from the
//     mod's music/ folder via miniaudio + stb_vorbis, cleanly auto-muting
//     native game BGM (XACT category 1) while preserving all SFX and voices.
//   - Per-context overrides (Menus/Lobby, All Bosses, and Chapters 1-11 Stage
//     and Boss themes), persisted locally in <user_data>/jukebox.toml.
//   - Opt-in Lobby Jukebox Sync + Automatic P2P Custom Music Sharing over
//     HarmonyRecomp's virtual UDP tunnel (port 47659): any opted-in player can
//     change music for everyone opted in, and custom tracks stream/cache P2P
//     automatically so teammates hear them even without having the files locally.

#pragma once

#include <filesystem>
#include <string>

struct ImGuiIO;

namespace harmony::jukebox {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& exe_dir);
void StartNetSync();
void Shutdown();

// Hotkey actions (safe to call from UI / input threads).
void NextTrackHotkey();
void PrevTrackHotkey();          // >3 s into a song: restart it; else the previous song
void TogglePlayPauseHotkey();    // nothing playing: starts a song (random with Shuffle)
void VolumeStepHotkey(int delta_pct);
void ToggleShuffleHotkey();
void ToggleRepeatHotkey();       // Repeat song on/off (off = the next song plays at the end)
void ToggleMiniPlayerHotkey();   // mini player off <-> last mode

// Mini music player overlay (id "##hrmod_music_player", movable through ui_layout). Drawn every
// frame by the extras HUD dialog. Its buttons take mouse clicks (not while the layout is unlocked).
void DrawMiniPlayer(ImGuiIO& io);
void SetMenuOpen(bool open);  // F6 settings window opened/closed
// Numpad +: keyboard/mouse mode hands the mouse to the player (the game gets no keyboard/mouse
// input meanwhile; the app owns the dialog that does that). Shows the player and a hint.
void SetMouseMode(bool on);
// F6 > HUD: the "Mini music player" mode combo. True when changed.
bool DrawMiniPlayerSettings();

// Test driver (testbot `jukebox` action): one-line state, and the mini player's transport calls
// (op = play <index> | play_pause | next | prev | seek <sec> | shuffle | repeat | volume <pct> | rescan).
std::string DescribeForTest();
std::string TestCommand(const std::string& op, float arg);

// "Jukebox" tab inside the F6 Settings menu.
class JukeboxTab {
 public:
  JukeboxTab() = default;
  void Draw();

 private:
  char custom_filter_[128] = {};
  char builtin_filter_[128] = {};
  char lobby_filter_[128] = {};
  int sub_tab_ = 0;  // 0=Custom, 1=Built-in HoD/DLC, 2=Stage & Boss Overrides, 3=Lobby Songs
};

}  // namespace harmony::jukebox
