// Rare-drop pity protection: the pure decision logic (no engine, no globals), so it can be
// unit-tested offline (tools/tests/pity_core_test.cpp) and used by pity.cpp in the game.
//
// What counts:
//   * A chest roll is "eligible" when its runtime list (the chest's own listed drops plus the
//     pool the game adds for the opener's character, see docs/HOD_MECHANICS_AND_TECH.md) holds
//     at least one rare candidate: an item of 5 stars or more (game rarity, as in the loot
//     catalog / Loot viewer), not gold or a consumable, that this player owns fewer than 9 of.
//   * Every eligible roll that gives something else adds 1 to the player's dry streak; a rare
//     candidate resets it to 0. A 4-star item is a dry roll like any other. Ineligible rolls
//     (chests with no 5-star item for this character: nearly all of Normal, all but the boss
//     chest on most of Hard) don't count either way.
// What it does:
//   * From `soft_start` dry rolls on, a dry result is turned into a rare candidate with a chance
//     that rises in a straight line, reaching 100% at `hard_cap` dry rolls. So a player never
//     goes more than `hard_cap` eligible rolls without a 5-star item.
//   * The replacement is picked among the chest's own rare candidates with the odds the chest
//     already gives them (listed weight, or the even pool share), preferring items the player
//     owns none of. Nothing outside the chest's list can ever drop.

#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace harmony::pity {

// 0 = Off (vanilla), 1 = Gentle, 2 = Strong.
constexpr int kModeCount = 3;
constexpr int kDefaultMode = 1;
constexpr int kRareMinStars = 5;
constexpr int kMaxOwned = 9;

struct Params {
  int soft_start = 0;  // dry rolls before pity can start converting (0 = never)
  int hard_cap = 0;    // dry rolls at which the next eligible roll is always rare
};

inline Params ParamsForMode(int mode) {
  switch (mode) {
    case 1: return Params{25, 50};
    case 2: return Params{12, 25};
    default: return Params{0, 0};
  }
}

inline const char* ModeLabel(int mode) {
  switch (mode) {
    case 1: return "Gentle (guaranteed by 50 dry rolls)";
    case 2: return "Strong (guaranteed by 25 dry rolls)";
    default: return "Off (Vanilla)";
  }
}

// One entry of the chest's runtime roll list.
struct Entry {
  uint32_t gid = 0;
  double share = 0.0;  // chance this entry is the roll's result (any unit; only ratios matter)
  int category = 0;    // global item category (1 gold, 13 consumable, 3..12 gear/magic)
  int stars = 0;       // rarity, 0 = unknown
  int owned = 0;       // copies the player already has (0..9)
};

inline bool IsRareCandidate(const Entry& e) {
  if (e.gid == 0 || e.share <= 0.0) return false;
  if (e.category < 3 || e.category > 12) return false;  // gold, consumables, unknown
  return e.stars >= kRareMinStars && e.owned < kMaxOwned;
}

// Chance (0..1) that a dry roll is converted after `dry` previous dry rolls.
inline double ConvertChance(int dry, const Params& p) {
  if (p.hard_cap <= 0 || dry < p.soft_start) return 0.0;
  if (dry + 1 >= p.hard_cap) return 1.0;
  const double span = static_cast<double>(p.hard_cap - p.soft_start);
  return std::clamp(static_cast<double>(dry - p.soft_start + 1) / span, 0.0, 1.0);
}

struct Outcome {
  uint32_t gid = 0;        // the item the player gets (the rolled one unless converted)
  bool eligible = false;   // the list held a rare candidate
  bool rolled_rare = false;
  bool converted = false;
  double chance = 0.0;     // conversion chance that applied (0 when not dry-eligible)
  int dry_before = 0;
  int dry_after = 0;
};

// rolled_gid: what the game rolled. u_convert, u_pick: uniform randoms in [0, 1).
inline Outcome Decide(const std::vector<Entry>& entries, uint32_t rolled_gid, int dry,
                      const Params& p, double u_convert, double u_pick) {
  Outcome o;
  o.gid = rolled_gid;
  o.dry_before = std::max(0, dry);
  o.dry_after = o.dry_before;

  std::vector<const Entry*> rare, rare_new;
  for (const auto& e : entries) {
    if (!IsRareCandidate(e)) continue;
    rare.push_back(&e);
    if (e.owned == 0) rare_new.push_back(&e);
    if (e.gid == rolled_gid) o.rolled_rare = true;
  }
  o.eligible = !rare.empty();
  if (!o.eligible) return o;
  if (o.rolled_rare) {
    o.dry_after = 0;
    return o;
  }
  o.chance = ConvertChance(o.dry_before, p);
  if (o.chance <= 0.0 || u_convert >= o.chance) {
    o.dry_after = o.dry_before + 1;
    return o;
  }
  const auto& pool = rare_new.empty() ? rare : rare_new;
  double total = 0.0;
  for (const auto* e : pool) total += e->share;
  double target = std::clamp(u_pick, 0.0, 0.999999999) * total;
  const Entry* pick = pool.back();
  for (const auto* e : pool) {
    if (target < e->share) {
      pick = e;
      break;
    }
    target -= e->share;
  }
  o.gid = pick->gid;
  o.converted = true;
  o.dry_after = 0;
  return o;
}

// Shares from the game's roll (sub_823AA6D8): listed entries (the first `listed` of `weights`)
// win with weight / range, range = max(10000, sum of listed weights); the rest of the range is
// split evenly over the pool entries that follow. Pool weights are ignored by the game.
inline std::vector<double> RollShares(const std::vector<uint32_t>& weights, size_t listed) {
  listed = std::min(listed, weights.size());
  double sum = 0.0;
  for (size_t i = 0; i < listed; ++i) sum += weights[i];
  const double range = std::max(10000.0, sum);
  std::vector<double> out(weights.size(), 0.0);
  for (size_t i = 0; i < listed; ++i) out[i] = weights[i] / range;
  const size_t pool_n = weights.size() - listed;
  if (pool_n > 0) {
    const double left = (range - sum) / range;
    for (size_t i = listed; i < weights.size(); ++i) out[i] = left / static_cast<double>(pool_n);
  }
  return out;
}

}  // namespace harmony::pity
