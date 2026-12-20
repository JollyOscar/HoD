// Offline test for the Endless mode math (src/endless_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/endless_core_test.cpp -o /tmp/t && /tmp/t
#include "endless_core.h"

#include <cmath>
#include <cstdio>

namespace core = harmony::endless::core;

static int g_fail = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
      ++g_fail;                                                        \
    }                                                                  \
  } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

int main() {
  // Off and wave 1 are the tier's own numbers.
  for (int w : {0, 1, -5}) {
    CHECK(core::HpMult(w) == 1.0f);
    CHECK(core::AtkMult(w) == 1.0f);
    CHECK(core::SpeedMult(w) == 1.0f);
  }
  CHECK(Near(core::HpMult(2), 1.10f));
  CHECK(Near(core::AtkMult(2), 1.05f));
  CHECK(Near(core::SpeedMult(2), 1.02f));
  CHECK(Near(core::HpMult(12), 2.8531f));   // second loop of the 11-boss route
  CHECK(Near(core::AtkMult(12), 1.7103f));
  CHECK(Near(core::SpeedMult(12), 1.22f));
  CHECK(Near(core::SpeedMult(16), 1.30f));
  CHECK(Near(core::SpeedMult(100), 1.30f));  // capped
  for (int w = 1; w < 200; ++w) {           // never weaker than the wave before
    CHECK(core::HpMult(w + 1) >= core::HpMult(w));
    CHECK(core::AtkMult(w + 1) >= core::AtkMult(w));
    CHECK(core::SpeedMult(w + 1) >= core::SpeedMult(w));
  }
  CHECK(std::isfinite(core::HpMult(1 << 30)));
  CHECK(Near(core::HpMult(23), 8.1403f));
  CHECK(core::HpMult(9999) == core::kHpCap);
  CHECK(core::AtkMult(9999) == core::kAtkCap);
  CHECK(core::HpMult(12) / core::HpMult(11) > 1.099f);  // compounding: every wave +10% of the last

  // Route loops.
  CHECK(core::NextChapter(1, 1, 11) == 2);
  CHECK(core::NextChapter(11, 1, 11) == 1);
  CHECK(core::NextChapter(6, 1, 6) == 1);
  CHECK(core::NextChapter(11, 7, 11) == 7);
  CHECK(core::NextChapter(1, 1, 1) == 1);  // one-chapter route
  CHECK(core::LoopOf(1, 1, 11) == 1);
  CHECK(core::LoopOf(11, 1, 11) == 1);
  CHECK(core::LoopOf(12, 1, 11) == 2);
  CHECK(core::LoopOf(3, 1, 1) == 3);
  CHECK(core::LoopOf(0, 1, 11) == 0);

  // HP rescaling.
  {
    core::HpTrack t;
    float hp = 1680.0f, max = 1680.0f;  // Ch1 Normal Gergoth, full HP
    CHECK(!core::Rescale(t, hp, max, 1.0f));  // x1: tracked, nothing written
    CHECK(core::Rescale(t, hp, max, 1.15f));
    CHECK(Near(max, 1932.0f) && Near(hp, 1932.0f));
    CHECK(!core::Rescale(t, hp, max, 1.15f));  // same wave: stays put
    hp = 966.0f;                                // half HP
    CHECK(core::Rescale(t, hp, max, 1.30f));  // wave moves on mid-fight: keeps the fraction
    CHECK(Near(max, 2184.0f) && Near(hp, 1092.0f));
    CHECK(core::Rescale(t, hp, max, 1.0f));   // endless off: back to the game's own max
    CHECK(Near(max, 1680.0f) && Near(hp, 840.0f));
  }
  {
    // A reused object (the game wrote a different max): starts over from the new max.
    core::HpTrack t;
    float hp = 100.0f, max = 100.0f;
    CHECK(core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(max, 200.0f));
    hp = 50.0f;
    max = 50.0f;  // new enemy in the same slot
    CHECK(core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(max, 100.0f) && Near(hp, 100.0f));
    // Damage taken in between, same object: no rescale at the same wave.
    hp = 30.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(hp, 30.0f) && Near(max, 100.0f));
  }
  {
    // Dead, odd or not-yet-set values are left alone.
    core::HpTrack t;
    float hp = 0.0f, max = 500.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f) && hp == 0.0f && max == 500.0f);
    hp = 900.0f;  // above max (parked boss form)
    CHECK(!core::Rescale(t, hp, max, 2.0f) && max == 500.0f);
    hp = NAN;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    hp = 10.0f;
    max = 0.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    hp = 1.0f;  // never scaled down to 0 HP
    max = 10.0f;
    core::HpTrack u;
    CHECK(core::Rescale(u, hp, max, 2.0f));
    hp = 0.4f;  // a sliver left
    CHECK(core::Rescale(u, hp, max, 1.0f) && hp >= 0.2f && hp <= max);
  }

  if (g_fail) {
    std::printf("%d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("endless_core: all checks passed\n");
  return 0;
}
