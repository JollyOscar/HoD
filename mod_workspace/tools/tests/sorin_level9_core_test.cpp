// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_level9_core_test.cpp
#include <cstdio>
#include <iterator>

#include "sorin_level9_core.h"

using namespace harmony::sorin;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++g_failed; } } while (0)

// The old beats stay as they are; exactly one comes after them.
template <size_t N, size_t M>
void OneMore(const Beat (&was)[N], const Beat (&now)[M]) {
  CHECK(M == N + 1);
  for (size_t i = 0; i < N; ++i) CHECK(was[i].at == now[i].at && was[i].share == now[i].share);
  CHECK(now[N].at > was[N - 1].at + kBeatActive);
  const float gain = level9::Sum(now) / level9::Sum(was) - 1.0f;
  CHECK(gain > 0.0f && gain <= level9::kMostGain);
}

int main() {
  CHECK(!level9::Has(8) && level9::Has(9) && level9::Has(15));
  OneMore(kDashBeats, level9::kDashBeats);
  OneMore(kFarBeats, level9::kFarBeats);
  OneMore(kFarBigBeats, level9::kFarBigBeats);
  OneMore(kCounterBeats, level9::kCounterBeats);
  CHECK(level9::kBlades <= kBlades * (1.0f + level9::kMostGain));

  // Rising cut: one hit more, in the same ticks without a gap.
  const auto& cuts = level9::kRiseCuts;
  CHECK(std::size(cuts) == std::size(rise::kCuts) + 1);
  CHECK(cuts[0].from == rise::kLaunchTick && cuts[std::size(cuts) - 1].to == rise::kEndTick);
  for (size_t i = 1; i < std::size(cuts); ++i) CHECK(cuts[i].from == cuts[i - 1].to);
  const float gain = level9::Sum(cuts) / level9::Sum(rise::kCuts) - 1.0f;
  CHECK(gain > 0.0f && gain <= level9::kMostGain);

  std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
  return g_failed != 0;
}
