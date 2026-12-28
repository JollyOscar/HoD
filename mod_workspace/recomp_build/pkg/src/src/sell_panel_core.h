// Where the Sell Extras panel goes on the Make preparations screens and how much of its list fits there (DrawSellPanel in
// mod_extras.cpp), kept free of Dear ImGui so it can be tested offline (mod_workspace/tools/tests/sell_panel_core_test.cpp).
//
// The six player cards stand at the left edge and the menus on both pages of the book. What is left is an ornament: in the co-op
// lobby the lower one of the right page, in single player the one at the bottom of the left page.
#pragma once

#include <algorithm>

namespace harmony::sell_panel {

struct Box {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

// In the game's 1280 x 720 menu units, measured on pictures of both screens.
constexpr Box kCards{64.0f, 64.0f, 242.0f, 636.0f};     // the players' cards with the button hints above them
constexpr Box kLobby{812.0f, 468.0f, 400.0f, 138.0f};   // pages 12 (host) and 13 (guest): between Shop and OK
constexpr Box kSolo{340.0f, 512.0f, 420.0f, 160.0f};    // page 40: under the chapter's scroll

constexpr int kSoloPage = 40;

// The free place in the window. `ui`: where the game draws its menus (widescreen::FrameFor).
inline Box PlaceFor(int page, const Box& ui) {
  const Box& b = page == kSoloPage ? kSolo : kLobby;
  const float sx = ui.w / 1280.0f, sy = ui.h / 720.0f;
  return {ui.x + b.x * sx, ui.y + b.y * sy, b.w * sx, b.h * sy};
}

// The panel's text, measured at the player's own size for it.
struct Content {
  float line = 0.0f;       // a line with the space under it
  float separator = 0.0f;  // a separator with the space under it
  float pad_x = 0.0f, pad_y = 0.0f;  // the window's padding, one side
  int names = 0;           // items that can be listed
  bool rest = false;       // there are more than those
  float widest = 0.0f;     // the widest item, with its count and price
  float gap = 0.0f;        // between two columns
  float title = 0.0f, hint = 0.0f;   // widths of the first line and of what is never sold
  float total = 0.0f, key = 0.0f;  // widths of "9 item(s) for 5550 G" and "Press F12 to sell"
  int extra = 0;           // other lines (gold cap, result of the last sale)
};

struct Fit {
  float text = 1.0f;      // text size on top of the player's own
  int columns = 1;
  int names = 0;          // items listed
  bool more = false;      // "...and N more" under them
  bool hint = false;      // the two lines on what is never sold
  bool one_line = false;  // total and key side by side
};

constexpr float kSmallestText = 0.6f;

inline Fit FitTo(const Box& place, const Content& c) {
  Fit f;
  const auto one_line = [&](float text) { return (c.total + c.gap + c.key) * text + c.pad_x * 2.0f <= place.w; };
  // Title, separator, total and key: always there.
  const auto least = [&](float text) {
    return c.pad_y * 2.0f + c.separator + c.line * text * static_cast<float>((one_line(text) ? 2 : 3) + c.extra);
  };
  while (f.text > kSmallestText && (least(f.text) > place.h || c.title * f.text + c.pad_x * 2.0f > place.w)) f.text = std::max(kSmallestText, f.text - 0.05f);
  f.one_line = one_line(f.text);
  if (c.names <= 0 || !(c.line > 0.0f)) return f;
  if ((c.widest * 2.0f + c.gap) * f.text + c.pad_x * 2.0f <= place.w) f.columns = 2;
  // The list has a separator of its own.
  const int lines = std::max(0, static_cast<int>((place.h - least(f.text) - c.separator) / (c.line * f.text)));
  const int all = (c.names + f.columns - 1) / f.columns + (c.rest ? 1 : 0);
  if (all <= lines) {
    f.names = c.names;
    f.more = c.rest;
    f.hint = all + 2 <= lines && c.hint * f.text + c.pad_x * 2.0f <= place.w;
  } else if (lines > 1) {
    f.names = std::min(c.names, (lines - 1) * f.columns);
    f.more = true;
  }
  return f;
}

}  // namespace harmony::sell_panel
