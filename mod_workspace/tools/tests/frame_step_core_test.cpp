// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/frame_step_core_test.cpp
#include "frame_step_core.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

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

// Runs `frame(share)` for `seconds` at `fps`, after a warm-up of a second (the running average).
template <class F>
static void Play(double fps, double jitter, double seconds, F frame) {
  Clock c{fps, jitter};
  FrameShare s;
  for (long f = 0; f < static_cast<long>(fps); ++f) s.OnFrame(c.Next());
  for (long f = 0; f < static_cast<long>(seconds * fps + 0.5); ++f) {
    s.OnFrame(c.Next());
    frame(s.Get());
  }
}

int main() {
  // At 60 FPS and below every frame counts in full, uneven frames too: the game plays as it always did.
  for (double fps : {15.0, 30.0, 45.0, 60.0})
    for (double jitter : {0.0, 0.05, 0.15, 0.2}) {
      bool full = true;
      Play(fps, jitter, 60.0, [&](double share) { full = full && share == 1.0; });
      if (!full) std::printf("  %.0f FPS (jitter %.2f) was scaled\n", fps, jitter);
      CHECK(full);
    }
  {  // from the first frame on, not only after the warm-up
    Clock c{60.0, 0.2};
    FrameShare s;
    bool full = true;
    for (int i = 0; i < 6000; ++i) {
      s.OnFrame(c.Next());
      full = full && s.Get() == 1.0;
    }
    CHECK(full);
  }
  CHECK(Extra(5.0, 1.0) == 0.0 && Decay(0.95, 1.0) == 0.95 && BlendScale(0.87, 1.0) == 1.0);

  for (double fps : {72.0, 75.0, 90.0, 120.0, 144.0, 165.0, 240.0, 360.0})
    for (double jitter : {0.0, 0.1}) {
      // An amount per frame (floats): after 5 s the same as 300 frames at 60 FPS.
      for (double step : {1.0, 0.04, -2.5}) {
        float acc = 0.0f;
        Play(fps, jitter, 5.0, [&](double share) {
          const double a = acc + Extra(step, share);  // the hook
          acc = static_cast<float>(a + step);         // the game's own add
        });
        const bool ok = std::fabs(acc - 300.0 * step) <= std::fabs(step) * 1.5;
        if (!ok) std::printf("  float at %.0f FPS (jitter %.2f) step %.2f: %.3f\n", fps, jitter, step, acc);
        CHECK(ok);
      }
      // A whole counter: 600 after 10 s, never more than one a frame.
      Gate g;
      long n = 0;
      bool one = true;
      Play(fps, jitter, 10.0, [&](double share) {
        const int d = CounterExtra(g, share) + 1;
        one = one && (d == 0 || d == 1);
        n += d;
      });
      if (std::labs(n - 600) > 1) std::printf("  counter at %.0f FPS (jitter %.2f): %ld\n", fps, jitter, n);
      CHECK(one && std::labs(n - 600) <= 1);
      // A speed that dies down by 0.95 a frame: after half a second 0.95^30.
      double v = 1.0;
      Play(fps, jitter, 0.5, [&](double share) { v *= Decay(0.95, share); });
      CHECK(std::fabs(v / std::pow(0.95, 30) - 1.0) < 0.08);
      // A turn by blending (87% old, 13% new, made one long again): the angle left after a third of a second.
      const auto turn = [](double rate, double jit) {
        double x = 0.0, y = 1.0;  // the target is (1, 0)
        Play(rate, jit, 1.0 / 3.0, [&](double share) {
          x = 0.87 * x + 0.13 * BlendScale(0.87, share);
          y = 0.87 * y;
          const double len = std::hypot(x, y);
          x /= len;
          y /= len;
        });
        return std::atan2(y, x);
      };
      const double want = turn(60.0, 0.0), got = turn(fps, jitter);
      if (std::fabs(got - want) > 0.03) std::printf("  turn at %.0f FPS: %.4f, want %.4f\n", fps, got, want);
      CHECK(std::fabs(got - want) <= 0.03);
    }

  // Without the hook a 144 FPS counter reads 1440 after 10 s: the bug this fixes.
  {
    long plain = 0;
    Play(144.0, 0.0, 10.0, [&](double) { ++plain; });
    CHECK(plain == 1440);
  }

  // Frames that say nothing (no time, NaN) and hitches.
  {
    FrameShare s;
    CHECK(s.Get() == 1.0);  // before the first frame
    s.OnFrame(0.0);
    CHECK(s.Get() == 1.0);
    for (int i = 0; i < 200; ++i) s.OnFrame(1.0 / 120.0);
    CHECK(std::fabs(s.Get() - 0.5) < 1e-9);
    s.OnFrame(0.0);  // standing still at 120 FPS: the usual frame, not a full one
    CHECK(std::fabs(s.Get() - 0.5) < 0.01);
    s.OnFrame(std::nan(""));
    CHECK(std::fabs(s.Get() - 0.5) < 0.01);
    s.OnFrame(3.0);  // a stall: one full step, never more
    CHECK(s.Get() == 1.0);
    s.OnFrame(1.0 / 120.0);  // and the next frame is back to normal
    CHECK(std::fabs(s.Get() - 0.5) < 1e-9);
    // The frame rate limit changes in the game (F6): 144 -> 60 -> 144.
    for (int i = 0; i < 60; ++i) s.OnFrame(1.0 / 60.0);
    CHECK(s.Get() == 1.0);
    for (int i = 0; i < 60; ++i) s.OnFrame(1.0 / 144.0);
    CHECK(std::fabs(s.Get() - 60.0 / 144.0) < 1e-9);
  }

  // One gate per object: two shots keep their own count.
  {
    GateTable<8> t;
    long a = 0, b = 0;
    for (int i = 0; i < 1440; ++i) {
      a += t.Extra(0x40001000u, 60.0 / 144.0) + 1;
      if (i % 2 == 0) b += t.Extra(0x40002000u, 120.0 / 144.0) + 1;  // updated every other frame
    }
    CHECK(std::labs(a - 600) <= 1 && std::labs(b - 600) <= 1);
    CHECK(t.Used() == 2);
    // Filling the table starts it over and keeps working.
    for (uint32_t o = 1; o <= 20; ++o) t.Extra(0x40000000u + o * 0x100u, 60.0 / 144.0);
    CHECK(t.Used() >= 1 && t.Used() <= 8);
    CHECK(&t.For(0) != &t.For(0x40001000u));  // object 0 never takes a slot
  }

  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
