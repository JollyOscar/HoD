// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/miser_ring_core_test.cpp
#include "miser_ring_core.h"

#include <cstdio>
#include <initializer_list>

using namespace harmony::miser_ring;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  const auto near = [](float a, float b) { return a - b < 1e-3f && b - a < 1e-3f; };
  const float plain = 1.0f, plus = 1.0f + kMark;
  CHECK(!Marked(0.0f) && !Marked(plain) && !Marked(2.0f) && Marked(plus) && Marked(2.0f + kMark));
  CHECK(!Marked(-0.5f) && !Marked(1e9f));
  for (uint32_t gold : {0u, 1u, 999999u, 5000000u, 10000000u}) CHECK(Bonus(plain, gold) == Bonus(plus, gold));
  CHECK(near(Bonus(plus, 5000000u), 5.0f));
  CHECK(near(Bonus(plain, 10000000u), 10.0f) && near(Bonus(plus, 10000000u), 10.0f));
  CHECK(near(Bonus(plain, 15000000u), 10.0f) && near(Bonus(plus, 15000000u), 15.0f));
  CHECK(near(Bonus(plain, 99999999u), 10.0f));
  CHECK(near(Bonus(plus, 20000000u), 20.0f) && Bonus(plus, 99999999u) == 20.0f);
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
