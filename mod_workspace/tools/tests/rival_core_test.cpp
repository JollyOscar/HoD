// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rival_core_test.cpp
#include <cstdio>
#include <initializer_list>

#include "rival_core.h"

using namespace harmony::rival;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

int main() {
  constexpr float kDt = 1.0f / 60.0f;
  {
    Brain b;
    Check(b.Step(200.0f, kDt).held == kRight && b.Step(-200.0f, kDt).held == kLeft, "walks towards the player");
  }
  for (const float dx : {10.0f, -10.0f}) {
    Brain b;
    int presses = 0;
    uint32_t before = 0;
    bool faced = true;
    for (int i = 0; i < 60 * 10; ++i) {
      const Pad p = b.Step(dx, kDt);
      if (p.pressed & kAttack) {
        ++presses;
        faced &= before == (dx < 0.0f ? kLeft : kRight);
      }
      before = p.held;
    }
    Check(presses >= 8 && presses <= 11, "about one swing a second beside the player");
    Check(faced, "turns to the player before each swing");
  }
  {
    Brain b;
    bool swung = false;
    for (int i = 0; i < 600; ++i) swung |= b.Step(300.0f, kDt).pressed != 0u;
    Check(!swung, "never swings from far away");
  }
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
