// Offline test of src/skill_levels_core.h.
// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/skill_levels_core_test.cpp
#include "skill_levels_core.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace harmony::skill_levels;

#define CHECK(x) \
  do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
  {  // the healing spells: as in the game up to 9, twice as much at 15, and nothing lost to rounding in between
    int left = 0, sum = 0;
    for (int i = 0; i < 12; ++i) sum += Heal(1, 9, &left);
    CHECK(sum == 12 && left == 0);
    for (int level = 10; level <= 15; ++level) {
      sum = left = 0;
      for (int i = 0; i < 12; ++i) sum += Heal(1, level, &left);
      CHECK(sum == 12 + 2 * (level - 9) && left == 0);
    }
    CHECK(Heal(7, 1, &left) == 7 && Heal(7, 15, &left) == 14);
  }
  // Who has them: every skill that hits, for its own character only.
  const auto count = [](uint32_t c) {
    int n = 0;
    for (uint32_t gid = 0; gid < 8331; ++gid) n += HasGid(c, gid);
    return n;
  };
  CHECK(count(0) == 0 && count(1) == 72 && count(2) == 5 && count(6) == 7 && count(7) == 25 && count(8) == 3 && count(9) == 4 && count(11) == 3);
  for (uint32_t c : {3u, 4u, 5u, 10u, 13u}) CHECK(count(c) == 17 && HasGid(c, 1551) && HasGid(c, 1567) && !HasGid(c, 1568));
  CHECK(count(12) == 6);  // Sorin: sorin_skills_core_test.cpp
  for (uint32_t c = 14; c <= 16; ++c) CHECK(count(c) == 0);
  CHECK(!Has(7, kSpell, 2) && Has(2, kDarkMagic, 0) && Has(2, kDarkMagic, 4) && !Has(2, kDarkMagic, 5) && !Has(7, kDarkMagic, 1) && !Has(6, kGlyph, 4) && !Has(9, kBeast, 3) && !Has(1, kSoul, 47));
  CHECK(ItemOf(1550).category == 0 && ItemOf(2221).category == 0 && ItemOf(1861).category == kSpell && ItemOf(1860).category == kDarkMagic);
  for (uint32_t gid = 1551; gid < 2221; ++gid) CHECK(GidOf(ItemOf(gid)) == gid);

  // Borrowed shots count for the skill that threw them, and only for its own character.
  CHECK(SkillOf(7, 0, 39).category == kSpell && SkillOf(7, 0, 39).id == 11 && SkillOf(1, 0, 39).category == kSoul && SkillOf(1, 0, 39).id == 39);
  CHECK(SkillOf(9, 1, 1).category == kBeast && SkillOf(4, 1, 1).category == kSubweapon && SkillOf(2, 0, 3).id == 2 && SkillOf(5, 9, 3).category == 0);
  CHECK(SkillOf(1, 8, 12).category == kSoul && SkillOf(1, 8, 12).id == 7 && SkillOf(1, 8, 5).id == 16 && SkillOf(1, 8, 13).id == 21);
  CHECK(SkillOf(1, 3, 3).category == kSoul && SkillOf(1, 3, 3).id == 25 && SkillOf(1, 8, 15).id == 48);
  CHECK(SkillOf(7, 8, 12).category == kSpell && SkillOf(7, 8, 12).id == 12 && SkillOf(6, 3, 3).category == kGlyph);
  for (const Borrowed& b : kBorrowed) CHECK(Has(b.character, b.skill.category, b.skill.id));

  // Copies: the unlocked level is the most, what is there stays, and never past the save's four bits.
  CHECK(MostCopies(9, 3) == 9 && MostCopies(12, 9) == 12 && MostCopies(15, 15) == 15 && MostCopies(9, 15) == 15 && MostCopies(15, 99) == 15);
  CHECK(LevelOfCopies(15, 12) == 12 && LevelOfCopies(4, 9) == 4 && FullStack(kSoul, 6) == 15 && FullStack(kSoul, 10) == 9 && FullStack(kSpell, 2) == 9);
  CHECK(FullStack(3, 5) == 9 && FullStack(kGlyph, 0) == 9 && FullStack(kSubweapon, 3) == 9);
  for (int copies = 0; copies <= 15; ++copies) {
    float parts = 0;
    for (int p = 0; p < kParts; ++p) parts += FilledByCopies(p, copies, 12);
    CHECK(parts == static_cast<float>(std::max(0, std::min(copies, 12) - 1)));
  }
  CHECK(Cap(false, false) == 9 && Cap(true, false) == 12 && Cap(true, true) == 15 && Cap(false, true) == 15);

  // Each level begins at its own count, and a locked one is never reached.
  for (int cap : {9, 12, 15}) {
    for (int level = 9; level <= 15; ++level) {
      CHECK(LevelOf(XpOf(level), cap) == std::min(level, cap));
      if (level > 9) CHECK(LevelOf(XpOf(level) - 1, cap) == std::min(level - 1, cap));
    }
    CHECK(LevelOf(0xFFFFFFFFu, cap) == cap);
    // Experience stops at the cap, also with a huge gain, and is never taken away.
    CHECK(Add(kGameMaxXp, 1000000000u, cap) == XpOf(cap) && Add(XpOf(cap), 5, cap) == XpOf(cap));
    CHECK(Add(300000, 5, cap) == 300000 && Add(XpOf(cap), 0, cap) == XpOf(cap));
  }
  CHECK(Add(kGameMaxXp, 5, 12) == 100004 && Add(kGameMaxXp, 5, 9) == kGameMaxXp && Add(200000, 5, 12) == 200000);

  // The bar: whole parts filled = level - 1; locked parts stay empty.
  const auto full = [](float growth, uint32_t xp, int cap) {
    int n = 0;
    for (int p = 0; p < kParts; ++p) n += Filled(p, growth, xp, cap) >= 1.0f;
    return n;
  };
  CHECK(kParts == 14 && full(0.0f, 0, 15) == 0 && full(0.5f, 1024, 15) == 4);
  for (int level = 9; level <= 15; ++level) CHECK(full(1.0f, XpOf(level), 15) == level - 1);
  CHECK(full(1.0f, XpOf(15), 12) == 11 && full(1.0f, XpOf(15), 9) == 8);
  CHECK(std::fabs(Filled(8, 1.0f, 110000, 12) - 0.5f) < 0.001f && Filled(9, 1.0f, 110000, 12) == 0.0f && Filled(8, 1.0f, 110000, 9) == 0.0f);
  CHECK(std::fabs(Filled(4, 0.5625f, 1500, 9) - 0.5f) < 0.001f);
  CHECK(FillColour(0) == kGreen && FillColour(7) == kGreen && FillColour(8) == kBlue && FillColour(10) == kBlue && FillColour(11) == kRed && FillColour(13) == kRed);
  CHECK(BackColour(10, 12) == kEmpty && BackColour(11, 12) == kLocked && BackColour(8, 9) == kLocked && BackColour(7, 9) == kEmpty);
  CHECK(CategoryOfRequest(2) == kSubweapon && CategoryOfRequest(3) == kSoul && CategoryOfRequest(4) == kDarkMagic && CategoryOfRequest(5) == kSpell);
  CHECK(CategoryOfRequest(6) == kGlyph && CategoryOfRequest(7) == kSpirit && CategoryOfRequest(8) == kBeast);
  CHECK(CategoryOfRequest(0) == 0 && CategoryOfRequest(1) == 0 && CategoryOfRequest(9) == 0 && CategoryOfRequest(11) == 0);
  std::puts("skill_levels_core: all checks passed");
}
