#pragma once
// Wishlist & farm planner (v3.2): pure ranking math over the loot catalog's per-character chest
// rows ("C" lines of hrmod/loot_catalog.tsv). No game state, no ImGui: offline test in
// mod_workspace/tools/tests/wishlist_core_test.cpp. Local only, never host-synced.

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace harmony::wishlist {

// Chest colours as the loot catalog numbers them (mod_extras ChestClassFromName).
constexpr int kChestBoss = 0;
constexpr int kChestBlue = 3;
constexpr int kChestRed = 5;

// One catalog row: in `chapter` on tier `mode` (0 Normal, 1 Hard, 2 Hard+, 3 Legend), `chests`
// chests of colour `chest_class` can give `item` (mod_extras ItemKey: type << 32 | id) to this
// character, each at a chance between c_min and c_max (1/100 %).
struct SourceRow {
  int chapter = 0;
  int mode = 0;
  int chest_class = 0;
  uint64_t item = 0;
  int chests = 0;
  int c_min = 0;
  int c_max = 0;
};

// Copies of the item one full clear of the stage gives on average (every listed chest opened once).
// The catalog keeps only the min and max chance over the chests, so the middle stands in for each.
inline double ExpectedPerRun(const SourceRow& r) {
  if (r.chests <= 0) return 0.0;
  const int lo = std::max(0, std::min(r.c_min, r.c_max));
  const int hi = std::max(0, std::max(r.c_min, r.c_max));
  const double p = std::min(1.0, (lo + hi) * 0.5 / 10000.0);
  return r.chests * p;
}

// Whether a row can really drop the item in this kind of game. Online co-op turns every blue
// chest into a Water of Life (base game rule), so blue rows only count solo. Red chests are a
// fixed gold bag. `max_mode` is the highest tier the player can play (locked tiers are left out).
inline bool RowCounts(const SourceRow& r, bool online, int max_mode) {
  if (r.chest_class == kChestRed) return false;
  if (online && r.chest_class == kChestBlue) return false;
  if (r.mode < 0 || r.mode > max_mode) return false;
  return ExpectedPerRun(r) > 0.0;
}

// Best places to farm one item, best first (ties: lower tier, then lower chapter).
inline std::vector<SourceRow> BestSources(const std::vector<SourceRow>& rows, uint64_t item,
                                          bool online, int max_mode, size_t limit) {
  std::vector<SourceRow> out;
  for (const auto& r : rows) {
    if (r.item == item && RowCounts(r, online, max_mode)) out.push_back(r);
  }
  std::stable_sort(out.begin(), out.end(), [](const SourceRow& a, const SourceRow& b) {
    const double ea = ExpectedPerRun(a), eb = ExpectedPerRun(b);
    if (ea != eb) return ea > eb;
    if (a.mode != b.mode) return a.mode < b.mode;
    return a.chapter < b.chapter;
  });
  if (out.size() > limit) out.resize(limit);
  return out;
}

struct StageScore {
  int chapter = 0;
  int mode = 0;
  double expected = 0.0;  // wished copies per clear, all wished items together
  int items = 0;          // how many different wished items this stage can give
};

// Stages ranked for a whole wishlist: per (chapter, tier), the sum of expected copies per clear
// of every wished item. Best first (ties: more different items, lower tier, lower chapter).
inline std::vector<StageScore> RankStages(const std::vector<SourceRow>& rows,
                                          const std::set<uint64_t>& wished, bool online,
                                          int max_mode, size_t limit) {
  std::map<std::pair<int, int>, StageScore> acc;
  std::map<std::pair<int, int>, std::set<uint64_t>> seen;
  for (const auto& r : rows) {
    if (!wished.count(r.item) || !RowCounts(r, online, max_mode)) continue;
    auto& s = acc[{r.chapter, r.mode}];
    s.chapter = r.chapter;
    s.mode = r.mode;
    s.expected += ExpectedPerRun(r);
    seen[{r.chapter, r.mode}].insert(r.item);
  }
  std::vector<StageScore> out;
  out.reserve(acc.size());
  for (auto& [k, s] : acc) {
    s.items = static_cast<int>(seen[k].size());
    out.push_back(s);
  }
  std::stable_sort(out.begin(), out.end(), [](const StageScore& a, const StageScore& b) {
    if (a.expected != b.expected) return a.expected > b.expected;
    if (a.items != b.items) return a.items > b.items;
    if (a.mode != b.mode) return a.mode < b.mode;
    return a.chapter < b.chapter;
  });
  if (out.size() > limit) out.resize(limit);
  return out;
}

// Clears on average until the first copy at `expected` copies per clear (1 / chance of at least
// one; each chest counted as independent). 0 = can't drop here.
inline double ClearsForOne(double expected) {
  if (expected <= 0.0) return 0.0;
  return expected >= 1.0 ? 1.0 : 1.0 / expected;
}

}  // namespace harmony::wishlist
