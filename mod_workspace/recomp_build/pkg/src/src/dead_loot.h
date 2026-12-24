#pragma once
// Chest loot for dead players (dead_loot.cpp).

namespace harmony::dead_loot {

// The game's "is this player dead?" question for a chest item has been asked: put the real state back.
// Called at the top of the hook on sub_823C8D50, the first thing the handler does after asking.
void OnPastDeadCheck();

}  // namespace harmony::dead_loot
