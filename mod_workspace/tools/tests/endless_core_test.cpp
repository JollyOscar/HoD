// Offline test for the Endless mode math (src/endless_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/endless_core_test.cpp -o /tmp/t && /tmp/t
#include "endless_core.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace core = harmony::endless::core;

static int g_fail = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
      ++g_fail;                                                        \
    }                                                                  \
  } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

int main() {
  // Off and wave 1 are the tier's own numbers.
  for (int w : {0, 1, -5}) {
    CHECK(core::HpMult(w) == 1.0f);
    CHECK(core::AtkMult(w) == 1.0f);
    CHECK(core::SpeedMult(w) == 1.0f);
  }
  CHECK(Near(core::HpMult(2), 1.10f));
  CHECK(Near(core::AtkMult(2), 1.05f));
  CHECK(Near(core::SpeedMult(2), 1.02f));
  CHECK(Near(core::HpMult(12), 2.8531f));   // second loop of the 11-boss route
  CHECK(Near(core::AtkMult(12), 1.7103f));
  CHECK(Near(core::SpeedMult(12), 1.22f));
  CHECK(Near(core::SpeedMult(16), 1.30f));
  CHECK(Near(core::SpeedMult(100), 1.30f));  // capped
  for (int w = 1; w < 200; ++w) {           // never weaker than the wave before
    CHECK(core::HpMult(w + 1) >= core::HpMult(w));
    CHECK(core::AtkMult(w + 1) >= core::AtkMult(w));
    CHECK(core::SpeedMult(w + 1) >= core::SpeedMult(w));
  }
  CHECK(std::isfinite(core::HpMult(1 << 30)));
  CHECK(Near(core::HpMult(23), 8.1403f));
  CHECK(core::HpMult(9999) == core::kHpCap);
  CHECK(core::AtkMult(9999) == core::kAtkCap);
  CHECK(core::HpMult(12) / core::HpMult(11) > 1.099f);  // compounding: every wave +10% of the last

  // Route loops.
  CHECK(core::NextChapter(1, 1, 11) == 2);
  CHECK(core::NextChapter(11, 1, 11) == 1);
  CHECK(core::NextChapter(6, 1, 6) == 1);
  CHECK(core::NextChapter(11, 7, 11) == 7);
  CHECK(core::NextChapter(1, 1, 1) == 1);  // one-chapter route
  CHECK(core::LoopOf(1, 1, 11) == 1);
  CHECK(core::LoopOf(11, 1, 11) == 1);
  CHECK(core::LoopOf(12, 1, 11) == 2);
  CHECK(core::LoopOf(3, 1, 1) == 3);
  CHECK(core::LoopOf(0, 1, 11) == 0);

  // Random boss: always in the route, never the one just beaten, every other one reachable.
  for (int last = 1; last <= 11; ++last) {
    bool seen[12] = {};
    for (uint32_t r = 0; r < 200; ++r) {
      const int ch = core::RandomChapter(r * 2654435761u, last, 1, 11);
      CHECK(ch >= 1 && ch <= 11 && ch != last);
      seen[ch] = true;
    }
    for (int c = 1; c <= 11; ++c) CHECK(seen[c] == (c != last));
  }
  CHECK(core::RandomChapter(12345u, 1, 1, 1) == 1);  // one-chapter route
  for (uint32_t r = 0; r < 50; ++r) {
    const int ch = core::RandomChapter(r, 0, 7, 11);  // first wave: any of the route
    CHECK(ch >= 7 && ch <= 11);
  }

  // Loot steps: Normal 1-8, Hard 9-15, Hard+ 16-22, Legend from 23.
  CHECK(core::LootTier(0) == 0 && core::LootTier(1) == 0 && core::LootTier(8) == 0);
  CHECK(core::LootTier(9) == 1 && core::LootTier(15) == 1);
  CHECK(core::LootTier(16) == 2 && core::LootTier(22) == 2);
  CHECK(core::LootTier(23) == 3 && core::LootTier(500) == 3 && core::LootTier(1 << 30) == 3);
  CHECK(core::LootStepWave(0) == 1 && core::LootStepWave(1) == 9);
  CHECK(core::LootStepWave(2) == 16 && core::LootStepWave(3) == 23);
  // A tier's loot never comes before the boss has that tier's regular HP, and comes on the first
  // wave that does (Ch5..11, where Hard is x2 Normal; from Hard up it holds for every chapter).
  for (int ch = 1; ch <= 11; ++ch) {
    for (int st = ch >= 5 ? 0 : 1; st <= 3; ++st) {
      for (int w = 1; w <= 60; ++w) {
        const float hp = core::TierBossHp(ch, st) * core::HpMult(w);
        const int tier = core::LootTier(w, st);
        CHECK(hp >= core::TierBossHp(ch, tier));
        CHECK(tier == 3 || hp < core::TierBossHp(ch, tier + 1));
      }
    }
  }

  // Start tier: the run begins on the picked Difficulty and steps up from there.
  for (int st = 0; st <= 3; ++st) {
    CHECK(core::LootTier(1, st) == st);
    CHECK(core::LootTier(8, st) == st);
    CHECK(core::LootTier(9, st) == std::min(3, st + 1));
    CHECK(core::LootTier(500, st) == 3);
    CHECK(core::LootTier(1, st) == core::LootTier(1) + st);  // Normal start unchanged
  }
  CHECK(core::LootTier(15, 1) == 2 && core::LootTier(16, 1) == 3);  // Hard run: Hard+ 9-15, Legend from 16
  CHECK(core::LootTier(8, 2) == 2 && core::LootTier(9, 2) == 3);    // Hard+ run: Legend from 9
  // Wave 1 on the start tier's own stage is the regular game: nothing on top.
  for (int ch = 1; ch <= 11; ++ch) {
    for (int st = 0; st <= 3; ++st) {
      const auto sc = core::ForStage(1, ch, st, st);
      CHECK(sc.hp == 1.0f && sc.atk == 1.0f && sc.speed == 1.0f);
      // Any wave / loaded tier: the total over Normal is the start tier times the curve.
      for (int w : {2, 4, 9, 30}) {
        for (int tier = st; tier <= 3; ++tier) {
          const auto s2 = core::ForStage(w, ch, tier, st);
          CHECK(Near(s2.hp * core::TierBossHp(ch, tier), core::TierBossHp(ch, st) * core::HpMult(w)));
          CHECK(Near(s2.atk * core::TierBossAtk(ch, tier), core::TierBossAtk(ch, st) * core::AtkMult(w)));
          CHECK(Near(s2.speed * core::TierSpeed(tier), core::TierSpeed(st) * core::SpeedMult(w)));
        }
      }
    }
  }
  {
    // Hard run, Ch1, wave 9 lands on a Hard+ stage: Hard+ HP x2 over Hard is taken back out.
    const auto sc = core::ForStage(9, 1, 2, 1);
    CHECK(Near(sc.hp, 2.14359f / 2.0f));
    CHECK(Near(sc.speed, 1.16f / 1.15f));
  }

  // On top of the stage: the tier's own boost comes back out, so the total follows the curve.
  for (int ch = 1; ch <= 11; ++ch) {
    for (int w : {1, 2, 4, 7, 10, 30}) {
      for (int tier = 0; tier <= 3; ++tier) {
        const auto sc = core::ForStage(w, ch, tier);
        CHECK(Near(sc.hp * core::TierBossHp(ch, tier), core::HpMult(w)));
        CHECK(Near(sc.atk * core::TierBossAtk(ch, tier), core::AtkMult(w)));
        CHECK(Near(sc.speed * core::TierSpeed(tier), core::SpeedMult(w)));
      }
    }
  }
  {
    const auto sc = core::ForStage(9, 1, 1);  // bot scenario: wave 9, Ch1 Hard
    CHECK(Near(sc.hp, 2.14359f / 2.75f));
    CHECK(std::fabs(1680.0f * 2.75f * sc.hp - 1680.0f * 2.14359f) < 0.1f);
    CHECK(Near(sc.speed, 1.16f));
    const auto off = core::ForStage(0, 5, 3);
    CHECK(off.hp == 1.0f && off.atk == 1.0f && off.speed == 1.0f);
    CHECK(Near(core::TierBossHp(11, 3), 8.0f));
    CHECK(Near(core::TierBossAtk(1, 2), 6.0f));
  }

  // HP rescaling.
  {
    core::HpTrack t;
    float hp = 1680.0f, max = 1680.0f;  // Ch1 Normal Gergoth, full HP
    CHECK(!core::Rescale(t, hp, max, 1.0f));  // x1: tracked, nothing written
    CHECK(core::Rescale(t, hp, max, 1.15f));
    CHECK(Near(max, 1932.0f) && Near(hp, 1932.0f));
    CHECK(!core::Rescale(t, hp, max, 1.15f));  // same wave: stays put
    hp = 966.0f;                                // half HP
    CHECK(core::Rescale(t, hp, max, 1.30f));  // wave moves on mid-fight: keeps the fraction
    CHECK(Near(max, 2184.0f) && Near(hp, 1092.0f));
    CHECK(core::Rescale(t, hp, max, 1.0f));   // endless off: back to the game's own max
    CHECK(Near(max, 1680.0f) && Near(hp, 840.0f));
  }
  {
    // A reused object (the game wrote a different max): starts over from the new max.
    core::HpTrack t;
    float hp = 100.0f, max = 100.0f;
    CHECK(core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(max, 200.0f));
    hp = 50.0f;
    max = 50.0f;  // new enemy in the same slot
    CHECK(core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(max, 100.0f) && Near(hp, 100.0f));
    // Damage taken in between, same object: no rescale at the same wave.
    hp = 30.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    CHECK(Near(hp, 30.0f) && Near(max, 100.0f));
  }
  {
    // Dead, odd or not-yet-set values are left alone.
    core::HpTrack t;
    float hp = 0.0f, max = 500.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f) && hp == 0.0f && max == 500.0f);
    hp = 900.0f;  // above max (parked boss form)
    CHECK(!core::Rescale(t, hp, max, 2.0f) && max == 500.0f);
    hp = NAN;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    hp = 10.0f;
    max = 0.0f;
    CHECK(!core::Rescale(t, hp, max, 2.0f));
    hp = 1.0f;  // never scaled down to 0 HP
    max = 10.0f;
    core::HpTrack u;
    CHECK(core::Rescale(u, hp, max, 2.0f));
    hp = 0.4f;  // a sliver left
    CHECK(core::Rescale(u, hp, max, 1.0f) && hp >= 0.2f && hp <= max);
  }

  if (g_fail) {
    std::printf("%d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("endless_core: all checks passed\n");
  return 0;
}
