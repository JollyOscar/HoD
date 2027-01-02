#pragma once

#include <cstdint>

#include "rafe_menu_core.h"

struct PPCContext;

// Rafe's cards on the game's Offensive Gear page (rafe_menu.cpp). Nothing here does anything while another character is chosen.
namespace harmony::rafe_menu {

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
  uint32_t real_[kSlots]{}, real_row_ = 0;
};

// Around the page's own step (sub_823F3498, hooked in sorin_skills.cpp). `row_slot` = the equipment slot of the row he is on.
void BeforeStep(uint8_t* base, uint32_t row_slot);
void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t page);
// Before the game builds the page (sub_823F3010, `session` holds the row to start on): back from his subweapons, back to their row.
void BeforePage(uint8_t* base, uint32_t session);
// Inside that step, asked by the game's "was this button pressed": true = the game must not see it. On the Suit, A takes the next one.
bool HidesPress(PPCContext& ctx, uint8_t* base);

uint32_t MpOf(int card);

// Once a frame: without a whip he would fight with bare hands, which his code has no moves for. His first whip goes back into his hand.
void OnMainLoopTick(uint8_t* base);

}  // namespace harmony::rafe_menu
