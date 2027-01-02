// Offline test for the controller reading of the mod's pages (src/ui_pad_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/ui_pad_core_test.cpp -o /tmp/t && /tmp/t
#include "ui_pad_core.h"

#include <cstdio>

using namespace harmony::ui_pad;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

int main() {
  Reader r;
  Pad out;
  int reads = 0;
  Pad now;
  bool there = true;
  const auto read = [&](Pad* p) {
    ++reads;
    if (there) Merge(p, now);
    return there;
  };

  // Nothing read yet and not allowed to wait: no controller, and nothing is asked.
  CHECK(!r.Get(false, read, &out));
  CHECK(reads == 0 && out == Pad{});

  // A normal paint reads.
  now = {0x1000, 5, -6};
  CHECK(r.Get(true, read, &out));
  CHECK(reads == 1 && out == now);

  // A paint inside a sent message never asks and keeps a held button held.
  now = {};
  CHECK(r.Get(false, read, &out));
  CHECK(reads == 1 && (out == Pad{0x1000, 5, -6}));

  // The next normal paint has the news; nothing sticks.
  CHECK(r.Get(true, read, &out));
  CHECK(reads == 2 && out == Pad{});

  // Controller unplugged: gone, also for the paint after that.
  now = {0x2000, 1, 1};
  r.Get(true, read, &out);
  there = false;
  CHECK(!r.Get(true, read, &out));
  CHECK(out == Pad{});
  CHECK(!r.Get(false, read, &out));

  // Several controllers: all buttons, the stick pushed furthest (also at the end of its way, -32768).
  Pad all{0x0001, 100, -200};
  Merge(&all, {0x0010, -32768, 150});
  CHECK((all == Pad{0x0011, -32768, -200}));

  if (g_fail == 0) std::printf("ui_pad_core: all checks passed\n");
  return g_fail ? 1 : 0;
}
