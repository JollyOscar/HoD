// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_technique_core_test.cpp
#include "sorin_technique_core.h"

#include <cstdio>

#include "retired_skills_core.h"

using namespace harmony::sorin_technique;
namespace sl = harmony::skill_levels;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  // The item: the first soul id the game doesn't use, a soul by its global id, nobody's skill to level 10..15.
  CHECK(GidOf(Move::kFar) == 1651u + 90u);
  CHECK(sl::ItemOf(GidOf(Move::kFar)).category == sl::kSoul);
  CHECK(sl::ItemOf(GidOf(Move::kFar)).id == 90u);
  CHECK(IsTechnique(1741u) && !IsTechnique(1740u) && !IsTechnique(1742u));
  CHECK(MoveOf(1741u) == Move::kFar);
  for (uint32_t c = 1; c <= 16; ++c) CHECK(!sl::HasGid(c, GidOf(Move::kFar)));
  CHECK(!harmony::retired_skills::Retired(sl::kSoul, 90u));
  CHECK(sl::FullStack(sl::kSoul, 90u) == sl::kGameMax);  // the copies stay at nine

  // Only Sorin, only while the test is on.
  CHECK(CanHold(12, true));
  CHECK(!CanHold(12, false));
  CHECK(!CanHold(1, true));  // Soma, whose souls these are by category
  for (uint32_t c = 1; c <= 11; ++c) CHECK(!CanHold(c, true));

  // His B slots are 8..11; the save's gear and experience places match retired_skills_core.h.
  uint32_t gear[15] = {};
  CHECK(!Equipped([&](uint32_t s) { return gear[s]; }, 1741u));
  gear[13] = 1741u;  // the ability soul row: not a B slot
  CHECK(!Equipped([&](uint32_t s) { return gear[s]; }, 1741u));
  gear[11] = 1741u;
  CHECK(Equipped([&](uint32_t s) { return gear[s]; }, 1741u));
  gear[11] = 0u;
  gear[8] = 1741u;
  CHECK(Equipped([&](uint32_t s) { return gear[s]; }, 1741u));
  for (uint32_t s = 0; s < 15; ++s) CHECK(GearAt(s) == harmony::retired_skills::GearAt(12, s));
  CHECK(XpAt(Move::kFar) == harmony::retired_skills::XpAt(12, 0));
  CHECK(GearAt(14) + 4u <= 1000u);  // gear of 16 characters ends where the copies begin
  CHECK(XpAt(Move::kFar) > harmony::retired_skills::XpAt(11, 49));

  // Levels by use: the game's steps, then the mod's, never past the cap.
  CHECK(LevelOfXp(0, 9) == 1);
  CHECK(LevelOfXp(15, 9) == 1);
  CHECK(LevelOfXp(16, 9) == 2);
  CHECK(LevelOfXp(1024, 9) == 5);
  CHECK(LevelOfXp(99998, 9) == 8);
  CHECK(LevelOfXp(99999, 9) == 9);
  CHECK(LevelOfXp(250000, 9) == 9);
  CHECK(LevelOfXp(250000, 12) == 12);
  CHECK(LevelOfXp(250000, 15) == 15);
  CHECK(LevelOfXp(120000, 15) == 10);
  CHECK(AddXp(0, 16, 9) == 16);
  CHECK(AddXp(99990, 100, 9) == 99999);     // stops where level 9 begins without Hard+
  CHECK(AddXp(99990, 100, 12) == 100090);
  CHECK(AddXp(400000, 10, 9) == 400000);    // never taken away
  CHECK(AddXp(0xFFFFFFF0u, 100, 15) == 0xFFFFFFF0u);

  // By copies: one copy is level 1, nine at most.
  CHECK(LevelOfCopies(0, 9) == 1);
  CHECK(LevelOfCopies(1, 9) == 1);
  CHECK(LevelOfCopies(4, 9) == 4);
  CHECK(LevelOfCopies(15, 15) == 9);
  CHECK(Level(Growth::kCopies, 999999, 3, 15) == 3);
  CHECK(Level(Growth::kUse, 64, 9, 15) == 3);

  // Names: indexes no text file has, base package only; name then description.
  CHECK(NameIndex(Move::kFar) == 0xF000u && DescIndex(Move::kFar) == 0xF001u);
  CHECK(TextOfParts(0, 0xF000u) == kTexts[0].name);
  CHECK(TextOfParts(0, 0xF001u) == kTexts[0].desc);
  CHECK(!TextOfParts(0, 0xF002u) && !TextOfParts(0, 0xEFFFu) && !TextOfParts(0, 1u));
  CHECK(!TextOfParts(16u * 16u, 0xF000u) && !TextOfParts(1u, 0xF000u));  // the Fuma DLC's file, a second base file

  // The placeholders change nothing; the test step adds per level on top.
  for (int level = 0; level <= 16; ++level) CHECK(PowerScale(level, 0) == 1.0f);
  CHECK(PowerScale(1, 10) == 1.0f);
  CHECK(PowerScale(3, 10) == 1.2f);
  CHECK(PowerScale(15, 10) == 2.4f);
  CHECK(PowerScale(20, 10) == 2.4f);
  CHECK(PowerScale(3, -5) == 1.0f);
  CHECK(kTune.xp_per_use >= 1u);

  if (failures) {
    std::printf("%d failure(s)\n", failures);
    return 1;
  }
  std::printf("sorin_technique_core: all passed\n");
  return 0;
}
