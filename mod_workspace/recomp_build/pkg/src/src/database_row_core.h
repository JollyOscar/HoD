// Which row the hand is on, with ours between two of the game's, and whose texts are whose: see database_row.h. No game types here, so that it can
// be tested alone (tools/tests/database_row_core_test.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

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
// Ours is between `above` and `below`, which is the first row when the hand goes round the end there.
constexpr Hand Step(bool ours, int before, int after, int above = kRowAbove, int below = kRowAbove + 1) {
  if (before == after) return {ours, after, false};
  if (ours) {
    if (after == above - 1) return {false, above, true};  // up: to the row above, not past it
    return {false, after, false};                                 // down: where the game went is right
  }
  const bool past = (before == above && after == below) || (before == below && after == above);
  if (past) return {true, above, true};
  return {false, after, false};
}

// One of our texts: the game's widget, and the two objects behind it (widget -> holder -> object). object 0 = the game has destroyed it.
struct Text {
  uint32_t widget = 0, holder = 0, object = 0;
  bool shows = false;  // what its page last asked for
};

// Our row on one page
struct Row {
  uint32_t screen = 0;
  int menu = 0;         // which of the menus (prestige_rows.cpp)
  Text black, red;
  bool on = false;      // the hand is on it
  bool opened = false;  // the database was opened from here
  int before = 0;       // the game's row before its step
  int quiet = 0;        // frames since its page was last there

  bool Quiet() const;
};

// All texts share one draw list, so one that is forgotten while it shows stays on every menu after it. A page that is there steps and draws every
// frame. One that is not, whatever took it away, must not leave its texts on the screen: after this many frames they are hidden.
inline constexpr int kQuietFrames = 15;
inline bool Row::Quiet() const { return quiet >= kQuietFrames; }

// The rows of all pages that were made and not yet taken down. A second page can be made before the first is gone, so each keeps its own.
class Rows {
 public:
  Row* Find(uint32_t screen) {
    const auto row = std::find_if(rows_.begin(), rows_.end(), [screen](const Row& r) { return r.screen == screen; });
    return screen && row != rows_.end() ? &*row : nullptr;
  }
  void Add(const Row& row) { rows_.push_back(row); }
  Row Take(uint32_t screen) {  // screen 0 = there was none
    Row taken;
    if (const Row* row = Find(screen)) {
      taken = *row;
      rows_.erase(rows_.begin() + (row - rows_.data()));
    }
    return taken;
  }
  // The page is there. True: its texts were hidden and must come back.
  bool Seen(uint32_t screen) {
    Row* row = Find(screen);
    if (!row) return false;
    const bool was_quiet = row->Quiet();
    row->quiet = 0;
    return was_quiet;
  }
  // Once a frame. hide(row): its page is not there any more.
  template <class Hide>
  void Frame(Hide hide) {
    for (Row& row : rows_) {
      if (!row.Quiet() && ++row.quiet == kQuietFrames) hide(row);
    }
  }
  // The game destroyed this text object, whoever asked for it: never touch its widget again.
  void Destroyed(uint32_t object) {
    for (Row& row : rows_) {
      for (Text* text : {&row.black, &row.red}) {
        if (object && text->object == object) text->object = 0;
      }
    }
  }
  bool HandOnRow() const {
    return std::any_of(rows_.begin(), rows_.end(), [](const Row& row) { return row.on && !row.Quiet(); });
  }
  size_t size() const { return rows_.size(); }
  const std::vector<Row>& All() const { return rows_; }

 private:
  std::vector<Row> rows_;
};

}  // namespace harmony::database_row
