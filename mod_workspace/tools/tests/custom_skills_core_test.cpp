// Offline test of src/custom_skills_core.h.
// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/custom_skills_core_test.cpp
#include "custom_skills_core.h"

#include <cstdio>
#include <cstdlib>

using namespace harmony::custom_skills;

#define CHECK(x) \
  do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
  // Every +1 / +2 skill leads to a vanilla one; vanilla skills and other categories stay themselves.
  for (uint32_t id = 0; id < 20; ++id) CHECK(BaseOf(kSubweapon, id) == id);
  for (uint32_t id = 20; id < 26; ++id) CHECK(BaseOf(kSubweapon, id) == 17 + (id - 20) % 3);
  CHECK(BaseOf(kSubweapon, 26) == 26);
  for (uint32_t id = 0; id < 26; ++id) CHECK(BaseOf(kSpell, id) == id);
  CHECK(BaseOf(kSpell, 26) == 11 && BaseOf(kSpell, 29) == 20 && BaseOf(kSpell, 30) == 19 && BaseOf(kSpell, 37) == 22);
  CHECK(BaseOf(kSpell, 38) == 38);
  for (uint32_t id = 0; id < 3; ++id) CHECK(BaseOf(kSpirit, id) == id);
  for (uint32_t id = 3; id < 9; ++id) CHECK(BaseOf(kSpirit, id) == id % 3);
  CHECK(BaseOf(3, 20) == 20 && BaseOf(6, 3) == 3 && BaseOf(9, 26) == 26);

  // Charlotte learns the +1 on Hard+ and the +2 on Legend, from the same attacks.
  for (uint32_t id = 0; id < 26; ++id) {
    CHECK(LearnedSpell(id, 0) == id && LearnedSpell(id, 3) == id);
    const uint32_t one = LearnedSpell(id, 1), two = LearnedSpell(id, 2);
    CHECK((one == id && two == id) || (one >= 26 && one < 32 && two == one + 6 && BaseOf(kSpell, one) == id));
  }
  CHECK(LearnedSpell(11, 1) == 26 && LearnedSpell(11, 2) == 32 && LearnedSpell(22, 2) == 37 && LearnedSpell(0, 2) == 0);

  // Global ids: only ours change, for every id the game knows.
  int changed = 0;
  for (uint32_t gid = 0; gid < 3000; ++gid) changed += BaseGid(gid) != gid;
  CHECK(changed == 24);
  CHECK(BaseGid(kSpellGid + 32) == kSpellGid + 11 && BaseGid(kSpiritGid + 8) == kSpiritGid + 2);
  CHECK(GidOf(kSubweapon, 25) == 1576 && BaseGid(1576) == 1570);
  CHECK(CategoryOfKind(1) == kSubweapon && CategoryOfKind(6) == kSpirit && CategoryOfKind(8) == kSpell);
  CHECK(CategoryOfKind(0) == 0 && CategoryOfKind(9) == 0);

  CHECK(SpellOfSoulShot(0, 39) == 11 && SpellOfSoulShot(0, 3) == 19);
  CHECK(SpellOfSoulShot(0, 11) == kNoSpell && SpellOfSoulShot(8, 3) == kNoSpell && SpellOfSoulShot(1, 39) == kNoSpell);

  // Which item was really used: the last cast, else what is equipped.
  const uint32_t flames = kSpiritGid, plus1 = kSpiritGid + 3, plus2 = kSpiritGid + 6, other = kSpiritGid + 1;
  CHECK(UsedFor(flames, 0, {0u, other, 0u, 0u}) == flames);
  CHECK(UsedFor(flames, 0, {other, plus1, 0u, 0u}) == plus1);
  CHECK(UsedFor(flames, plus2, {flames, plus1, plus2, 0u}) == plus2);
  CHECK(UsedFor(flames, flames, {flames, plus1, plus2, 0u}) == flames);
  CHECK(UsedFor(flames, 0, {plus1, flames, 0u, 0u}) == flames);
  CHECK(UsedFor(flames, other, {plus1, other, 0u, 0u}) == plus1);

  // Mastery XP goes to the skill that hit; the vanilla one gets its own hits only.
  int levelled = 0;
  for (uint32_t gid = 0; gid < 3000; ++gid) levelled += UseLevelIndex(gid) != kNoUseLevel;
  CHECK(levelled == kUseLevelled && UseLevelIndex(1568) == 0 && UseLevelIndex(1570) == 2);
  CHECK(UseLevelIndex(flames) == 3 && UseLevelIndex(flames + 2) == 5 && UseLevelIndex(plus1) == kNoUseLevel);
  CHECK(XpGid(flames, plus1, plus1, 0) == plus1 && XpGid(flames, plus2, 0, 60000) == plus2);
  CHECK(XpGid(flames, flames, 0, 0) == flames && XpGid(flames, 0, 0, 0) == flames && XpGid(flames, other, 0, 0) == flames);
  CHECK(XpGid(flames, flames, plus1, kShotLifeMs - 1) == plus1 && XpGid(flames, flames, plus1, kShotLifeMs) == flames);

  // The spell collection: a +1 / +2 counts its own copies instead of the vanilla spell's, never fewer.
  const float few = 6.0f / 198.0f;
  CHECK(Collection(few, 1, 1, 198) == few && Collection(few, 1, 9, 198) == few && Collection(few, 0, 0, 198) == few);
  CHECK(Collection(few, 9, 1, 0) == few);
  const float more = Collection(few, 9, 1, 198) - 14.0f / 198.0f;
  CHECK(more < 1e-6f && more > -1e-6f);
  CHECK(Collection(1.0f, 9, 1, 198) == 1.0f && Collection(0.99f, 9, 1, 198) == 1.0f);
  std::puts("custom_skills_core: all checks passed");
}
