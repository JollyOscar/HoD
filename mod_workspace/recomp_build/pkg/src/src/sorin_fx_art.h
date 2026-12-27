// The pictures of Sorin's attack effects: pixel art that keeps only its shade, so every sword cuts in its own
// colours. Packed by tools/build_sorin_fx.py from tools/sorin_art/fx into hrmod/sorin_fx.bin.
// No game or ImGui code here (offline test: tools/tests/sorin_moves_core_test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "sorin_moves_core.h"

namespace harmony::sorin {

// The order of the file.
enum class Piece : uint8_t { kLine, kRift, kBurst, kWave, kWaveSmall, kCrescent, kDash, kHit, kParry, kCounter, kCut, kRise, kCount };

struct FxRun {
  uint16_t x = 0;
  uint8_t y = 0, len = 0, shade = 0;
};
struct FxPicture {
  int w = 0, h = 0;
  std::vector<FxRun> runs;
};

struct FxArt {
  static constexpr int kShades = 6;  // 0 = ink .. 5 = white-hot
  std::array<FxPicture, static_cast<size_t>(Piece::kCount)> pictures;

  bool Load(std::span<const uint8_t> b) {
    *this = {};
    if (b.size() < 5 || std::memcmp(b.data(), "SFX1", 4) != 0 || b[4] != pictures.size()) return false;
    size_t at = 5;
    const auto u16 = [&](size_t i) { return static_cast<uint16_t>(b[i] | (b[i + 1] << 8)); };
    for (FxPicture& p : pictures) {
      if (b.size() < at + 6) return *this = {}, false;
      p.w = u16(at);
      p.h = u16(at + 2);
      const size_t n = u16(at + 4);
      at += 6;
      if (b.size() < at + n * 5) return *this = {}, false;
      p.runs.reserve(n);
      for (size_t i = 0; i < n; ++i, at += 5) {
        const FxRun r{u16(at), b[at + 2], b[at + 3], b[at + 4]};
        if (r.x + r.len > p.w || r.y >= p.h || r.shade >= kShades) return *this = {}, false;
        p.runs.push_back(r);
      }
    }
    return true;
  }
  const FxPicture& operator[](Piece p) const { return pictures[static_cast<size_t>(p)]; }
};

// The colour of a shade for a sword: ink, two dark steps of its edge, its middle, its core, white-hot.
inline Rgb ShadeOf(const SwordLook& l, int shade) {
  const auto mix = [](Rgb a, Rgb b, float t) {
    const auto m = [t](uint8_t p, uint8_t q) { return static_cast<uint8_t>(p + (q - p) * t); };
    return Rgb{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
  };
  constexpr Rgb ink{8, 4, 12}, white{255, 255, 255};
  switch (shade) {
    case 0: return mix(ink, l.edge, 0.08f);
    case 1: return mix(ink, l.edge, 0.5f);
    case 2: return l.edge;
    case 3: return l.mid;
    case 4: return l.core;
    default: return mix(l.core, white, 0.75f);
  }
}

// How far along the stroke a spot of a crescent lies: 0 = its tail (lower left), 1 = the far end of its head (top).
// u, v = 0..1 across the picture.
inline float AlongCrescent(float u, float v) {
  const float a = std::atan2(v - 0.38f, u - 0.38f);  // clockwise from the right, y down: the tail is at about 2.6
  return std::clamp((2.7f - a) / 4.6f, 0.0f, 1.0f);
}

// How a picture breaks up. `gone` 0 = whole, 1 = nothing left; returns how much of this run is still there.
// Its brush streaks go out one after the other: a line loses its ink first and its bright core last, a wave its torn
// back before its front edge, a crescent runs out from its tail to its head, a rising cut from the ground up.
enum class Break : uint8_t { kCore, kFront, kCurve, kRise };
inline float RunLeft(const FxPicture& p, const FxRun& r, Break how, float gone) {
  if (gone <= 0.0f) return 1.0f;
  const float rnd = Rand01(static_cast<uint32_t>(r.y / 3u) * 389u + static_cast<uint32_t>((r.x + 5u * r.y) / 26u) * 7919u);
  const float u = (static_cast<float>(r.x) + 0.5f * static_cast<float>(r.len)) / static_cast<float>(p.w);
  const float v = (static_cast<float>(r.y) + 0.5f) / static_cast<float>(p.h);
  const float order = how == Break::kCore ? static_cast<float>(r.shade) / (FxArt::kShades - 1) : how == Break::kFront ? u : how == Break::kRise ? 1.0f - v : AlongCrescent(u, v);
  const float left = std::clamp((0.6f * order + 0.4f * rnd + 0.25f - gone * 1.25f) / 0.25f, 0.0f, 1.0f);
  return left * static_cast<float>(r.len) < 0.5f ? 0.0f : left;
}

}  // namespace harmony::sorin
