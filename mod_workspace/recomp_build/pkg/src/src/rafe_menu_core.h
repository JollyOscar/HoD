// Rafe's cards on the game's own Offensive Gear page: what stands in each row, the texts, the icons. The page itself is the game's.
// Cards, names and numbers: rafe_cards_core.h. Offline test: tools/tests/rafe_menu_core_test.cpp. Engine side: rafe_menu.cpp.
//
//   X whip   Y empty (it takes the previous Suit)   RB the Suit in his hand, A = the next one   B, Up, Forward, Down + B his Arcana
//   the row under RB: his subweapon (Up + X). It is a real item in the slot of Up + B, which the game throws from; the row is the
//   one of Soma's ability soul, empty for everybody else. A there opens the game's own list for the slot of Up + B.
//
// To the page a card is an item of the spirit category, as Sorin's skills are. A card he doesn't have leaves its row empty.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "icon_sheet_core.h"
#include "rafe_cards_core.h"

namespace harmony::rafe_menu {

using namespace harmony::rafe;

constexpr uint32_t kSlots = 5;  // 8..12: the four Arcana and the Suit in hand
constexpr uint32_t kSubweaponRowSlot = 13, kSubweaponRow = 3, kRowOfItsList = 5;  // the row shown, and the one whose list is opened
constexpr uint32_t GidOf(int card) { return card < 0 ? 0u : kCategoryGid + IdOf(card); }  // 0 = an empty slot
constexpr int CardOfGid(uint32_t gid) { return gid < kCategoryGid ? -1 : CardOfId(gid - kCategoryGid); }

// The card in a slot, -1 = none. `level(card)`: copies he has, 0 = not his.
template <typename Level>
constexpr int CardInSlot(uint32_t slot, Suit in_hand, Level&& level) {
  const int card = slot == kSuitSlot ? CardOf(in_hand) : CardOf(ArcanaInSlot(slot));
  return card >= 0 && level(card) > 0 ? card : -1;
}

// The Suit after `now` that he has; `now` when there is no other, the first he has when he holds none.
template <typename Level>
constexpr Suit NextSuit(Suit now, Level&& level) {
  for (int i = 1; i <= kSuits; ++i) {
    const Suit s = static_cast<Suit>((static_cast<int>(now) + i) % kSuits);
    if (level(CardOf(s)) > 0) return s;
  }
  return now;
}

// How far the game's level bar is filled, 0..1 for level 1 to 9; below 0 = no bar.
constexpr float BarOf(int level) { return level < 1 ? -1.0f : static_cast<float>((level > kMostCopies ? kMostCopies : level) - 1) / static_cast<float>(kMostCopies - 1); }

// ---- Texts: two lines of up to 33 letters ----
// An Arcana says what it does with the Suit in his hand.
inline constexpr const char* kPairText[kArcanas][kSuits] = {
    {"With Flame: the tip of the whip\nexplodes. Best at full reach.", "With Frost: a stiff whip. Slow,\nheavy, and it hits above him.",
     "With Storm: the whip latches on.\nHold X to keep shocking."},
    {"With Flame: a rush that leaves\na burning trail.", "With Frost: a low slide on ice,\nunder attacks.",
     "With Storm: a rush through\nenemies. The hit follows."},
    {"With Flame: a pillar of fire\nin front of him.", "With Frost: ice spikes rise\nfrom the floor.", "With Storm: a spark climbs the\nwhip and bursts overhead."},
    {"With Flame: a guard. Let go to\nthrow it as a burning ring.", "With Frost: a guard. Shots\nfreeze and drop.",
     "With Storm: a guard. Each shot\ncharges the next lash."},
};
inline constexpr const char* kSuitText[kSuits] = {
    "The Suit in your hand: fire.\nA takes the next one.",
    "The Suit in your hand: ice.\nA takes the next one.",
    "The Suit in your hand: lightning.\nA takes the next one.",
};

// Text ids: package << 26 | category << 16 | index. No text file has package 41 (40 = Sorin's skills): the hook in sorin_slot.cpp asks here.
constexpr uint32_t kTextPackageOfCards = 41, kNameText = 13, kDescText = 14;
constexpr uint32_t NameId(int card) { return kTextPackageOfCards << 26 | kNameText << 16 | static_cast<uint32_t>(card); }
constexpr uint32_t DescId(int card, Suit in_hand) {
  const uint32_t suit = Is(in_hand) ? static_cast<uint32_t>(in_hand) : 0u;
  return kTextPackageOfCards << 26 | kDescText << 16 | (static_cast<uint32_t>(card) << 4 | suit);
}
constexpr const char* CardText(uint32_t top, uint32_t category, uint32_t index) {  // top = id >> 22, see sorin_text.h
  if (top != kTextPackageOfCards << 4) return nullptr;
  if (category == kNameText) return index < static_cast<uint32_t>(kCards) ? kInfo[index].name : nullptr;
  const int card = static_cast<int>(index >> 4), suit = static_cast<int>(index & 15u);
  if (category != kDescText || card >= kCards || suit >= kSuits) return nullptr;
  return Is(ArcanaOfCard(card)) ? kPairText[card][suit] : kSuitText[SuitOfCard(card)];
}

// ---- Icons: stand-ins of our own, on the game's subweapon sheet (icon00_sub.dds, cells 0..36 the game's, 120..125 Sorin's) ----
constexpr uint32_t kFirstCell = 112;
constexpr uint32_t CellOf(int card) { return kFirstCell + static_cast<uint32_t>(card); }

// The picture on the card, 6 x 10. y gold, o orange, w white, c ice blue, . the card's dark blue
inline constexpr const char* kSymbol[kCards][10] = {
    {"..yy..", "..yy..", "......", ".yyyy.", "y.yy.y", "..yy..", "..yy..", "..yy..", ".y..y.", ".y..y."},  // a man with raised arms
    {"......", "yy....", ".y....", ".yyyyy", ".yyyyy", "..yyy.", "......", ".yy.yy", ".yy.yy", "......"},  // a cart
    {"y.yy.y", "yyyyyy", ".yyyy.", ".y..y.", ".yyyy.", ".yyyy.", ".y..y.", ".yyyy.", ".yyyy.", "yyyyyy"},  // a tower
    {"......", "..yyy.", ".yy...", "yy....", "yy....", "yy....", "yy....", ".yy...", "..yyy.", "......"},  // a crescent
    {"..o...", "..oo..", ".ooo..", ".oooo.", "oooyo.", "ooyyoo", "oyyyoo", "oywwyo", ".owwo.", "..oo.."},  // a flame
    {"......", "..cc..", "c.cc.c", ".cwwc.", "ccwwcc", "ccwwcc", ".cwwc.", "c.cc.c", "..cc..", "......"},  // a snowflake
    {"...yy.", "..yy..", "..yy..", ".yy...", ".yyyy.", "...yy.", "..yy..", "..y...", ".yy...", ".y...."},  // a flash
};

constexpr icon_sheet::Icon SheetIcon(int card) {
  constexpr uint32_t kX0 = 3, kY0 = 1, kX1 = 12, kY1 = 14;  // outline; one pixel of paper inside it
  icon_sheet::Icon icon;
  icon.cell = CellOf(card);
  for (uint32_t y = kY0; y <= kY1; ++y) {
    for (uint32_t x = kX0; x <= kX1; ++x) {
      auto& at = icon.art[y * 16u + x];
      if (x == kX0 || x == kX1 || y == kY0 || y == kY1) { at = icon_sheet::Pixel(24, 16, 20); continue; }
      if (x == kX0 + 1u || x == kX1 - 1u || y == kY0 + 1u || y == kY1 - 1u) { at = icon_sheet::Pixel(236, 222, 186); continue; }
      switch (kSymbol[card][y - kY0 - 2u][x - kX0 - 2u]) {
        case 'y': at = icon_sheet::Pixel(248, 208, 88); break;
        case 'o': at = icon_sheet::Pixel(236, 104, 32); break;
        case 'w': at = icon_sheet::Pixel(255, 250, 232); break;
        case 'c': at = icon_sheet::Pixel(128, 208, 244); break;
        default: at = icon_sheet::Pixel(36, 48, 88); break;
      }
    }
  }
  return icon;
}

}  // namespace harmony::rafe_menu
