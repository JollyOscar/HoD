// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/fly_xp_core_test.cpp
#include "fly_xp_core.h"

#include <cstdio>

using namespace harmony::fly_xp;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  CHECK(MayBeFly(0x10u) && MayBeFly(0x11u));
  CHECK(!MayBeFly(0x4u) && !MayBeFly(0x44u) && !MayBeFly(0x8u) && !MayBeFly(0x2u) && !MayBeFly(0x14u));
  CHECK(IsAttack(2u) && !IsAttack(0u) && !IsAttack(1u));
  OncePerCast once;
  CHECK(!once.Take());  // nothing cast yet
  once.OnCast();
  CHECK(once.Take() && !once.Take() && !once.Take());  // a whole swarm: one
  once.OnCast();
  once.OnCast();  // the first one missed: not saved up
  CHECK(once.Take() && !once.Take());
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
