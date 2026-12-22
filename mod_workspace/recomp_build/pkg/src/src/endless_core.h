// Endless mode: the scaling math, kept free of game and engine headers so it can be tested
// offline (mod_workspace/tools/tests/endless_core_test.cpp, plain g++).
//
// A wave is one boss. Wave 1 is a boss of the route at the start tier's own numbers (the Difficulty
// the host picked for the run: a Hard run's wave 1 is regular Hard); every boss beaten makes
// everything that follows stronger, on top of that start tier (Normal..Legend). HP and
// damage compound per wave (Alex, 2026-12-20: "a small exponential increase to each boss"), so a
// run always ends somewhere; speed grows linearly and stops at x1.30 (it changes how fights feel):
//   enemy HP      x 1.10 ^ (wave - 1)   (wave 12 x2.85, wave 23 x8.14; at most x1000)
//   enemy damage  x 1.05 ^ (wave - 1)   (wave 12 x1.71, wave 23 x2.93; at most x100)
//   enemy speed   x (1 + 0.02 * (wave - 1)), at most x1.30
// For scale: vanilla Hard is boss HP x2..2.75 over Normal (Dennis's datamine,
// difficulty_multipliers.tsv), which endless reaches at wave 9..12.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harmony::endless::core {

constexpr float kHpPerWave = 0.10f;   // compounding
constexpr float kAtkPerWave = 0.05f;  // compounding
constexpr float kHpCap = 1000.0f;
constexpr float kAtkCap = 100.0f;
constexpr float kSpeedPerWave = 0.02f;
constexpr float kSpeedCap = 1.30f;
constexpr int kMaxWave = 9999;

inline int ClampWave(int wave) { return std::clamp(wave, 0, kMaxWave); }

// wave 0 = endless is off: every multiplier is 1.
inline float HpMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f
                   : std::min(kHpCap, std::pow(1.0f + kHpPerWave, static_cast<float>(wave - 1)));
}
inline float AtkMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f
                   : std::min(kAtkCap, std::pow(1.0f + kAtkPerWave, static_cast<float>(wave - 1)));
}
inline float SpeedMult(int wave) {
  wave = ClampWave(wave);
  return wave <= 1 ? 1.0f : std::min(kSpeedCap, 1.0f + kSpeedPerWave * static_cast<float>(wave - 1));
}

// The route loops: after its last chapter comes its first again (Skip in the F6 menu).
inline int NextChapter(int chapter, int start_ch, int end_ch) {
  return chapter >= end_ch ? start_ch : chapter + 1;
}

// The next wave's boss: a random chapter of the route, never the one just beaten (when the route
// has more than one). r is any random number (the host's RNG); guests follow the host's pick.
inline int RandomChapter(uint32_t r, int last_ch, int start_ch, int end_ch) {
  const int n = end_ch - start_ch + 1;
  if (n <= 1) return start_ch;
  const bool skip = last_ch >= start_ch && last_ch <= end_ch;
  int k = static_cast<int>(r % static_cast<uint32_t>(skip ? n - 1 : n));
  int ch = start_ch + k;
  if (skip && ch >= last_ch) ++ch;
  return ch;
}

// ---- Loot escalation ----
// A run starts on the start tier (the run's Difficulty pick); the stage difficulty (and with it
// the boss chest and drop tables) steps up one tier only once the wave curve has made the bosses
// as strong (HP) as that tier's regular ones, up to Legend (Frank, 2026-12-22; it was every 3
// waves, long before the bosses caught up). Each tier is about x2 boss HP over the one below
// (Hard+ and Legend exactly; Normal -> Hard is x2 for Ch5..11 and x2.25..2.75 for Ch1..4, but the
// waves are the same for every chapter), so a step comes at every doubling of HpMult:
//   Normal run: Hard from wave 9, Hard+ from 16, Legend from 23
//   Hard run:   Hard+ from wave 9, Legend from 16
//   Hard+ run:  Legend from wave 9
// So from Ch5 on a boss is never scaled below its loaded stage's own HP. Death (Ch5) needs that: until he
// awakens his hit handler (sub_822BB528) allows 666 damage in total, counted from a copy of his unscaled
// full HP (+64192); scaled below it, his first hit put him at that full HP - 666 (wave 10: 21723/6599).
// tier: 0 Normal, 1 Hard, 2 Hard+, 3 Legend (Boss Rush's tier_mode).
constexpr float kLootStepHp = 2.0f;
inline int LootTier(int wave, int start_tier = 0) {
  int tier = std::clamp(start_tier, 0, 3);
  const float hp = HpMult(wave);
  for (float need = kLootStepHp; tier < 3 && hp >= need; need *= kLootStepHp) ++tier;
  return tier;
}
// The first wave whose loot is `steps` tiers above the start tier (for the F6 text).
inline int LootStepWave(int steps) {
  int wave = 1;
  while (wave < kMaxWave && LootTier(wave) < std::clamp(steps, 0, 3)) ++wave;
  return wave;
}

// What a tier already does to a chapter's boss over Normal, so the wave curve can take it back
// out: only the loot gets better at a step, the strength keeps following the curve.
//  * Normal -> Hard per chapter: vanilla stage-file boss multipliers (Dennis's datamine,
//    difficulty_multipliers.tsv: boss_hp / boss_atk).
//  * Hard+ / Legend over Hard: patchers/difficulty.py (HP x2 / x4, ATK x1.5 / x2.25) and
//    enemy_speed (x1.15 / x1.30). Boss DEF (Hard x2, Hard+ x1.2, Legend x1.44) is not taken out:
//    a step still makes the boss a little tougher.
constexpr float kHardBossHp[12] = {1.0f, 2.75f, 2.5f, 2.5f, 2.25f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f};
constexpr float kHardBossAtk[12] = {1.0f, 4.0f, 3.0f, 2.5f, 2.5f, 2.5f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f};
inline float TierBossHp(int chapter, int tier) {
  if (tier <= 0) return 1.0f;
  const float hard = kHardBossHp[std::clamp(chapter, 0, 11)];
  return tier == 1 ? hard : hard * (tier == 2 ? 2.0f : 4.0f);
}
inline float TierBossAtk(int chapter, int tier) {
  if (tier <= 0) return 1.0f;
  const float hard = kHardBossAtk[std::clamp(chapter, 0, 11)];
  return tier == 1 ? hard : hard * (tier == 2 ? 1.5f : 2.25f);
}
inline float TierSpeed(int tier) { return tier == 2 ? 1.15f : (tier >= 3 ? 1.30f : 1.0f); }

// The multipliers Endless applies on top of the loaded stage (chapter, tier) so that wave `wave`
// is the wave curve (HpMult...) over the start tier: wave 1 on the start tier's own stage is x1
// (exactly the regular game at that difficulty). Below 1 after a loot step is expected.
struct StageScale {
  float hp = 1.0f, atk = 1.0f, speed = 1.0f;
};
inline StageScale ForStage(int wave, int chapter, int tier, int start_tier = 0) {
  StageScale s;
  if (ClampWave(wave) <= 0) return s;
  s.hp = HpMult(wave) * TierBossHp(chapter, start_tier) / TierBossHp(chapter, tier);
  s.atk = AtkMult(wave) * TierBossAtk(chapter, start_tier) / TierBossAtk(chapter, tier);
  s.speed = SpeedMult(wave) * TierSpeed(start_tier) / TierSpeed(tier);
  return s;
}
// Which pass over the route wave `wave` is on (1-based).
inline int LoopOf(int wave, int start_ch, int end_ch) {
  const int n = std::max(1, end_ch - start_ch + 1);
  return wave <= 0 ? 0 : (wave - 1) / n + 1;
}

// Per enemy object: what its max HP was before scaling and which multiplier is applied now.
struct HpTrack {
  float base_max = 0.0f;     // the game's own max HP
  float applied = 1.0f;      // multiplier currently in the object
  float written_max = 0.0f;  // the max HP we wrote (a different value = new enemy or reset)
  bool valid = false;
};

// One enemy update. hp / max_hp are the object's current values; returns true when they must
// be written back (both updated in place). target = HpMult(wave).
//  * A new object (or one whose max HP the game changed: a reused slot, a reset) starts over
//    from its own max HP.
//  * When the multiplier changes while the enemy lives (the wave moved on, endless was turned
//    off), its HP keeps the same fraction of the new max.
//  * Dead (hp <= 0) or odd values (hp above max, not finite) are left alone.
inline bool Rescale(HpTrack& t, float& hp, float& max_hp, float target) {
  if (!std::isfinite(hp) || !std::isfinite(max_hp) || !std::isfinite(target)) return false;
  if (max_hp <= 0.0f || max_hp > 1e7f || hp <= 0.0f || hp > max_hp * 1.01f) return false;
  if (target <= 0.0f) target = 1.0f;
  if (!t.valid || max_hp != t.written_max) {
    t.base_max = max_hp;
    t.applied = 1.0f;
    t.written_max = max_hp;
    t.valid = true;
  }
  if (target == t.applied) return false;
  const bool full = hp >= max_hp;
  const float new_max = t.base_max * target;
  float new_hp = full ? new_max : hp * (target / t.applied);
  new_hp = std::clamp(new_hp, 1.0f, new_max);
  hp = new_hp;
  max_hp = new_max;
  t.applied = target;
  t.written_max = new_max;
  return true;
}

}  // namespace harmony::endless::core
