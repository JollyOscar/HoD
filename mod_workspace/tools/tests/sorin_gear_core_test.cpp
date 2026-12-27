// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_gear_core_test.cpp
#include "sorin_gear_core.h"

#include <cstdio>

using namespace harmony::sorin;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Can(uint32_t gid, uint32_t mask) {
  return CanUse(gid, [&](uint32_t cid) { return ((mask >> (cid - 1u)) & 1u) != 0u; });
}

int main() {
  CHECK(Can(51 + 165, 0x800));    // his swords
  CHECK(Can(51 + 174, 0x800));
  CHECK(Can(51 + 121, 0x023));    // Bare Knuckles: an empty hand
  CHECK(Can(51 + 189, 0x800));
  CHECK(Can(51 + 19, 0x802));     // Badelaire
  CHECK(Can(51 + 6, 0x003));      // Muramasa
  CHECK(Can(51 + 10, 0x003));     // Masamune
  CHECK(Can(51 + 162, 0x003));    // Muramasa +2
  CHECK(!Can(51 + 17, 0x003));    // Valmanway
  CHECK(!Can(51 + 34, 0x002));    // Vorpal Blade
  CHECK(!Can(51 + 115, 0x003));   // Estoc
  CHECK(!Can(51 + 5, 0x001));
  CHECK(Can(51 + 61, 0x003));     // Morning Star
  CHECK(Can(51 + 63, 0x002));     // Holy Rod
  CHECK(!Can(51 + 59, 0x002));    // Knuckle Dusters
  CHECK(!Can(51 + 66, 0x001));    // Silver Gun
  CHECK(BorrowedLook(61, 0x2) == kIronLook);
  CHECK(BorrowedLook(63, 0x42) == 11u);  // holy shows first
  CHECK(BorrowedPicture(BorrowedLook(18, 0x1)) == 0xD1u);  // Short Sword: clean steel, not his chipped blade
  CHECK(BorrowedPicture(4) == 0xB4u && BorrowedPicture(kIronLook) == 0xBFu);
  CHECK(!Can(51 + 0, 0x001));
  for (uint32_t id = 0; id < 500; ++id) {
    CHECK(!(IsBorrowedSword(id) && IsOwnSword(id)));
    CHECK(BorrowedLook(id, id * 8u) < kSwordLooks);
  }
  CHECK(Can(551 + 282, 0x800));   // his coat
  CHECK(Can(551 + 161, 0x7FF));   // Cloth Tunic (everyone)
  CHECK(Can(551 + 163, 0x63F));   // Leather Plate, his starting armour
  CHECK(!Can(551 + 142, 0x61C));  // Chain Mail (no Alucard)
  CHECK(!Can(551 + 134, 0x003));  // Dracula's Tunic (no Jonathan)
  CHECK(!Can(551 + 0, 0x1E0));    // women's gear
  CHECK(!Can(1551, 0x61C));       // subweapon
  CHECK(!Can(1674, 0x001));       // soul
  CHECK(Can(7321, 0xFFF));        // no mask test in the game: its own answer stands
  CHECK(&TraitsForWeapon(0) == &kDrawTraits[0]);
  CHECK(&TraitsForWeapon(165) == &kDrawTraits[0]);
  CHECK(&TraitsForWeapon(174) == &kDrawTraits[9]);
  CHECK(&TraitsForWeapon(180) == &kDrawTraits[10]);  // Murasame +1
  CHECK(&TraitsForWeapon(184) == &kDrawTraits[14]);
  CHECK(&TraitsForWeapon(185) == &kDrawTraits[10]);
  CHECK(&TraitsForWeapon(189) == &kDrawTraits[14]);  // Starless Meridian +2
  CHECK(&TraitsForWeapon(190) == &kDrawTraits[0]);   // Ironwood Bokken
  for (uint32_t id = 191; id <= 194; ++id) CHECK(&TraitsForWeapon(id) == &kDrawTraits[kIronLook]);
  CHECK(IsOwnSword(240) && OwnLook(240) == kYamatoLook && &TraitsForWeapon(240) == &kDrawTraits[kYamatoLook]);
  CHECK(!IsBorrowedSword(240) && !IsOwnSword(239) && !IsOwnSword(241));
  CHECK(&TraitsForWeapon(195) == &kDrawTraits[0] && !IsOwnSword(195));
  for (uint32_t id = 0; id < 256; ++id) {
    if (IsBorrowedSword(id)) CHECK(&TraitsForWeapon(id) == &kBorrowedTraits && !IsOwnSword(id));
  }
  for (const auto& t : kDrawTraits) {
    const bool yamato = &t == &kDrawTraits[kYamatoLook];  // a far stronger blade, so a weaker draw
    CHECK(t.power_pct >= (yamato ? 60 : 90) && t.power_pct <= 125);
    CHECK(t.charge_pct >= 80 && t.charge_pct <= 130);
    CHECK(t.reach_pct >= 100 && t.reach_pct <= 135);
    CHECK(t.perfect_mp >= 0 && t.perfect_mp <= 10);
  }
  // His Y hand: a sword comes off, an empty or bare hand and every other slot stay as they are.
  uint32_t gear[15] = {51 + 168, 51 + 165, 7, 551 + 163};
  const auto get = [&](uint32_t slot) { return gear[slot]; };
  const auto set = [&](uint32_t slot, uint32_t gid) { gear[slot] = gid; };
  CHECK(EmptyYHand(get, set) && gear[0] == 51 + 168 && gear[1] == 0 && gear[2] == 7 && gear[3] == 551 + 163);
  CHECK(!EmptyYHand(get, set));
  gear[1] = 172;  // bare hands
  CHECK(!EmptyYHand(get, set) && gear[1] == 172);
  std::printf(failures ? "%d FAILED\n" : "sorin_gear_core_test: all passed\n", failures);
  return failures != 0;
}
