// Sorin's ultimate, "Final Draw": pure rules, no engine, so tools/tests/sorin_ultimate_core_test.cpp can check
// them offline. Engine side: sorin_moves.cpp. Drawing: sorin_ultimate_fx.h. Sound: tools/gen_sorin_ultimate.py,
// which copies the times below.
//
// Awakened, his perfect draws earn bright diamonds (Focus::bright in sorin_moves_core.h). With `cost` of them,
// B alone on the ground: he draws again and again, faster and faster, and every cut stays in the air as a thin
// line. Then nothing moves. The guard clicks shut, all the lines open at once, and the awakened form is over.
// With fewer, B twice within `tap_gap` ends the form.
//
// Every number here is a proposal for Dennis (Sorin's balance is his, #141).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>

#include "sorin_moves_core.h"

namespace harmony::sorin::ultimate {

struct Tuning {
  int cost = 5;           // bright diamonds
  float power = 7.5f;     // x ATK over all its hits, before the awakened form's own factor
  float half_w = 230.0f;  // what it hits, round where he stands: to both sides,
  float up = 125.0f;      // above his middle
  float down = 27.0f;     // and below it: down to his feet, not through the floor
  float hush = 1.36f;     // the last cut is over: silence
  float burst = 1.75f;    // the guard clicks shut and every line opens
  float time = 2.0f;      // he can't be hurt and can't act this long
  float tap_gap = 0.40f;  // the second B this soon after the first ends the form
};
inline constexpr Tuning kTune{};

// The cuts, each quicker than the one before.
inline constexpr float kCuts[] = {0.32f, 0.48f, 0.62f, 0.74f, 0.845f, 0.935f, 1.01f,
                                  1.075f, 1.13f, 1.175f, 1.215f, 1.25f, 1.285f, 1.32f};
inline constexpr int kCutCount = static_cast<int>(std::size(kCuts));

// The hits: four light ones on cuts of the flurry, then the lines open in three, the last one heaviest. The shares
// add up to a little over 1, as for his other skills: every hit pays the enemy's DEF again.
inline constexpr Beat kBeats[] = {{kCuts[2], 0.06f}, {kCuts[5], 0.06f}, {kCuts[8], 0.06f}, {kCuts[11], 0.06f},
                                  {kTune.burst, 0.22f}, {kTune.burst + 0.08f, 0.22f}, {kTune.burst + 0.18f, 0.40f}};

inline Rect Area(float x, float y) { return {x - kTune.half_w, y - kTune.up, x + kTune.half_w, y + kTune.down}; }

// Cut i from edge to edge of that area, so what is drawn is what hits. The angles are only looks: every PC makes its own.
struct Line {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
inline Line CutLine(int i, uint32_t seed, float x, float y) {
  const Rect a = Area(x, y);
  const uint32_t id = seed + static_cast<uint32_t>(i) * 29u;
  // Every line passes near him; neighbours lean opposite ways and no two share an angle.
  const float px = x + (Rand01(id) - 0.5f) * 1.1f * kTune.half_w;
  const float py = (a.y0 + a.y1) * 0.5f + (Rand01(id + 1u) - 0.5f) * 0.55f * (a.y1 - a.y0);
  const float lean = (0.10f + 0.95f * Rand01(id + 2u)) * (i % 2 ? 1.0f : -1.0f);
  const float dx = std::cos(lean), dy = std::sin(lean);
  const auto reach = [&](float way) {  // how far to the first edge
    const float tx = ((way * dx > 0.0f ? a.x1 : a.x0) - px) / (way * dx);
    const float ty = ((way * dy > 0.0f ? a.y1 : a.y0) - py) / (way * dy);
    return std::min(tx, ty);
  };
  const float f = reach(1.0f), b = reach(-1.0f);
  Line l{px - dx * b, py - dy * b, px + dx * f, py + dy * f};
  if (i % 4 >= 2) {  // not all of them from the left
    std::swap(l.x0, l.x1);
    std::swap(l.y0, l.y1);
  }
  return l;
}

// His pictures, all of them drawn already: he waits at the hilt, four draws, then the spinning sheathe, whose guard
// clicks 28 ticks in: on the burst.
struct Step {
  float at = 0;
  int anim = 0;
};
inline constexpr int kWait = 131, kSheathe = 132, kSheatheClick = 28;
inline constexpr Step kPoses[] = {{0.0f, kWait}, {0.30f, 109}, {0.62f, 107}, {0.87f, 108}, {1.10f, 130},
                                  {kTune.burst - kSheatheClick / 60.0f, kSheathe}};

struct Ultimate {
  bool on = false;
  float t = 0;
  float x = 0, y = 0;  // where it began

  void Start(float at_x, float at_y) { *this = {true, 0.0f, at_x, at_y}; }
  void Stop() { *this = {}; }

  // What happened in this step.
  struct Now {
    int pose = 0;        // show this animation now
    bool burst = false;  // the lines open: the awakened form ends here
    bool over = false;
  };
  Now Advance(float dt) {
    Now n;
    if (!on || !(dt > 0.0f)) return n;
    const float was = t == 0.0f ? -1.0f : t;
    t += dt;
    for (const Step& s : kPoses) {
      if (s.at > was && s.at <= t) n.pose = s.anim;
    }
    n.burst = was < kTune.burst && t >= kTune.burst;
    if (t >= kTune.time) {
      n.over = true;
      Stop();
    }
    return n;
  }
};

// Something took him out of it (a partner started a dual crush with him, a cutscene began, a hit he could not stop).
// Before the lines open nothing of the burst was dealt, so the bright diamonds come back and the awakened form goes
// on; he can start it again once he is free. The light hits of the flurry that already landed stay landed. From the
// burst on the form is over anyway. Returns whether the diamonds came back.
inline bool BreakOff(Ultimate& u, Focus& f) {
  const bool back = u.on && u.t < kTune.burst && f.awake;
  u.Stop();
  if (back) {
    f.bright = std::min(f.bright + kTune.cost, harmony::sorin::kTune.focus_max);
  } else {
    f.End();
  }
  return back;
}

// How far his own screen shakes, in heights of the view: a tick for each cut, still in the silence, a jolt as the
// lines open. Teammates' screens stay still.
struct Kick {
  float x = 0, y = 0;
};
inline Kick KickAt(float t) {
  float size = 0, since = 1.0f;
  for (int i = 0; i < kCutCount; ++i) {
    if (t >= kCuts[i]) since = t - kCuts[i], size = 0.0028f;
  }
  for (const float at : {kTune.burst, kTune.burst + 0.18f}) {
    if (t >= at) since = t - at, size = 0.011f;
  }
  const float a = size * std::exp(-since * 16.0f);
  return {a * std::sin(t * 97.0f), a * std::sin(t * 71.0f + 1.0f)};
}

// B with too few bright diamonds: the second one in time ends the form.
struct DoubleTap {
  float left = 0;
  bool Press() {
    const bool second = left > 0.0f;
    left = second ? 0.0f : kTune.tap_gap;
    return second;
  }
  void Step(float dt) { left = std::max(0.0f, left - dt); }
};

}  // namespace harmony::sorin::ultimate
