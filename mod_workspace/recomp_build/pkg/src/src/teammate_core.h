// Teammate locator arrows: when an arrow shows and which position updates to keep (pure logic,
// no engine; unit-tested offline by tools/tests/teammate_core_test.cpp). Placement on screen
// reuses map_ping::PlaceMarker.

#pragma once

#include <cmath>
#include <cstdint>

namespace harmony::teammates {

constexpr double kSendSeconds = 0.25;   // each client sends its own position 4 times a second
constexpr double kStaleSeconds = 2.0;   // no update for this long: the teammate left the stage or lagged out
// Closer than this (world units, ~12 m) the teammate is about on screen: no arrow. The camera
// zooms and stops at room edges, so this is a distance, not a real on-screen test.
constexpr float kShowDistance = 480.0f;
constexpr float kMaxCoord = 1.0e6f;     // castle maps are a few thousand units; past this is junk

// Whether an arrow shows for a teammate `dx, dy` away (teammate minus local player).
// A downed teammate (skeleton) shows a little closer too, so someone comes to revive them.
inline bool ShouldShow(float dx, float dy, bool down) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return false;
  const float d = std::hypot(dx, dy);
  if (!std::isfinite(d)) return false;
  return d >= (down ? kShowDistance * 0.5f : kShowDistance);
}

// Whether a position packet replaces the one kept: newer sequence, or the kept one is stale
// (sender restarted its counter, e.g. a new game). UDP can reorder.
inline bool AcceptUpdate(bool have_prev, uint32_t prev_seq, double prev_age_s, uint32_t seq) {
  if (!have_prev) return true;
  if (prev_age_s > kStaleSeconds) return true;
  return seq > prev_seq;
}

inline bool ValidCoord(float x, float y) {
  return std::isfinite(x) && std::isfinite(y) && std::fabs(x) <= kMaxCoord && std::fabs(y) <= kMaxCoord;
}

}  // namespace harmony::teammates
