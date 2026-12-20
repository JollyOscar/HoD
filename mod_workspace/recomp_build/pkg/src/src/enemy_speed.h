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

// Test bed: measures the game time the update loop hands out. Start, wait, then Stop returns
// one line: per enemy codename the objects, frames and given/real dt ratio, plus the same for
// every other object (players, shots, chests), which must stay 1.00.
void EnemyClockStart();
std::string EnemyClockStop();

}  // namespace harmony::world
