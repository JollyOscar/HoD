// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/frame_step_core_test.cpp
#include "frame_step_core.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <cstdint>

using namespace harmony::frame_step;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

// A frame clock at `fps`: frame i ends at (i + jitter x u) / fps with u in -1..1, the same sequence every
// run. Frames are anchored to the clock, as the game's vblank-driven ones are, so jitter never adds up.
struct Clock {
  double fps, jitter;
  uint32_t seed = 12345;
  long i = 0;
  double last = 0.0;
  double Next() {
    seed = seed * 1664525u + 1013904223u;
    const double u = (seed >> 8) / 16777216.0 * 2.0 - 1.0;
    const double now = (++i + jitter * u) / fps;
    const double dt = now - last;
    last = now;
    return dt;
  }
};

// What a counter (+1 per frame, as the game does it) reads after `seconds` with the hook in front.
static long CounterAfter(double fps, double jitter, double seconds, int cap = 1) {
  Clock c{fps, jitter};
  Gate g;
  long counter = 0;
  for (long f = 0; f < static_cast<long>(seconds * fps + 0.5); ++f) {
    const double dt = c.Next();
    counter += CounterExtra(g, dt, cap);  // the hook
    counter += 1;                         // the game's own addi r,r,1
  }
  return counter;
}

// A float moved by step every frame (fadds acc,acc,step), with the hook in front.
static double FloatAfter(double fps, double jitter, double seconds, double step) {
  Clock c{fps, jitter};
  float acc = 0.0f;
  for (long f = 0; f < static_cast<long>(seconds * fps + 0.5); ++f) {
    const double dt = c.Next();
    double a = acc;
    a += FloatExtra(step, dt);               // the hook (on the double register)
    acc = static_cast<float>(a + step);      // fadds rounds to single
  }
  return acc;
}

int main() {
  // Frames worth of one dt
  CHECK(FramesAt60(1.0 / 60.0) > 0.999 && FramesAt60(1.0 / 60.0) < 1.001);
  CHECK(std::fabs(FramesAt60(1.0 / 144.0) - 60.0 / 144.0) < 1e-9);
  CHECK(FramesAt60(0.0) == 1.0 && FramesAt60(-1.0) == 1.0);      // not known: the game's own step
  CHECK(FramesAt60(2.0) == kMaxFrames);                         // a hitch
  CHECK(FloatExtra(1.0, 1.0 / 60.0) > -1e-9 && FloatExtra(1.0, 1.0 / 60.0) < 1e-9);
  CHECK(FloatExtra(5.0, 0.0) == 0.0);

  // 60 FPS, steady and with frames ending up to 5% or 20% of a frame early or late: exactly one tick
  // every frame, as today.
  for (double jitter : {0.0, 0.05, 0.2}) {
    Clock c{60.0, jitter};
    Gate g;
    bool every = true;
    for (int i = 0; i < 6000; ++i) every = every && g.Take(c.Next()) == 1;
    CHECK(every);
  }

  // A counter reads the same after 10 s at every frame rate from 60 up (within one tick).
  for (double fps : {60.0, 75.0, 90.0, 120.0, 144.0, 165.0, 240.0, 360.0}) {
    for (double jitter : {0.0, 0.1}) {
      const long n = CounterAfter(fps, jitter, 10.0);
      if (std::labs(n - 600) > 1) std::printf("  counter at %.0f FPS (jitter %.2f): %ld, want 600\n", fps, jitter, n);
      CHECK(std::labs(n - 600) <= 1);
    }
  }
  // Below 60 FPS a counter with cap 1 never jumps a value, so it stays at today's speed; cap 2 keeps time.
  CHECK(CounterAfter(30.0, 0.0, 10.0) == 300);
  CHECK(std::labs(CounterAfter(30.0, 0.0, 10.0, 2) - 600) <= 1);
  // Without the hook a 144 FPS counter reads 1440 after 10 s: the bug this fixes.
  {
    Clock c{144.0, 0.0};
    long plain = 0;
    for (double t = 0.0; t < 10.0;) { t += c.Next(); ++plain; }
    CHECK(plain >= 1439 && plain <= 1441);
  }

  // With cap 1 a counter never moves by more than one in a frame (equality checks still fire).
  {
    Clock c{144.0, 0.3};
    Gate g;
    bool ok = true;
    for (int i = 0; i < 10000; ++i) {
      const int n = g.Take(c.Next());
      ok = ok && (n == 0 || n == 1);
    }
    CHECK(ok);
  }

  // Floats (timers, positions): the same total at every frame rate, 30 FPS included.
  for (double fps : {30.0, 60.0, 90.0, 120.0, 144.0, 240.0}) {
    for (double step : {1.0, 2.5, -0.75}) {
      const double v = FloatAfter(fps, 0.1, 5.0, step), want = 300.0 * step;
      const bool ok = std::fabs(v - want) <= std::fabs(step) * 0.5;
      if (!ok) std::printf("  float at %.0f FPS step %.2f: %.3f, want %.3f\n", fps, step, v, want);
      CHECK(ok);
    }
  }

  // dt not known (hook outside the update loop): the game's own step, nothing else.
  {
    Gate g;
    CHECK(g.Take(0.0) == 1 && g.Take(-0.01) == 1 && g.residual == 0.0);
    CHECK(g.Take(std::nan("")) == 1 && g.residual == 0.0);  // a NaN dt counts as not known too
  }
  // A frame of any length (a stall, an infinite dt) moves a counter by at most cap and leaves less than
  // a frame behind.
  {
    Gate g;
    CHECK(g.Take(1e300, 4) == 4 && g.residual < 1.0 - kEarly);
    CHECK(g.Take(HUGE_VAL) == 1 && g.residual < 1.0 - kEarly);
  }

  // One gate per object: two shots at 144 FPS keep their own count.
  {
    GateTable<8> t;
    long a = 0, b = 0;
    for (int i = 0; i < 1440; ++i) {
      a += t.Extra(0x40001000u, 1.0 / 144.0) + 1;
      if (i % 2 == 0) b += t.Extra(0x40002000u, 2.0 / 144.0) + 1;  // updated every other frame
    }
    CHECK(std::labs(a - 600) <= 1 && std::labs(b - 600) <= 1);
    CHECK(t.Used() == 2);
    // Filling the table starts it over and keeps working.
    for (uint32_t o = 1; o <= 20; ++o) t.Extra(0x40000000u + o * 0x100u, 1.0 / 144.0);
    CHECK(t.Used() >= 1 && t.Used() <= 8);
    CHECK(&t.For(0) != &t.For(0x40001000u));  // object 0 never takes a slot
  }

  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
