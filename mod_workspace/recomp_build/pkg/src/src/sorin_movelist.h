#pragma once

// Sorin's move list: F6 > Character > Sorin's Moves, listed only when this install has him (mod_extras.cpp).
// Display only, nothing saved or sent. The words and numbers are in sorin_movelist_core.h, built from the
// numbers his moves use (sorin_moves_core.h, sorin_gear_core.h).
namespace harmony::sorin_movelist {

// UI thread. `playing_him` = the local player is Sorin right now (a line at the top says so).
void DrawPanel(bool playing_him);

}  // namespace harmony::sorin_movelist
