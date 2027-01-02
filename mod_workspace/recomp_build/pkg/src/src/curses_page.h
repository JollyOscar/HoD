// The pages X opens on chapter select: the curses, for whoever decides (solo or host), not in Survival; on the practice row the
// practice room's options; on the daily challenge nothing. They look like a page of
// the game's own (curses_page_view.h) and are played with the game's own buttons. The curses themselves: curses.h.
#pragma once

#include <cstdint>

struct ImGuiIO;
struct PPCContext;

namespace harmony::curses_page {

void OnSelectOpened();  // game thread: chapter select was opened anew
// Game thread, before each step of chapter select. True = the page has the player's attention, so the game must not take this step.
bool OnSelectStep(PPCContext& ctx, uint8_t* base, uint32_t page);
void Draw(ImGuiIO& io);  // UI thread
bool IsShown();  // any thread: the page is on the screen (the tier bar would lie on its top line)

}  // namespace harmony::curses_page
