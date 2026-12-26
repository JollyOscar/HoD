#pragma once

#include "cards_core.h"

struct ImDrawList;
struct ImGuiIO;

// Enemy cards in the game's own Monster Compendium: a small card next to each enemy, full when its
// card is owned, empty when it is not. Blue = regular enemy, green = mini boss
// (Ch10/11), gold = boss. The empty page next to the list shows the blue card rewards. Display only, local only. The collection itself: cards.h.
namespace harmony::card_icons {

void Draw(ImGuiIO& io);
// One card, 12 x 12 art pixels of `px` screen pixels, from its upper left corner.
void DrawCard(ImDrawList* dl, float x, float y, float px, cards::Kind kind, bool owned, float alpha);

}  // namespace harmony::card_icons
