// Offline unit test for the enemy card rules (src/cards_core.h, src/card_art.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/cards_core_test.cpp -o cards_core_test   (one line)
//   ./cards_core_test
// Exit code 0 = every check passed.

#include "card_art.h"
#include "cards_core.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace harmony::cards;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

int main() {
  // The set of cards
  Owned all;
  for (const Card& c : kCards) {
    CHECK(!all.test(c.enemy_id));
    all.set(c.enemy_id);
  }
  CHECK(std::size(kCards) == 92);
  CHECK(CountOwned(all, Kind::kRegular) == 73);
  CHECK(CountOwned(all, Kind::kMiniBoss) == 8);
  CHECK(CountOwned(all, Kind::kBoss) == 11);
  CHECK(KindOf(46) == Kind::kBoss && KindOf(103) == Kind::kMiniBoss && KindOf(7) == Kind::kRegular);
  for (const uint32_t id : {53u, 54u, 86u, 87u, 119u, 200u, 70000u}) CHECK(Find(id) == nullptr);
  CHECK(Find(kDraculaId) && !std::strcmp(Find(kDraculaId)->name, "Dracula"));

  // Bonuses
  CHECK(LuckBonus({}) == 0 && MpRegenMult({}) == 1.0);
  CHECK(LuckBonus(all) == 11);
  CHECK(std::fabs(MpRegenMult(all) - 1.10) < 1e-9);
  Owned some;
  some.set(46).set(47).set(7).set(103).set(53);
  CHECK(LuckBonus(some) == 2 && std::fabs(MpRegenMult(some) - 1.0125) < 1e-9);

  // Who can drop: every card on Hard+ (1) and Legend (2), none on Normal and Hard (0), never an owned one
  for (const Card& c : kCards) CHECK(!CanDrop({}, c.enemy_id, 0) && CanDrop({}, c.enemy_id, 1) && CanDrop({}, c.enemy_id, 2));
  for (int tier = 1; tier <= 2; ++tier) {
    CHECK(!CanDrop(some, 7, tier) && !CanDrop({}, 119, tier) && !CanDrop({}, 70000, tier));
  }

  // Rate
  CHECK(DropRate(0) == 0.0 && DropRate(1) == 0.01 && DropRate(2) == 0.03);
  std::mt19937_64 rng{std::random_device{}()};
  constexpr int kRolls = 20000000;
  int full = 0, none = 0;
  for (int i = 0; i < 100000; ++i) full += Roll(rng, 1.0) ? 1 : 0, none += Roll(rng, 0.0) ? 1 : 0;
  for (int tier = 1; tier <= 2; ++tier) {
    const double want = DropRate(tier);
    int hits = 0;
    for (int i = 0; i < kRolls; ++i) hits += Roll(rng, want) ? 1 : 0;
    const double rate = double(hits) / kRolls;
    std::printf("tier %d rate over %d rolls: %.4f%%\n", tier, kRolls, rate * 100.0);
    CHECK(std::fabs(rate - want) < 5.0 * std::sqrt(want * (1.0 - want) / kRolls));
  }
  CHECK(full == 100000 && none == 0);

  // File
  for (const Owned& o : {Owned{}, all, some}) {
    const auto back = FromText(ToText(o));
    CHECK(back && *back == o);
  }
  CHECK(FromText("owned=[ 7 ,\r\n 46 ]\r\n") && FromText("owned = [7, 46,]"));
  const std::string good = ToText(all);
  for (size_t n = 0; n + 2 < good.size(); ++n) CHECK(!FromText(std::string_view(good).substr(0, n)));  // cut short
  for (const char* bad : {"", "\0\0\0", "owned = 7", "owned = [7 x]", "owned = [-1]", "owned = [256]", "owned = [7] junk",
                          "owned = [,]", "hello"}) {
    CHECK(!FromText(bad));
  }

  // Fall: goes up first, lands exactly, stays
  double y = 100.0, vy = -kPopSpeed, top = y;
  for (int i = 0; i < 600; ++i) {
    Fall(1.0 / 60.0, 180.0, &y, &vy);
    top = std::min(top, y);
  }
  std::printf("pop height %.1f\n", 100.0 - top);
  CHECK(top < 95.0 && top > 60.0 && y == 180.0);
  y = 100.0, vy = -kPopSpeed;  // no floor: comes back to where it started
  for (int i = 0; i < 600; ++i) Fall(1.0 / 30.0, 100.0, &y, &vy);
  CHECK(y == 100.0);

  // Flight: always arrives, never faster than a soul, same time and path at every frame rate
  for (const double dist : {60.0, 100.0, 400.0, 3000.0}) {
    for (int dir = 0; dir < 8; ++dir) {
      for (const double spread : {-1.0, -0.3, 0.0, 1.0}) {
        double took[3] = {};
        int n = 0;
        for (const double fps : {30.0, 60.0, 144.0}) {
          Flight f;
          double x = 0.0, y = 0.0, t = 0.0, fastest = 0.0;
          const double tx = dist * std::cos(dir * 0.785398), ty = dist * std::sin(dir * 0.785398);
          while (t < 30.0 && (std::fabs(x - tx) > 18.0 || std::fabs(y - ty) > 30.0 || t == 0.0)) {
            const double ox = x, oy = y;
            Fly(1.0 / fps, tx, ty, spread, &f, &x, &y);
            fastest = std::max(fastest, std::hypot(x - ox, y - oy) * fps);
            t += 1.0 / fps;
          }
          CHECK(t < 1.7 + dist / 500.0 && fastest <= kFlyMax + 0.01);
          took[n++] = t;
        }
        CHECK(std::fabs(took[0] - took[1]) < 0.05 && std::fabs(took[1] - took[2]) < 0.05);
        if (dir == 0 && spread == 0.0) std::printf("flight %.0f units: %.2f / %.2f / %.2f s\n", dist, took[0], took[1], took[2]);
      }
    }
  }
  {  // a player who runs away at walking speed is caught
    Flight f;
    double x = 0.0, y = 0.0, tx = 200.0, t = 0.0;
    for (; t < 10.0 && (std::fabs(x - tx) > 18.0 || std::fabs(y) > 30.0); t += 1.0 / 60.0) {
      tx += 200.0 / 60.0;
      Fly(1.0 / 60.0, tx, 0.0, 0.5, &f, &x, &y);
    }
    CHECK(t < 4.0);
  }
  CHECK(BubbleText(*Find(7)) == "Skeleton Card" && BubbleText(*Find(46)) == "Gergoth Card");
  CHECK(IconCell(Kind::kRegular) == 253u && IconCell(Kind::kMiniBoss) == 254u && IconCell(Kind::kBoss) == 255u);

  // Art: only palette letters, nothing below row 12
  for (const auto& frame : kSpin) {
    for (int r = 0; r < kSpinSize; ++r) {
      CHECK(std::strlen(frame[r]) == size_t(kSpinSize));
      for (const char* p = frame[r]; *p; ++p) CHECK(*p == '.' || (*p >= 'a' && *p < 'a' + kSpinColours));
    }
    CHECK(std::strchr(frame[12], 'a') && !std::strchr(frame[13], 'a'));
  }

  for (const Kind k : {Kind::kRegular, Kind::kMiniBoss, Kind::kBoss}) {
    std::printf("%s:", k == Kind::kRegular ? "blue" : k == Kind::kMiniBoss ? "green" : "gold");
    for (const Card& c : kCards) if (c.kind == k) std::printf(" %s,", c.name);
    std::printf("\n");
  }
  std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
  return g_fail ? 1 : 0;
}
