// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_rise_core_test.cpp
#include "sorin_rise_core.h"

#include <cmath>
#include <cstdio>

using namespace harmony::sorin::rise;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  // The cuts follow each other without a gap and pay a little more than the whole power (each pays the DEF again).
  float sum = 0;
  for (size_t i = 0; i < std::size(kCuts); ++i) {
    CHECK(kCuts[i].from < kCuts[i].to && (i == 0 || kCuts[i].from == kCuts[i - 1].to));
    sum += kCuts[i].share;
  }
  CHECK(sum >= 1.0f && sum < 1.1f);
  // Modest: narrower than it is high, and he is out of the safe time before the cut is over.
  CHECK(kTune.front - kTune.back < 0.5f * kTop && kTune.safe < kEndTick * kTick);
  CHECK(HeightAt(0) == 0 && std::abs(HeightAt(1.0f) - 90.0f) < 0.2f);
  CHECK(SlideTo(200.0f) == kTune.slide && SlideTo(30.0f) == 30.0f - kStopBefore && SlideTo(5.0f) == 0.0f && SlideTo(-5.0f) == 0.0f);
  // The slide in is over as he leaves the ground, and never goes back.
  CHECK(SlideAt(0) == 0.0f && SlideAt(kLaunchTick * kTick) == kTune.slide && SlideAt(1.0f) == kTune.slide);
  for (int i = 1; i <= kLaunchTick; ++i) CHECK(SlideAt(i * kTick) > SlideAt((i - 1) * kTick));
  float last = 0;
  for (int i = 0; i <= 30; ++i) {
    const float d = DrawnTo(i * kTick);
    CHECK(d >= last && d <= 1.0f);
    last = d;
  }
  CHECK(DrawnTo(0) == 0.0f && last == 1.0f);

  using Do = Rise::Do;
  for (const float dt : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f}) {
    Rise r;
    CHECK(r.Ready() && r.Step(dt, false, false) == Do::kNothing);
    r.Start(-1);
    CHECK(!r.Ready() && r.Safe() && r.dir == -1);
    int launches = 0, lets = 0;
    float flown = 0, waited = 0;
    for (int i = 0; i < 400 && !r.Ready(); ++i) {
      const Do d = r.Step(dt, false, false);
      launches += d == Do::kLaunch;
      lets += d == Do::kLetGo;
      if (d == Do::kLaunch || d == Do::kFly) flown += dt * kTune.speed;
      if (d == Do::kStand) CHECK(launches == 0);
      waited += dt;
    }
    CHECK(launches == 1 && lets == 1 && std::abs(flown - HeightAt(1.0f)) < kTune.speed * dt * 1.5f);
    CHECK(std::abs(waited - kTune.cooldown) < 2 * dt);

    // The pause of a hit holds everything; getting hit ends it.
    r.Start(1);
    while (!r.launched) r.Step(dt, false, false);
    const float at = r.t;
    for (int i = 0; i < 20; ++i) CHECK(r.Step(dt, true, false) == Do::kNothing);
    CHECK(r.t == at && r.on);
    CHECK(r.Step(dt, false, true) == Do::kNothing && !r.on && !r.Safe());
  }
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
