// Offline test of Sorin's counter draw (sorin_counter_core.h):
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_counter_core_test.cpp
// Checks the rules, not the numbers: every number is a proposal for Dennis, so this test reads them from kTune.
#include <cmath>
#include <cstdio>

#include "sorin_counter_core.h"
#include "sorin_moves_core.h"

using namespace harmony::sorin::counter;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

// Steps `seconds` of game time; counts whiffs.
static int Run(Counter& c, float seconds, float dt) {
  int whiffs = 0;
  for (float s = 0; s + dt * 0.5f < seconds; s += dt) whiffs += c.Step(dt) == Event::kWhiff;
  return whiffs;
}

int main() {
  // The proposals stay sane whatever Dennis picks.
  CHECK(kTune.window > 0.0f && kTune.window <= 1.0f);
  CHECK(kTune.after <= kTune.wait);  // the shield ends before the next stance may start
  // It covers his whole answer and a moment more.
  CHECK(kTune.after >= harmony::sorin::FindAnim(harmony::sorin::kCounterCut)->ticks / 60.0f + 0.1f && kTune.after < 0.7f);
  CHECK(kTune.power > 0.0f && std::isfinite(kTune.power));
  CHECK(kTune.stance_mp >= 0.0f);
  CHECK(kTune.whiff_wait >= kTune.wait);  // guessing costs more than catching

  for (float dt : {1 / 30.0f, 1 / 60.0f, 1 / 144.0f}) {
    // Idle: nothing caught, nothing to answer.
    Counter c;
    CHECK(c.Ready() && !c.Guarding());
    CHECK(!c.OnHit());
    CHECK(!c.TakeStrike());

    // A hit inside the stance: caught, answered once, and the stance is over.
    CHECK(c.Start(kTune.window));
    CHECK(c.Guarding() && !c.Ready());
    CHECK(!c.Start(kTune.window));  // no second stance on top
    Run(c, kTune.window * 0.5f, dt);
    CHECK(c.OnHit());
    CHECK(!c.Guarding());
    CHECK(c.TakeStrike());
    CHECK(!c.TakeStrike());  // one answer per catch

    // A second hit of the same attack right after: caught too, no second answer.
    Run(c, kTune.after * 0.5f, dt);
    CHECK(c.OnHit());
    CHECK(c.caught == 2);
    CHECK(!c.TakeStrike());
    // After the shield: hits land again.
    Run(c, kTune.after, dt);
    CHECK(!c.OnHit());
    // Ready again after `wait`.
    Run(c, kTune.wait, dt);
    CHECK(c.Ready());

    // A stance that catches nothing: one whiff, a hit after it lands, and a longer wait.
    Counter w;
    CHECK(w.Start(kTune.window));
    const int whiffs = Run(w, kTune.window + 0.1f, dt);
    CHECK(whiffs == 1);
    CHECK(!w.Guarding());
    CHECK(!w.OnHit());
    CHECK(!w.TakeStrike());
    CHECK(!w.Ready());
    Run(w, kTune.whiff_wait - 0.15f, dt);
    CHECK(!w.Ready());
    Run(w, 0.2f, dt);
    CHECK(w.Ready());

    // Another move ends the stance like a whiff (no catch, no answer, the long wait).
    Counter l;
    CHECK(l.Start(kTune.window));
    Run(l, dt, dt);
    l.Cancel();
    CHECK(!l.Guarding() && !l.OnHit() && !l.TakeStrike());
    CHECK(l.wait >= kTune.whiff_wait - 1e-4f);
    l.Cancel();  // twice is harmless
    CHECK(Run(l, kTune.whiff_wait + 0.05f, dt) == 0 && l.Ready());

    // The test's window (test_window) is used as given, within 5 s.
    Counter t;
    CHECK(t.Start(2.0f));
    Run(t, 1.5f, dt);
    CHECK(t.Guarding() && t.OnHit());
    Counter big;
    CHECK(big.Start(60.0f) && big.guard <= 5.0f);
    Counter none;
    CHECK(!none.Start(0.0f) && !none.Start(NAN) && none.Ready());
  }

  // Bad step lengths change nothing.
  Counter c;
  CHECK(c.Start(kTune.window));
  CHECK(c.Step(0.0f) == Event::kNone && c.Step(-1.0f) == Event::kNone && c.Step(NAN) == Event::kNone);
  CHECK(c.Guarding());

  // The answer is a perfect draw times `power`: with the proposal of 1 it hits exactly as hard as one.
  const float perfect = harmony::sorin::kTune.draw_perfect_power;
  CHECK(perfect * kTune.power > harmony::sorin::kTune.draw_power);  // never weaker than a late draw

  if (fails) std::printf("%d check(s) failed\n", fails);
  else std::printf("sorin_counter_core: all checks passed\n");
  return fails ? 1 : 0;
}
