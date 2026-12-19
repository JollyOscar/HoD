#pragma once

#include <cstdint>

namespace harmony::world {

// Guest address of the gimmick (chest, lever, shutter...) whose position is (x, y) within 4 px,
// or 0 while the update loop hasn't seen it yet. The first call registers the lookup; keep
// calling it every frame. A stale object (stage ended) is dropped and looked up again.
uint32_t FindGimmickAt(float x, float y);

// Test bed: during the next frame, logs every updated object that holds the float pair (x, y)
// (within r) at any offset.
void DebugScanNear(float x, float y, float r);

}  // namespace harmony::world
