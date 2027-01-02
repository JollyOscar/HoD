// The Database row in the menu with the compendiums (page 17: the preparation screens of the lobby, and the grimoires in a stage), right under the Item
// Compendium. The game has ten rows there; they stand a little closer together so that an eleventh fits. Display only, not host-synced.
#pragma once

#include <cstdint>

struct PPCContext;

namespace harmony::database_row {

// Around the game's own functions, on the game's thread
void BeforePage(uint8_t* base);                                    // before the page is made: moves the rows
void OnPage(PPCContext& ctx, uint8_t* base, uint32_t screen);      // the page is made: adds the row
bool BeforeStep(PPCContext& ctx, uint8_t* base, uint32_t screen);  // true = the database has the player's attention, so the page must not take this step
void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t screen);
void OnThere(uint8_t* base, uint32_t screen);  // every step of the page, also one that it doesn't take

void OnFrame(uint8_t* base);            // game thread, every frame, menus and stages: hides the row of a page that is not there any more
void OnTextDestroyed(uint32_t object);  // the game destroys this text object (special_items.cpp has the hook)

bool HandOnRow();  // test driver

}  // namespace harmony::database_row
