// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/rafe_core_test.cpp
#include "rafe_core.h"

#include <cstdio>

using namespace harmony::rafe;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  const auto can = [](uint32_t mask) { return CanUse([&](uint32_t cid) { return ((mask >> (cid - 1u)) & 1u) != 0u; }); };
  CHECK(can(0x1000));   // his own
  CHECK(can(0x004));    // his base character's
  CHECK(!can(0x802));   // Sorin's and Alucard's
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
