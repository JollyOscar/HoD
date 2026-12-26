// Offline unit test for the blue card rewards (src/card_rewards_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/card_rewards_core_test.cpp -o card_rewards_core_test   (one line)
//   ./card_rewards_core_test
// Exit code 0 = every check passed.

#include "card_rewards_core.h"

#include <cmath>
#include <cstdio>
#include <iterator>

using namespace harmony::card_rewards;
using harmony::cards::Kind;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

static bool Near(double a, double b) { return std::fabs(a - b) < 1.0e-6; }

int main() {
  // The last step is the whole set
  {
    harmony::cards::Owned all;
    for (const auto& c : harmony::cards::kCards) all.set(c.enemy_id);
    CHECK(kSteps[std::size(kSteps) - 1].cards == harmony::cards::CountOwned(all, Kind::kRegular));
  }

  // Each step begins at its own card and stays
  CHECK(MaxHp(0) == 0 && MaxHp(9) == 0 && MaxHp(10) == 10 && MaxHp(49) == 10 && MaxHp(50) == 25 && MaxHp(73) == 25);
  CHECK(SkillXpPercent(19) == 0 && SkillXpPercent(20) == 25 && SkillXpPercent(73) == 25);
  CHECK(SoulPercent(29) == 0 && SoulPercent(30) == 25 && SoulPercent(73) == 25);

  // Damage: regular enemies first, bosses and mini bosses only with the full set
  CHECK(Near(DealtMult(59, Target::kRegular), 1.0) && Near(DealtMult(60, Target::kRegular), 1.10));
  CHECK(Near(DealtMult(72, Target::kRegular), 1.10) && Near(DealtMult(73, Target::kRegular), 1.15));
  CHECK(Near(DealtMult(72, Target::kOther), 1.0) && Near(DealtMult(73, Target::kOther), 1.05));
  CHECK(Near(TakenMult(39, Target::kRegular), 1.0) && Near(TakenMult(40, Target::kRegular), 0.90));
  CHECK(Near(TakenMult(73, Target::kOther), 1.0));

  // Who is regular: only the enemies with a blue card
  CHECK(TargetOf(7) == Target::kRegular);    // Skeleton
  CHECK(TargetOf(46) == Target::kOther);     // Gergoth
  CHECK(TargetOf(103) == Target::kOther);    // R. Phantom Bat, mini boss
  CHECK(TargetOf(53) == Target::kOther);     // Dracula's second form has no card of its own
  CHECK(TargetOf(0xFFFF) == Target::kOther);

  // The step just reached and the next one
  CHECK(StepsReached(0) == 0 && StepsReached(10) == 1 && StepsReached(72) == 6 && StepsReached(73) == 7);
  CHECK(NextStep(0) && NextStep(0)->cards == 10);
  CHECK(NextStep(34) && NextStep(34)->cards == 40);
  CHECK(NextStep(73) == nullptr);

  // Skill experience: 25% more adds in the long run, each skill on its own
  {
    XpBonus xp;
    int extra = 0;
    for (int i = 0; i < 4; ++i) extra += xp.Extra(1, 3, 1, 25);
    CHECK(extra == 1);
    extra = 0;
    for (int i = 0; i < 40; ++i) extra += xp.Extra(1, 3, 5, 25);  // the mod's x5
    CHECK(extra == 50);
    XpBonus two;  // two skills in turn: neither takes the other's part
    int a = 0, b = 0;
    for (int i = 0; i < 40; ++i) {
      a += two.Extra(1, 3, 1, 25);
      b += two.Extra(1, 4, 1, 25);
    }
    CHECK(a == 10 && b == 10);
    CHECK(two.Extra(1, 3, 5, 0) == 0);
    CHECK(two.Extra(99, 3, 5, 25) == 0 && two.Extra(1, 999, 5, 25) == 0);  // not a skill
  }

  // Souls: the game's own sum, (chance + 5) x 1.5 per Soul Eater, in thousandths
  CHECK(SoulChance(40, 0, 5.0f, 1.5f) == 40);
  CHECK(SoulChance(40, 1, 5.0f, 1.5f) == 67);
  CHECK(SoulChance(40, 2, 5.0f, 1.5f) == 108);
  CHECK(SoulExtra(40, 0, 5.0f, 1.5f, 25) == 10);  // 4% -> 5%
  CHECK(SoulExtra(40, 0, 5.0f, 1.5f, 0) == 0);
  CHECK(SoulExtra(0, 0, 5.0f, 1.5f, 25) == 0);
  for (const int chance : {20, 40, 65, 100}) {  // with rings the finished chance is still a quarter higher
    for (const int rings : {1, 2, 3}) {
      const int before = SoulChance(chance, rings, 5.0f, 1.5f);
      const int after = SoulChance(chance + SoulExtra(chance, rings, 5.0f, 1.5f, 25), rings, 5.0f, 1.5f);
      CHECK(after >= before * 1.25 - 0.5 && after <= before * 1.25 + 4.0);
    }
  }
  CHECK(AbsorbThreshold(1500, 25) == 1875 && AbsorbThreshold(1500, 0) == 1500);

  // A message for every step passed, only once, and none for cards owned at the start
  {
    Announcer say;
    say.Start(12);
    CHECK(say.Reached(13) == nullptr);
    const Step* s = say.Reached(20);
    CHECK(s && s->cards == 20);
    CHECK(say.Reached(20) == nullptr && say.Reached(21) == nullptr);
    s = say.Reached(41);  // two at once: the later one
    CHECK(s && s->cards == 40);
    CHECK(say.Reached(41) == nullptr);
  }

  if (g_fail == 0) std::printf("card_rewards_core: all checks passed\n");
  return g_fail ? 1 : 0;
}
