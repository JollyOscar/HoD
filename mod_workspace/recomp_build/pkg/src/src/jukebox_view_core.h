// The music player's look: the parts without Dear ImGui (jukebox_view.cpp draws it).
// Offline test: mod_workspace/tools/tests/jukebox_view_core_test.cpp
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace harmony::jukebox_view {

// Saved as a number in jukebox.toml (player_look): only append.
enum class Look : int { kBrass = 0, kParchment = 1, kModern = 2, kCount = 3 };
inline constexpr const char* kLookNames[] = {"Brass", "Parchment", "Modern"};

// A number from the settings file; anything unknown (a newer version's look) is the default.
inline Look LookFrom(int64_t v) { return v >= 0 && v < static_cast<int64_t>(Look::kCount) ? static_cast<Look>(v) : Look::kBrass; }

inline constexpr float kStaysOpen = 0.35f;     // seconds after the mouse has left, so that it doesn't flicker at the edge
inline constexpr float kShowsChange = 2.5f;    // seconds after a key (volume, shuffle...), whose effect only the open player shows
inline constexpr float kRestingMouse = 5.0f;   // a mouse left lying on it doesn't keep it open for a controller player

struct Opening {
  bool menu = false;        // F6 is open, or Numpad + gave the player the mouse
  bool editing = false;     // F6 > HUD > Unlock layout: it is placed at its full size
  bool dragging = false;    // the seek or volume bar is held
  float since_hover = 1e9f;
  float since_moved = 1e9f;  // the mouse, anywhere
  float since_key = 1e9f;
};
// The small player (song and time) opens to all its buttons.
inline bool ShowsAll(const Opening& o) {
  return o.menu || o.editing || o.dragging || o.since_key < kShowsChange || (o.since_hover < kStaysOpen && o.since_moved < kRestingMouse);
}

inline std::string Clock(float seconds) {
  const int t = std::max(0, static_cast<int>(std::isfinite(seconds) ? seconds : 0.0f));
  char out[16];
  std::snprintf(out, sizeof(out), "%d:%02d", t / 60, t % 60);
  return out;
}

// The next character of UTF-8 text; '?' for a broken one.
inline uint32_t NextChar(std::string_view s, size_t& at) {
  const auto c = static_cast<uint8_t>(s[at++]);
  if (c < 0x80u) return c;
  const int more = c >= 0xF0u ? 3 : c >= 0xE0u ? 2 : c >= 0xC0u ? 1 : 0;
  uint32_t code = more == 3 ? c & 7u : more == 2 ? c & 15u : c & 31u;
  int got = 0;
  for (; got < more && at < s.size() && (static_cast<uint8_t>(s[at]) & 0xC0u) == 0x80u; ++got) code = code << 6 | (static_cast<uint8_t>(s[at++]) & 0x3Fu);
  return more > 0 && got == more ? code : U'?';
}

// Text that is too wide ends in "..."; never cut inside a character. width(text) measures it.
template <typename Width>
std::string Shorten(std::string_view text, float room, const Width& width) {
  if (width(text) <= room) return std::string(text);
  size_t low = 0, high = text.size();  // the most bytes that fit
  while (low < high) {
    const size_t mid = (low + high + 1) / 2;
    if (width(std::string(text.substr(0, mid)) + "...") <= room) low = mid;
    else high = mid - 1;
  }
  while (low > 0 && (static_cast<uint8_t>(text[low]) & 0xC0u) == 0x80u) --low;
  while (low > 0 && text[low - 1] == ' ') --low;
  return std::string(text.substr(0, low)) + "...";
}

}  // namespace harmony::jukebox_view
