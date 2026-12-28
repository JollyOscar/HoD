#pragma once

#include <cstdint>

#include "rafe_menu_core.h"

struct PPCContext;

// Rafe's cards on the game's Offensive Gear page (rafe_menu.cpp). Nothing here does anything while another character is chosen.
namespace harmony::rafe_menu {

// Where the cards he owns and the Suit in his hand are kept. rafe_cards.cpp sets these when it starts; until then he has the cards he
// starts with, one copy each, and the Suit is forgotten when the game closes.
struct Source {
  int (*level)(int card);     // copies he has, 0 = not his
  Suit (*suit_in_hand)();
  void (*set_suit)(Suit suit);
};
void SetSource(const Source& source);
int Level(int card);
Suit SuitInHand();

// His cards are in his skill slots of the save while this exists and he is the character of the menu. They are taken out again before
// the page function returns: nothing of it is ever in the save, his inventory or a stage.
class ShownCards {
 public:
  explicit ShownCards(uint8_t* base);
  ~ShownCards();
  ShownCards(const ShownCards&) = delete;
  ShownCards& operator=(const ShownCards&) = delete;

 private:
  uint8_t* base_;
  bool on_ = false;
  uint32_t real_[kSlots]{};
};

// Around the page's own step (sub_823F3498, hooked in sorin_skills.cpp). `row_slot` = the equipment slot of the row he is on.
void BeforeStep(uint8_t* base, uint32_t row_slot);
void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t page);
// Inside that step, asked by the game's "was this button pressed": true = the game must not see it. On the Suit, A takes the next one.
bool HidesPress(PPCContext& ctx, uint8_t* base);

uint32_t MpOf(int card);

// Once a frame: without a whip he would fight with bare hands, which his code has no moves for. His first whip goes back into his hand.
void OnMainLoopTick(uint8_t* base);

}  // namespace harmony::rafe_menu
