// Offline unit test for loading a saved loadout at a grimoire (src/book_loadouts_core.h). No game files needed.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/book_loadouts_core_test.cpp -o book_loadouts_core_test   (one line)
//   ./book_loadouts_core_test

#include "book_loadouts_core.h"

#include <cstdio>
#include <map>

using namespace harmony::book_loadouts;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

constexpr uint32_t kAxe = 100, kGreatSword = 101, kSword = 60, kKnife = 61, kRing = 700, kStud = 701, kSoul = 1700, kSpell = 1701, kTheirs = 90;
static std::map<uint32_t, int> g_owned;

static Plan Make(const Gear& worn, const Gear& saved) {
  return MakePlan(
      worn, saved, [](uint32_t gid, size_t) { return gid != kTheirs; },
      [](uint32_t gid) { return g_owned.count(gid) ? g_owned[gid] : 0; }, [](uint32_t gid) { return gid == kAxe || gid == kGreatSword; });
}
static Gear Hands(uint32_t a, uint32_t b) {
  Gear g{};
  g[0] = a;
  g[1] = b;
  return g;
}

int main() {
  g_owned = {{kAxe, 1}, {kGreatSword, 1}, {kSword, 1}, {kKnife, 1}, {kRing, 1}, {kStud, 2}, {kSoul, 1}, {kSpell, 3}, {kTheirs, 9}};

  // Everything there
  Gear saved = Hands(kSword, kKnife);
  saved[6] = saved[7] = kStud;
  saved[8] = kSoul;
  saved[9] = saved[10] = kSpell;
  Plan p = Make(Gear{}, saved);
  CHECK(p.gear == saved && p.missing.empty(), "all owned: as saved");

  // An empty slot of the loadout is emptied
  Gear worn = saved;
  worn[14] = 2321;
  CHECK(Make(worn, Hands(kSword, 0)).gear == Hands(kSword, 0), "empty slots are emptied");
  CHECK(Make(worn, Hands(kBareHands, kBareHands)).gear == Gear{}, "bare hands are empty hands");

  // Hands
  CHECK(Make(Hands(kSword, kKnife), Hands(kKnife, kSword)).gear == Hands(kKnife, kSword), "swapped hands need no second copy");
  CHECK(Make(Hands(kSword, kKnife), Hands(kAxe, kAxe)).gear == Hands(kAxe, kAxe), "two-handed: one copy, both hands");
  CHECK(Make(Gear{}, Hands(kAxe, 0)).gear == Hands(kAxe, kAxe), "two-handed saved in one hand");
  CHECK(Make(Gear{}, Hands(0, kAxe)).gear == Hands(kAxe, kAxe), "two-handed saved in the other hand");
  CHECK(Make(Gear{}, Hands(kSword, kAxe)).gear == Hands(kSword, 0), "a sword and a two-handed weapon don't go together");
  p = Make(Gear{}, Hands(kSword, kSword));
  CHECK(p.gear == Hands(kSword, 0) && p.missing.size() == 1, "two of a sword owned once");

  // Not owned any more: the slot stays as it is
  g_owned[kSword] = 0;
  p = Make(Hands(kKnife, 0), Hands(kSword, 0));
  CHECK(p.gear == Hands(kKnife, 0) && p.missing == std::vector<uint32_t>{kSword}, "missing weapon: the worn one stays");
  p = Make(Hands(kKnife, 0), Hands(kSword, kKnife));
  CHECK(p.gear == Hands(0, kKnife), "but not if the loadout needs its only copy");
  p = Make(Hands(kAxe, kAxe), Hands(kSword, kKnife));
  CHECK(p.gear == Hands(0, kKnife), "a worn two-handed weapon doesn't stay in one hand");
  p = Make(Hands(kAxe, kAxe), Hands(kSword, 0));
  CHECK(p.gear == Hands(kAxe, kAxe), "but better that one than bare hands");
  g_owned[kGreatSword] = 0;
  p = Make(Hands(kAxe, kAxe), Hands(kGreatSword, kGreatSword));
  CHECK(p.gear == Hands(kAxe, kAxe) && p.missing.size() == 1, "missing two-handed weapon: counted once, the worn one stays");
  p = Make(Hands(kKnife, 0), Hands(kTheirs, 0));
  CHECK(p.gear == Hands(kKnife, 0) && p.missing == std::vector<uint32_t>{kTheirs}, "another character's weapon");

  Gear rings{};
  rings[6] = rings[7] = kRing;
  Gear now{};
  now[7] = kRing;
  p = Make(now, rings);
  CHECK(p.gear[6] == kRing && p.gear[7] == 0 && p.missing.size() == 1, "the second ring isn't kept as a copy that isn't there");

  std::printf(g_fail ? "%d FAILED\n" : "all book loadout tests passed\n", g_fail);
  return g_fail ? 1 : 0;
}
