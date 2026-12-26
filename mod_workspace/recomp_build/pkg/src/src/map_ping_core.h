// Co-op map pings: where the arrow goes (pure geometry, no engine; unit-tested offline by
// tools/tests/map_ping_core_test.cpp). The camera zooms and stops at room edges, so the ping is
// not projected onto the screen: the arrow sits on an ellipse around the screen centre and only
// points the way, with the distance written next to it.

#pragma once

#include <algorithm>
#include <cmath>

namespace harmony::map_ping {

constexpr float kPixelsPerMetre = 40.0f;  // world units per "metre" shown (a player is ~2 m)
constexpr float kHereRadius = 96.0f;      // closer than this: "here" ring instead of an arrow
constexpr float kRingX = 0.40f;           // ellipse half-width, fraction of the screen width
constexpr float kRingY = 0.36f;           // ellipse half-height, fraction of the screen height

struct Marker {
  bool here = false;
  float x = 0.0f, y = 0.0f;          // arrow tip on screen
  float dir_x = 0.0f, dir_y = 0.0f;  // unit direction (screen space, y down like the world)
  int metres = 0;
};

// dx, dy: ping position minus local player position (world units, y grows downwards).
inline Marker PlaceMarker(float dx, float dy, float screen_w, float screen_h) {
  Marker m;
  const float dist = std::hypot(dx, dy);  // no overflow for large offsets
  if (std::isfinite(dist)) {
    m.metres = static_cast<int>(std::min(dist / kPixelsPerMetre, 99999.0f) + 0.5f);
  }
  if (!std::isfinite(dist) || dist < kHereRadius) {  // also catches NaN
    m.here = true;
    m.x = screen_w * 0.5f;
    m.y = screen_h * 0.5f;
    return m;
  }
  m.dir_x = dx / dist;
  m.dir_y = dy / dist;
  // Point on the ellipse (a, b) in direction (dir_x, dir_y).
  const float a = screen_w * kRingX, b = screen_h * kRingY;
  const float k = 1.0f / std::sqrt((m.dir_x * m.dir_x) / (a * a) + (m.dir_y * m.dir_y) / (b * b));
  m.x = screen_w * 0.5f + m.dir_x * k;
  m.y = screen_h * 0.5f + m.dir_y * k;
  return m;
}

// The same inside one part of the window, e.g. the game's picture when it is letterboxed or
// pillarboxed (src/widescreen_core.h): the ring is that part's, the point in window pixels.
inline Marker PlaceMarkerIn(float dx, float dy, float left, float top, float w, float h) {
  Marker m = PlaceMarker(dx, dy, w, h);
  m.x += left;
  m.y += top;
  return m;
}

}  // namespace harmony::map_ping
