#pragma once
// A player always starts a co-op stage fresh (clean_spawn.cpp).

namespace harmony::clean_spawn {

// Test driver, for every co-op spawn from now on: `plant` puts a copy of the last state packet of our own dying player
// where the game reads, `fixed` false = as without the fix.
void TestPlant(bool plant, bool fixed);

}  // namespace harmony::clean_spawn
