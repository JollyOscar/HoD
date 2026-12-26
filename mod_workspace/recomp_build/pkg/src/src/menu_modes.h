// harmonyrecomp - Boss Rush and Endless as two rows under the last chapter of the game's chapter select.
// Picking one only marks it; the run begins with the game's own Start the Game.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <rex/ppc/context.h>

#include "menu_modes_core.h"

namespace harmony::menu_modes {

// Chapter select, called by menu_tiers: before / after the game opens it, every step of
// it, a chapter was picked, the difficulty on it changed (the rows show the best run on it).
void OnSelectOpening(uint8_t* base);
void OnSelectOpened(uint8_t* base);
void OnSelectTick(uint8_t* base, uint32_t page);
void OnSelectPicked(uint8_t* base, uint32_t page);
void OnSelectStepChanged(PPCContext& ctx, uint8_t* base, uint32_t page);

// The solo (40), host (12) and guest (13) preparation screens have just written their chapter.
void OnPrepText(PPCContext& ctx, uint8_t* base, uint32_t screen, int page);
// A solo or host preparation screen is on its way into the stage. by_player: not the mod's own launch.
void OnStart(uint8_t* base, int page, bool by_player);
void OnMainMenu();
// Game thread, every frame, menus and stages
void OnMainLoopTick();

// The host tells its guests what is picked, for their screens only (extras sideband).
constexpr uint8_t kPktMenuMode = 14;
void OnNetPacket(const uint8_t* data, size_t len);

// Writes a text of the game's (a widget of one of its pages); returns how many lines it takes there.
uint32_t SetText(PPCContext& ctx, uint8_t* base, uint32_t widget, const std::string& words);

// Test driver: the chapter number of the row the hand is on (31 Boss Rush, 32 Endless), 0 = not open.
int TestRow();

}  // namespace harmony::menu_modes
