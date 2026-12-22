// Dual crushes keep up with the difficulty (v3.2.2): the pure math (no engine, no globals), tested
// offline by tools/tests/crush_scale_core_test.cpp.
//
// A dual crush's power is a table value and both players' INT, doubled on the game's Hard. Weapons
// get better on Hard+ and Legend, crushes don't, so a crush took about 1/2 (Hard+) or 1/4 (Legend)
// of the share of a health bar it takes on Hard. Here every crush hit is worked out against the
// enemy as it is on a reference difficulty (its DEF there) and the result is multiplied by how much
// more HP the enemy really has. With the same INT the hit is then the same share of the health bar
// as on the reference, for every enemy and whatever its DEF is.
//   Reference: vanilla Hard. In Endless it is Normal for a run that started on Normal, so a loot
//   step (which loads a Hard stage file but keeps the boss on the wave curve) changes nothing.
//   Normal and Hard outside Endless are never touched.
#pragma once

#include <algorithm>
#include <cmath>

namespace harmony::crush_scale::core {

constexpr float kMaxDef = 255.0f;  // sub_82240538 caps an enemy's DEF here

// Vanilla stage-file multipliers (section 0 of stage00_XX_set[_hard].dat): HP and DEF.
struct Mults {
  float hp = 1.0f, def = 1.0f;
};
struct StageMults {
  Mults mob, boss;
};
constexpr int kChapters = 11;
constexpr StageMults kNormal[kChapters] = {
    {{1.0f, 1.0f}, {1.0f, 1.0f}},  {{1.25f, 1.0f}, {1.0f, 1.0f}}, {{1.5f, 1.0f}, {1.0f, 1.0f}},
    {{1.75f, 1.0f}, {1.0f, 1.0f}}, {{2.0f, 1.0f}, {1.0f, 1.0f}},  {{2.0f, 1.0f}, {1.0f, 1.0f}},
    {{2.0f, 1.0f}, {1.0f, 1.0f}},  {{2.5f, 1.0f}, {1.0f, 1.0f}},  {{2.5f, 1.0f}, {1.0f, 1.0f}},
    {{2.0f, 1.0f}, {1.0f, 1.0f}},  {{2.0f, 1.0f}, {1.0f, 1.0f}},
};
constexpr StageMults kHard[kChapters] = {
    {{4.0f, 1.0f}, {2.75f, 2.0f}}, {{4.0f, 1.0f}, {2.5f, 2.0f}},  {{4.25f, 1.0f}, {2.5f, 2.0f}},
    {{4.25f, 1.0f}, {2.25f, 2.0f}}, {{4.5f, 1.0f}, {2.0f, 2.0f}}, {{4.5f, 1.0f}, {2.0f, 2.0f}},
    {{4.5f, 1.0f}, {2.0f, 2.0f}},  {{5.5f, 1.25f}, {2.0f, 2.0f}}, {{5.5f, 1.25f}, {2.0f, 2.0f}},
    {{4.0f, 2.0f}, {2.0f, 2.0f}},  {{4.0f, 2.0f}, {2.0f, 2.0f}},
};

// The stage this machine has loaded. tier / start_tier: 0 Normal, 1 Hard, 2 Hard+, 3 Legend.
struct Stage {
  int chapter = 0;  // 0 = none
  int tier = 0;
  int wave = 0;  // Endless wave, 0 = not an Endless run
  int start_tier = 0;
};

// The difficulty whose crush share of the health bar is kept: 0 Normal, 1 Hard.
inline int ReferenceTier(const Stage& s) {
  const int t = s.wave > 0 ? s.start_tier : s.tier;
  return t <= 0 ? 0 : 1;
}
inline bool Active(const Stage& s) {
  return s.chapter >= 1 && s.chapter <= kChapters && (s.wave > 0 || s.tier >= 2);
}
// The game doubles crush power whenever its Hard flag is on. A run measured against Normal must
// not get that when a loot step loads a Hard stage.
inline bool UndoHardDoubling(const Stage& s) {
  return Active(s) && s.tier >= 1 && ReferenceTier(s) == 0;
}
// power = P + P * INT / 64 + INT / 4 with P already doubled -> the same with P not doubled.
inline float UndoubledPower(float power, float avg_int) { return (power + avg_int * 0.25f) * 0.5f; }

struct HitScale {
  float def = 1.0f;     // on the enemy's DEF before the game's damage formula
  float damage = 1.0f;  // on the formula's result
};
// loaded: the multipliers the loaded stage really uses. endless_hp: Endless' own HP multiplier on
// top of the stage (1 outside a run). base_def: the enemy's DEF before the stage (<= 0: unknown).
inline HitScale ForHit(const Stage& s, bool boss, const Mults& loaded, float endless_hp, float base_def) {
  HitScale out;
  if (!Active(s)) return out;
  const int ref_tier = ReferenceTier(s);
  const StageMults& table = (ref_tier == 0 ? kNormal : kHard)[s.chapter - 1];
  // On the reference stage itself, the file's own numbers (an install may carry changed ones).
  const Mults ref = s.tier == ref_tier ? loaded : (boss ? table.boss : table.mob);
  if (!(loaded.hp > 0.0f) || !(loaded.def > 0.0f) || !(ref.hp > 0.0f) || !(ref.def > 0.0f) ||
      !(endless_hp > 0.0f) || !std::isfinite(loaded.hp * loaded.def * endless_hp)) {
    return out;
  }
  out.damage = loaded.hp * endless_hp / ref.hp;
  out.def = base_def > 0.0f ? std::min(kMaxDef, base_def * ref.def) / std::min(kMaxDef, base_def * loaded.def)
                            : ref.def / loaded.def;
  return out;
}

// The game's damage formula (sub_82227B70) before resistances, for the offline test.
inline float GameDamage(float power, float def) {
  const float a = power - def * 0.5f;
  return a < 1.0f ? 1.0f : std::max(1.0f, a * (256.0f - def) / 256.0f);
}

}  // namespace harmony::crush_scale::core
