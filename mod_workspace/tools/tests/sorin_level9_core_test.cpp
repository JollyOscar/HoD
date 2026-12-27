// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_level9_core_test.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>

#include "sorin_level9_core.h"

using namespace harmony::sorin;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++g_failed; } } while (0)

template <typename T>
float Sum(std::span<const T> list) {
  float sum = 0.0f;
  for (const T& b : list) sum += b.share;
  return sum;
}
template <typename T>
void SmallGain(std::span<const T> was, std::span<const T> now) {
  CHECK(now.size() == was.size() + 1);
  const float gain = Sum(now) / Sum(was) - 1.0f;
  CHECK(gain > 0.0f && gain <= level9::kMostGain);
}

// One hit more, between the first and the last, which stay where and as strong as they were.
void OneMore(std::span<const Beat> was, std::span<const Beat> now) {
  SmallGain(was, now);
  CHECK(now.front().at == was.front().at && now.back().at == was.back().at);
  CHECK(now.front().share == was.front().share && now.back().share == was.back().share);
  for (size_t i = 1; i < now.size(); ++i) CHECK(now[i].at - now[i - 1].at > kBeatActive - 1e-4f);
  const auto hard = [](std::span<const Beat> b) { return std::count_if(b.begin(), b.end(), [](const Beat& x) { return x.share >= kStrongShare; }); };
  CHECK(hard(was) == hard(now));
}

int main() {
  CHECK(!level9::Has(8) && level9::Has(9) && level9::Has(15));
  OneMore(level9::Dash(false), level9::Dash(true));
  OneMore(level9::Far(false, false), level9::Far(true, false));
  OneMore(level9::Far(false, true), level9::Far(true, true));
  OneMore(level9::Counter(false), level9::Counter(true));

  // Rising cut: one hit more, in the same ticks without a gap.
  const auto cuts = level9::Rise(true);
  SmallGain(level9::Rise(false), cuts);
  CHECK(cuts.front().from == rise::kLaunchTick && cuts.back().to == rise::kEndTick);
  for (size_t i = 1; i < cuts.size(); ++i) CHECK(cuts[i].from == cuts[i - 1].to && cuts[i].to > cuts[i].from + 1);

  // Five blades: evenly spread on the same circle.
  CHECK(level9::Blades(false) == kBlades && level9::Blades(true) <= static_cast<int>(kBlades * (1.0f + level9::kMostGain)));
  const int n = level9::Blades(true);
  float x = 0, y = 0, mx = 0, my = 0;
  for (int i = 0; i < n; ++i) {
    BladePos(0, 0, 1.3f, i, &x, &y, n);
    CHECK(std::fabs(std::hypot(x, y / 0.6f) - kTune.blade_radius) < 0.01f);
    mx += x, my += y;
  }
  CHECK(std::fabs(mx) < 0.01f && std::fabs(my) < 0.01f);
  CHECK(level9::kAwakenBright == 1);

  std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
  return g_failed != 0;
}
