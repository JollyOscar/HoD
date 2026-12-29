// Draws the music player: the small one on the screen and the Jukebox tab in F6, in three looks (Brass, Parchment, Modern).
// Dear ImGui only, no engine: jukebox.cpp says what is playing and does what was pressed.
//
// The letters of Brass and Parchment and the paper of Parchment are read from the player's own game files (book::Art); Modern uses
// Windows' own Segoe UI. Names with other letters (Japanese...) fall back to the overlay's font. Nothing of these is shipped.
// Pictures without the game: tools/imgui_checks/run_jukebox_view.py
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "book_canvas.h"
#include "jukebox_view_core.h"

namespace harmony::jukebox_view {

enum class Do {
  kNothing, kPrev, kPlayPause, kNext, kShuffle, kRepeat, kVolume, kSeek, kGameMusic, kSource,
  // The tab's own.
  kSaveSong, kFetchSong, kCancelSave, kLobbySync, kLobbyShare, kClearCache, kPlayMode, kOpenFolder, kRescan,
  kAllOn, kAllOff, kTick, kPlaySong,  // list
  kOverride, kClearOverrides,         // slot, list, index (-1: the game's own)
  kRefreshLobby, kFetchAll, kFetchLobby, kLook, kMiniMode, kHodSeconds,
};
enum List { kMine = 0, kHod = 1 };
struct Press {
  Do what = Do::kNothing;
  float value = 0.0f;
  int index = -1, list = kMine, slot = 0;
};

struct Player {
  std::string title;
  std::string sub;   // instead of the time bar, for music that has none
  std::string note;  // to the right of the title: whose music it is
  float pos = 0.0f, len = 0.0f;  // len 0 = no time bar
  bool playing = false;  // the button in the middle shows Pause
  bool paused = false;
  bool ours = false;     // a jukebox song, not the game's own music
  bool shuffle = false, repeat = false, pinned = false;
  int volume = 75, source = 0;
  bool mouse_hint = false;
};

struct Song {
  std::string_view name, tag;
  bool shuffled = true, playing = false;
};
enum class Got { kNo, kOwned, kSaving, kQueued };
struct LobbySong {
  std::string_view from, name;
  float mb = 0.0f;
  Got got = Got::kNo;
};
struct Load {
  bool on = false;
  float part = 0.0f;
  std::string words;
};
struct Slot {
  std::string_view heading, name;  // a heading is drawn when it isn't empty
  std::string song;                // empty: the game's own
};
struct Tab {
  Player now;
  std::string where;
  bool can_save = false, can_fetch = false;
  Load sync, save;
  bool lobby_sync = false, lobby_share = true, online = false;
  std::string room;  // empty: no line
  int cached = 0, missing = 0;
  int play_mode = 0;
  std::vector<const char*> play_modes;
  std::string folder;
  std::vector<Song> songs[2];
  std::vector<Slot> slots;
  std::vector<LobbySong> lobby;
  Look look = Look::kBrass;
  int mini_mode = 2, hod_seconds = 180;
};
// What stays from frame to frame.
enum class Page { kMine, kHod, kOverrides, kLobby, kPlayer };
struct TabState {
  Page page = Page::kMine;
  bool opened_lobby = false;  // the page was opened this frame
  char find[3][128] = {};
};

// Tells where pictures and letters come from; art may be null (no screen yet). Reads the files once, so call it early.
void Prepare(book::Art* art);
// Dear ImGui's textures are gone (shutdown).
void Clear();
// Other places to look for the two typefaces first (the pictures without the game).
void SetTypefaces(const std::string& serif, const std::string& plain, const std::string& plain_bold);

ImVec2 PlayerSize(bool all, bool hint, float scale);
// Fills the window that is open now.
Press DrawPlayer(const Player& p, Look look, bool all, float scale, float alpha, bool takes_mouse, bool* held);

std::vector<Press> DrawTab(const Tab& tab, TabState& state);

}  // namespace harmony::jukebox_view
