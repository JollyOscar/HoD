// Game logic that counts frames instead of time: the math that makes it count 60 FPS frames.
// Pure math, no game memory. Offline test: tools/tests/frame_step_core_test.cpp.
//
// The game hands every object the frame's time in seconds (dt) and most code multiplies it by 60.
// A few places add a fixed step every frame instead (a counter +1, a float timer +1.0, a position
// += speed), written for the Xbox's fixed 60 FPS; at 144 FPS those run 2.4 times as fast. The hooks
// in framerate_fixes.cpp run right before the game's own add and use this file to add the
// difference, so after the game's add the total is "step x frames at 60 FPS".
//
// dt <= 0 means "not known here" (a hook outside the update loop): then nothing changes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace harmony::frame_step {

constexpr double kConsoleFps = 60.0;
// One very long frame (a hitch, a loading stall) never adds more than this many console frames.
constexpr double kMaxFrames = 4.0;
// A whole counter ticks once the time left over reaches 1 - kEarly frames, so a 60 FPS clock that
// jitters a little (16.4 ms, 16.9 ms, ...) still gives exactly one tick per frame, as on the Xbox.
// The total over time stays exact: what fires early is taken from the next frame.
constexpr double kEarly = 0.25;

// How many 60 FPS frames this frame's time is worth (1 when dt is not known).
constexpr double FramesAt60(double dt) {
  if (!(dt > 0.0)) return 1.0;
  const double f = dt * kConsoleFps;
  return f > kMaxFrames ? kMaxFrames : f;
}

// Float that the game moves by `step` every frame (acc += step): what to add to acc before the
// game's own add. At 60 FPS 0, at 144 FPS -0.583 x step, at 30 FPS +1 x step.
constexpr double FloatExtra(double step, double dt) { return step * (FramesAt60(dt) - 1.0); }

// Whole counter that the game moves by 1 every frame. Keeps the part of a frame not yet counted.
struct Gate {
  double residual = 0.0;

  // Console frames this frame covers, 0..cap. With cap 1 (the default) a counter never jumps a
  // value, so a check like "== 40" still sees 40; below 60 FPS it then runs slow, as it does today.
  int Take(double dt, int cap = 1) {
    if (!(dt > 0.0)) return 1;
    residual += FramesAt60(dt);
    int n = 0;
    while (n < cap && residual >= 1.0 - kEarly) {
      ++n;
      residual -= 1.0;
    }
    if (residual >= 1.0 - kEarly) residual = 1.0 - kEarly - 1e-9;  // capped: drop the rest
    return n;
  }
};

// What to add to a counter before the game's own +1 (0 at 60 FPS, -1 on the frames that don't count).
inline int CounterExtra(Gate& g, double dt, int cap = 1) { return g.Take(dt, cap) - 1; }

// One gate per object for one patched place in the code. Objects are keyed by their guest address;
// a table that fills up starts over (a lost residual is less than one frame). Game thread only.
template <size_t N>
class GateTable {
 public:
  Gate& For(uint32_t obj) {
    if (obj == 0) return spare_;
    size_t i = Hash(obj) % N;
    for (size_t k = 0; k < N; ++k, i = (i + 1) % N) {
      if (keys_[i] == obj) return gates_[i];
      if (keys_[i] == 0) {
        keys_[i] = obj;
        gates_[i] = Gate{};
        ++used_;
        return gates_[i];
      }
    }
    Clear();
    keys_[Hash(obj) % N] = obj;
    used_ = 1;
    return gates_[Hash(obj) % N];
  }
  int Extra(uint32_t obj, double dt, int cap = 1) { return CounterExtra(For(obj), dt, cap); }
  void Clear() {
    for (size_t i = 0; i < N; ++i) {
      keys_[i] = 0;
      gates_[i] = Gate{};
    }
    used_ = 0;
  }
  size_t Used() const { return used_; }

 private:
  // Fibonacci hashing: the product's high bits depend on every bit of the address (its low bits,
  // which "% N" would keep, only on the address's own low bits, so objects 0x100 apart would share a
  // handful of slots).
  static size_t Hash(uint32_t v) { return static_cast<size_t>((uint64_t{v} * 0x9E3779B97F4A7C15ull) >> 32); }
  uint32_t keys_[N] = {};
  Gate gates_[N] = {};
  Gate spare_;
  size_t used_ = 0;
};

}  // namespace harmony::frame_step
