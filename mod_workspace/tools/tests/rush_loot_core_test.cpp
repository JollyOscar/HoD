// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rush_loot_core_test.cpp
#include <cmath>
#include <cstdio>
#include <random>

#include "rush_loot_core.h"

using namespace harmony::rush_loot;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

int main() {
  const Exclusive& y = kExclusives[0];
  Check(kExclusiveCount == 1 && y.item_type == 3 && y.item_id == static_cast<int>(harmony::kYamatoWeaponId) && y.per_10000 == 50, "the Yamato, 0.5%");

  const Situation base{true, false, 11, 3, 1, 0};
  const auto with = [&](auto change) {
    Situation s = base;
    change(s);
    return Eligible(y, s);
  };
  Check(Eligible(y, base), "Soma, Legend Boss Rush, Ryukotsuki");
  Check(with([](auto& s) { s.char_id = 2; }) && with([](auto& s) { s.char_id = 12; }), "Alucard and Sorin too");
  int others = 0;
  for (int c = 0; c <= 13; ++c) {
    if (c != 1 && c != 2 && c != 12 && with([&](auto& s) { s.char_id = c; })) ++others;
  }
  Check(others == 0, "nobody else");
  Check(!with([](auto& s) { s.rush = false; }), "not outside a Boss Rush");
  Check(!with([](auto& s) { s.endless = true; }), "not in Endless");
  Check(!with([](auto& s) { s.tier = 2; }) && !with([](auto& s) { s.tier = 0; }), "not below Legend");
  int chapters = 0;
  for (int c = 0; c <= 11; ++c) chapters += with([&](auto& s) { s.chapter = c; }) ? 1 : 0;
  Check(chapters == 1, "only Chapter 11");
  Check(with([](auto& s) { s.owned = 8; }) && !with([](auto& s) { s.owned = 9; }), "no roll at 9 owned");

  int hits = 0;
  for (uint32_t r = 0; r < 10000; ++r) hits += Hits(y, r) ? 1 : 0;
  Check(hits == 50, "exactly 50 of the 10000 possible rolls hit");

  // The same generator as the game, 10 million rolls: 0.5% within 5 standard deviations.
  std::mt19937_64 rng(1);
  std::uniform_int_distribution<uint32_t> die(0, 9999);
  constexpr int kRolls = 10'000'000;
  int got = 0;
  for (int i = 0; i < kRolls; ++i) got += Hits(y, die(rng)) ? 1 : 0;
  std::printf("     %d of %d rolls = %.4f%%\n", got, kRolls, 100.0 * got / kRolls);
  Check(std::fabs(got - kRolls * 0.005) < 5.0 * std::sqrt(kRolls * 0.005 * 0.995), "simulated rate is 0.5%");
  return g_fail ? 1 : 0;
}
