// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/crush_scale_core_test.cpp
#include <cmath>
#include <cstdio>

#include "crush_scale_core.h"
#include "endless_core.h"

using namespace harmony::crush_scale::core;
namespace ec = harmony::endless::core;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}
static bool Near(float a, float b, float rel = 1e-4f) { return std::fabs(a - b) <= rel * std::max(1e-6f, std::fabs(b)); }

// The mod's stage files: patchers/difficulty.py.
static Mults Loaded(int ch, int tier, bool boss) {
  const StageMults& t = (tier == 0 ? kNormal : kHard)[ch - 1];
  Mults m = boss ? t.boss : t.mob;
  if (tier >= 2) {
    m.hp *= tier == 2 ? 2.0f : 4.0f;
    m.def = std::min(boss ? 2.8f : 2.6f, m.def * (tier == 2 ? 1.2f : 1.44f));
  }
  return m;
}
// The game's crush power for a table value and the players' average INT.
static float Power(float p, float avg, bool hard) {
  if (hard) p *= 2.0f;
  return p + p * avg / 64.0f + avg / 4.0f;
}
// Share of an enemy's health bar one crush hit takes, through the mod.
static float Share(const Stage& s, bool boss, float hp, float def, float p, float avg) {
  const Mults m = Loaded(s.chapter, s.tier, boss);
  const float endless = ec::ForStage(s.wave, s.chapter, s.tier, s.start_tier).hp;
  const HitScale k = ForHit(s, boss, m, endless, def);
  float power = Power(p, avg, s.tier >= 1);
  if (UndoHardDoubling(s)) power = UndoubledPower(power, avg);
  return GameDamage(power, std::min(kMaxDef, def * m.def) * k.def) * k.damage / (hp * m.hp * endless);
}
static float VanillaShare(int ch, int tier, bool boss, float hp, float def, float p, float avg) {
  const Mults m = Loaded(ch, tier, boss);
  return GameDamage(Power(p, avg, tier >= 1), std::min(kMaxDef, def * m.def)) / (hp * m.hp);
}

int main() {
  const float powers[] = {16, 40, 45, 50, 80, 130}, ints[] = {5, 20, 60, 120}, defs[] = {0, 2, 9, 20, 60, 180, 255};
  bool untouched = true, tiers = true, start = true, smooth = true, mobs = true, undouble = true;
  for (int ch = 1; ch <= kChapters; ++ch)
    for (float p : powers)
      for (float avg : ints) {
        undouble &= Near(UndoubledPower(Power(p, avg, true), avg), Power(p, avg, false));
        for (float def : defs) {
          for (int t = 0; t <= 1; ++t)
            for (int b = 0; b <= 1; ++b) {
              const HitScale k = ForHit({ch, t, 0, 0}, b, Loaded(ch, t, b), 1.0f, def);
              untouched &= k.def == 1.0f && k.damage == 1.0f && !UndoHardDoubling({ch, t, 0, 0});
            }
          for (int t = 2; t <= 3; ++t) {
            tiers &= Near(Share({ch, t, 0, 0}, true, 2000, def, p, avg), VanillaShare(ch, 1, true, 2000, def, p, avg));
            mobs &= Near(Share({ch, t, 0, 0}, false, 100, def, p, avg), VanillaShare(ch, 1, false, 100, def, p, avg));
          }
          for (int st = 0; st <= 3; ++st) {
            const float want = VanillaShare(ch, st == 0 ? 0 : 1, true, 2000, def, p, avg);
            for (int wave = 1; wave <= 60; ++wave)
              for (int t = st; t <= 3; ++t) {  // whatever loot tier the wave loads
                const float got = Share({ch, t, wave, st}, true, 2000, def, p, avg);
                (wave == 1 && t == st ? start : smooth) &= Near(got, want, 2e-3f);
              }
          }
        }
      }
  Check(untouched, "Normal and Hard outside Endless are exactly the game's own");
  Check(undouble, "the Hard doubling comes out exactly");
  Check(tiers, "Hard+ / Legend: a crush hit takes the same share of any boss's health bar as on Hard");
  Check(mobs, "Hard+ / Legend: same for regular enemies");
  Check(start, "Endless wave 1 matches the start tier's regular game");
  Check(smooth, "Endless: same share on every wave, whatever loot tier the stage was loaded for");
  // Numbers for the write-up: Dracula (DEF 9) in Chapter 6, 130 power, 20 INT.
  for (int t = 1; t <= 3; ++t)
    std::printf("  Ch6 boss tier %d: %.2f%% of the bar per hit (without the mod %.2f%%)\n", t,
                100 * Share({6, t, 0, 0}, true, 1500, 9, 130, 20), 100 * VanillaShare(6, t, true, 1500, 9, 130, 20));
  // Odd input never breaks a hit.
  const HitScale bad = ForHit({3, 3, 0, 0}, true, {0.0f, 0.0f}, 1.0f, 10.0f);
  Check(bad.def == 1.0f && bad.damage == 1.0f, "missing stage multipliers: no change");
  Check(!Active({0, 3, 5, 0}) && !Active({12, 3, 0, 0}), "no chapter: off");
  std::printf("%s\n", g_fail ? "FAILED" : "ALL PASS");
  return g_fail ? 1 : 0;
}
