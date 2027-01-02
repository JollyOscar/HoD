// Offline test of the Database row between the game's rows. Build and run:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/database_row_core_test.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <initializer_list>
#include <set>

#include "database_row_core.h"

using namespace harmony::database_row;

int g_failed = 0;
void Check(bool ok, const char* what) {
  if (ok) return;
  std::printf("FAIL: %s\n", what);
  ++g_failed;
}

// The game's own step: one row, round the ends; without martial arts it passes over row 2.
int GameMove(int row, int way, bool martial_arts) {
  row = (row + way + kGameRows) % kGameRows;
  return row == 2 && !martial_arts ? row + way : row;
}

// The game's draw list and pages, as far as our two texts go. A widget's number is also its object's.
struct Game {
  Rows rows;
  std::set<uint32_t> alive, showing;
  uint32_t next = 1;
  int bad = 0;  // touched a text that is gone

  void Hide(const Text& text) {
    if (!text.object) return;
    if (!alive.count(text.widget)) ++bad;
    showing.erase(text.widget);
  }
  void Destroy(uint32_t widget) {
    if (!alive.erase(widget)) ++bad;
    showing.erase(widget);
    rows.Destroyed(widget);
  }
  void Make(uint32_t screen) {
    const Row old = rows.Take(screen);
    Hide(old.black);
    Hide(old.red);
    Row row;
    row.screen = screen;
    for (Text* text : {&row.black, &row.red}) {
      text->widget = text->object = next++;
      alive.insert(text->widget);
    }
    rows.Add(row);
  }
  void Draw(uint32_t screen, bool shown = true) {
    rows.Seen(screen);
    if (Row* row = rows.Find(screen)) shown ? (void)showing.insert(row->black.widget) : (void)showing.erase(row->black.widget);
  }
  void TakeDown(uint32_t screen) {
    const Row row = rows.Take(screen);
    for (const Text& text : {row.black, row.red}) {
      if (text.object) Destroy(text.widget);
    }
  }
  void Frames(int count, uint32_t screen = 0) {
    for (int i = 0; i < count; ++i) {
      if (screen) Draw(screen);
      rows.Frame([this](const Row& row) { Hide(row.black), Hide(row.red); });
    }
  }
};

void TestLeftBehind() {
  constexpr uint32_t kA = 0x1000u, kB = 0x2000u;
  {
    Game g;
    g.Make(kA);
    g.Frames(100, kA);
    Check(g.showing.size() == 1, "the label shows for as long as its page is there");
    g.TakeDown(kA);
    Check(g.alive.empty() && g.rows.size() == 0, "the usual way out frees both texts");
    g.TakeDown(kA);
    Check(g.bad == 0, "taken down twice: freed once");
  }
  {
    Game g;
    g.Make(kA);
    g.Draw(kA);
    g.Make(kB);  // before the first is gone
    g.Draw(kB);
    g.TakeDown(kA);
    Check(g.alive.size() == 2 && g.showing.size() == 1, "two pages at once: the first takes its own texts with it, the second keeps its own");
    g.TakeDown(kB);
    Check(g.alive.empty() && g.showing.empty() && g.bad == 0, "and nothing is left after the second");
  }
  {
    Game g;
    g.Make(kA);
    g.Frames(5, kA);
    g.Frames(kQuietFrames);
    Check(g.showing.empty(), "a page that went away without being taken down leaves nothing on the screen");
    Check(g.rows.Seen(kA), "it was only standing still: its texts come back");
    Check(!g.rows.Seen(kA), "once");
    g.Frames(kQuietFrames - 1);
    Check(!g.rows.Seen(kA), "a short pause hides nothing");
    g.TakeDown(kA);
    Check(g.alive.empty() && g.bad == 0, "taken down late: freed, once");
  }
  {
    Game g;
    g.Make(kA);
    g.Draw(kA);
    for (const uint32_t widget : std::set<uint32_t>(g.alive)) g.Destroy(widget);  // the game cleared its whole list
    g.Frames(2 * kQuietFrames);
    g.TakeDown(kA);
    Check(g.bad == 0, "texts the game destroyed itself are never touched again");
  }
  {
    Game g;
    g.Make(kA);
    g.Draw(kA);
    g.Make(kA);  // the memory of a page that is gone, used again
    Check(g.showing.empty() && g.rows.size() == 1, "a new page in the same place: the old label is off the screen");
    g.Draw(kA);
    g.TakeDown(kA);
    Check(g.showing.empty() && g.bad == 0, "and the new one goes the usual way");
  }
  Rows rows;
  Check(!rows.Find(0) && rows.Take(0).screen == 0 && !rows.HandOnRow(), "no page, no row");
  Row row;
  row.screen = kA;
  row.on = true;
  rows.Add(row);
  Check(rows.HandOnRow(), "the hand is on our row");
  for (int i = 0; i < kQuietFrames; ++i) rows.Frame([](const Row&) {});
  Check(!rows.HandOnRow(), "not on a page that is gone");
}

// The Prestige row: between the last two rows of nine, or after the last of four, where the hand goes round the end.
void OtherMenus() {
  struct { int rows, above, below; } menus[] = {{9, 7, 8}, {4, 3, 0}};
  for (const auto& m : menus) {
    const auto walk = [&](int way) {
      bool ours = false;
      int row = 0, seen_ours = 0;
      std::set<int> seen{0};
      for (int i = 0; i < m.rows + 1; ++i) {
        const Hand hand = Step(ours, row, (row + way + m.rows) % m.rows, m.above, m.below);
        ours = hand.ours, row = hand.row;
        if (ours) ++seen_ours, Check(row == m.above && hand.moved, "on ours the game believes the row above");
        else seen.insert(row);
      }
      Check(seen_ours == 1 && static_cast<int>(seen.size()) == m.rows && row == 0 && !ours, "once round is every row and ours once");
    };
    walk(1);
    walk(-1);
    Check(Step(true, m.above, m.above, m.above, m.below).ours, "stays without a step");
  }
}

int main() {
  OtherMenus();
  TestLeftBehind();
  for (const bool martial_arts : {true, false}) {
    for (const int way : {1, -1}) {
      bool ours = false;
      int row = 0, stops = 0, place = PlaceOf(0);
      do {
        const int before = row;
        const Hand hand = Step(ours, before, GameMove(before, way, martial_arts));
        ours = hand.ours;
        row = hand.row;
        const int now = ours ? kOurPlace : PlaceOf(row);
        int want = (place + way + kGameRows + 1) % (kGameRows + 1);
        if (want == 2 && !martial_arts) want += way;
        Check(now == want, "the hand visits every row in order");
        Check(!ours || row == kRowAbove, "on our row the game believes it is on the row above");
        place = now;
        ++stops;
      } while (stops < 40 && !(row == 0 && !ours));
      Check(stops == (martial_arts ? 11 : 10), "once round");
    }
  }
  Check(Step(true, 4, 4).ours && !Step(true, 4, 4).moved, "no button: the hand stays on our row");
  Check(!Step(false, 4, 4).ours, "no button: the hand stays on the row above");
  for (int row = 1; row < kGameRows; ++row) Check(RowY(PlaceOf(row)) > RowY(PlaceOf(row - 1)), "rows from top to bottom");
  Check(RowY(kGameRows) <= kGameFirstY + kGamePitch * (kGameRows - 1) + 2.0f, "the last row stays in the box");
  if (g_failed == 0) std::printf("database_row_core: ok\n");
  return g_failed ? 1 : 0;
}
