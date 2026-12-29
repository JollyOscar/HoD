// Each character's own achievements: what has to happen in a stage. The list itself (names, points, texts) and those
// that a look at the save or the record can tell are in achievements_core.h, Sorin's three in its SorinStage.
// No game code in here (offline test: tools/tests/hero_achievements_core_test.cpp).
//
// A skill is known from two places of the game: what this player asks for when they cast, and which skill gets the
// experience of a hit. The second exists only for skills that level by use (subweapons, glyphs, spirits, beasts), so
// "finish with" and "kill with one" are kept to those.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "achievements_core.h"
#include "rafe_cards_core.h"
#include "skill_levels_core.h"

namespace harmony::achievements {

struct HeroRule {
  enum class Kind : uint8_t {
    kClear,      // a cleared chapter
    kFinish,     // the last hit on a boss came from one of the skills `ids`
    kOneCast,    // `count` enemies killed by one use of that skill
    kUntouched,  // a boss beaten without losing HP from the first hit on it
  };
  Id id;
  int hero;
  Kind kind = Kind::kClear;
  int min_tier = 0;           // 0 Normal .. 3 Legend
  int chapter = 0;            // 0 = any
  bool no_deaths = false, no_heals = false;
  uint32_t under_ms = 0;      // and no boss warp
  uint32_t category = 0;      // of the skills below
  uint64_t ids = 0;           // a bit per id, 0 = every skill that attacks
  int count = 0;              // kClear: this many different ones used; kOneCast: kills
  bool none = false;          // kClear: none of them used
};

constexpr uint64_t SkillBit(uint32_t id) { return uint64_t{1} << id; }
constexpr int kHardUp = 1, kHardPlusUp = 2;

// A pair of Rafe's cards counts as one skill of a category the game doesn't have.
constexpr uint32_t kRafePairs = 100;
constexpr skill_levels::Item PairSkill(rafe::Arcana a, rafe::Suit s) {
  if (!rafe::Is(a) || !rafe::Is(s)) return {};
  return {kRafePairs, static_cast<uint32_t>(a) * static_cast<uint32_t>(rafe::kSuits) + static_cast<uint32_t>(s)};
}
constexpr uint64_t kAnyPair = (uint64_t{1} << (rafe::kArcanas * rafe::kSuits)) - 1u;

namespace rules {
using K = HeroRule::Kind;
namespace sl = skill_levels;
inline constexpr HeroRule kAll[] = {
    {.id = Id::kPowerOfDominance, .hero = 1, .category = sl::kSoul, .count = 4},
    {.id = Id::kMyOwnMan, .hero = 1, .min_tier = kHardPlusUp, .chapter = 6, .category = sl::kSoul, .none = true},
    {.id = Id::kDarkRepertoire, .hero = 2, .category = sl::kDarkMagic, .ids = SkillBit(1) | SkillBit(2) | SkillBit(3), .count = 3},
    {.id = Id::kFullToolbox, .hero = 3, .category = sl::kSubweapon, .count = 4},
    {.id = Id::kPaperCut, .hero = 3, .kind = K::kFinish, .category = sl::kSubweapon, .ids = SkillBit(9)},
    {.id = Id::kOutOfTheFrame, .hero = 3, .min_tier = kHardPlusUp, .chapter = 4, .no_deaths = true},
    {.id = Id::kUntouchedByTime, .hero = 4, .kind = K::kUntouched, .min_tier = kHardUp},
    {.id = Id::kGrandCross, .hero = 4, .kind = K::kFinish, .min_tier = kHardPlusUp, .category = sl::kSubweapon, .ids = SkillBit(3)},
    {.id = Id::kHolyDownpour, .hero = 5, .kind = K::kOneCast, .category = sl::kSubweapon, .ids = SkillBit(2), .count = 4},
    {.id = Id::kAllegro, .hero = 5, .min_tier = kHardPlusUp, .under_ms = kStormMs},
    {.id = Id::kGlyphScholar, .hero = 6, .category = sl::kGlyph, .count = 4},
    {.id = Id::kLightsOut, .hero = 6, .kind = K::kFinish, .category = sl::kGlyph, .ids = SkillBit(3) | SkillBit(7)},
    {.id = Id::kDominus, .hero = 6, .min_tier = kHardPlusUp, .chapter = 6, .no_deaths = true},
    {.id = Id::kShowOff, .hero = 7, .category = sl::kSpell, .count = 5},
    {.id = Id::kNoTimeToHeal, .hero = 7, .min_tier = kHardPlusUp, .no_heals = true, .category = sl::kSpell, .ids = SkillBit(2), .none = true},
    {.id = Id::kBelnadesMagic, .hero = 8, .category = sl::kSpirit, .ids = SkillBit(0) | SkillBit(1) | SkillBit(2), .count = 3},
    {.id = Id::kChainLightning, .hero = 8, .kind = K::kOneCast, .category = sl::kSpirit, .ids = SkillBit(2), .count = 4},
    {.id = Id::kFourFriends, .hero = 9, .category = sl::kBeast, .ids = SkillBit(0) | SkillBit(1) | SkillBit(2) | SkillBit(3), .count = 4},
    {.id = Id::kHereKitty, .hero = 9, .kind = K::kFinish, .category = sl::kBeast, .ids = SkillBit(2)},
    {.id = Id::kChildsPlay, .hero = 9, .min_tier = kHardPlusUp, .chapter = 6, .no_deaths = true},
    {.id = Id::kNothingButTheWhip, .hero = 10, .min_tier = kHardUp, .category = sl::kSubweapon, .none = true},
    {.id = Id::kNintendoHard, .hero = 10, .min_tier = kHardPlusUp, .chapter = 10, .no_deaths = true, .no_heals = true},
    {.id = Id::kStarShower, .hero = 11, .kind = K::kFinish, .category = sl::kSubweapon, .ids = SkillBit(19)},
    {.id = Id::kTheLastBrother, .hero = 11, .min_tier = kHardPlusUp, .chapter = 11, .no_heals = true},
    {.id = Id::kFullSpread, .hero = 13, .category = kRafePairs, .ids = kAnyPair, .count = 4},
    {.id = Id::kFinalReading, .hero = 13, .kind = K::kFinish, .category = kRafePairs, .ids = kAnyPair},
    {.id = Id::kThirteenthCard, .hero = 13, .min_tier = kHardPlusUp, .chapter = 5, .no_deaths = true},
};
}  // namespace rules

// Whether this skill is one the rule is about.
constexpr bool Means(const HeroRule& rule, skill_levels::Item skill) {
  if (rule.category == 0 || skill.category != rule.category) return false;
  if (rule.ids == 0) return skill_levels::Has(static_cast<uint32_t>(rule.hero), skill.category, skill.id);
  return skill.id < 64 && (rule.ids & SkillBit(skill.id)) != 0;
}

// What the local player does in one stage. Times are seconds of any steady clock. God Mode is up to the caller.
class HeroStage {
 public:
  // A shot's hit, the experience for it and the kill it makes come in the same step, in no fixed order.
  static constexpr double kSameHit = 0.1;
  // The game may count a boss as beaten only some time after the last hit (as for Sorin's One Draw).
  static constexpr double kBossCounted = 2.0, kEnemyCounted = 0.5;

  void OnStageStarted(int tier) {
    *this = {};
    tier_ = tier;
  }

  void OnCast(skill_levels::Item skill) {
    if (skill.category == 0) return;
    used_.insert({skill.category, skill.id});
    chains_[{skill.category, skill.id}] = 0;
  }

  // An attack went into an enemy. `mine` = the local player's.
  void OnAttack(uint32_t enemy, bool mine, bool boss, double now) {
    if (attacks_.size() > 512) attacks_.clear();
    const Attack a{now, mine};
    attacks_[enemy] = a;
    if (boss || fight_since_ >= 0.0) last_ = a;
    if (!boss) return;
    if (fight_since_ < 0.0) fight_since_ = now;
    fought_ = fought_ || mine;
  }

  void OnHurt(double now) { hurt_at_ = now; }

  // The game has counted an enemy as beaten.
  Set OnKill(int hero, uint32_t enemy, bool boss, double now) {
    Set out;
    if (boss) {
      for (const HeroRule& rule : rules::kAll) {
        if (rule.kind == HeroRule::Kind::kUntouched && rule.hero == hero && tier_ >= rule.min_tier && fought_ &&
            fight_since_ >= 0.0 && hurt_at_ < fight_since_) {
          out.set(Index(rule.id));
        }
      }
    }
    // A boss of several parts is hit in another place than the one that is counted: its last hit is taken then.
    const auto it = attacks_.find(enemy);
    const Attack a = it != attacks_.end() ? it->second : boss ? last_ : Attack{};
    if (boss) {
      fight_since_ = -1.0;
      fought_ = false;
    }
    if (it != attacks_.end()) attacks_.erase(it);
    if (!a.mine || now - a.at > (boss ? kBossCounted : kEnemyCounted)) return out;
    for (const SkillHit& hit : hits_) {
      if (hit.skill.category != 0 && std::fabs(hit.at - a.at) <= kSameHit) return out | Killed(hero, hit.skill, boss);
    }
    if (now - a.at <= kSameHit) waiting_.push_back({now, boss});  // the experience may still come
    return out;
  }

  // The game gives this skill the experience of a hit.
  Set OnSkillHit(int hero, skill_levels::Item skill, double now) {
    Set out;
    if (skill.category == 0) return out;
    used_.insert({skill.category, skill.id});
    hits_[next_hit_] = {skill, now};
    next_hit_ = (next_hit_ + 1) % std::size(hits_);
    for (const Waiting& w : waiting_) {
      if (now - w.at <= kSameHit) out |= Killed(hero, skill, w.boss);
    }
    waiting_.clear();
    return out;
  }

  Set OnClear(const Clear& c) const {
    Set out;
    if (c.god || c.chapter < 1 || c.chapter > kChapters) return out;
    for (const HeroRule& rule : rules::kAll) {
      if (rule.kind != HeroRule::Kind::kClear || rule.hero != c.character || c.tier < rule.min_tier) continue;
      if (rule.chapter != 0 && rule.chapter != c.chapter) continue;
      if ((rule.no_deaths && c.deaths > 0) || (rule.no_heals && c.heals > 0)) continue;
      if (rule.under_ms != 0 && (c.ms == 0 || c.ms >= rule.under_ms || c.warped)) continue;
      const int used = Used(rule);
      if (rule.none ? used > 0 : used < rule.count) continue;
      out.set(Index(rule.id));
    }
    return out;
  }

  // Different skills of the rule used so far.
  int Used(const HeroRule& rule) const {
    return static_cast<int>(
        std::count_if(used_.begin(), used_.end(), [&](const auto& s) { return Means(rule, {s.first, s.second}); }));
  }
  const std::set<std::pair<uint32_t, uint32_t>>& UsedSkills() const { return used_; }  // category, id

 private:
  struct Attack {
    double at = -1e9;
    bool mine = false;
  };
  struct SkillHit {
    skill_levels::Item skill;
    double at = -1e9;
  };
  struct Waiting {
    double at;
    bool boss;
  };

  Set Killed(int hero, skill_levels::Item skill, bool boss) {
    Set out;
    const int chain = ++chains_[{skill.category, skill.id}];
    for (const HeroRule& rule : rules::kAll) {
      if (rule.hero != hero || tier_ < rule.min_tier || !Means(rule, skill)) continue;
      if (rule.kind == HeroRule::Kind::kFinish && boss) out.set(Index(rule.id));
      if (rule.kind == HeroRule::Kind::kOneCast && chain >= rule.count) out.set(Index(rule.id));
    }
    return out;
  }

  int tier_ = 0;
  std::set<std::pair<uint32_t, uint32_t>> used_;
  std::unordered_map<uint32_t, Attack> attacks_;  // the last one on each enemy
  Attack last_;                                   // in a boss fight, on anything
  SkillHit hits_[8];
  size_t next_hit_ = 0;
  std::vector<Waiting> waiting_;
  std::map<std::pair<uint32_t, uint32_t>, int> chains_;  // kills of a skill since it was last cast
  double fight_since_ = -1.0, hurt_at_ = -1e9;
  bool fought_ = false;
};

}  // namespace harmony::achievements
