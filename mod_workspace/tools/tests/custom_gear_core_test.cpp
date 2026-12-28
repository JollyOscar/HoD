// Offline test of src/custom_gear_core.h. Build (after re/env.ps1): clang++ -std=c++20 -fuse-ld=lld
//   -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/custom_gear_core_test.cpp
#include <cstdio>

#include "custom_gear_core.h"

using namespace harmony::custom_gear;

static_assert(kWeaponCount == 20);
static_assert(BaseOf(145) == 0 && BaseOf(152) == 68 && BaseOf(164) == 136);
static_assert(BaseOf(0) == 0 && BaseOf(144) == 144 && BaseOf(165) == 165 && BaseOf(0xFFFFFFFFu) == 0xFFFFFFFFu);
static_assert(BaseOf(240) == 240 && BaseOf(241) == 1 && BaseOf(242) == 114 && BaseOf(243) == 125 && BaseOf(244) == 18 &&
              BaseOf(246) == 8 && BaseOf(248) == 62 && BaseOf(249) == 85 && BaseOf(252) == 80 &&
              BaseOf(253) == 92 && BaseOf(254) == 254);
static_assert(HeldFor(92, 253, kFirstWeapon, 0) == 253);  // Alucard Shield +1
static_assert(HeldFor(125, 243, kFirstWeapon, 0) == 243);  // Longinus +1
constexpr uint32_t kNone = 0xFFFFFFFFu;
static_assert(HeldFor(68, 152, kNone, 0) == 152);   // RPG +1: its rocket hits with +1 attack
static_assert(HeldFor(68, 68, kNone, 0) == 68);     // vanilla stays vanilla
static_assert(HeldFor(17, 152, 145, 0) == 17);      // a weapon nobody holds is left alone
static_assert(HeldFor(142, 142, 162, 0) == 142);    // both: the attacking hand decides
static_assert(HeldFor(142, 142, 162, 1) == 162);
static_assert(HeldFor(142, 142, 162, -1) == 142);
static_assert(HeldFor(0, kNone, 145, -1) == 145);   // base id 0 (Death Scythe)
static_assert(HeldFor(0, kNone, kNone, 0) == 0);
static_assert(GrowLike(30, 30, 60, 44, 82) == 44.0 && GrowLike(60, 30, 60, 44, 82) == 82.0);
static_assert(GrowLike(45, 30, 60, 44, 82) == 63.0 && GrowLike(1, 5, 5, 7, 9) == 7.0);

int main() { std::puts("custom_gear_core: all checks passed"); }
