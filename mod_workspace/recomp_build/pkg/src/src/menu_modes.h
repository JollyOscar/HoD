// harmonyrecomp - Boss Rush, Endless, the daily challenge and the practice room as rows under the last chapter of the game's chapter select.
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
void OnSelectTicked();
int ChapterOnRow(uint8_t* base, uint32_t page);  // of the row the hand is on: 1 to 11, or one of the rows of ours (TestRow)
bool OnDailyRow(uint8_t* base, uint32_t page);  // the hand is on the daily challenge
bool OnPracticeRow(uint8_t* base, uint32_t page);
uint32_t ChaptersOffered(uint8_t* base, uint32_t page);  // on the list on screen: bit n = chapter n
void OnPracticeChanged(PPCContext& ctx, uint8_t* base, uint32_t page);  // another boss was chosen for that row
// During that step: this press of A is on a daily challenge that this player can't play, so the game must not see it.
bool HidesPress(uint32_t button);
void OnSelectPicked(uint8_t* base, uint32_t page);
void OnSelectStepChanged(PPCContext& ctx, uint8_t* base, uint32_t page);

// The solo (40), host (12) and guest (13) preparation screens have just written their chapter.
void OnPrepText(PPCContext& ctx, uint8_t* base, uint32_t screen, int page);
// A solo or host preparation screen is on its way into the stage. by_player: not the mod's own launch.
void OnStart(PPCContext& ctx, uint8_t* base, int page, bool by_player);
void OnMainMenu();
// The day of the daily challenge that is picked or being played, also as a guest of the host's. 0 = none.
int DailyDay();
// A stage ended and the game has worked out its records: `scene` = the stage scene, `score` = the whole score.
void OnStageRecords(uint8_t* base, uint32_t scene, int32_t score);
// Game thread, every frame, menus and stages
void OnMainLoopTick();

// The host tells its guests what is picked, for their screens only (extras sideband).
constexpr uint8_t kPktMenuMode = 14;
void OnNetPacket(const uint8_t* data, size_t len);

// Writes a text of the game's (a widget of one of its pages); returns how many lines it takes there.
uint32_t SetText(PPCContext& ctx, uint8_t* base, uint32_t widget, const std::string& words);

// Test driver: the chapter number of the row the hand is on (29 Boss Rush, 30 Endless, 31 daily, 32 practice), 0 = not open.
int TestRow();

}  // namespace harmony::menu_modes
