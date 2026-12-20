// Offline unit test for the wishlist farm planner (src/wishlist_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/wishlist_core_test.cpp -o wishlist_core_test   (one line)
//   ./wishlist_core_test

#include "wishlist_core.h"

#include <cmath>
#include <cstdio>

using namespace harmony::wishlist;

static int g_fail = 0;
#define CHECK(cond, ...)                               \
  do {                                                 \
    if (!(cond)) {                                     \
      ++g_fail;                                        \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
    }                                                  \
  } while (0)

static bool Near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
  // chapter, mode, class, gid, chests, c_min, c_max
  const std::vector<SourceRow> rows = {
      {1, 0, 1, 100, 2, 500, 500},    // Ch1 Normal purple: 2 x 5% = 0.10
      {1, 1, 1, 100, 2, 1000, 1000},  // Ch1 Hard purple: 2 x 10% = 0.20
      {3, 2, 0, 100, 1, 2500, 2500},  // Ch3 Hard+ boss: 0.25
      {4, 3, 0, 100, 1, 5000, 5000},  // Ch4 Legend boss: 0.50 (locked below Legend)
      {2, 0, 3, 100, 5, 2000, 2000},  // Ch2 Normal blue: 1.00 solo, nothing online
      {2, 0, 5, 100, 3, 9000, 9000},  // red: never
      {1, 1, 4, 200, 4, 200, 600},    // Ch1 Hard brown: 4 x 4% = 0.16
      {3, 2, 1, 200, 1, 0, 0},        // zero chance: never
  };

  CHECK(Near(ExpectedPerRun(rows[0]), 0.10), "2 chests at 5%% = 0.10");
  CHECK(Near(ExpectedPerRun(rows[6]), 0.16), "min/max midpoint");
  CHECK(Near(ExpectedPerRun({1, 0, 1, 1, 3, 20000, 20000}), 3.0), "chance capped at 100%%");
  CHECK(ExpectedPerRun({1, 0, 1, 1, 0, 5000, 5000}) == 0.0, "no chests, nothing");

  // Online, Hard+ max: blue, red, Legend and zero rows drop out.
  auto best = BestSources(rows, 100, true, 2, 5);
  CHECK(best.size() == 3, "online Hard+ sources: %zu", best.size());
  CHECK(best.size() == 3 && best[0].chapter == 3 && best[1].mode == 1 && best[2].mode == 0,
        "ordered by expected copies");
  // Solo with Legend: blue Ch2 (1.0) is the best, then Legend boss.
  best = BestSources(rows, 100, false, 3, 2);
  CHECK(best.size() == 2 && best[0].chapter == 2 && best[1].chapter == 4, "solo + Legend order, limit");

  // Stage ranking: Ch1 Hard has both items (0.20 + 0.16).
  auto stages = RankStages(rows, {100, 200}, true, 2, 10);
  CHECK(stages.size() == 3, "stages: %zu", stages.size());
  CHECK(!stages.empty() && stages[0].chapter == 1 && stages[0].mode == 1 && stages[0].items == 2 &&
            Near(stages[0].expected, 0.36),
        "Ch1 Hard first with 2 items, 0.36");
  CHECK(stages.size() == 3 && stages[1].chapter == 3 && stages[2].chapter == 1 && stages[2].mode == 0,
        "then Ch3 Hard+, Ch1 Normal");
  CHECK(RankStages(rows, {999}, true, 3, 10).empty(), "unknown item: no stages");
  CHECK(RankStages(rows, {200}, true, 0, 10).empty(), "item only on Hard, Normal max: none");

  // Tie: same expected, fewer tiers first.
  const std::vector<SourceRow> tie = {{5, 2, 1, 7, 1, 1000, 1000}, {6, 1, 1, 7, 1, 1000, 1000}};
  best = BestSources(tie, 7, true, 3, 5);
  CHECK(best.size() == 2 && best[0].mode == 1, "tie goes to the lower tier");

  CHECK(ClearsForOne(0.0) == 0.0 && Near(ClearsForOne(0.25), 4.0) && ClearsForOne(2.0) == 1.0,
        "clears for one copy");

  if (g_fail == 0) std::printf("wishlist_core_test: all checks passed\n");
  return g_fail == 0 ? 0 : 1;
}
