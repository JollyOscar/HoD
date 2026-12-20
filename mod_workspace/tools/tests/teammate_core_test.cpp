// Offline unit test for the teammate locator arrow rules (src/teammate_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/teammate_core_test.cpp -o teammate_core_test   (one line)
//   ./teammate_core_test

#include "teammate_core.h"

#include <cstdio>
#include <limits>

using namespace harmony::teammates;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

int main() {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  CHECK(!ShouldShow(100.0f, 50.0f, false), "close teammate: no arrow");
  CHECK(ShouldShow(kShowDistance, 0.0f, false), "at the threshold: arrow");
  CHECK(ShouldShow(-300.0f, -400.0f, false), "500 away diagonally: arrow");
  CHECK(!ShouldShow(300.0f, 0.0f, false), "300 away alive: no arrow");
  CHECK(ShouldShow(300.0f, 0.0f, true), "300 away and down: arrow");
  CHECK(!ShouldShow(100.0f, 0.0f, true), "down but right here: no arrow");
  CHECK(!ShouldShow(nan, 0.0f, false) && !ShouldShow(0.0f, inf, true), "junk offsets: no arrow");
  CHECK(!ShouldShow(3e38f, 3e38f, false), "overflowing distance: no arrow");

  CHECK(AcceptUpdate(false, 0, 0.0, 1), "first packet accepted");
  CHECK(AcceptUpdate(true, 5, 0.1, 6), "newer seq accepted");
  CHECK(!AcceptUpdate(true, 5, 0.1, 5), "same seq dropped");
  CHECK(!AcceptUpdate(true, 5, 0.1, 4), "reordered older seq dropped");
  CHECK(AcceptUpdate(true, 500, kStaleSeconds + 0.5, 1), "restarted counter accepted once stale");

  CHECK(ValidCoord(1234.0f, -56.0f), "normal coords valid");
  CHECK(!ValidCoord(nan, 0.0f) && !ValidCoord(0.0f, 2e6f), "junk coords rejected");

  if (g_fail == 0) std::printf("teammate_core_test: all checks passed\n");
  return g_fail == 0 ? 0 : 1;
}
