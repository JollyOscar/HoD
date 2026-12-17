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

namespace harmony::jukebox {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& exe_dir);
void StartNetSync();
void Shutdown();

// Hotkey actions (safe to call from UI / input threads).
void NextTrackHotkey();
void TogglePlayPauseHotkey();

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
