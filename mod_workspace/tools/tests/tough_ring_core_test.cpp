// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/tough_ring_core_test.cpp
#include "tough_ring_core.h"

#include <cstdio>

using namespace harmony::tough_ring;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  // The game counts values above 0 itself: nothing changes
  CHECK(WithPiece(0.0f, 0) == 0.0f && WithPiece(30.0f, 0) == 30.0f);
  CHECK(WithPiece(30.0f, 30) == 30.0f && WithPiece(60.0f, 30) == 60.0f);
  // Tough Ring +1: one, two, with the plain ring in either slot
  CHECK(WithPiece(0.0f, -40) == -40.0f);
  CHECK(WithPiece(WithPiece(0.0f, -40), -40) == -80.0f);
  CHECK(WithPiece(30.0f, -40) == -10.0f && WithPiece(WithPiece(0.0f, -40) + 30.0f, 30) == -10.0f);
  // Never near -100, where the stun would not end
  CHECK(WithPiece(-80.0f, -40) == kLowest && WithPiece(0.0f, -32768) == kLowest);
  CHECK(0.2f * (1.0f + 0.01f * kLowest) > 0.03f);
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
