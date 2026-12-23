// Offline unit test for the records of Hard+ and Legend (src/tier_records_core.h). No game files needed.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/tier_records_core_test.cpp -o tier_records_core_test   (one line)
#include "tier_records_core.h"

#include <cstdio>

using namespace harmony::tier_records;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  // The game's places in the save: 4 * (3255 or 3319 + 2 * (chapter - 1) + hard)
  CHECK(ScoreOffset(1, 0) == 13020u && ScoreOffset(1, 1) == 13024u && ScoreOffset(11, 1) == 13104u);
  CHECK(TimeOffset(1, 0) == 13276u && TimeOffset(1, 1) == 13280u && TimeOffset(11, 1) == 13360u);
  CHECK(ScoreOffset(32, 1) + 4u == TimeOffset(1, 0) && TimeOffset(32, 1) + 4u == kTablesEnd);

  Records r;
  for (int step = -1; step <= 5; ++step) {
    for (int chapter = -1; chapter <= 33; ++chapter) {
      const bool ours = (step == 2 || step == 3) && chapter >= 1 && chapter <= 11;
      CHECK((r.Find(step, chapter) != nullptr) == ours);
      if (ours) CHECK(*r.Find(step, chapter) == Record{} && r.Find(step, chapter)->score == -1 && r.Find(step, chapter)->time == 600000);
    }
  }
  *r.Find(2, 1) = {100, 200};
  *r.Find(3, 11) = {300, 400};
  CHECK(r.hard_plus[0] == (Record{100, 200}) && r.legend[10] == (Record{300, 400}));
  CHECK(r.legend[0] == Record{} && r.hard_plus[10] == Record{});

  const std::string text = FileText(r);
  CHECK(text.find("[hard_plus]\nscore = [100, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1]\ntime = [200, 600000,") != std::string::npos);
  CHECK(text.find("-1, 300]\ntime = [600000,") != std::string::npos && text.find("600000, 400]\n") != std::string::npos);

  CHECK(SaneScore(0) == 0 && SaneScore(47733) == 47733 && SaneScore(-5) == kNoScore && SaneScore(1ll << 40) == kNoScore);
  CHECK(SaneTime(0) == 0 && SaneTime(599999) == 599999 && SaneTime(600000) == kNoTime && SaneTime(-1) == kNoTime);

  CHECK(ScoreText(-1) == "---------" && ScoreText(0) == "0" && ScoreText(47733) == "47733");
  CHECK(TimeText(kNoTime) == "--:--.--" && TimeText(-1) == "--:--.--");
  CHECK(TimeText(8742) == "1:27.42" && TimeText(8130) == "1:21.30" && TimeText(70123) == "11:41.23" && TimeText(5) == "0:00.05");
  CHECK(TimeText(599999) == "99:59.99");
  std::printf(failures ? "tier_records_core: %d failed\n" : "tier_records_core: all passed\n", failures);
  return failures != 0;
}
