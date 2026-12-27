// Sorin's rising cut (Up + B on the ground): sword held low, he leaps and swings it up like an uppercut, and
// makes half a turn and back on the way down. Rules and numbers only,
// no engine: offline test tools/tests/sorin_rise_core_test.cpp. Moving him and hitting: sorin_moves.cpp (StartRise /
// StepRise). Drawing: sorin_rise_fx.h. Pictures and damage boxes: animation 139, tools/sorin_art/takes.json.
//
// The leap is the game's own jump (its state 11), only its speed is held while he cuts, so afterwards he can do all
// he can in a jump: swing, draw, dash cut, second jump, dive kick.
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace harmony::sorin::rise {

struct Tuning {
  float mp = 7.0f;            // as the dash cut
  float power = 1.35f;        // as the dash cut, if all three cuts land; an enemy on the ground takes the first two
  float speed = 386.0f;       // units per second upwards while he cuts
  float carry = 150.0f;       // what is left of it when the cut is over
  float pull = 370.0f;        // added to the game's own fall (about 630 a second per second) while he turns
  float fastest = 500.0f;     // but not past this speed
  float safe = 0.17f;         // no damage taken this long from the button on, as in the dash
  float cooldown = 0.65f;     // from the button on; he has to land first anyway
  float back = -10.0f, front = 48.0f;  // the drawn slash from his middle, ahead = +; the boxes end at `front`
  float blade = 99.0f;        // how far over his feet the point of his sword is
};
inline constexpr Tuning kTune{};

inline constexpr int kAnim = 139;
inline constexpr float kTick = 1.0f / 60.0f;
inline constexpr int kLaunchTick = 6, kEndTick = 20;  // he leaves the ground, the cut is over

// The three cuts: ticks of the animation in which each one can hit, and its share of the power. Low in front of him,
// beside him on the way up, at the height of his head.
struct Cut {
  int from = 0, to = 0;  // first tick, one past the last
  float share = 1;
};
inline constexpr Cut kCuts[] = {{6, 11, 0.40f}, {11, 16, 0.25f}, {16, 20, 0.40f}};
static_assert(kCuts[0].from == kLaunchTick && kCuts[std::size(kCuts) - 1].to == kEndTick);

// How high his feet are above the ground he left, `t` seconds after the button, while he cuts.
inline constexpr float HeightAt(float t) {
  return kTune.speed * (std::clamp(t, kLaunchTick * kTick, kEndTick * kTick) - kLaunchTick * kTick);
}
inline constexpr float kTop = HeightAt(1.0f) + kTune.blade;  // the highest point of the slash

// How high the point of his sword is over his feet in each tick of the animation (its pictures: takes.json).
inline constexpr float kTip[kEndTick + 1] = {0, 0, 0, 0, 0, 0, 0, 4, 21, 47, 52, 65, 68, 75, 78, 89, 92, 96, 97, 99, 99};

// How much of the slash is there yet (0..1 from the ground up): it ends at the point of his sword.
inline constexpr float DrawnTo(float t) {
  const float at = std::clamp(t / kTick, 0.0f, static_cast<float>(kEndTick));
  const int i = std::min(static_cast<int>(at), kEndTick - 1);
  return std::clamp((HeightAt(t) + kTip[i] + (kTip[i + 1] - kTip[i]) * (at - static_cast<float>(i))) / kTop, 0.0f, 1.0f);
}

struct Rise {
  bool on = false, launched = false;
  bool falling = false;  // the cut is over and he turns on his way down
  float t = 0, wait = 0;
  int dir = 1;

  bool Ready() const { return !on && wait <= 0.0f; }
  void Start(int facing) {
    on = true;
    launched = falling = false;
    t = 0.0f;
    wait = kTune.cooldown;
    dir = facing;
  }
  bool Safe() const { return on && t < kTune.safe; }

  enum class Do { kNothing, kStand, kLaunch, kFly, kLetGo };
  // One step of game time. `still` = the pause when a cut lands, `broken` = hit, scripted, diving.
  Do Step(float dt, bool still, bool broken) {
    wait = std::max(0.0f, wait - dt);
    if (!on) return Do::kNothing;
    if (broken) {
      on = false;
      return Do::kNothing;
    }
    if (still) return launched ? Do::kNothing : Do::kStand;
    t += dt;
    if (t < kLaunchTick * kTick) return Do::kStand;
    if (!launched) {
      launched = true;
      return Do::kLaunch;
    }
    if (t < kEndTick * kTick) return Do::kFly;
    on = false;
    falling = true;
    return Do::kLetGo;
  }

  // His speed downwards after one step of the spin. `spins` = its animation still shows (a swing, a dash, a second
  // jump or the landing ends that), and with it the stronger pull is over.
  float Fall(float vy, float dt, bool still, bool spins) {
    falling = falling && spins;
    if (!falling || still || vy >= kTune.fastest) return vy;
    return std::min(vy + kTune.pull * dt, kTune.fastest);
  }
};

}  // namespace harmony::sorin::rise
