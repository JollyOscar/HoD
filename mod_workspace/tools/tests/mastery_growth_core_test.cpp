// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/mastery_growth_core_test.cpp
#include "mastery_growth_core.h"

#include <cstdio>
#include <initializer_list>

using namespace harmony::mastery_growth;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static bool Is(uint32_t cid, uint32_t cat, uint32_t first, uint32_t count) {
  const Extra e = ExtraFor(cid);
  return e.category == cat && e.first == first && e.count == count;
}

int main() {
  for (uint32_t cid : {3u, 4u, 5u, 10u}) CHECK(Is(cid, 5, 12, 5));
  CHECK(Is(6, 9, 4, 4));
  CHECK(Is(9, 11, 3, 1));
  for (uint32_t cid : {0u, 1u, 2u, 8u, 11u, 12u, 16u}) CHECK(ExtraFor(cid).count == 0);
  const auto near = [](float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; };
  // Vampire Killer 3 -> 60 (Simon 10 -> 60): new max 80 for all four, however many skills are listed
  CHECK(near(60 + 57 * Growth(ExtraFor(3), 45, 108), 80.0f));
  CHECK(near(60 + 57 * Growth(ExtraFor(4), 45, 54), 80.0f));
  CHECK(near(60 + 57 * Growth(ExtraFor(5), 45, 54), 80.0f));
  CHECK(near(60 + 50 * Growth(ExtraFor(10), 45, 45), 80.0f));
  CHECK(Is(7, 8, 23, 3));
  CHECK(near(60 + 57 * Growth(ExtraFor(7), 27, 198), 67.7727f));  // Charlotte: 22 listed spells, three R. spells on top
  CHECK(near(Growth(ExtraFor(9), 1, 36), 1.0f / 36.0f));  // Maria: one level = one level of a listed skill
  CHECK(near(LevelOf(ExtraFor(9), 3, 1, 5.0f / 9.0f), 5.0f));  // Xuan Wu: average level of the listed skills
  CHECK(near(LevelOf(ExtraFor(6), 4, 1, 1.0f), 9.0f));         // Magnes too
  CHECK(LevelOf(ExtraFor(6), 4, 0, 1.0f) == 0.0f);             // not owned
  CHECK(LevelOf(ExtraFor(6), 5, 3, 1.0f) == 3.0f);             // Globus: its own level
  CHECK(near(Growth(ExtraFor(6), 36, 36), 0.25f));        // Shanoa: 25% in total
  CHECK(near(Growth(ExtraFor(6), 9, 36), 0.0625f));
  CHECK(near(Growth(ExtraFor(9), 9, 36), 0.25f));
  CHECK(Growth(ExtraFor(4), 0, 54) == 0.0f);              // nothing owned: vanilla
  CHECK(Growth(ExtraFor(4), 99, 54) == Growth(ExtraFor(4), 45, 54));
  CHECK(Growth(ExtraFor(1), 9, 54) == 0.0f);
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
