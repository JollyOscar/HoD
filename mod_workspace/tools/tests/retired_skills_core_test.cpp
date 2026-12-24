// Offline test of src/retired_skills_core.h.
// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/retired_skills_core_test.cpp
#include "retired_skills_core.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

using namespace harmony::retired_skills;
using namespace harmony::skill_levels;

#define CHECK(x) \
  do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {
struct Save {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(0x3B00, 0);
  uint32_t Word(uint32_t at) const { return bytes[at] << 24 | bytes[at + 1] << 16 | bytes[at + 2] << 8 | bytes[at + 3]; }
  void Word(uint32_t at, uint32_t v) { for (int i = 0; i < 4; ++i) bytes[at + i] = static_cast<uint8_t>(v >> (24 - 8 * i)); }
  int Copies(uint32_t c, uint32_t id) const { return bytes[harmony::retired_skills::CopiesAt(GidOf({c, id}))] >> 4; }
  void Own(uint32_t c, uint32_t id, int n) { bytes[harmony::retired_skills::CopiesAt(GidOf({c, id}))] = static_cast<uint8_t>(n << 4 | 1); }
};
}  // namespace

int main() {
  // The ids v3.2.6 to v3.2.8 gave out, and nothing a player can still get.
  int retired = 0;
  for (uint32_t gid = 0; gid < 8331; ++gid) {
    const Item item = ItemOf(gid);
    if (!Retired(item.category, item.id)) { CHECK(BaseGid(gid) == gid); continue; }
    ++retired;
    uint32_t users = 0;
    for (uint32_t c = 1; c <= 16; ++c) {
      CHECK(!HasGid(c, gid));
      users += HasGid(c, BaseGid(gid));
    }
    CHECK(users == 1);
  }
  CHECK(retired == 24);
  CHECK(BaseOf(kSubweapon, 20) == 17 && BaseOf(kSubweapon, 25) == 19 && BaseOf(kSubweapon, 26) == 26 && BaseOf(kSubweapon, 19) == 19);
  CHECK(BaseOf(kSpell, 29) == 20 && BaseOf(kSpell, 30) == 19 && BaseOf(kSpell, 37) == 22 && BaseOf(kSpell, 25) == 25 && BaseOf(kSpirit, 8) == 2);
  CHECK(BaseOf(3, 20) == 20 && BaseGid(0) == 0);

  // A save without any is left alone, byte by byte.
  Save s;
  s.Own(kSubweapon, 17, 3);
  s.Word(GearAt(11, 8), GidOf({kSubweapon, 17}));
  s.Word(XpAt(11, 17), 99999);
  s.Word(XpAt(5, 20), 77);
  Save before = s;
  CHECK(CleanSave(s.bytes.data()) == 0 && s.bytes == before.bytes);

  // Fuma: +1 and +2 of one skill worn together; the normal one keeps its copies and level, and is worn once.
  s.Own(kSubweapon, 20, 1);
  s.Own(kSubweapon, 23, 2);
  s.Word(GearAt(11, 8), GidOf({kSubweapon, 20}));
  s.Word(GearAt(11, 9), GidOf({kSubweapon, 23}));
  s.Word(GearAt(11, 10), GidOf({kSubweapon, 18}));
  s.Word(XpAt(11, 20), 5000);
  // Charlotte: owns only the +2 of a spell, worn; and nine copies of another she already has.
  s.Own(kSpell, 32, 9);
  s.Own(kSpell, 28, 9);
  s.Own(kSpell, 13, 4);
  s.Word(GearAt(7, 11), GidOf({kSpell, 32}));
  // Yoko: worn but no copy left (sold), next to the normal one.
  s.Word(GearAt(8, 8), GidOf({kSpirit, 0}));
  s.Word(GearAt(8, 9), GidOf({kSpirit, 3}));
  CHECK(CleanSave(s.bytes.data()) == 5);
  CHECK(s.Copies(kSubweapon, 20) == 0 && s.Copies(kSubweapon, 23) == 0 && s.Copies(kSubweapon, 17) == 3);
  CHECK(s.Word(GearAt(11, 8)) == GidOf({kSubweapon, 17}) && s.Word(GearAt(11, 9)) == 0 && s.Word(GearAt(11, 10)) == GidOf({kSubweapon, 18}));
  CHECK(s.Word(XpAt(11, 20)) == 0 && s.Word(XpAt(11, 17)) == 99999 && s.Word(XpAt(5, 20)) == 77);
  CHECK(s.Copies(kSpell, 32) == 0 && s.Copies(kSpell, 28) == 0 && s.Copies(kSpell, 11) == 1 && s.Copies(kSpell, 13) == 4);
  CHECK(s.Word(GearAt(7, 11)) == GidOf({kSpell, 11}));
  CHECK(s.Word(GearAt(8, 8)) == GidOf({kSpirit, 0}) && s.Word(GearAt(8, 9)) == 0);
  before = s;
  CHECK(CleanSave(s.bytes.data()) == 0 && s.bytes == before.bytes);  // once is enough
  std::puts("retired_skills_core: OK");
}
