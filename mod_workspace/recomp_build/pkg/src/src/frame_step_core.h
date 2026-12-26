// Game logic that counts frames instead of time: the math that makes it count 60 FPS frames.
// Pure math, no game memory. Offline test: tools/tests/frame_step_core_test.cpp.
//
// The game hands every object the frame's time in seconds (dt) and most code multiplies it by 60.
// A few places do a fixed amount every frame instead (a counter +1, a speed += 0.04, a position
// += speed), written for the Xbox's fixed 60 FPS; at 144 FPS those run 2.4 times as fast. The hooks
// in framerate_fixes.cpp scale that amount by the frame's share of a 60 FPS frame: 1 at 60 FPS,
// 0.42 at 144.
//
// Only above 60 FPS: at 60 and below the share is exactly 1, so the game plays as it always did.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace harmony::frame_step {

constexpr double kConsoleFps = 60.0;
// Average frames of at least this many 60 FPS frames count as "60 FPS or less" (66 FPS and up are faster).
constexpr double kFull = 0.9;
// A whole counter ticks once the time left over reaches 1 - kEarly frames, so uneven frames still tick
// evenly. The total over time stays exact: what fires early is taken from the next frame.
constexpr double kEarly = 0.25;

// The current frame's share of a 60 FPS frame, from every frame's time. Single frames are uneven (at
// 60 FPS every tenth one is shorter than 15 ms), so the running average decides whether the game runs
// faster than 60 FPS at all; only then the frame's own time counts.
class FrameShare {
 public:
  void OnFrame(double dt) {
    if (!(dt > 0.0)) {  // not known, or the game stands still: the usual frame
      share_ = average_ >= kFull ? 1.0 : average_;
      return;
    }
    const double frames = dt * kConsoleFps;
    const double capped = frames > 2.0 ? 2.0 : frames;  // a hitch must not fill the average
    average_ += (capped - average_) * 0.05;
    share_ = average_ >= kFull || frames >= 1.0 ? 1.0 : frames;
  }
  double Get() const { return share_; }

 private:
  double average_ = 1.0;  // starts as 60 FPS; a faster game is known after about 20 frames
  double share_ = 1.0;
};

// The game adds `step` right after the hook: what to add before, so that the total is step x share.
constexpr double Extra(double step, double share) { return step * (share - 1.0); }

// A value the game multiplies by `factor` every frame (0.95: it dies down): the factor for this frame.
inline double Decay(double factor, double share) { return share >= 1.0 ? factor : std::pow(factor, share); }

// "direction = old x keep + new x (1 - keep), then made one long again", every frame: what to scale `new`
// by, so that the direction turns as far in a second as at 60 FPS (only the ratio of the two counts).
inline double BlendScale(double keep, double share) {
  if (share >= 1.0) return 1.0;
  const double k = std::pow(keep, share);
  return ((1.0 - k) / k) / ((1.0 - keep) / keep);
}

// Whole counter that the game moves by 1 every frame. Keeps the part of a frame not yet counted.
struct Gate {
  double residual = 0.0;

  // 1 = this frame counts, 0 = it doesn't. Never more, so a check like "== 48" still sees 48.
  int Take(double share) {
    if (share >= 1.0) return 1;
    residual += share;
    if (residual < 1.0 - kEarly) return 0;
    residual -= 1.0;
    return 1;
  }
};

// What to add to a counter before the game's own +1 (0 at 60 FPS, -1 on the frames that don't count).
inline int CounterExtra(Gate& g, double share) { return g.Take(share) - 1; }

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
  int Extra(uint32_t obj, double share) { return CounterExtra(For(obj), share); }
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
