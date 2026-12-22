// Offline unit test for the pity protection logic (src/pity_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/pity_core_test.cpp -o pity_core_test   (one line)
//   ./pity_core_test
// Exit code 0 = every check passed.

#include "pity_core.h"

#include <cmath>
#include <cstdio>
#include <random>

using namespace harmony::pity;

static int g_fail = 0;
#define CHECK(cond, ...)                         \
  do {                                           \
    if (!(cond)) {                               \
      ++g_fail;                                  \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                  \
      std::printf("\n");                         \
    }                                            \
  } while (0)

// Ch1 Hard boss chest for a character who can use every listed item (weights x10 as in the
// game), followed by a 10-entry pool of 2-star gear with one 5-star accessory. The soul and
// Mjollnjr are 4 stars: with 5-star pity they are dry rolls.
struct Chest {
  std::vector<Entry> entries;
};

Chest MakeChest() {
  // gid, weight, category, stars
  struct Raw {
    uint32_t gid;
    uint32_t w;
    int cat;
    int stars;
  };
  const Raw listed[] = {
      {2355, 300, 13, 2},   // Super Potion 3%
      {2358, 300, 13, 2},   // Mana Prism 3%
      {1652, 1000, 6, 4},   // Gergoth soul 10% (4 stars by default for souls)
      {580, 200, 4, 5},     // stands in for a 5-star listed item, 2%
      {669, 300, 4, 3},     // Tough Ring 3% (3 stars: not rare)
      {111, 300, 3, 4},     // Mjollnjr 3%
  };
  std::vector<uint32_t> weights;
  Chest c;
  for (const auto& r : listed) {
    c.entries.push_back(Entry{r.gid, 0.0, r.cat, r.stars, 0});
    weights.push_back(r.w);
  }
  for (int i = 0; i < 10; ++i) {
    const bool rare = i == 7;
    c.entries.push_back(Entry{static_cast<uint32_t>(700 + i), 0.0, 4, rare ? 5 : 2, 0});
    weights.push_back(0);
  }
  const auto shares = RollShares(weights, 6);
  for (size_t i = 0; i < shares.size(); ++i) c.entries[i].share = shares[i];
  return c;
}

uint32_t GameRoll(const Chest& c, std::mt19937_64& rng) {
  std::uniform_real_distribution<double> u(0.0, 1.0);
  double r = u(rng);
  for (const auto& e : c.entries) {
    if (r < e.share) return e.gid;
    r -= e.share;
  }
  return c.entries.back().gid;
}

double RareShare(const Chest& c) {
  double s = 0.0;
  for (const auto& e : c.entries)
    if (IsRareCandidate(e)) s += e.share;
  return s;
}

void TestShares() {
  const auto s = RollShares({2500, 0, 0, 0}, 1);  // brown chest: 25% gold (weights x10) + 3-entry pool
  CHECK(std::fabs(s[0] - 0.25) < 1e-9, "gold share %f", s[0]);
  CHECK(std::fabs(s[1] - 0.25) < 1e-9, "pool share %f", s[1]);
  const auto over = RollShares({8000, 4000}, 2);  // sum past 10000: range = sum
  CHECK(std::fabs(over[0] - 8000.0 / 12000.0) < 1e-9, "over-range share %f", over[0]);
  double total = 0.0;
  for (double v : RollShares({300, 300, 1000, 200, 300, 300, 0, 0, 0}, 6)) total += v;
  CHECK(std::fabs(total - 1.0) < 1e-9, "shares sum %f", total);
}

void TestChanceCurve() {
  for (int mode = 0; mode < kModeCount; ++mode) {
    const Params p = ParamsForMode(mode);
    double prev = 0.0;
    for (int dry = 0; dry < 60; ++dry) {
      const double c = ConvertChance(dry, p);
      CHECK(c >= prev - 1e-12, "mode %d chance falls at %d", mode, dry);
      CHECK(c >= 0.0 && c <= 1.0, "mode %d chance %f out of range", mode, c);
      if (mode == 0) CHECK(c == 0.0, "Off converts at %d", dry);
      if (mode > 0 && dry < p.soft_start) CHECK(c == 0.0, "mode %d converts early at %d", mode, dry);
      if (mode > 0 && dry + 1 >= p.hard_cap) CHECK(c == 1.0, "mode %d not guaranteed at %d", mode, dry);
      prev = c;
    }
  }
}

void TestDecideRules() {
  const Chest c = MakeChest();
  const Params p = ParamsForMode(2);
  // A rare roll resets the streak and is never changed.
  Outcome o = Decide(c.entries, 580, 14, p, 0.0, 0.0);
  CHECK(o.eligible && o.rolled_rare && !o.converted && o.gid == 580 && o.dry_after == 0,
        "rare roll kept");
  // A 4-star roll is dry: it adds to the streak, and at the cap it is upgraded to a 5-star.
  o = Decide(c.entries, 111, 3, p, 0.0, 0.0);
  CHECK(o.eligible && !o.rolled_rare && !o.converted && o.gid == 111 && o.dry_after == 4,
        "4-star roll counts as dry");
  o = Decide(c.entries, 111, p.hard_cap - 1, p, 0.999, 0.5);
  CHECK(o.converted && (o.gid == 580 || o.gid == 707) && o.dry_after == 0,
        "4-star roll at the cap becomes a 5-star (got %u)", o.gid);
  // A chest whose best item is 4 stars never counts and never converts.
  std::vector<Entry> four = {{111, 0.5, 3, 4, 0}, {2355, 0.5, 13, 2, 0}};
  for (uint32_t g : {111u, 2355u}) {
    o = Decide(four, g, p.hard_cap - 1, p, 0.0, 0.0);
    CHECK(!o.eligible && !o.converted && o.gid == g && o.dry_after == p.hard_cap - 1,
          "4-star chest left alone (rolled %u)", g);
  }
  // A dry roll below the soft start only counts.
  o = Decide(c.entries, 2355, 3, p, 0.0, 0.0);
  CHECK(!o.converted && o.gid == 2355 && o.dry_after == 4, "early dry roll counts");
  // At the cap it is always converted, to a rare candidate from this chest.
  o = Decide(c.entries, 2355, p.hard_cap - 1, p, 0.999, 0.5);
  bool in_chest = false;
  for (const auto& e : c.entries) in_chest |= (e.gid == o.gid && IsRareCandidate(e));
  CHECK(o.converted && in_chest && o.dry_after == 0, "cap converts into the chest's rare list");
  // Off never converts, however long the streak.
  o = Decide(c.entries, 2355, 500, ParamsForMode(0), 0.0, 0.0);
  CHECK(!o.converted && o.gid == 2355 && o.dry_after == 501, "Off never converts");
  // A list without rare candidates is not eligible and leaves the streak alone.
  std::vector<Entry> food = {{2343, 1.0, 13, 2, 0}};
  o = Decide(food, 2343, 7, p, 0.0, 0.0);
  CHECK(!o.eligible && o.dry_after == 7 && o.gid == 2343, "ineligible roll ignored");
  // Maxed items (9 owned) are not candidates.
  std::vector<Entry> maxed = {{111, 0.5, 3, 5, 9}, {2355, 0.5, 13, 2, 0}};
  o = Decide(maxed, 2355, 40, p, 0.0, 0.0);
  CHECK(!o.eligible && !o.converted, "maxed rare ignored");
  // Unowned rares are preferred.
  std::vector<Entry> mix = {{111, 0.45, 3, 5, 3}, {580, 0.05, 4, 5, 0}, {2355, 0.5, 13, 2, 0}};
  for (double u : {0.0, 0.3, 0.6, 0.99}) {
    o = Decide(mix, 2355, 40, p, 0.0, u);
    CHECK(o.converted && o.gid == 580, "prefers the unowned rare (u %f got %u)", u, o.gid);
  }
}

// Simulate long farming sessions: the longest streak never passes the cap, Off keeps vanilla
// odds, and the converted picks keep the chest's relative odds between rare items.
void TestSimulation() {
  const Chest c = MakeChest();
  const double base = RareShare(c);
  std::mt19937_64 rng(12345);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  for (int mode = 0; mode < kModeCount; ++mode) {
    const Params p = ParamsForMode(mode);
    const int rolls = 2000000;
    int dry = 0, longest = 0, cur = 0, rare_hits = 0, converted = 0, listed = 0, pooled = 0;
    for (int i = 0; i < rolls; ++i) {
      const uint32_t g = GameRoll(c, rng);
      const Outcome o = Decide(c.entries, g, dry, p, u(rng), u(rng));
      dry = o.dry_after;
      if (o.rolled_rare || o.converted) {
        ++rare_hits;
        cur = 0;
        if (o.gid == 580) ++listed;
        if (o.gid == 707) ++pooled;
      } else {
        longest = std::max(longest, ++cur);
      }
      converted += o.converted ? 1 : 0;
    }
    const double rate = static_cast<double>(rare_hits) / rolls;
    std::printf("mode %-38s base rare %.4f  with pity %.4f  converted %.4f%%  longest dry %d  "
                "pool:listed %.2f (chest 3.80)\n",
                ModeLabel(mode), base, rate, 100.0 * converted / rolls, longest,
                listed ? static_cast<double>(pooled) / listed : 0.0);
    if (mode == 0) {
      CHECK(converted == 0, "Off converted %d", converted);
      CHECK(std::fabs(rate - base) < 0.002, "Off rate %f vs base %f", rate, base);
    } else {
      CHECK(longest < p.hard_cap, "mode %d longest dry %d >= cap %d", mode, longest, p.hard_cap);
      CHECK(rate >= base - 0.002, "mode %d lowers the rare rate", mode);
      // Pity is a safety net: on a chest that already has ~10% rare odds it adds little
      // (Strong: about 2.4 points; more than when 4-star items reset the streak too).
      CHECK(rate - base < 0.03, "mode %d adds %.4f to the rare rate", mode, rate - base);
      CHECK(std::fabs(static_cast<double>(pooled) / listed - 3.8) < 0.4, "relative odds kept");
    }
  }
}

// A chest with one 1% rare item: pity matters most here.
void TestLongShot() {
  std::vector<Entry> e = {{111, 0.01, 3, 5, 0}, {2355, 0.99, 13, 2, 0}};
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  for (int mode = 1; mode < kModeCount; ++mode) {
    const Params p = ParamsForMode(mode);
    int dry = 0, hits = 0, cur = 0, longest = 0;
    const int rolls = 1000000;
    for (int i = 0; i < rolls; ++i) {
      const uint32_t g = u(rng) < 0.01 ? 111u : 2355u;
      const Outcome o = Decide(e, g, dry, p, u(rng), u(rng));
      dry = o.dry_after;
      if (o.gid == 111) {
        ++hits;
        cur = 0;
      } else {
        longest = std::max(longest, ++cur);
      }
    }
    std::printf("1%% item, %-38s rate %.4f (1 in %.1f), longest dry %d\n", ModeLabel(mode),
                static_cast<double>(hits) / rolls, static_cast<double>(rolls) / hits, longest);
    CHECK(longest < p.hard_cap, "long shot mode %d longest %d", mode, longest);
  }
}

int main() {
  TestShares();
  TestChanceCurve();
  TestDecideRules();
  TestSimulation();
  TestLongShot();
  std::printf(g_fail ? "%d check(s) FAILED\n" : "all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
