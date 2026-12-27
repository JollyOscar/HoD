// Offline test of the Database row between the game's rows. Build and run:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/database_row_core_test.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <initializer_list>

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

int main() {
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
