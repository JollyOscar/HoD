// The moving pictures of Prestige: Death cutting the old orb in two, the light behind the new one, and the four cards with the game's own
// characters. No engine and no screen: pixels in, pixels out (offline test: mod_workspace/tools/tests/prestige_art_core_test.cpp).
//
// The characters are the game's art. They are read from the player's files while the game runs; nothing of them is in this repo. Who has not
// got a DLC sees the card without its characters.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <utility>
#include <vector>

#include "game_art_core.h"

namespace harmony::prestige_art {

using game_art::Picture;

struct Figure {
  Picture picture;
  int x = 0, y = 0;  // of its corner, from the point it stands on
};

enum class Who : uint8_t { kDeath, kBats, kJulius, kLegion, kRichter, kDracula, kCount };
struct Files {
  const char *pictures, *colours;  // below the game's or a DLC's data folder
};
constexpr std::array<Files, static_cast<size_t>(Who::kCount)> kFiles{{
    {"boss/death/p_death.opd", "boss/death/c_death.col"},
    {"player/aru/P_ARU_00.OPD", "player/aru/C_X2BASE.COL"},  // Alucard as a bat
    {"opd/player/julius/p_juli.opd", "opd/player/julius/c_juli.col"},
    {"enemy/DLL_region/p_region.opd", "enemy/DLL_region/c_region.col"},
    {"opd/player/ric/P_0S_RIC.OPD", "opd/player/ric/c_0s_ric.col"},
    {"boss/X1DR00/P_X1DR00.OPD", "boss/X1DR00/C_X1DRA.COL"},
}};
// Some files have their colours from 0 to 31 instead of 63: made alike, for ReadFigure.
inline game_art::Bytes Colours(game_art::Bytes col) {
  constexpr size_t kHead = 32;
  uint8_t most = 0;
  for (size_t i = kHead; i < col.size(); ++i) {
    if (i % 4 != 3) most = std::max(most, col[i]);
  }
  if (most > 31u) return col;
  for (size_t i = kHead; i < col.size(); ++i) {
    if (i % 4 != 3) col[i] = static_cast<uint8_t>(col[i] * 63 / 31);
  }
  return col;
}
using FigureFn = std::function<const Figure&(Who, int picture)>;  // an empty one when it can't be read

constexpr int R(uint32_t rgb) { return static_cast<int>(rgb >> 16 & 255u); }
constexpr int G(uint32_t rgb) { return static_cast<int>(rgb >> 8 & 255u); }
constexpr int B(uint32_t rgb) { return static_cast<int>(rgb & 255u); }

struct Layer {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
  Layer(int wide, int high) : w(wide), h(high), rgba(static_cast<size_t>(wide * high) * 4u) {}
  Layer(int wide, int high, uint32_t rgb) : Layer(wide, high) {
    for (size_t i = 0; i < rgba.size(); i += 4) rgba[i] = static_cast<uint8_t>(R(rgb)), rgba[i + 1] = static_cast<uint8_t>(G(rgb)), rgba[i + 2] = static_cast<uint8_t>(B(rgb)), rgba[i + 3] = 255u;
  }
  void Blend(int x, int y, int r, int g, int b, int a) {
    if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
    uint8_t* p = &rgba[static_cast<size_t>(y * w + x) * 4u];
    const int under = p[3] * (255 - a) / 255, all = a + under;
    const int from[3] = {r, g, b};
    for (int i = 0; i < 3; ++i) p[i] = static_cast<uint8_t>((from[i] * a + p[i] * under + all / 2) / all);
    p[3] = static_cast<uint8_t>(all);
  }
};

constexpr uint32_t kNoColour = 0xFFFFFFFFu;
struct Look {
  bool flip = false;
  int quarter = 0;  // turns to the left, round its middle, which is put at x, y
  float zoom = 1.0f, alpha = 1.0f;
  std::array<float, 3> mul{1.0f, 1.0f, 1.0f};
  uint32_t edge = kNoColour, solid = kNoColour;
};

inline void Put(Layer& to, const Figure& f, float x, float y, const Look& k) {
  if (f.picture.w <= 0 || f.picture.h <= 0) return;
  const bool turned = k.quarter % 2 != 0;
  const int w0 = turned ? f.picture.h : f.picture.w, h0 = turned ? f.picture.w : f.picture.h;
  const int w = std::max(1, static_cast<int>(std::lround(static_cast<float>(w0) * k.zoom))), h = std::max(1, static_cast<int>(std::lround(static_cast<float>(h0) * k.zoom)));
  const int left = static_cast<int>(std::lround(k.quarter != 0 ? x - static_cast<float>(w) / 2.0f : x + static_cast<float>(k.flip ? -(f.x + f.picture.w) : f.x) * k.zoom));
  const int top = static_cast<int>(std::lround(k.quarter != 0 ? y - static_cast<float>(h) / 2.0f : y + static_cast<float>(f.y) * k.zoom));
  const auto pixel = [&](int i, int j) -> const uint8_t* {
    if (i < 0 || j < 0 || i >= w || j >= h) return nullptr;
    int px = std::min(w0 - 1, i * w0 / w), py = std::min(h0 - 1, j * h0 / h);
    if (k.flip) px = w0 - 1 - px;
    switch (k.quarter & 3) {
      case 1: std::swap(px, py), px = f.picture.w - 1 - px; break;
      case 2: px = f.picture.w - 1 - px, py = f.picture.h - 1 - py; break;
      case 3: std::swap(px, py), py = f.picture.h - 1 - py; break;
      default: break;
    }
    const uint8_t* p = &f.picture.rgba[static_cast<size_t>(py * f.picture.w + px) * 4u];
    return p[3] != 0 ? p : nullptr;
  };
  for (int j = -1; j <= h; ++j) {
    if (top + j < 0 || top + j >= to.h) continue;
    for (int i = -1; i <= w; ++i) {
      if (left + i < 0 || left + i >= to.w) continue;
      if (const uint8_t* p = pixel(i, j)) {
        int c[3];
        for (int n = 0; n < 3; ++n) c[n] = std::clamp(static_cast<int>(static_cast<float>(p[n]) * k.mul[static_cast<size_t>(n)]), 0, 255);
        if (k.solid != kNoColour) c[0] = R(k.solid), c[1] = G(k.solid), c[2] = B(k.solid);
        to.Blend(left + i, top + j, c[0], c[1], c[2], static_cast<int>(static_cast<float>(p[3]) * k.alpha));
      } else if (k.edge != kNoColour && (pixel(i - 1, j) || pixel(i + 1, j) || pixel(i, j - 1) || pixel(i, j + 1))) {
        to.Blend(left + i, top + j, R(k.edge), G(k.edge), B(k.edge), static_cast<int>(255.0f * k.alpha));
      }
    }
  }
}

inline float Ease(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// ---- Death ------------------------------------------------------------------------------------------
// 320 x 180, shown at three times that on a 960 x 540 screen. He comes, raises the scythe, flies through the orb, and its halves slide apart.

constexpr int kDeathW = 320, kDeathH = 180, kOrbX = 160, kOrbY = 58, kDeathFrames = 50, kRaise = 16, kCut = 30, kApart = 36;
constexpr double kDeathStep = 0.06;  // seconds a frame

inline int Shake(int i) { return i > kCut + 1 && i < kApart ? (i % 2 ? -1 : 1) : i >= kApart + 9 ? (i - kApart) % 2 : 0; }  // pixels to the side

inline Layer DeathFrame(int i, const FigureFn& figure, const Picture& orb, const Picture& orb_with_glow, uint32_t new_colour) {
  Layer l(kDeathW, kDeathH);
  const auto put_orb = [&](int x) { Put(l, {orb_with_glow, -orb_with_glow.w / 2, -orb_with_glow.h / 2}, static_cast<float>(x), static_cast<float>(kOrbY), {}); };
  // Half of the old orb, above or below the cut
  const auto half = [&](bool upper, float dx, float dy) {
    const int x0 = static_cast<int>(std::lround(static_cast<float>(kOrbX - orb.w / 2) + dx)), y0 = static_cast<int>(std::lround(static_cast<float>(kOrbY - orb.h / 2) + dy));
    for (int y = upper ? 0 : orb.h / 2; y < (upper ? orb.h / 2 : orb.h); ++y) {
      for (int x = 0; x < orb.w; ++x) {
        const uint8_t* p = &orb.rgba[static_cast<size_t>(y * orb.w + x) * 4u];
        l.Blend(x0 + x, y0 + y, p[0], p[1], p[2], p[3]);
      }
    }
  };
  Look death;
  death.mul = {1.45f, 1.35f, 1.6f};
  death.edge = 0x1E0E30;
  if (i < kRaise) {
    death.alpha = Ease(static_cast<float>(i) / 13.0f);
    put_orb(kOrbX);
    Put(l, figure(Who::kDeath, 29 + i / 3 % 4), 238.0f, 64.0f + std::round(2.0f * std::sin(static_cast<float>(i) * 0.35f)), death);
  } else if (i < kCut) {
    const int q = i - kRaise;
    put_orb(kOrbX + (q > 8 ? i % 2 : 0));
    Put(l, figure(Who::kDeath, q < 3 ? 56 : 57 + std::min(4, (q - 3) / 2)), 238.0f + static_cast<float>(q) * 0.9f, static_cast<float>(std::min(80, 64 + q * 2)), death);
  } else if (i < kApart) {
    const int q = i - kCut, x = 250 - q * 66;
    if (q < 2) put_orb(kOrbX);
    else half(true, 0.0f, 0.0f), half(false, 0.0f, 0.0f);
    for (const int ghost : {2, 1}) {
      Look g;
      g.solid = 0x965AFF;
      g.alpha = 0.28f / static_cast<float>(ghost);
      Put(l, figure(Who::kDeath, 62), static_cast<float>(x + ghost * 26), 58.0f, g);
    }
    Put(l, figure(Who::kDeath, 62 + q % 4), static_cast<float>(x), 58.0f, death);
    if (q >= 1) {
      for (int at = std::max(0, x - 60); at < kDeathW; ++at) {
        l.Blend(at, 58, 255, 255, 255, 255);
        if (q < 4) l.Blend(at, 57, 255, 255, 255, 255);
      }
    }
  } else {
    const int q = i - kApart;
    const float u = Ease(static_cast<float>(q) / 13.0f), gap = u * 7.0f;
    if (q > 2) {
      const float wide = 20.0f + u * 90.0f;
      for (const auto& [more, alpha] : {std::pair{5.0f, 70}, std::pair{3.0f, 140}, std::pair{1.0f, 255}}) {
        const float high = gap / 2.0f + more * u * 2.0f;
        const uint32_t c = more == 1.0f ? 0xFFFFFFu : new_colour;
        for (int y = -20; y <= 20; ++y) {
          const float part = high > 0.0f ? 1.0f - std::fabs(static_cast<float>(y)) / high : 0.0f;
          if (part < 0.0f || (part == 0.0f && y != 0)) continue;
          for (int x = -static_cast<int>(wide * part); x <= static_cast<int>(wide * part); ++x) l.Blend(kOrbX + x, kOrbY + y, R(c), G(c), B(c), alpha);
        }
      }
    }
    half(true, gap * 0.9f, -gap);
    half(false, -gap * 0.9f, gap);
  }
  return l;
}

// What is left of the old orb once the new one is there: pieces that fly off for 16 steps of 70 ms, drawn by the caller.
struct Piece {
  int u = 0, v = 0, w = 0, h = 0;  // of the orb's picture
  float x = 0.0f, y = 0.0f;        // on the 320 x 180
};
inline std::vector<Piece> Pieces(float i) {
  std::vector<Piece> out;
  uint32_t seed = 4u;
  const auto random = [&seed](int from, int to) {
    seed = seed * 1664525u + 1013904223u;
    return from + static_cast<int>((seed >> 16) % static_cast<uint32_t>(to - from));
  };
  for (int n = 0; n < 46; ++n) {
    Piece p{random(12, 50), random(4, 58), random(3, 6), random(3, 6), 0.0f, 0.0f};
    const float angle = std::atan2(static_cast<float>(p.v - 32), static_cast<float>(p.u - 32)), speed = 3.0f + 0.055f * static_cast<float>(random(0, 100));
    p.x = static_cast<float>(kOrbX + p.u - 32) + std::cos(angle) * speed * i;
    p.y = static_cast<float>(kOrbY + p.v - 32) + std::sin(angle) * speed * i + 0.16f * i * i;
    out.push_back(p);
  }
  return out;
}

// ---- The light behind ---------------------------------------------------------------------------------
// w x h points for a screen of `wide` x 720 units, the orb's middle at 232 below the top.

class Light {
 public:
  Light(int w, int h, float wide) : w_(w), h_(h), points_(static_cast<size_t>(w * h)), out_(static_cast<size_t>(w * h) * 4u, 255u) {
    uint32_t seed = 1u;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        Point& p = points_[static_cast<size_t>(y * w + x)];
        const float dx = (static_cast<float>(x) + 0.5f) * wide / static_cast<float>(w) - wide * 0.5f, at_y = (static_cast<float>(y) + 0.5f) * 720.0f / static_cast<float>(h), dy = at_y - 232.0f;
        p.r = std::hypot(dx, dy);
        const float a = std::atan2(dy, dx);
        for (size_t i = 0; i < kRays.size(); ++i) p.cos[i] = std::cos(a * kRays[i]), p.sin[i] = std::sin(a * kRays[i]);
        p.room = Bell(p.r / 420.0f), p.near_by = Bell(p.r / 253.0f), p.core = Bell(p.r / 150.0f);
        p.ray = std::exp(-p.r / 250.0f) * std::clamp(p.r / 70.0f, 0.0f, 1.0f);
        p.calm = 1.0f - 0.88f * std::clamp((at_y - 400.0f) / 90.0f, 0.0f, 1.0f);
        seed = seed * 1664525u + 1013904223u;
        p.grain = static_cast<float>(seed >> 16) / 65535.0f * 2.4f - 1.2f;  // or the dark would show bands
      }
    }
  }
  int w() const { return w_; }
  int h() const { return h_; }

  const std::vector<uint8_t>& Death(int i, uint32_t new_colour) {
    std::array<float, 3> c{110.0f, 50.0f, 190.0f};
    float k = 0.5f, lite = 0.0f, rays = 0.0f, turn = 0.0f;
    if (i < kRaise) k = 0.15f + 0.35f * Ease(static_cast<float>(i) / 13.0f);
    else if (i < kCut) c = {130.0f, 55.0f, 220.0f};
    else if (i < kApart) c = {150.0f, 90.0f, 255.0f}, lite = i == kCut + 2 || i == kCut + 3 ? 0.16f * 255.0f : 0.0f;
    else {
      const float u = Ease(static_cast<float>(i - kApart) / 13.0f);
      c = Rgb(new_colour), k = 0.1f + 0.8f * u, rays = u, turn = static_cast<float>(i - kApart) * 0.06f;
    }
    const std::array<float, 2> cs{std::cos(turn), std::cos(turn * 1.4f)}, sn{std::sin(turn), std::sin(-turn * 1.4f)};
    return Fill([&](const Point& p, std::array<float, 3>& to) {
      float light = k * p.near_by;
      if (rays > 0.0f) light += (Pow8(p, 3, cs[0], sn[0]) + 0.6f * Pow8(p, 4, cs[1], sn[1])) * std::exp(-p.r / (160.0f + 266.0f * rays)) * rays;
      for (size_t n = 0; n < 3; ++n) to[n] += c[n] * light + lite;
    });
  }

  // t: 0.40 the burst .. 1 all the words are there, and on
  const std::vector<uint8_t>& Ceremony(float t, uint32_t colour) {
    const std::array<float, 3> c = Rgb(colour);
    const float born = std::clamp((t - 0.38f) / 0.12f, 0.0f, 1.0f), ring = std::clamp((t - 0.40f) / 0.5f, 0.0f, 1.0f), flash = Bell((t - 0.40f) / 0.055f);
    const std::array<float, 3> turn{t * 1.6f, t * -2.0f + 1.1f, t * 1.1f + 2.4f}, much{0.55f, 0.34f, 0.2f};
    std::array<float, 3> cs, sn;
    for (size_t i = 0; i < 3; ++i) cs[i] = std::cos(turn[i]), sn[i] = std::sin(turn[i]);
    return Fill([&](const Point& p, std::array<float, 3>& to) {
      float light = 0.0f;
      for (size_t i = 0; i < 3; ++i) light += Pow8(p, i, cs[i], sn[i]) * much[i];
      light = (light * p.ray * 0.95f * p.calm + p.core * 0.38f) * born;
      if (ring > 0.0f && ring < 1.0f) light += Bell((p.r - 90.0f - 560.0f * ring) / 5.0f) * (1.0f - ring) * 0.8f * p.calm;
      const float white = flash > 0.004f ? 255.0f * flash * Bell(p.r / (120.0f + 700.0f * flash)) : 0.0f;
      for (size_t n = 0; n < 3; ++n) to[n] += c[n] * light + white;
    });
  }

 private:
  static constexpr std::array<float, 5> kRays{8.0f, 12.0f, 20.0f, 9.0f, 13.0f};  // how many: three for the ceremony, two for Death
  struct Point {
    float r = 0.0f, room = 0.0f, near_by = 0.0f, core = 0.0f, ray = 0.0f, calm = 0.0f, grain = 0.0f;
    std::array<float, 5> cos{}, sin{};
  };
  static float Bell(float x) { return std::exp(-x * x); }
  static std::array<float, 3> Rgb(uint32_t c) { return {static_cast<float>(R(c)), static_cast<float>(G(c)), static_cast<float>(B(c))}; }
  static float Pow8(const Point& p, size_t rays, float cs, float sn) {
    float v = std::max(0.0f, p.cos[rays] * cs - p.sin[rays] * sn);
    v *= v, v *= v;
    return v * v;
  }
  template <typename Fn>
  const std::vector<uint8_t>& Fill(Fn&& light) {
    for (size_t i = 0; i < points_.size(); ++i) {
      const Point& p = points_[i];
      std::array<float, 3> c{9.0f + 26.0f * p.room + p.grain, 5.0f + 8.0f * p.room + p.grain, 9.0f + 14.0f * p.room + p.grain};
      light(p, c);
      for (size_t n = 0; n < 3; ++n) out_[i * 4u + n] = static_cast<uint8_t>(std::clamp(c[n], 0.0f, 255.0f));
    }
    return out_;
  }
  int w_, h_;
  std::vector<Point> points_;
  std::vector<uint8_t> out_;
};

// ---- The cards 6, 7, 8 and 10 ---------------------------------------------------------------------------
// 48 frames of 213 x 84, ten a second. The backdrops are ours, 216 x 84.

constexpr int kCardW = 213, kCardH = 84, kCardBackW = 216, kCardFrames = 48;

namespace detail {
struct Run {
  std::initializer_list<int> pictures;
  int each = 1, times = 1;
};
inline std::vector<int> Expand(std::initializer_list<Run> runs, int rest) {
  std::vector<int> out;
  for (const Run& r : runs) {
    for (int t = 0; t < r.times; ++t) {
      for (const int p : r.pictures) out.insert(out.end(), static_cast<size_t>(r.each), p);
    }
  }
  out.resize(static_cast<size_t>(kCardFrames), rest);
  return out;
}
inline void Glow(Layer& l, float x, float y, float r, std::array<float, 3> c, float k) {
  for (int j = 0; j < l.h; ++j) {
    for (int i = 0; i < l.w; ++i) {
      const float dx = static_cast<float>(i) - x, dy = static_cast<float>(j) - y, g = std::round(std::exp(-(dx * dx + dy * dy) / (r * r)) * k * 6.0f) / 6.0f;
      uint8_t* p = &l.rgba[static_cast<size_t>(j * l.w + i) * 4u];
      for (size_t n = 0; n < 3; ++n) p[n] = static_cast<uint8_t>(std::clamp(static_cast<float>(p[n]) + g * c[n], 0.0f, 255.0f));
    }
  }
}
constexpr float kPi = 3.14159265f;
}  // namespace detail

inline void DeathCard(std::vector<Layer>& frames, const FigureFn& figure) {
  using namespace detail;
  static const std::vector<int> pose = Expand({{{29, 30, 31, 32}, 1, 3}, {{67, 68, 69}}, {{70, 71, 72, 73, 74, 75, 72, 73, 74, 75, 72, 73}}, {{69, 68}}, {{87, 88}}, {{56}, 2}, {{57, 58, 59}}, {{60}, 2}, {{61, 62, 63}}, {{64, 65, 66}}, {{56}, 2}, {{29, 30, 31, 32}}}, 29);
  for (int i = 0; i < kCardFrames; ++i) {
    Layer& l = frames[static_cast<size_t>(i)];
    if (i >= 12 && i < 30) Glow(l, 140.0f, 34.0f, 46.0f, {120.0f, 60.0f, 220.0f}, 0.55f * std::sin(static_cast<float>(i - 12) / 18.0f * kPi));
    Look k;
    k.mul = {1.45f, 1.35f, 1.55f}, k.edge = 0x0E061A;
    Put(l, figure(Who::kDeath, pose[static_cast<size_t>(i)]), 140.0f, 48.0f + std::round(2.0f * std::sin(static_cast<float>(i) / kCardFrames * 4.0f * kPi)), k);
    for (int j = 0; j < 7; ++j) {  // his sickles
      const int t = i - 15 - j;
      const float a = static_cast<float>(j) * 2.1f, x = 112.0f + 14.0f * std::cos(a), y = 22.0f + 18.0f * std::sin(a);
      if (t < 0 || t > 22) continue;
      Look s;
      if (t < 5) {
        s.mul = {1.5f, 1.4f, 1.7f};
        Put(l, figure(Who::kDeath, 18 + t), x, y, s);
      } else {
        const auto u = static_cast<float>(t - 5);
        s.mul = {1.0f, 1.0f, 1.25f}, s.edge = 0x462882, s.quarter = (t - 5) % 4 == 0 ? 4 : (t - 5) % 4;
        Put(l, figure(Who::kDeath, 0), x - u * 7.0f - u * u * 0.12f, y + std::sin(u * 0.5f + static_cast<float>(j)) * 7.0f + static_cast<float>(j - 3) * u * 0.6f, s);
      }
    }
  }
}

inline void BatsCard(std::vector<Layer>& frames, const FigureFn& figure) {
  constexpr std::array<int, 8> kWings{0, 2, 3, 4, 5, 6, 7, 8};
  struct Bat {
    float zoom, start, y, swing;
    int way, waves, wing;
  };
  static const std::vector<Bat> bats = [] {
    uint32_t seed = 11u;
    const auto random = [&seed] {
      seed = seed * 1664525u + 1013904223u;
      return static_cast<float>(seed >> 16) / 65536.0f;
    };
    std::vector<Bat> out;
    for (const auto& [zoom, count] : {std::pair{0.34f, 11}, std::pair{0.5f, 8}, std::pair{1.0f, 4}}) {
      for (int j = 0; j < count; ++j) {
        constexpr float kNear[] = {14.0f, 40.0f, 24.0f, 52.0f};
        Bat b{zoom, random(), zoom < 1.0f ? 2.0f + 58.0f * random() : kNear[j], 4.0f + 6.0f * random(), random() < 0.5f ? -1 : 1, random() < 0.5f ? 1 : 2, 0};
        b.wing = static_cast<int>(random() * 8.0f);
        out.push_back(b);
      }
    }
    return out;
  }();
  for (int i = 0; i < kCardFrames; ++i) {
    const float part = static_cast<float>(i) / kCardFrames;
    for (const Bat& b : bats) {
      const float k = std::fmod(b.start + part, 1.0f);
      float x = -55.0f + k * (kCardW + 110.0f);
      if (b.way < 0) x = kCardW - x;
      const float y = b.y + b.swing * std::sin(2.0f * detail::kPi * (static_cast<float>(b.waves) * part + b.start)) + (b.zoom == 1.0f ? 6.0f : 2.0f) * std::sin(6.0f * detail::kPi * part + static_cast<float>(b.wing));
      Look look;
      look.zoom = b.zoom, look.flip = b.way < 0;
      if (b.zoom == 1.0f) look.mul = {0.62f, 0.38f, 0.42f}, look.edge = 0xEC1E1E;
      else look.mul = {0.4f, 0.2f, 0.25f}, look.edge = b.zoom == 0.5f ? 0x960E12 : kNoColour;
      Put(frames[static_cast<size_t>(i)], figure(Who::kBats, kWings[static_cast<size_t>((i + b.wing) % 8)]), x, y + 14.0f * b.zoom, look);
    }
  }
}

inline void LegionCard(std::vector<Layer>& frames, const FigureFn& figure) {
  using namespace detail;
  static const std::vector<int> pose = Expand({{{218, 219, 220, 221, 222}}, {{223, 224, 225, 226, 227, 228, 229, 230}, 1, 2}, {{231}}, {{232, 233, 234, 235, 236, 237, 239, 240}}, {{223, 224, 225, 226, 227, 228, 229, 230}}, {{231}}, {{218, 219, 220, 221, 222}, 1, 2}}, 222);
  constexpr std::array<int, 3> kHits{7, 15, 32};
  // Legion's ball is far bigger than the card: made smaller once, smoothly
  Figure ball;
  if (const Picture& big = figure(Who::kLegion, 125).picture; big.w > 0) {
    Picture& p = ball.picture;
    p.w = static_cast<int>(std::lround(static_cast<float>(big.w) * 0.45f)), p.h = static_cast<int>(std::lround(static_cast<float>(big.h) * 0.45f));
    p.rgba.resize(static_cast<size_t>(p.w * p.h) * 4u);
    for (int y = 0; y < p.h; ++y) {
      for (int x = 0; x < p.w; ++x) {
        const int x0 = x * big.w / p.w, x1 = std::max(x0 + 1, (x + 1) * big.w / p.w), y0 = y * big.h / p.h, y1 = std::max(y0 + 1, (y + 1) * big.h / p.h);
        int sum[3] = {}, seen = 0;
        for (int v = y0; v < y1; ++v) {
          for (int u = x0; u < x1; ++u) {
            const uint8_t* from = &big.rgba[static_cast<size_t>(v * big.w + u) * 4u];
            if (from[3] == 0) continue;
            ++seen;
            for (int n = 0; n < 3; ++n) sum[n] += from[n];
          }
        }
        if (seen * 2 <= (x1 - x0) * (y1 - y0)) continue;
        uint8_t* to = &p.rgba[static_cast<size_t>(y * p.w + x) * 4u];
        for (int n = 0; n < 3; ++n) to[n] = static_cast<uint8_t>(sum[n] / seen);
        to[3] = 255u;
      }
    }
    ball.x = -p.w / 2, ball.y = -p.h / 2;
  }
  for (int i = 0; i < kCardFrames; ++i) {
    Layer& l = frames[static_cast<size_t>(i)];
    const float part = static_cast<float>(i) / kCardFrames;
    const bool hit = std::any_of(kHits.begin(), kHits.end(), [i](int t) { return i - t >= 0 && i - t < 2; });
    Look k;
    k.edge = 0x140208;
    k.mul = hit ? std::array<float, 3>{1.7f, 1.45f, 1.45f} : std::array<float, 3>{1.25f, 1.15f, 1.15f};
    Put(l, ball, 154.0f + std::round(1.5f * std::sin(part * 4.0f * kPi)) + (hit ? 2.0f : 0.0f), 36.0f + std::round(3.0f * std::sin(part * 2.0f * kPi)), k);
    constexpr std::array<std::pair<int, int>, 6> kFalling{{{0, 122}, {9, 190}, {17, 116}, {25, 176}, {33, 126}, {41, 186}}};
    for (size_t j = 0; j < kFalling.size(); ++j) {  // the dead that drop off it
      const int t = (i - kFalling[j].first + kCardFrames) % kCardFrames, x = kFalling[j].second;
      if (t >= 11) continue;
      constexpr std::array<int, 3> kDead{114, 116, 118};
      Look d;
      d.mul = {1.1f, 1.1f, 1.1f}, d.edge = 0x140208;
      const auto s = static_cast<float>(t);
      Put(l, figure(Who::kLegion, kDead[(static_cast<size_t>(t) / 3u + j) % 3u]), static_cast<float>(x) - (x < 150 ? s * 0.9f : -s * 0.6f), 52.0f + s * s * 0.42f, d);
    }
    for (const int t : kHits) {
      if (i - t >= 0 && i - t < 3) Glow(l, 108.0f, 34.0f, static_cast<float>(9 + 4 * (i - t)), {255.0f, 240.0f, 190.0f}, 1.0f - 0.3f * static_cast<float>(i - t));
    }
    Look j;
    j.mul = {1.1f, 1.1f, 1.1f}, j.edge = 0x080E10;
    Put(l, figure(Who::kJulius, pose[static_cast<size_t>(i)]), 78.0f, 80.0f, j);
  }
}

inline void DuelCard(std::vector<Layer>& frames, const FigureFn& figure) {
  using namespace detail;
  static const std::vector<int> dracula = Expand({{{0}, 8}, {{1, 2, 3, 4, 5}}, {{6}, 19}, {{5, 4, 3, 2, 1}}, {{0}, 11}}, 0);
  static const std::vector<int> richter = Expand({{{0, 1, 2, 1}, 2}, {{217, 218, 219, 220, 221}}, {{222, 223, 224, 225, 226, 227, 228, 229, 231, 232}, 1, 2}, {{233, 234, 235, 236, 237, 238}}, {{0, 1, 2, 1}, 2}, {{0}}}, 0);
  constexpr std::array<int, 3> kShots{13, 18, 23};
  const auto middle = [&](Layer& l, int picture, float x, float y) {
    const Figure& f = figure(Who::kDracula, picture);
    Put(l, f, x - static_cast<float>(f.x) - static_cast<float>(f.picture.w) / 2.0f, y - static_cast<float>(f.y) - static_cast<float>(f.picture.h) / 2.0f, {});
  };
  for (int i = 0; i < kCardFrames; ++i) {
    Layer& l = frames[static_cast<size_t>(i)];
    Look k;
    k.mul = {1.15f, 1.15f, 1.15f}, k.edge = 0x06040C;
    Put(l, figure(Who::kDracula, dracula[static_cast<size_t>(i)]), 96.0f, -42.0f, k);
    for (size_t n = 0; n < kShots.size(); ++n) {
      const int t = i - kShots[n];
      const float y = n == 0 ? 26.0f : n == 1 ? 34.0f : 32.0f;
      if (t >= 0 && t < 6) {
        const float x = 124.0f - static_cast<float>(t) * 5.0f;
        Glow(l, x, y, 13.0f, {200.0f, 80.0f, 10.0f}, 0.6f);
        middle(l, 18 + i % 8, x, y);
      } else if (t >= 6 && t < 11) {
        constexpr std::array<int, 5> kBurst{30, 31, 32, 33, 31};
        Glow(l, 94.0f, y, 16.0f, {255.0f, 150.0f, 40.0f}, 0.9f - 0.18f * static_cast<float>(t - 6));
        middle(l, kBurst[static_cast<size_t>(t - 6)], 94.0f, y);
      }
    }
    k.mul = {1.1f, 1.1f, 1.1f}, k.edge = 0x040814;
    Put(l, figure(Who::kRichter, richter[static_cast<size_t>(i)]), 10.0f, -40.0f, k);
  }
}

// Empty for the other cards, whose frames are finished pictures, or when the backdrop is missing.
inline std::vector<Layer> CardFrames(int level, const Picture& back, const FigureFn& figure) {
  if ((level != 6 && level != 7 && level != 8 && level != 10) || back.w != kCardBackW || back.h != kCardH) return {};
  const float dim = level == 7 ? 0.9f : level == 10 ? 0.75f : 0.8f;
  Layer behind(kCardW, kCardH, 0u);
  for (int y = 0; y < kCardH; ++y) {
    for (int x = 0; x < kCardW; ++x) {
      for (int n = 0; n < 3; ++n) behind.rgba[static_cast<size_t>((y * kCardW + x) * 4 + n)] = static_cast<uint8_t>(static_cast<float>(back.rgba[static_cast<size_t>((y * kCardBackW + x + 2) * 4 + n)]) * dim);
    }
  }
  std::vector<Layer> frames(static_cast<size_t>(kCardFrames), behind);
  (level == 6 ? DeathCard : level == 7 ? BatsCard : level == 8 ? LegionCard : DuelCard)(frames, figure);
  return frames;
}

}  // namespace harmony::prestige_art
