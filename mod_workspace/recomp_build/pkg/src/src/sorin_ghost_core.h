// The ghost of Sorin's taunt: while he holds it, a pale see-through copy of him steps out, dances once
// around him per loop, and slips back in when he stops. Pictures: tools/build_sorin_ghost.py. No game or
// ImGui code here (offline test: tools/tests/sorin_moves_core_test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace harmony::sorin {

struct GhostRun {
  int8_t x, y;  // from his feet, facing right, y down
  uint8_t len, light;
};

struct GhostArt {
  struct Frame {
    int until = 0;  // the tick of the dance at which it ends
    std::vector<GhostRun> runs;
  };
  std::vector<Frame> frames;
  int ticks = 0;  // one dance

  bool Load(std::span<const uint8_t> b) {
    *this = {};
    size_t at = 5;
    if (b.size() < at || std::memcmp(b.data(), "SGH1", 4) != 0) return false;
    for (int i = 0; i < b[4]; ++i) {
      if (b.size() < at + 3) return *this = {}, false;
      const size_t n = b[at + 1] | (b[at + 2] << 8);
      ticks += b[at];
      at += 3;
      if (b.size() < at + n * sizeof(GhostRun)) return *this = {}, false;
      Frame f{ticks, std::vector<GhostRun>(n)};
      if (n) std::memcpy(f.runs.data(), b.data() + at, n * sizeof(GhostRun));
      at += n * sizeof(GhostRun);
      frames.push_back(std::move(f));
    }
    return ticks > 0;
  }
  const Frame* At(float tick) const {
    if (ticks <= 0 || !(tick >= 0.0f)) return nullptr;
    const float t = std::fmod(tick, static_cast<float>(ticks));
    for (const Frame& f : frames) {
      if (t < static_cast<float>(f.until)) return &f;
    }
    return &frames.back();
  }
};

inline constexpr float kGhostOut = 26.0f, kGhostBack = 12.0f;  // ticks to step out and to return
inline constexpr float kGhostWide = 62.0f;
inline constexpr float kFeetBelow = 20.5f;  // his feet below his middle, standing

// One taunt, counted in ticks (1/60 s).
struct GhostDance {
  float tick = 0;  // since he began
  float back = 0;  // since he stopped
  void Step(bool on, float dt) {
    const float d = std::isfinite(dt) ? std::clamp(dt, 0.0f, 0.1f) * 60.0f : 0.0f;
    if (on && back > 0.0f) *this = {};
    tick += d;
    if (!on) back += d;
  }
  bool Over() const { return back >= kGhostBack; }
};

struct GhostSpot {
  float x = 0, y = 0;  // from his feet, y down; x to the side he faces
  float depth = 0;     // above 0 = behind him
  float alpha = 0;
};
// Where the ghost was `echo` ticks ago in a dance of `loop` ticks.
inline GhostSpot GhostAt(const GhostDance& g, float echo, int loop) {
  const float t = g.tick - echo;
  if (t < 0.0f || loop <= 0 || g.Over()) return {};
  float r = std::min(1.0f, t / kGhostOut);
  r = r * r * (3.0f - 2.0f * r) * (1.0f - std::min(1.0f, g.back / kGhostBack));
  const float a = t / static_cast<float>(loop) * 6.2831853f;
  GhostSpot s;
  s.x = kGhostWide * r * std::sin(a);
  s.y = -5.0f * r - 4.0f * r * std::cos(a) - 3.0f * r * std::fabs(std::sin(t / 9.0f));
  s.depth = std::cos(a) * r;
  s.alpha = std::min(1.0f, t / 14.0f) * (1.0f - 0.6f * g.back / kGhostBack);
  return s;
}

}  // namespace harmony::sorin
