#pragma once

#include <cstdint>

namespace harmony::fly_xp {

// This machine's player asked for a skill (sub_8244CA98: r5 kind).
void OnCast(uint32_t request_kind);

}  // namespace harmony::fly_xp
