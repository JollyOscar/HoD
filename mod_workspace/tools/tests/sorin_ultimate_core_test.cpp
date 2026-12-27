// Sorin's ultimate (src/sorin_ultimate_core.h): times, hits, area, poses and the double press.
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_ultimate_core_test.cpp
#include <cmath>
#include <cstdio>

#include "sorin_ultimate_core.h"

using namespace harmony::sorin;
namespace u = harmony::sorin::ultimate;

static int failures = 0;
#define CHECK(x) \
  do { \
    if (!(x)) { \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      ++failures; \
    } \
  } while (0)

int main() {
  // The cuts come faster and faster and are over before the silence, which ends in the burst.
  for (int i = 2; i < u::kCutCount; ++i) CHECK(u::kCuts[i] - u::kCuts[i - 1] <= u::kCuts[i - 1] - u::kCuts[i - 2] + 0.001f);
  CHECK(u::kCuts[u::kCutCount - 1] < u::kTune.hush && u::kTune.hush < u::kTune.burst && u::kTune.burst < u::kTune.time);

  // The hits: a little over the whole power, the last one heaviest, all while he can't be hurt.
  float sum = 0, before = -1;
  for (const Beat& b : u::kBeats) {
    sum += b.share;
    CHECK(b.at > before && b.at + kBeatActive <= u::kTune.time + 0.001f && b.share <= u::kBeats[std::size(u::kBeats) - 1].share);
    before = b.at;
  }
  CHECK(sum > 1.0f && sum < 1.12f);

  // Every line runs from edge to edge of the area that is hit, whatever the seed.
  const Rect a = u::Area(1000, 500);
  for (uint32_t seed = 1; seed < 400; ++seed) {
    for (int i = 0; i < u::kCutCount; ++i) {
      const u::Line l = u::CutLine(i, seed * 977u, 1000, 500);
      for (const auto& [x, y] : {std::pair{l.x0, l.y0}, std::pair{l.x1, l.y1}}) {
        CHECK(std::isfinite(x) && std::isfinite(y) && x >= a.x0 - 0.1f && x <= a.x1 + 0.1f && y >= a.y0 - 0.1f && y <= a.y1 + 0.1f);
        const float edge = std::fmin(std::fmin(std::fabs(x - a.x0), std::fabs(x - a.x1)), std::fmin(std::fabs(y - a.y0), std::fabs(y - a.y1)));
        CHECK(edge < 0.1f);
      }
      CHECK(std::hypot(l.x1 - l.x0, l.y1 - l.y0) > 100.0f);
    }
  }

  // Every pose once and in order, one burst, one end, at 15 to 240 steps a second. The guard clicks on the burst.
  for (const float dt : {1.0f / 15, 1.0f / 30, 1.0f / 60, 1.0f / 144, 1.0f / 240}) {
    u::Ultimate m;
    CHECK(!m.Advance(dt).over);
    m.Start(5, 6);
    int poses = 0, last = 0, bursts = 0, overs = 0, steps = 0;
    while (m.on && ++steps < 2000) {
      const auto now = m.Advance(dt);
      if (now.pose) ++poses, last = now.pose;
      bursts += now.burst;
      overs += now.over;
    }
    CHECK(poses == static_cast<int>(std::size(u::kPoses)) && last == u::kSheathe && bursts == 1 && overs == 1 && !m.on);
    CHECK(std::fabs(static_cast<float>(steps) * dt - u::kTune.time) <= dt * 1.01f);
  }
  for (const u::Step& s : u::kPoses) CHECK(FindAnim(s.anim));
  CHECK(std::fabs(u::kPoses[std::size(u::kPoses) - 1].at + u::kSheatheClick / 60.0f - u::kTune.burst) < 0.001f);

  // Taken out of it (a partner's dual crush, a cutscene): before the burst the diamonds come back and the form goes
  // on; from the burst on the form is over.
  for (const float t : {0.0f, 0.5f, u::kTune.burst - 0.1f, u::kTune.burst + 0.1f}) {
    Focus f;
    f.pips = kTune.focus_awaken;
    CHECK(f.Awaken());
    f.bright = u::kTune.cost;
    u::Ultimate m;
    f.bright -= u::kTune.cost;  // as StartUltimate pays
    m.Start(5, 6);
    bool burst = false;
    while (m.on && m.t + 1.0f / 60 <= t) burst |= m.Advance(1.0f / 60).burst;
    if (burst) f.End();  // as StepUltimate does at the burst
    const bool before = t < u::kTune.burst;
    CHECK(u::BreakOff(m, f) == before && !m.on);
    CHECK(before ? (f.awake && f.bright == u::kTune.cost) : (!f.awake && f.bright == 0));
  }
  {  // never more diamonds than the meter holds, and nothing comes back when it was not running
    Focus f;
    f.awake = true;
    f.bright = kTune.focus_max;
    u::Ultimate m;
    CHECK(!u::BreakOff(m, f) && !f.awake);
    f.awake = true;
    f.bright = 3;
    m.Start(0, 0);
    CHECK(u::BreakOff(m, f) && f.bright == kTune.focus_max);
  }

  // B twice in time ends the form; two slow ones don't, and the pair is used up.
  u::DoubleTap tap;
  CHECK(!tap.Press());
  tap.Step(u::kTune.tap_gap * 0.5f);
  CHECK(tap.Press() && !tap.Press());
  tap.Step(u::kTune.tap_gap + 0.01f);
  CHECK(!tap.Press());

  // The camera: still in the silence, small always.
  for (float t = 0; t < 3.0f; t += 0.004f) {
    const u::Kick k = u::KickAt(t);
    CHECK(std::hypot(k.x, k.y) < 0.02f);
    if (t > u::kTune.burst - 0.1f && t < u::kTune.burst) CHECK(std::hypot(k.x, k.y) < 0.0002f);
  }

  std::printf(failures ? "%d FAILED\n" : "OK\n", failures);
  return failures != 0;
}
