#pragma once

#include <cstdint>
#include <string>

namespace harmony::world {

// Guest address of the world object of class `vt` (its vtable) that keeps the position (x, y)
// at pos_off (within 4 px), or 0 while the update loop hasn't seen it yet. The first call
// registers the lookup; keep calling it. A stale object (stage ended) is looked up again.
uint32_t FindObject(uint32_t vt, uint32_t pos_off, float x, float y);

constexpr uint32_t kShutterVtable = 0x821E74D0u;  // "+shutterV": position at +240
constexpr uint32_t kLeverVtable = 0x821E7658u;    // "switch": box top-left at +256

// Test bed: during the next frame, logs every updated object that holds the float pair (x, y)
// (within r) at any offset.
void DebugScanNear(float x, float y, float r);

// Test bed: during the next frame, logs every enemy object (only `filter` if not empty): its
// EnemyParam record and its first `len` bytes as hex ("[test] enemy dump <seq> ..."), and with
// `follow` 0x200 bytes behind every heap pointer it holds ("[test] enemy ptr ..."). For finding
// the HP fields offline (tools/re/enemy_hp_diff.py).
void DebugDumpEnemies(const std::string& filter, uint32_t len, bool follow);

// Test bed: keeps the live position (+88/+92) of the enemy with this codename ("" stops).
void DebugTrackEnemy(const std::string& name);
void DebugTrackedEnemyHp(float hp);  // every enemy of that name keeps this HP, 0 = as the game has it
bool DebugTrackedEnemyPos(float* x, float* y);

// Test bed: enemies run at `mult` x their normal speed (1 = off), to try moves on a boss that stays put.
void TestEnemyHold(float mult);

// Test bed: measures the game time the update loop hands out. Start, wait, then Stop returns
// one line: per enemy codename the objects, frames and given/real dt ratio (the tier's enemy
// speed), plus the same for every other object (players, shots, chests), which must stay 1.000.
void EnemyClockStart();
std::string EnemyClockStop();

}  // namespace harmony::world
