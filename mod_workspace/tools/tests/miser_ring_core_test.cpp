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
  CHECK(Plus1Rings(0.0f) == 0 && Plus1Rings(plain) == 0 && Plus1Rings(plain + plain) == 0);
  CHECK(Plus1Rings(plus) == 1 && Plus1Rings(plus + plain) == 1 && Plus1Rings(plus + plus) == 2);
  CHECK(Plus1Rings(-0.5f) == 0 && Plus1Rings(1e9f) == 0);
  for (uint32_t gold : {0u, 1u, 999999u, 5000000u, 10000000u}) CHECK(Bonus(plain, gold) == Bonus(plus, gold));
  CHECK(near(Bonus(plus, 5000000u), 5.0f));
  CHECK(near(Bonus(plain, 10000000u), 10.0f) && near(Bonus(plus, 10000000u), 10.0f));
  CHECK(near(Bonus(plain, 15000000u), 10.0f) && near(Bonus(plus, 15000000u), 15.0f));
  CHECK(near(Bonus(plain, 99999999u), 10.0f));
  CHECK(near(Bonus(plus, 20000000u), 20.0f) && Bonus(plus, 99999999u) == 20.0f);
  // Two rings worn: each has its own cap
  const auto two = [&](float value, float at5, float at10, float at15, float at20, float at40) {
    return near(Bonus(value, 5000000u), at5) && near(Bonus(value, 10000000u), at10) &&
           near(Bonus(value, 15000000u), at15) && near(Bonus(value, 20000000u), at20) &&
           near(Bonus(value, 40000000u), at40);
  };
  CHECK(two(plain + plain, 10, 20, 20, 20, 20));
  CHECK(two(plus + plain, 10, 20, 25, 30, 30));
  CHECK(two(plus + plus, 10, 20, 30, 40, 40));
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
