// Offline test for overlay placement (src/ui_layout_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/ui_layout_core_test.cpp -o /tmp/t && /tmp/t
#include "ui_layout_core.h"

#include <cmath>
#include <cstdio>

namespace core = harmony::ui_layout::core;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

int main() {
  // The case from Frank's sandbox: Endless card (520 px, centred pivot) saved at x = 0.10 of 1280.
  CHECK(Near(core::ClampAxis(128.0f, 520.0f, 0.5f, 1280.0f), 260.0f));  // left edge 0
  // Fully on screen: unchanged.
  CHECK(Near(core::ClampAxis(640.0f, 520.0f, 0.5f, 1280.0f), 640.0f));
  CHECK(Near(core::ClampAxis(10.0f, 250.0f, 0.0f, 1280.0f), 10.0f));
  // Off the right / bottom edge: pulled back in.
  CHECK(Near(core::ClampAxis(1270.0f, 300.0f, 0.0f, 1280.0f), 980.0f));
  CHECK(Near(core::ClampAxis(1280.0f, 230.0f, 1.0f, 1280.0f), 1280.0f));  // right-anchored at the edge: fine
  CHECK(Near(core::ClampAxis(100.0f, 230.0f, 1.0f, 1280.0f), 230.0f));    // right-anchored too far left
  // Bigger than the screen: top/left edge at 0.
  CHECK(Near(core::ClampAxis(500.0f, 2000.0f, 0.5f, 1280.0f), 1000.0f));
  // Size unknown or no display: left alone.
  CHECK(Near(core::ClampAxis(-50.0f, 0.0f, 0.5f, 1280.0f), -50.0f));
  CHECK(Near(core::ClampAxis(-50.0f, 100.0f, 0.5f, 0.0f), -50.0f));
  if (g_fail) return 1;
  std::printf("ui_layout_core: all checks passed\n");
  return 0;
}
