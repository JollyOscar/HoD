// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rafe_core_test.cpp
#include "rafe_core.h"

#include <cstdio>

using namespace harmony::rafe;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  const auto can = [](uint32_t gid, uint32_t mask) { return CanUse(gid, [&](uint32_t cid) { return ((mask >> (cid - 1u)) & 1u) != 0u; }); };
  CHECK(can(51 + 225, 0x1000) && can(51 + 123, 0x01C));                     // his whips, the Vampire Killer
  CHECK(!can(51 + 121, 0x7FF) && !can(51 + 10, 0x003) && !can(51 + 240, 0x803));  // bare hands, swords, the Yamato
  CHECK(can(551 + 400, 0x1000) && can(551 + 10, 0x004) && !can(551 + 282, 0x800) && !can(551 + 20, 0x003));  // clothes: his own and Jonathan's
  CHECK(can(1551, 0x01C) && can(1567, 0x004) && !can(1568, 0x400) && !can(1650, 0x1000));  // Jonathan's subweapons, not Fuma's
  CHECK(!can(1651, 0x004) && !can(2231, 0x004));                            // no soul, no martial art
  CHECK(can(7321, 0xFFFF));                                                 // consumables: the game says yes to everybody
  CHECK(ShownWhip(123, 51 + 226) == 226 && ShownWhip(123, 51 + 229) == 229 && ShownWhip(123, 51 + 123) == 123 && ShownWhip(123, 0) == 123 && ShownWhip(7, 51 + 226) == 7);
  CHECK(NeedsWhip(51 + 121) && !NeedsWhip(0) && !NeedsWhip(51 + 225));
  CHECK(RunningSwingSpeed(23, 0, true, false, 1, 150.0f) == 150.0f);
  CHECK(RunningSwingSpeed(23, 0, true, true, -1, 150.0f) == -150.0f);
  CHECK(RunningSwingSpeed(23, 0, true, false, -1, 150.0f) == 0.0f);  // away from where he faces: he stands
  CHECK(RunningSwingSpeed(23, 0, true, false, 0, 150.0f) == 0.0f);
  CHECK(RunningSwingSpeed(23, 1, true, false, 1, 150.0f) == 0.0f);   // crouching
  CHECK(RunningSwingSpeed(23, 0, false, false, 1, 150.0f) == 0.0f);  // in the air
  CHECK(RunningSwingSpeed(1, 0, true, false, 1, 150.0f) == 0.0f);
  if (!failures) std::puts("rafe_core: ok");
  return failures != 0;
}
