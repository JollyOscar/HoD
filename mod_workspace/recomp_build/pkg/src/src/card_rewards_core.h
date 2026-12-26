// Rewards for blue enemy cards: the rules, without the game (offline test: mod_workspace/tools/tests/card_rewards_core_test.cpp).
//
// The number of blue cards a player owns opens the steps of kSteps, for all their characters. Every step stays and adds
// to the ones before it. "Regular" enemies are the ones with a blue card: bosses and the Ch10/11 mini bosses are not.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

#include "cards_core.h"

namespace harmony::card_rewards {

struct Step {
  int cards;
  const char* text;
};
constexpr Step kSteps[] = {
    {10, "+10 max HP"},
    {20, "+25% skill XP"},
    {30, "+25% soul, spell and glyph chance"},
    {40, "10% less damage from regular enemies"},
    {50, "+15 max HP"},
    {60, "+10% damage to regular enemies"},
    {73, "+5% damage to all enemies"},
};
constexpr int kAllBlue = kSteps[std::size(kSteps) - 1].cards;

constexpr int MaxHp(int blue) { return (blue >= 10 ? 10 : 0) + (blue >= 50 ? 15 : 0); }
constexpr int SkillXpPercent(int blue) { return blue >= 20 ? 25 : 0; }
constexpr int SoulPercent(int blue) { return blue >= 30 ? 25 : 0; }

enum class Target { kRegular, kOther };
constexpr Target TargetOf(uint32_t enemy_id) {
  const cards::Card* card = cards::Find(enemy_id);
  return card && card->kind == cards::Kind::kRegular ? Target::kRegular : Target::kOther;
}
constexpr double DealtMult(int blue, Target target) {
  return 1.0 + (blue >= 60 && target == Target::kRegular ? 0.10 : 0.0) + (blue >= kAllBlue ? 0.05 : 0.0);
}
constexpr double TakenMult(int blue, Target from) { return blue >= 40 && from == Target::kRegular ? 0.90 : 1.0; }

constexpr int StepsReached(int blue) {
  int n = 0;
  for (const Step& s : kSteps) n += blue >= s.cards ? 1 : 0;
  return n;
}
constexpr const Step* NextStep(int blue) {
  const int n = StepsReached(blue);
  return n < static_cast<int>(std::size(kSteps)) ? &kSteps[n] : nullptr;
}

// The game adds experience in whole hits, so the extra part is saved up per skill until it makes one.
class XpBonus {
 public:
  // How many more times to add a hit that counts `times` times.
  int Extra(uint32_t kind, uint32_t id, int times, int percent) {
    if (kind >= kKinds || id >= kIds || times <= 0 || percent <= 0) return 0;
    int& saved = saved_[kind * kIds + id];
    saved += times * percent;
    const int extra = saved / 100;
    saved %= 100;
    return extra;
  }

 private:
  static constexpr uint32_t kKinds = 8, kIds = 64;
  std::array<int, kKinds * kIds> saved_{};
};

// Chance of an enemy's soul in thousandths (sub_82243248): rate + luck, then (chance + add) x mult for every Soul Eater.
constexpr int SoulChance(int chance, int rings, float add, float mult) {
  for (int i = 0; i < rings; ++i) chance = static_cast<int>((static_cast<float>(chance) + add) * mult);
  return chance;
}
// What to add to rate + luck so that the finished chance is `percent` higher.
constexpr int SoulExtra(int chance, int rings, float add, float mult, int percent) {
  if (chance <= 0 || percent <= 0) return 0;
  const int want = (SoulChance(chance, rings, add, mult) * (100 + percent) + 50) / 100;
  int extra = 0;
  while (extra < 1000 && SoulChance(chance + extra, rings, add, mult) < want) ++extra;
  return extra;
}
// Spells and glyphs: the finished chance in ten thousandths.
constexpr uint64_t AbsorbThreshold(uint64_t threshold, int percent) {
  return threshold * static_cast<uint64_t>(100 + percent) / 100u;
}

// Which step to tell the player about.
class Announcer {
 public:
  void Start(int blue) { told_ = StepsReached(blue); }
  const Step* Reached(int blue) {
    const int n = StepsReached(blue);
    if (n <= told_) return nullptr;
    told_ = n;
    return &kSteps[n - 1];
  }

 private:
  int told_ = 0;
};

}  // namespace harmony::card_rewards
