// Which row the hand is on, with ours between two of the game's: see database_row.h. No game types here, so that it can be tested alone
// (tools/tests/database_row_core_test.cpp).
#pragma once

namespace harmony::database_row {

inline constexpr int kGameRows = 10;
inline constexpr int kRowAbove = 4;  // Item Compendium. While the hand is on our row, the game believes it is here

// Where each row stands, in the 1920 x 1080 units of the game's table. Its own: 548, then every 44.
inline constexpr float kFirstY = 546.0f, kPitch = 40.0f, kGameFirstY = 548.0f, kGamePitch = 44.0f;
constexpr float RowY(int place) { return kFirstY + kPitch * static_cast<float>(place); }  // place 0..10 on the page
constexpr int PlaceOf(int game_row) { return game_row <= kRowAbove ? game_row : game_row + 1; }
inline constexpr int kOurPlace = kRowAbove + 1;

struct Hand {
  bool ours = false;   // on our row
  int row = 0;         // what the game must believe
  bool moved = false;  // to our row, or from it back to the row above: the game put the hand somewhere else
};

// The game took a step and moved the hand from `before` to `after` (one row, or round the ends).
constexpr Hand Step(bool ours, int before, int after) {
  if (before == after) return {ours, after, false};
  if (ours) {
    if (after == kRowAbove - 1) return {false, kRowAbove, true};  // up: to the Item Compendium, not past it
    return {false, after, false};                                 // down: where the game went is right
  }
  const bool past = (before == kRowAbove && after == kRowAbove + 1) || (before == kRowAbove + 1 && after == kRowAbove);
  if (past) return {true, kRowAbove, true};
  return {false, after, false};
}

}  // namespace harmony::database_row
