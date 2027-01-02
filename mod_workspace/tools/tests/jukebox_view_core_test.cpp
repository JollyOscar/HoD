// Offline test of the music player's look (src/jukebox_view_core.h).
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/jukebox_view_core_test.cpp -o t && ./t
#include <cstdio>
#include <limits>
#include <string>

#include "jukebox_view_core.h"

using namespace harmony::jukebox_view;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (void)(++g_failed, std::printf("FAIL line %d: %s\n", __LINE__, #x)))

int main() {
  // The look in the settings file: Brass unless it is a known other one.
  CHECK(LookFrom(0) == Look::kBrass && LookFrom(1) == Look::kParchment && LookFrom(2) == Look::kModern);
  CHECK(LookFrom(3) == Look::kBrass && LookFrom(-1) == Look::kBrass);

  // Small while one plays; open for the mouse, a key, F6 and the layout editor.
  CHECK(!ShowsAll({}));
  CHECK(ShowsAll({.menu = true}) && ShowsAll({.editing = true}) && ShowsAll({.dragging = true}));
  CHECK(ShowsAll({.since_key = 1.0f}) && !ShowsAll({.since_key = 3.0f}));
  CHECK(ShowsAll({.since_hover = 0.1f, .since_moved = 0.5f}));
  CHECK(!ShowsAll({.since_hover = 0.6f, .since_moved = 0.5f}));
  CHECK(!ShowsAll({.since_hover = 0.0f, .since_moved = 30.0f}));  // a mouse left lying there

  CHECK(Clock(0) == "0:00" && Clock(84.9f) == "1:24" && Clock(600) == "10:00" && Clock(-3) == "0:00");
  CHECK(Clock(std::numeric_limits<float>::quiet_NaN()) == "0:00");

  const auto width = [](std::string_view t) {
    float w = 0;
    for (size_t at = 0; at < t.size(); w += 1) NextChar(t, at);
    return w;
  };
  CHECK(Shorten("Night", 5, width) == "Night");
  CHECK(Shorten("Night walk", 8, width) == "Night...");
  CHECK(Shorten("Night", 0, width) == "...");
  const std::string castle = "\xE6\x82\xAA\xE9\xAD\x94\xE5\x9F\x8E\xE6\x82\xAA\xE9\xAD\x94";  // five characters of three bytes
  CHECK(width(castle) == 5);
  CHECK(Shorten(castle, 4, width) == "\xE6\x82\xAA...");
  size_t at = 0;
  CHECK(NextChar("\xE6\x82\xAA", at) == 0x60AAu && at == 3);
  at = 0;
  CHECK(NextChar("\xE6", at) == U'?' && at == 1);
  std::printf(g_failed == 0 ? "PASS\n" : "%d failed\n", g_failed);
  return g_failed == 0 ? 0 : 1;
}
