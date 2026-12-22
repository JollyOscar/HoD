#pragma once

struct ImGuiIO;

// Enemy cards in the game's own Monster Compendium: a small card next to each enemy, full when its
// card is owned, empty when it is not. Blue = regular enemy, green = mini boss
// (Ch10/11), gold = boss. Display only, local only. The collection itself: cards.h.
namespace harmony::card_icons {

void Draw(ImGuiIO& io);

}  // namespace harmony::card_icons
