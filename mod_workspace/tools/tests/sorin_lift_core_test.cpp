// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_lift_core_test.cpp
#include "sorin_lift_core.h"

#include <cmath>
#include <cstdio>

using namespace harmony::sorin;
using lift::Lift;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  CHECK(lift::Stays("honeb") && lift::Stays("minoHD") && !lift::Stays("axe_am") && !lift::Stays("") && !lift::Stays("hone"));
  const float end = rise::kEndTick * rise::kTick, caught = 7 * rise::kTick, way = rise::HeightAt(end) - rise::HeightAt(caught);
  for (const float dt : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f}) {
    // Up as far as he goes from the first hit on, and back to the very place, about when he lands (a fall of 630 a second).
    Lift l;
    l.Catch(caught, lift::kNoCap);
    float top = 0, age = 0, last = 0;
    bool fell = false;
    while (l.Step(dt, -1.0f, false) && age < 5.0f) {
      if (l.h < last) fell = true;
      if (fell) CHECK(l.h <= last);
      last = l.h;
      top = std::max(top, l.h);
      age += dt;
    }
    CHECK(l.h == 0.0f && top >= way && top < way + 6.0f);
    const float v = rise::kTune.carry, he = (v + std::sqrt(v * v + 2 * 630.0f * rise::HeightAt(end))) / 630.0f;
    const float it = age + caught - end;
    CHECK(std::abs(it - he) < 0.09f && it > 0.45f);  // side by side, and time for a follow-up
  }
  {  // His own PC: the pause of a hit holds both, a broken move lets go at once.
    Lift l;
    l.Catch(caught, lift::kNoCap);
    for (int i = 0; i < 30; ++i) CHECK(l.Step(rise::kTick, caught, false) && l.h == 0.0f);
    CHECK(l.Step(rise::kTick, caught + 0.05f, false) && l.h > 15.0f && l.rising);
    CHECK(l.Step(rise::kTick, -1.0f, true) && !l.rising);
    int n = 0;
    while (l.Step(rise::kTick, -1.0f, false) && n < 200) ++n;
    CHECK(n > 10 && n < 60 && l.h == 0.0f);
  }
  {  // A ceiling over him stops both.
    CHECK(lift::CapAt(end, 88.0f) == lift::kNoCap && lift::CapAt(end, 30.0f) == 30.0f);
    Lift l;
    l.Catch(caught, lift::kNoCap);
    l.Catch(12 * rise::kTick, 30.0f);
    float top = 0;
    for (int i = 0; i < 300 && l.Step(rise::kTick, -1.0f, false); ++i) top = std::max(top, l.h);
    CHECK(top < 35.0f && l.h == 0.0f);
  }
  {  // Caught again in the air: on from there, down to the old place.
    Lift l;
    l.Catch(caught, lift::kNoCap);
    while (l.rising) l.Step(rise::kTick, -1.0f, false);
    for (int i = 0; i < 15; ++i) l.Step(rise::kTick, -1.0f, false);
    const float h = l.h;
    l.Catch(caught, lift::kNoCap);
    float top = 0;
    for (int i = 0; i < 400 && l.Step(rise::kTick, -1.0f, false); ++i) top = std::max(top, l.h);
    CHECK(top >= h + way && l.h == 0.0f);
  }
  {  // The game stood still while it was up, and moved it a little: down from there to its place. Somewhere else = another enemy.
    Lift l;
    l.Catch(caught, lift::kNoCap);
    while (l.rising) l.Step(rise::kTick, -1.0f, false);
    const float h = l.h;
    CHECK(!l.Resume(200.0f, h) && !l.Resume(0.0f, h + 100.0f) && !l.Resume(0.0f, -100.0f) && !l.Resume(NAN, h) && l.h == h);
    CHECK(l.Resume(3.0f, h - 5.0f) && l.h == h - 5.0f && !l.rising);
    float last = l.h;
    int n = 0;
    for (; n < 300 && l.Step(rise::kTick, -1.0f, false); ++n) {
      CHECK(l.h <= last);
      last = l.h;
    }
    CHECK(n > 10 && n < 60 && l.h == 0.0f);
    l.Catch(caught, lift::kNoCap);  // it has fallen all the way by itself: it just stands there
    l.Step(rise::kTick, -1.0f, false);
    CHECK(l.Resume(0.0f, -2.0f) && l.h == 0.0f && !l.Step(rise::kTick, -1.0f, false));
  }
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
