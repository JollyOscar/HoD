// Offline unit test for the map ping arrow placement (src/map_ping_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/map_ping_core_test.cpp -o map_ping_core_test   (one line)
//   ./map_ping_core_test

#include "map_ping_core.h"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace harmony::map_ping;

static int g_fail = 0;
#define CHECK(cond, ...)                                 \
  do {                                                   \
    if (!(cond)) {                                       \
      ++g_fail;                                          \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__);   \
      std::printf(__VA_ARGS__);                          \
      std::printf("\n");                                 \
    }                                                    \
  } while (0)

int main() {
  const float w = 1920.0f, h = 1080.0f;
  // Close by: a "here" ring, no arrow.
  Marker m = PlaceMarker(30.0f, -40.0f, w, h);
  CHECK(m.here && m.metres == 1, "close ping is 'here' (%d m)", m.metres);
  m = PlaceMarker(std::numeric_limits<float>::quiet_NaN(), 0.0f, w, h);
  CHECK(m.here, "NaN offset falls back to 'here'");
  // Huge but finite offsets must not overflow into NaN vertices.
  m = PlaceMarker(1e30f, -1e30f, w, h);
  CHECK(!m.here && std::isfinite(m.x) && std::isfinite(m.y) && m.metres == 99999,
        "huge offset: (%.1f, %.1f) %d m", m.x, m.y, m.metres);
  m = PlaceMarker(std::numeric_limits<float>::infinity(), 0.0f, w, h);
  CHECK(m.here, "infinite offset falls back to 'here'");
  // Straight right / left / up / down land on the ellipse's axes.
  m = PlaceMarker(800.0f, 0.0f, w, h);
  CHECK(!m.here && std::fabs(m.x - (w * 0.5f + w * kRingX)) < 0.5f && std::fabs(m.y - h * 0.5f) < 0.5f,
        "right: (%.1f, %.1f)", m.x, m.y);
  CHECK(m.metres == 20, "800 px = 20 m, got %d", m.metres);
  m = PlaceMarker(-800.0f, 0.0f, w, h);
  CHECK(std::fabs(m.x - (w * 0.5f - w * kRingX)) < 0.5f, "left: x %.1f", m.x);
  m = PlaceMarker(0.0f, -5000.0f, w, h);  // world y grows downwards: negative = up
  CHECK(std::fabs(m.y - (h * 0.5f - h * kRingY)) < 0.5f && m.dir_y < 0.0f, "up: y %.1f", m.y);
  m = PlaceMarker(0.0f, 300.0f, w, h);
  CHECK(std::fabs(m.y - (h * 0.5f + h * kRingY)) < 0.5f, "down: y %.1f", m.y);
  // Every direction stays on screen, on the ellipse, and points the right way.
  for (int deg = 0; deg < 360; deg += 7) {
    const float r = deg * 3.14159265f / 180.0f;
    const float dx = std::cos(r) * 2000.0f, dy = std::sin(r) * 2000.0f;
    m = PlaceMarker(dx, dy, w, h);
    const float ex = (m.x - w * 0.5f) / (w * kRingX), ey = (m.y - h * 0.5f) / (h * kRingY);
    CHECK(std::fabs(ex * ex + ey * ey - 1.0f) < 1e-3f, "deg %d off the ellipse", deg);
    CHECK(m.x > 0 && m.x < w && m.y > 0 && m.y < h, "deg %d off screen", deg);
    CHECK(std::fabs(m.dir_x * m.dir_x + m.dir_y * m.dir_y - 1.0f) < 1e-4f, "deg %d not unit", deg);
    CHECK((m.x - w * 0.5f) * dx >= -1e-3f && (m.y - h * 0.5f) * dy >= -1e-3f,
          "deg %d points the wrong way", deg);
  }
  std::printf(g_fail ? "%d check(s) FAILED\n" : "all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
