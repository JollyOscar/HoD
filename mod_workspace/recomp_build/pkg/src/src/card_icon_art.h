// The small enemy card: 12x12 pixels, drawn in the Monster Compendium (card_icons.cpp) and, for the pickup
// bubble (cards.cpp), on the game's weapon icon sheet (asset_patch.cpp).

#pragma once

#include <cstdint>

#include "cards_core.h"
#include "icon_sheet_core.h"

namespace harmony::card_icons {

constexpr int kArt = 12;
// a = outline, b = frame, c = light half
constexpr const char* kFull[kArt] = {
    ".....aa.....", "....abba....", "...abbbba...", ".abbcaabba..", "abbccaaaba..", "abbcccacaba.",
    ".abcacaaabba", "..abcccaabba", "..abbccabba.", "...abbbba...", "....abba....", ".....aa.....",
};

struct Rgb {
  uint8_t r, g, b;
};
struct CardColours {
  Rgb outline, frame, light;
};
constexpr CardColours kCardColours[] = {  // blue, green, gold (cards::Kind)
    {{0x09, 0x0a, 0x1a}, {0x5c, 0x76, 0xb0}, {0xf0, 0xf7, 0xfc}},
    {{0x08, 0x18, 0x0e}, {0x46, 0xa8, 0x5a}, {0xef, 0xfd, 0xeb}},
    {{0x1e, 0x0e, 0x0a}, {0xec, 0xb2, 0x34}, {0xff, 0xf8, 0xce}},
};

constexpr icon_sheet::Icon SheetIcon(cards::Kind kind) {
  icon_sheet::Icon icon;
  icon.cell = cards::IconCell(kind);
  const CardColours& colours = kCardColours[static_cast<int>(kind)];
  for (int y = 0; y < kArt; ++y) {
    for (int x = 0; x < kArt; ++x) {
      const char c = kFull[y][x];
      if (c == '.') continue;
      const Rgb& p = c == 'a' ? colours.outline : c == 'b' ? colours.frame : colours.light;
      icon.art[static_cast<size_t>((y + 2) * static_cast<int>(icon_sheet::kSize) + x + 2)] =
          icon_sheet::Pixel(p.r, p.g, p.b);
    }
  }
  return icon;
}

}  // namespace harmony::card_icons
