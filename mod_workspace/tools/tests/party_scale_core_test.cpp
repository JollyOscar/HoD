// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/party_scale_core_test.cpp
#include <cmath>
#include <cstdio>

#include "party_scale_core.h"

using namespace harmony::party_scale;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

int main() {
  for (int n = 0; n <= 8; ++n) Check(Near(BossHpMult(0, n), 1.0f), "Off is x1 at every party size");
  Check(Near(BossHpMult(1, 1), 1.0f) && Near(BossHpMult(2, 1), 1.0f), "solo is never scaled");
  Check(Near(BossHpMult(1, 0), 1.0f), "0 players (loading) counts as solo");
  Check(Near(BossHpMult(1, 2), 1.05f) && Near(BossHpMult(1, 4), 1.15f) && Near(BossHpMult(1, 6), 1.25f),
        "Light: 2p x1.05, 4p x1.15, 6p x1.25");
  Check(Near(BossHpMult(2, 2), 1.1f) && Near(BossHpMult(2, 3), 1.2f) && Near(BossHpMult(2, 6), 1.5f),
        "Standard: 2p x1.1, 3p x1.2, 6p x1.5");
  Check(Near(BossHpMult(2, 9), 1.5f), "more than 6 players is capped at 6");
  Check(Near(BossHpMult(7, 2), 1.1f) && Near(BossHpMult(-1, 4), 1.0f), "modes are clamped");
  // Gentle: a bigger party always beats the boss faster (time ~ mult / players keeps falling).
  for (int m = 0; m < kModeCount; ++m) {
    bool faster = true;
    for (int n = 2; n <= kMaxPlayers; ++n) {
      faster &= BossHpMult(m, n) / n < BossHpMult(m, n - 1) / (n - 1);
    }
    Check(faster, "every extra player still shortens the fight");
  }
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
