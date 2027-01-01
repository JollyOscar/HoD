// Card auras: the pictures, without the game (offline test: mod_workspace/tools/tests/card_aura_core_test.cpp).
//
// The reward for owning every enemy card. An aura is drawn pixel by pixel on a small canvas round the character
// (1 canvas pixel = 1 world unit = 1 sprite pixel, his origin at kCX / kFeet), then put over the game's picture.
// "Behind the character" = left out where the character's own pixels are (Shape), since the mod can only draw on
// top. Every aura repeats after kLoop seconds and depends only on the time, so nothing has to be stored.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "card_art.h"

namespace harmony::card_aura {

constexpr int kW = 176, kH = 160, kCX = 88, kFeet = 120;
constexpr double kLoop = 4.0, kTau = 6.283185307179586476925;

struct Rgb {
  double r = 0.0, g = 0.0, b = 0.0;
};
constexpr bool operator==(const Rgb& a, const Rgb& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
using Ramp = std::array<Rgb, 4>;  // dark, main, light, near white

constexpr uint32_t Pack(const Rgb& c) {
  return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
}
constexpr Rgb Unpack(uint32_t c) {
  return {static_cast<double>((c >> 16) & 0xFF), static_cast<double>((c >> 8) & 0xFF), static_cast<double>(c & 0xFF)};
}

// ---- Which picture is on the screen ----------------------------------------------

// The game works ahead of the screen: while picture n is shown it already draws n + 1. The last few pictures are
// kept, and the aura is drawn for the one on the screen, else it would run ahead of a moving player.
constexpr uint32_t kHistory = 8;

// The one that belongs to picture `shown`: the newest that is not newer. Null when there is none.
template <typename T>
const T* AtSwap(const std::array<T, kHistory>& all, uint32_t shown) {
  const T* best = nullptr;
  for (const T& e : all) {
    if (e.swap == 0u || static_cast<int32_t>(e.swap - shown) > 0) continue;
    if (!best || static_cast<int32_t>(e.swap - best->swap) > 0) best = &e;
  }
  return best;
}

// Whether a player last drawn in picture `drawn` is still in the one on the screen. Counted in pictures, not in time:
// a hitch leaves an old picture on the screen with the player in it. Every picture normally has the player, a few
// may be missed.
constexpr uint32_t kMissedPictures = 3;
constexpr bool StillThere(uint32_t drawn, uint32_t shown) { return shown - drawn <= kMissedPictures; }

// Characters who trail an afterimage of their own: Soma, Alucard and Sorin. The Afterimage aura gives it to all others.
constexpr bool OwnAfterimage(uint32_t character) { return character == 1u || character == 2u || character == 12u; }

// How solid the game draws a body: the last byte of the colour it draws it in. It fades out on death.
constexpr float Solidity(uint32_t colour) { return static_cast<float>(colour & 0xFFu) / 255.0f; }

// ---- The auras and their colours -------------------------------------------------

// How the shades follow from a picked colour. The default colour always uses the shades of the approved picture.
enum class Shades : uint8_t { kRamp, kWax, kCloud, kFlat };
struct Pick {
  const char* name;
  Ramp ramp;
  Shades shades = Shades::kRamp;
  constexpr int MainIndex() const { return shades == Shades::kWax ? 2 : 1; }
  constexpr uint32_t Default() const { return Pack(ramp[static_cast<size_t>(MainIndex())]); }
};
constexpr int kMaxPicks = 5;

constexpr Ramp kBlue{{{24, 52, 150}, {58, 120, 235}, {130, 190, 255}, {235, 247, 255}}};
constexpr Ramp kGreen{{{16, 90, 60}, {40, 175, 100}, {130, 235, 150}, {238, 255, 235}}};
constexpr Ramp kGold{{{130, 70, 14}, {224, 150, 32}, {255, 214, 96}, {255, 250, 220}}};
constexpr Ramp kCrimson{{{100, 8, 30}, {205, 24, 50}, {255, 96, 96}, {255, 226, 214}}};
constexpr Ramp kViolet{{{62, 20, 120}, {136, 58, 220}, {196, 140, 255}, {246, 234, 255}}};
constexpr Ramp kIce{{{40, 92, 140}, {96, 176, 220}, {176, 226, 246}, {248, 254, 255}}};
constexpr Ramp kRaven{{{34, 30, 74}, {66, 54, 138}, {134, 112, 232}, {214, 214, 255}}};
constexpr Ramp kPink{{{150, 54, 100}, {228, 104, 154}, {255, 168, 200}, {255, 222, 234}}};
constexpr Ramp kVolt{{{30, 70, 190}, {70, 150, 255}, {150, 215, 255}, {196, 230, 255}}};  // last = core of an arc
constexpr Ramp kWaxRamp{{{110, 84, 50}, {170, 150, 130}, {232, 222, 200}, {250, 244, 226}}};
constexpr Ramp kCloudRamp{{{34, 36, 54}, {58, 62, 88}, {92, 98, 130}, {92, 98, 130}}};
constexpr Ramp kFireRamp{{{176, 30, 12}, {240, 92, 20}, {255, 176, 48}, {255, 244, 190}}};
constexpr Ramp kHoly{{{60, 90, 190}, {112, 164, 250}, {196, 222, 255}, {255, 255, 255}}};
constexpr Ramp kTeal{{{12, 84, 104}, {30, 168, 180}, {120, 232, 226}, {226, 255, 250}}};
constexpr Ramp kPaper{{{104, 80, 50}, {176, 146, 100}, {226, 206, 164}, {255, 248, 226}}};
constexpr Ramp kHeartRed{{{40, 6, 16}, {216, 40, 48}, {255, 116, 104}, {255, 244, 236}}};
constexpr Ramp kSteel{{{34, 74, 120}, {84, 150, 210}, {160, 212, 246}, {240, 252, 255}}};
constexpr Ramp kRedEye{{{120, 0, 12}, {236, 16, 28}, {255, 72, 60}, {255, 214, 200}}};
constexpr Ramp kAbyss{{{44, 14, 84}, {112, 34, 182}, {190, 92, 246}, {252, 220, 255}}};
constexpr Ramp Flat(double r, double g, double b) { return {{{r, g, b}, {r, g, b}, {r, g, b}, {r, g, b}}}; }
constexpr Rgb kDark{12, 10, 20};

// Saved and sent by number: never renumber.
enum class Id : uint8_t {
  kCards = 1, kSun = 2, kWisps = 4, kBats = 5, kMoon = 9, kCandles = 14, kRavens = 15, kChains = 16, kFrost = 17,
  kRunes = 18, kSkulls = 19, kRoses = 20, kRibbon = 21, kGlass = 22, kEyes = 24, kStorm = 25, kClock = 26,
  kMusic = 27, kStars = 28, kHands = 29, kSakura = 30, kSparks = 31, kOutline = 32, kEnergy = 33,
  kAfterimage = 34, kAblaze = 35, kCross = 36, kButterflies = 37, kPages = 38, kHearts = 39, kSwords = 40, kRift = 41,
  kDrums = 42, kGlyph = 43, kShade = 44, kEcho = 45,
};

struct Look {
  Id id;
  const char* name;
  int picks;
  std::array<Pick, kMaxPicks> pick;
};

constexpr Look kLooks[] = {
    {Id::kCards, "Orbiting cards", 3, {{{"Card 1", kBlue}, {"Card 2", kGreen}, {"Card 3", kGold}}}},
    {Id::kSun, "Sun halo", 1, {{{"Light", kGold}}}},
    {Id::kWisps, "Soul wisps", 3, {{{"Wisp 1", kBlue}, {"Wisp 2", kGreen}, {"Wisp 3", kGold}}}},
    {Id::kBats, "Bats and mist", 2, {{{"Bats", kCrimson}, {"Mist", kCrimson}}}},
    {Id::kMoon, "Blood moon", 2, {{{"Moon", kCrimson}, {"Bats", kCrimson}}}},
    {Id::kCandles, "Candlelight", 2, {{{"Flame", kGold}, {"Wax", kWaxRamp, Shades::kWax}}}},
    {Id::kRavens, "Raven feathers", 1, {{{"Feathers", kRaven}}}},
    {Id::kChains, "Ghost chains", 1, {{{"Chains", kBlue}}}},
    {Id::kFrost, "Frost", 1, {{{"Ice", kIce}}}},
    {Id::kRunes, "Blood runes", 1, {{{"Runes", kCrimson}}}},
    {Id::kSkulls, "Lost skulls", 1, {{{"Skulls", kGreen}}}},
    {Id::kRoses, "Rose petals", 2, {{{"Petals", kCrimson}, {"Leaves", Flat(16, 90, 60), Shades::kFlat}}}},
    {Id::kRibbon, "Blood ribbon", 1, {{{"Ribbon", kCrimson}}}},
    {Id::kGlass, "Stained glass", 5,
     {{{"Glass 1", kCrimson}, {"Glass 2", kBlue}, {"Glass 3", kGold}, {"Glass 4", kGreen}, {"Glass 5", kViolet}}}},
    {Id::kEyes, "Watching eyes", 2, {{{"Iris", kCrimson}, {"Eyeball", Flat(255, 226, 214), Shades::kFlat}}}},
    {Id::kStorm, "Storm cloud", 2, {{{"Rain", kBlue}, {"Cloud", kCloudRamp, Shades::kCloud}}}},
    {Id::kClock, "Clockwork", 1, {{{"Metal", kGold}}}},
    {Id::kMusic, "Phantom music", 1, {{{"Notes", kViolet}}}},
    {Id::kStars, "Constellation", 1, {{{"Stars", kBlue}}}},
    {Id::kHands, "Shadow hands", 1, {{{"Hands", kViolet}}}},
    {Id::kSakura, "Sakura blossoms", 2, {{{"Petals", kPink}, {"Centre", Flat(255, 226, 120), Shades::kFlat}}}},
    {Id::kSparks, "Electric sparks", 1, {{{"Sparks", kVolt}}}},
    {Id::kOutline, "Glowing outline", 1, {{{"Glow", kBlue}}}},
    {Id::kEnergy, "Pink energy", 1, {{{"Energy", Flat(255, 34, 112), Shades::kFlat}}}},
    {Id::kAfterimage, "Split soul", 2, {{{"Left", kBlue}, {"Right", kCrimson}}}},
    {Id::kAblaze, "Ablaze", 1, {{{"Fire", kFireRamp}}}},
    {Id::kCross, "Grand cross", 1, {{{"Light", kHoly}}}},
    {Id::kButterflies, "Butterflies", 2, {{{"Butterfly 1", kViolet}, {"Butterfly 2", kTeal}}}},
    {Id::kPages, "Spell pages", 2, {{{"Paper", kPaper}, {"Magic", kViolet}}}},
    {Id::kHearts, "8-bit hearts", 1, {{{"Hearts", kHeartRed}}}},
    {Id::kSwords, "Phantom swords", 1, {{{"Swords", kSteel}}}},
    {Id::kRift, "Chaos rift", 1, {{{"Rift", kAbyss}}}},
    {Id::kDrums, "Thunder drums", 2, {{{"Drums", kGold}, {"Lightning", kVolt}}}},
    {Id::kGlyph, "Great glyph", 2, {{{"Glyph", kTeal}, {"Signs", kGold}}}},
    {Id::kShade, "Crimson gaze", 2, {{{"Glow", kCrimson}, {"Eye", kRedEye}}}},
    {Id::kEcho, "Afterimage", 0, {}},  // the game draws it itself: see card_aura.cpp
};
constexpr int kLookCount = static_cast<int>(std::size(kLooks));

constexpr const Look* FindLook(int id) {
  for (const Look& l : kLooks) {
    if (static_cast<int>(l.id) == id) return &l;
  }
  return nullptr;
}

inline Rgb Mix(const Rgb& a, const Rgb& b, double u) {
  return {a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u};
}
inline Rgb Scale(const Rgb& c, double k) {
  return {std::min(255.0, c.r * k), std::min(255.0, c.g * k), std::min(255.0, c.b * k)};
}

inline Ramp MakeRamp(const Pick& p, uint32_t colour) {
  colour &= 0xFFFFFFu;
  if (colour == p.Default()) return p.ramp;
  const Rgb c = Unpack(colour), white{255, 255, 255};
  switch (p.shades) {
    case Shades::kWax: return {{Scale(c, 0.45), Scale(c, 0.72), c, Mix(c, white, 0.5)}};
    case Shades::kCloud: return {{Scale(c, 0.6), c, Mix(Scale(c, 1.4), white, 0.05), Mix(Scale(c, 1.4), white, 0.05)}};
    case Shades::kFlat: return {{c, c, c, c}};
    case Shades::kRamp: break;
  }
  return {{Scale(c, 0.45), c, Mix(c, white, 0.45), Mix(c, white, 0.88)}};
}

// Rainbow: every colour goes round the colour wheel once in kRainbowSeconds, keeping the distance between them.
// Colours without a hue of their own (white, grey, black) get some, else they would stay as they are.
constexpr double kRainbowSeconds = 8.0;
inline uint32_t Rainbow(uint32_t colour, double seconds) {
  const Rgb c = Unpack(colour);
  const double hi = std::max({c.r, c.g, c.b}) / 255.0, lo = std::min({c.r, c.g, c.b}) / 255.0, d = hi - lo;
  double h = 0.0;
  if (d > 1.0e-6) {
    const double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0;
    if (hi == r) h = (g - b) / d;
    else if (hi == g) h = 2.0 + (b - r) / d;
    else h = 4.0 + (r - g) / d;
  }
  const double s = std::max(hi > 0.0 ? d / hi : 0.0, 0.65), v = std::max(hi, 0.45);
  h = h / 6.0 + seconds / kRainbowSeconds;
  h = (h - std::floor(h)) * 6.0;
  const auto channel = [&](double n) {
    const double k = std::fmod(n + h, 6.0);
    return v - v * s * std::clamp(std::min(k, 4.0 - k), 0.0, 1.0);
  };
  return Pack({channel(5.0) * 255.0, channel(3.0) * 255.0, channel(1.0) * 255.0});
}

using Colours = std::array<uint32_t, kMaxPicks>;
inline Colours DefaultColours(const Look& l) {
  Colours c{};
  for (int i = 0; i < l.picks; ++i) c[static_cast<size_t>(i)] = l.pick[static_cast<size_t>(i)].Default();
  return c;
}

// ---- The character's shape -------------------------------------------------------

struct Shape {
  std::array<uint8_t, kW * kH> body{};  // 1 = a pixel of the character
  std::array<uint8_t, kW * kH> hide{};  // the same and what they hold: nothing "behind" is drawn there
  double height = 44.0;                 // from the origin up to the top of the head
  static constexpr int kTrail = 24;     // pictures, at 60 a second
  struct Eye {
    bool ok = false, left = false;  // known; the character looks to the left
    double x = 0.0, y = 0.0;        // from the origin, y down
    std::array<std::pair<double, double>, kTrail> trail{};  // where it was in the stage, from where it is now, newest first
  } eye;
  uint64_t key = 0;                     // changes with the picture; 0 = don't keep anything worked out from it

  void Clear() {
    body.fill(0);
    hide.fill(0);
  }
  static bool In(int x, int y) { return x >= 0 && x < kW && y >= 0 && y < kH; }
  bool Body(int x, int y) const { return In(x, y) && body[static_cast<size_t>(y * kW + x)] != 0; }
  bool Hidden(int x, int y) const { return In(x, y) && hide[static_cast<size_t>(y * kW + x)] != 0; }
  // x, y from the character's origin, y down
  void Set(int x, int y, bool held) {
    x += kCX;
    y += kFeet;
    if (!In(x, y)) return;
    hide[static_cast<size_t>(y * kW + x)] = 1;
    if (!held) body[static_cast<size_t>(y * kW + x)] = 1;
  }
  // The top of the head: the highest pixel near the middle, so a raised arm or sword does not count.
  double MeasureHeight() const {
    for (int y = 0; y < kFeet; ++y) {
      for (int x = kCX - 5; x <= kCX + 5; ++x) {
        if (body[static_cast<size_t>(y * kW + x)]) return static_cast<double>(kFeet - y);
      }
    }
    return 0.0;
  }
};

// ---- Drawing ---------------------------------------------------------------------

// An opacity that can also mean: this pixel is behind the character.
struct Al {
  double v = 1.0;
  bool behind = false;
  constexpr Al(double value, bool is_behind = false) : v(value), behind(is_behind) {}  // NOLINT: like a number
};
constexpr Al operator*(Al a, Al b) { return {a.v * b.v, a.behind || b.behind}; }
constexpr Al kBehind{1.0, true};

struct Canvas {
  std::vector<float> px = std::vector<float>(static_cast<size_t>(kW * kH * 4), 0.0f);  // colour x alpha, alpha
  const Shape* shape = nullptr;

  void Clear() { std::fill(px.begin(), px.end(), 0.0f); }
  void Put(double x, double y, const Rgb& c, Al al = 1.0) {
    if (!(al.v > 0.0)) return;
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    if (!Shape::In(ix, iy) || (al.behind && shape->Hidden(ix, iy))) return;
    const float a = static_cast<float>(std::min(al.v, 1.0)), k = 1.0f - a;
    float* p = &px[static_cast<size_t>((iy * kW + ix) * 4)];
    p[0] = p[0] * k + static_cast<float>(c.r) * a;
    p[1] = p[1] * k + static_cast<float>(c.g) * a;
    p[2] = p[2] * k + static_cast<float>(c.b) * a;
    p[3] = p[3] * k + a;
  }
};

namespace art {

constexpr double kFps = 20.0;  // steps of the frame-by-frame parts
constexpr int kMid = kFeet - 22;
using std::cos;
using std::floor;
using std::max;
using std::min;
using std::sin;

inline double Rnd(double i, double k = 0.0) {  // 0..1, always the same for the same numbers
  const double v = sin(i * 127.1 + k * 311.7 + 1.3) * 43758.5453;
  return v - floor(v);
}
inline double Frac(double v) { return v - floor(v); }
inline int Int(double v) { return static_cast<int>(v); }
inline double Smooth(double a) {
  a = max(0.0, min(1.0, a));
  return a * a * (3.0 - 2.0 * a);
}
// Things going round the body: dimmer the further back, hidden by it on the back half.
inline Al Vis(double z) {
  const double v = 0.55 + 0.45 * Smooth((z + 0.45) / 0.9);
  return {v, z < 0.0};
}

// Things lying on the ground round the feet, s = sin of the angle: the far half passes behind the legs.
inline Al Ground(double s, double al) { return {al, s < 0.0}; }

struct Key {
  char ch;
  Rgb c;
};
inline void Sprite(Canvas& c, double x, double y, std::initializer_list<const char*> rows, std::initializer_list<Key> pal,
                   Al al, bool flip = false) {
  const int h = static_cast<int>(rows.size()), w = static_cast<int>(std::strlen(*rows.begin()));
  const double x0 = floor(x) - w / 2, y0 = floor(y) - h / 2;
  int yy = 0;
  for (const char* row : rows) {
    for (int xx = 0; xx < w; ++xx) {
      const char ch = row[flip ? w - 1 - xx : xx];
      for (const Key& k : pal) {
        if (k.ch == ch) c.Put(x0 + xx, y0 + yy, k.c, al);
      }
    }
    ++yy;
  }
}
inline void Glow(Canvas& c, double x, double y, int r, const Rgb& col, Al al) {
  for (int yy = -r; yy <= r; ++yy) {
    for (int xx = -r; xx <= r; ++xx) {
      const double d = std::hypot(xx, yy);
      if (d < r) c.Put(x + xx, y + yy, col, al * std::pow(1.0 - d / r, 1.5));
    }
  }
}
inline void Line(Canvas& c, double x0, double y0, double x1, double y1, const Rgb& col, Al al = 1.0) {
  const int n = Int(max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
  for (int i = 0; i <= n; ++i) {
    const double u = static_cast<double>(i) / n;
    c.Put(x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, col, al);
  }
}
struct Seen {  // each pixel of a ring once
  std::vector<int> at;
  bool Fresh(int x, int y) {
    const int k = y * 4096 + x;
    if (std::find(at.begin(), at.end(), k) != at.end()) return false;
    at.push_back(k);
    return true;
  }
};
inline void Ring(Canvas& c, double rx, double ry, double y, const Rgb& col, double al, int n = 100) {
  Seen seen;
  for (int i = 0; i < n; ++i) {
    const double th = kTau * i / n;
    const int px = Int(kCX + rx * cos(th)), py = Int(y + ry * sin(th));
    if (seen.Fresh(px, py)) c.Put(px, py, col, Ground(sin(th), al * (sin(th) >= 0.0 ? 1.0 : 0.55)));
  }
}
struct Orbit {
  double x, y, z;
};
inline Orbit At(double t, double i, double n, double rx, double y, double ry) {
  const double th = kTau * (t / kLoop + i / n);
  return {kCX + rx * cos(th), y + ry * sin(th), sin(th)};
}
// 0..n-1 from the back to the front
template <int N>
std::array<std::pair<double, int>, N> BackToFront(double t) {
  std::array<std::pair<double, int>, N> o;
  for (int i = 0; i < N; ++i) o[static_cast<size_t>(i)] = {At(t, i, N, 0, 0, 1).z, i};
  std::sort(o.begin(), o.end());
  return o;
}
inline void Pool(Canvas& c, double rx, double ry, const Rgb& col, double al, double wob) {  // soft shadow on the floor
  for (int y = -Int(ry) - 3; y < Int(ry) + 4; ++y) {
    for (int x = -Int(rx) - 4; x < Int(rx) + 5; ++x) {
      const double a = x / (rx + 1.5 * sin(wob + y)), b = y / ry, d = std::sqrt(a * a + b * b);
      if (d < 1.0) c.Put(kCX + x, kFeet + 1 + y, col, kBehind * (al * Smooth((1.0 - d) * 2.6)));
    }
  }
}
// Small lights rising from the ground
inline void Motes(Canvas& c, double t, int n, int k, int seed, double spread, double y0, double rise, const Rgb& col,
                  double al = 1.0) {
  for (int i = 0; i < n; ++i) {
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i, seed));
    c.Put(kCX + (Rnd(i, k) - 0.5) * spread, y0 - ph * rise, col, kBehind * (sin(ph * kTau / 2) * al));
  }
}

constexpr const char* kBat[3][6] = {
    {"#.......#", "##.....##", "###.#.###", ".#######.", "...###...", "....#...."},
    {".........", ".........", "##..#..##", "#########", ".#.###.#.", "....#...."},
    {".........", "....#....", "...###...", ".#######.", "###.#.###", "#.......#"}};
constexpr int kFlap[4] = {0, 1, 2, 1};

inline void Cards(Canvas& c, double t, const Ramp* ramps, const bool* own_colour) {
  constexpr int n = 6;
  for (const auto& [z, i] : BackToFront<n>(t)) {
    const double th = kTau * (t / kLoop + static_cast<double>(i) / n);
    const Ramp& R = ramps[i % 3];
    for (int q = 1; q < 15; ++q) {  // sparkling trail
      const double tq = th - q * 0.045, x = kCX + 30 * cos(tq), y = kFeet - 23 + 8 * sin(tq) + 2 * sin(tq * 2);
      const Al v = (sin(tq) > 0.0 ? Al(0.85) : kBehind * 0.4) * (1.0 - q / 15.0);
      c.Put(x, y, R[q < 7 ? 2 : 1], {min(1.0, v.v * 1.3), v.behind});
      if (q < 9) c.Put(x, y + 1, R[1], v);
      if (q < 5) c.Put(x, y - 1, R[1], v * 0.6);
      if (q % 4 == Int(t * kFps / 2) % 4) c.Put(x, y + 2 + q * 0.2, R[3], v * 0.7);
    }
    const double x = kCX + 30 * cos(th), y = kFeet - 23 + 8 * sin(th) + 2 * sin(th * 2);
    const Al al = z >= 0.0 ? Al(1.0) : kBehind * 0.6;
    const auto& frame = cards::kSpin[Int(t * 3 / kLoop * 12 + i * 2) % 12];
    std::array<Rgb, cards::kSpinColours> pal;
    for (int k = 0; k < cards::kSpinColours; ++k) {
      const auto kk = static_cast<size_t>(k);
      pal[kk] = Unpack(cards::kSpinPalette[own_colour[i % 3] ? 0 : i % 3][k]);
      if (!own_colour[i % 3]) continue;
      const double l = min(4.0, (pal[kk].r + pal[kk].g + pal[kk].b) / 765.0 * 4.6);  // the blue card, by its light
      const auto shade = [&](int s) { return s == 0 ? Rgb{20, 10, 20} : R[static_cast<size_t>(s - 1)]; };
      pal[kk] = Mix(shade(Int(l)), shade(min(Int(l) + 1, 4)), l - Int(l));
    }
    for (int yy = 0; yy < cards::kSpinSize; ++yy) {
      for (int xx = 0; xx < cards::kSpinSize; ++xx) {
        const char ch = frame[yy][xx];
        if (ch != '.') c.Put(x - 7 + xx, y - 7 + yy, pal[static_cast<size_t>(ch - 'a')], al);
      }
    }
  }
}

inline void Sun(Canvas& c, double t, double sh, const Ramp& R) {
  const double w = kTau * t / kLoop, pul = 0.85 + 0.15 * sin(w * 3);
  const int g = kFeet - 1;
  Ring(c, 34, 8.5, g, R[1], 0.9 * pul, 260);
  Ring(c, 31, 7.6, g, R[2], 0.95 * pul, 260);
  Ring(c, 17, 4.1, g, R[1], 0.8 * pul, 260);
  for (int i = 0; i < 16; ++i) {  // turning rays between the rings
    const double th = kTau * (i / 16.0 + t / kLoop / 4), l = i % 2 ? 1.0 : 0.72;
    for (int q = 0; q < 12; ++q) {
      const double r = 19 + (10 * l) * q / 11, a = th + 0.05 * q / 11;
      c.Put(kCX + r * cos(a), g + r * 0.245 * sin(a), R[i % 2 ? 2 : 1], Ground(sin(a), (0.95 - 0.05 * q) * pul));
    }
  }
  const double hy = kFeet - sh + 5;  // halo round the head
  for (int i = 0; i < 90; ++i) {
    const double th = kTau * i / 90;
    if (sin(th) < 0.45) c.Put(kCX + 11 * cos(th) + 0.5, hy + 11 * sin(th) + 0.5, R[cos(th - 0.8) > 0 ? 2 : 1], 0.8 * pul);
  }
  for (int i = 0; i < 12; ++i) {
    const double th = kTau * (i / 12.0 - t / kLoop / 6);
    if (sin(th) >= 0.35) continue;
    for (int q = 0; q < (i % 2 ? 5 : 3); ++q) {
      c.Put(kCX + (13 + q) * cos(th) + 0.5, hy + (13 + q) * sin(th) + 0.5, R[q < 2 ? 3 : 2], (1 - 0.17 * q) * pul);
    }
  }
  for (int i = 0; i < 18; ++i) {  // rising light
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i)), th = kTau * (i * 0.382 + 0.1 * Rnd(i, 2));
    const double x = kCX + (20 + 13 * Rnd(i, 3)) * cos(th), y = g + 8 * sin(th) - ph * 46, al = sin(ph * kTau / 2);
    for (int q = 0; q < 4 + Int(4 * Rnd(i, 5)); ++q) c.Put(x, y + q, R[q == 0 ? 3 : 2], Ground(sin(th), al * (1 - q / 8.0) * 0.85));
  }
}

inline void Wisps(Canvas& c, double t, const Ramp* ramps) {
  constexpr int n = 6;
  for (int i = 0; i < n; ++i) {
    const Ramp& R = ramps[i % 3];
    const double base = Frac(t / kLoop + static_cast<double>(i) / n);
    for (int q = 26; q >= 0; --q) {
      const double p = base - q * 0.0075;
      if (p < 0) continue;
      const double th = kTau * (p * 2 + i * 0.29), r = 16 + 12 * sin(p * kTau / 2);
      const double x = kCX + r * cos(th), y = kFeet - 1 - p * 62 + 4 * sin(th);
      const Al v = (sin(th) > 0 ? Al(1.0) : kBehind * 0.75) * min({1.0, p * 8, (1 - p) * 5});
      if (q == 0) {
        for (int yy = -3; yy < 4; ++yy) {
          for (int xx = -3; xx < 4; ++xx) {
            const double d = std::hypot(xx, yy);
            if (d < 3.4) c.Put(x + xx, y + yy, R[d < 1.5 ? 3 : d < 2.4 ? 2 : 1], v * (d < 2.4 ? 1.0 : 0.55));
          }
        }
      } else {
        const double s = 1 - q / 27.0;
        c.Put(x, y, R[q < 13 ? 2 : 1], {min(1.0, v.v * s * 1.4), v.behind});
        if (q < 14) {
          c.Put(x, y + 1, R[1], v * s * 0.8);
          c.Put(x, y - 1, R[1], v * s * 0.5);
        }
      }
    }
  }
  for (int i = 0; i < 70; ++i) {
    const double th = kTau * i / 70;
    c.Put(kCX + 22 * cos(th), kFeet - 1 + 5 * sin(th), ramps[0][1],
          Ground(sin(th), 0.35 + 0.25 * sin(th * 3 + kTau * t / kLoop * 2)));
  }
}

inline void Bats(Canvas& c, double t, const Ramp& R, const Ramp& M) {
  const double w = kTau * t / kLoop;
  for (int y = -20; y < 11; ++y) {  // low mist; the waves are fixed to the first drawings' coordinates
    for (int x = -48; x < 49; ++x) {
      const double mx = x + 56, my = y + 84;
      const double b = y / (y < 0 ? 12 + 4 * sin(mx * 0.16 + w) * cos(mx * 0.07 - w) : 8.5);
      const double d = (x / 42.0) * (x / 42.0) + b * b;
      if (d >= 1) continue;
      const double v = (1 - d) * (0.55 + 0.25 * sin(mx * 0.23 + w * 2 + my * 0.3) + 0.2 * sin(mx * 0.11 - w - my * 0.45));
      c.Put(kCX + x, kFeet + y, M[v > 0.38 ? 1 : 0], kBehind * min(0.68, 1.15 * v));
    }
  }
  for (int i = 0; i < 7; ++i) {
    const double side = i % 2 ? 1 : -1, th = w * side + kTau * i / 7, z = sin(th);
    const double x = kCX + (25 + 7 * sin(w + i * 2)) * cos(th), y = kFeet - 28 + 15 * sin(th + i * 1.7) + 6 * sin(w * 2 + i);
    const Al v = z > 0 ? Al(1.0) : kBehind * 0.65;
    const auto& b = kBat[kFlap[Int(t * kFps / 2 + i) % 4]];
    for (int q = 1; q < 6; ++q) c.Put(x - (q * 2.2) * (-z) * side, y + q * 0.4, R[1], v * (0.5 - 0.09 * q));
    for (int yy = 0; yy < 6; ++yy) {
      for (int xx = 0; xx < 9; ++xx) {
        if (b[yy][xx] != '#') continue;
        const int k = yy == 3 && (xx == 3 || xx == 5) ? 3 : yy == 0 || b[yy - 1][xx] != '#' ? 2 : 1;
        c.Put(x - 4 + xx, y - 3 + yy, R[static_cast<size_t>(k)], v);
      }
    }
  }
}

inline void Moon(Canvas& c, double t, double sh, const Ramp& R, const Ramp& B) {
  const double w = kTau * t / kLoop, my = kFeet - sh - 14 + sin(w), pul = 0.8 + 0.2 * sin(w * 2);
  for (int y = -17; y < 18; ++y) {
    for (int x = -17; x < 18; ++x) {
      const double d = std::hypot(x, y);
      if (d < 9) {
        const double s = (-x * 0.5 - y * 0.6) / 9, n = sin(x * 0.9 + 1) * sin(y * 0.8 + x * 0.3);
        c.Put(kCX + x, my + y, R[s + n * 0.22 > 0.25 ? 2 : s + n * 0.3 > -0.5 ? 1 : 0], 0.97);
      } else if (d < 10) {
        c.Put(kCX + x, my + y, R[2], 0.8 * pul);
      } else if (d < 17) {
        c.Put(kCX + x, my + y, R[1], 0.4 * pul * std::pow(1 - (d - 10) / 7, 1.6));
      }
    }
  }
  for (int i = 0; i < 12; ++i) {
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i));
    const double x = kCX + (i % 2 ? -1 : 1) * (8 + 18 * Rnd(i, 1) * (1 - ph)), y = kFeet - ph * (kFeet - my - 6);
    for (int q = 0; q < 3; ++q) c.Put(x, y + q, B[q == 0 ? 3 : 2], sin(ph * kTau / 2) * (1 - q / 4.0));
  }
  for (int i = 0; i < 3; ++i) {
    const Orbit o = At(t, i, 3, 21, my, 4);
    const double side = std::fabs(o.x - kCX);
    const auto& b = kBat[kFlap[Int(t * kFps / 2 + i) % 4]];
    if (o.z > 0 || side > 14) Sprite(c, o.x, o.y, {b[0], b[1], b[2], b[3], b[4], b[5]}, {{'#', side > 13 ? B[1] : kDark}}, 1.0);
  }
  for (int i = 0; i < 80; ++i) {
    const double th = kTau * i / 80;
    c.Put(kCX + 18 * cos(th), kFeet + 4 * sin(th), R[1], Ground(sin(th), (sin(th) > 0 ? 0.6 : 0.35) * pul));
  }
}

inline void Candles(Canvas& c, double t, const Ramp& R, const Ramp& W) {
  const double w = kTau * t / kLoop;
  for (const auto& [z, i] : BackToFront<6>(t)) {
    const Orbit o = At(t, i, 6, 27, kMid - 3, 8);
    const double x = o.x, y = o.y + 2.5 * sin(w * 2 + i * 2), f = 0.8 + 0.2 * sin(w * (7 + i % 3) + i * 2);
    const Al v = Vis(z);
    Glow(c, x, y - 7, 8, R[1], v * (0.42 * f));
    Sprite(c, x, y, {"wws", "wss", "wws", "wws", "wws", "kkk"}, {{'w', W[2]}, {'s', W[1]}, {'k', W[0]}}, v);
    c.Put(floor(x) - 1, floor(y) - (i % 2 ? 1 : 0), W[3], v);
    const double fx = floor(x), fy = floor(y) - 4;
    const int s = Int(t * kFps / 2 + i * 3) % 3 - 1;
    c.Put(fx, fy, {60, 40, 40}, v);
    const int flame[9][3] = {{0, -1, 3}, {-1, -1, 2}, {1, -1, 2}, {0, -2, 3}, {-1, -2, 1}, {1, -2, 1}, {0, -3, 2}, {s, -4, 2}, {s, -5, 1}};
    for (const auto& p : flame) c.Put(fx + p[0], fy + p[1], R[static_cast<size_t>(p[2])], v * f);
    for (int q = 0; q < 3; ++q) {
      const double ph = Frac(t / kLoop * 3 + Rnd(i, q));
      c.Put(fx + 2 * sin(ph * 6 + i), fy - 6 - ph * 10, {150, 146, 160}, v * (0.35 * (1 - ph)));
    }
  }
}

// One feather: tip at +u, bare quill at -u. roll (-1..1) turns it about its shaft.
inline void Feather(Canvas& c, double x, double y, double ang, double len, double roll, const Ramp& R, Al al) {
  const double cs = cos(ang), sn = sin(ang), flat = 0.5 + 0.5 * std::fabs(roll);
  const int m = Int(len) + 2;
  for (int yy = -m; yy <= m; ++yy) {
    for (int xx = -m; xx <= m; ++xx) {
      const double u = (xx * cs + yy * sn) / len * 2, v = (-xx * sn + yy * cs) - 1.5 * (1 - u * u) * (roll > 0 ? 1 : -1) * 0.8;
      if (u < -1 || u > 1) continue;
      const double s = (u + 0.62) / 1.62;  // 0 = where the vane starts, 1 = tip
      if (s < 0) {
        if (std::fabs(v) < 0.6) c.Put(x + xx, y + yy, R[3], al);
        continue;
      }
      const double wd = len * 0.27 * std::pow(sin(min(1.0, std::pow(s, 0.62)) * kTau / 2 * 0.97), 0.62) * flat;
      const bool lead = v < 0;
      const double w = wd * (lead ? 0.72 : 1.1);
      if (std::fabs(v) > w + 0.35) continue;
      if (!lead && v > w * 0.45 && Int(s * len) == Int(len * 0.45)) continue;  // splits in the trailing edge
      int k = std::fabs(v) < 0.5 && s < 0.8 ? 2 : lead ? 1 : 0;
      if (lead && std::fabs(v) > w - 0.6 && w > 1.2) k = 2;
      c.Put(x + xx, y + yy, R[static_cast<size_t>(k)], al);
    }
  }
}
constexpr const char* kBird[3][12] = {
    {"...1...........", "...111.........", "....1111.......", "....11111......", ".....11111.....", "1....111111.11.",
     "1111111111111X3", "..11111111111..", "......1111.....", "...............", "...............", "..............."},
    {"...............", "...............", "...............", ".1111..........", "..1111111......", "1...1111111.11.",
     "1111111111111X3", "..11111111111..", "......1111.....", "...............", "...............", "..............."},
    {"...............", "...............", "...............", "...............", "...............", "1.........1.11.",
     "1111111111111X3", "..11111111111..", "....1111111....", "...11111.......", "...111.........", "..11..........."}};
inline void Ravens(Canvas& c, double t, double sh, const Ramp& R) {
  const double w = kTau * t / kLoop;
  Pool(c, 31, 5.2, R[0], 0.85, kTau * t / 2);
  struct F {
    double depth, x, y, tilt, len, roll, al, side;
  };
  std::array<F, 9> fs;
  for (int i = 0; i < 9; ++i) {  // feathers rock from side to side as they sink
    const double ph = Frac(t / kLoop + i / 9.0), sd = i % 2 ? 1 : -1, depth = Rnd(i, 2), sw = kTau * (ph * 2 + Rnd(i, 3));
    fs[static_cast<size_t>(i)] = {depth, kCX + sd * (15 + 15 * Frac(i * 0.618)) + 6.5 * sin(sw),
                                  kFeet - 57 + ph * 58 - 2.6 * std::fabs(sin(sw)), 0.95 * cos(sw), 8.5 + 5 * depth,
                                  cos(sw * 0.5 + i), min({1.0, ph * 7, (1 - ph) * 7}), sd};
  }
  std::sort(fs.begin(), fs.end(), [](const F& a, const F& b) { return a.depth < b.depth; });
  for (const F& f : fs) {
    const double ang = f.side > 0 ? f.tilt * 0.75 + 0.25 : kTau / 2 - (-f.tilt * 0.75 + 0.25);
    Feather(c, f.x, f.y, ang, f.len, f.roll, R, kBehind * (f.al * (0.62 + 0.38 * f.depth)));
  }
  // The raven that sheds them
  const double x = kCX + 33 * cos(w), y = kFeet - sh - 15 + 4 * sin(w) + 1.5 * sin(w * 4), z = sin(w);
  const auto& b = kBird[kFlap[Int(t * kFps / 2) % 4]];
  const bool right = -z > 0;
  const double x0 = floor(x) - 7, y0 = floor(y) - 6;
  for (int yy = 0; yy < 12; ++yy) {
    for (int xx = 0; xx < 15; ++xx) {
      const char ch = b[yy][xx];
      if (ch == '.') continue;
      const Rgb q = ch == 'X' ? Rgb{255, 70, 60} : ch == '3' ? Rgb{190, 170, 120} : R[yy == 0 || b[yy - 1][xx] == '.' ? 2 : 1];
      c.Put(x0 + (right ? xx : 14 - xx), y0 + yy, q, z > 0 ? Al(1.0) : kBehind * 0.8);
    }
  }
  for (int i = 0; i < 14; ++i) {  // wisps of shadow and glints
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i, 7));
    c.Put(kCX + (Rnd(i, 8) - 0.5) * 58, kFeet - 2 - ph * 30, R[i % 3 ? 2 : 3], kBehind * (sin(ph * kTau / 2) * 0.8));
  }
}

inline void Chains(Canvas& c, double t, const Ramp& R) {
  constexpr int n = 26;
  for (int back = 1; back >= 0; --back) {
    for (int s = 0; s < 2; ++s) {
      const double cy = s ? kMid + 8 : kMid - 8, tilt = s ? -6 : 7, rx = s ? 25 : 21, d = s ? -1 : 1;
      for (int i = 0; i < n; ++i) {
        const double th = kTau * (static_cast<double>(i) / n + d * t / kLoop * 6 / n), z = sin(th);
        if ((z < 0) != (back != 0)) continue;
        const double x = kCX + rx * cos(th), y = cy + tilt * cos(th) + 5 * z + 1.2 * sin(kTau * t / kLoop * 2 + s);
        const Al v = z >= 0 ? Al(0.95) : kBehind * 0.5;
        if (i % 2) Sprite(c, x, y, {".22.", "2..1", "2..1", ".11."}, {{'1', R[0]}, {'2', R[1]}}, v);
        else Sprite(c, x, y, {"....", "3322", "1111", "...."}, {{'1', R[0]}, {'2', R[1]}, {'3', R[3]}}, v);
      }
    }
  }
  for (int i = 0; i < 16; ++i) {
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i)), th = kTau * Rnd(i, 1);
    c.Put(kCX + 24 * cos(th), kMid + 10 - ph * 30 + 6 * sin(th), R[ph < 0.3 ? 3 : 2], kBehind * (1 - ph));
  }
}

inline void Frost(Canvas& c, double t, const Ramp& R) {
  for (int x = -34; x < 35; ++x) {  // frozen ground
    const double r = Rnd(x + 70);
    const int hgt = max(0, Int((1 - std::abs(x) / 36.0) * 3 + 5 * r * r * r * (std::abs(x) > 8 ? 1 : 0)));
    for (int y = 0; y < hgt; ++y) c.Put(kCX + x, kFeet - y, R[y == hgt - 1 ? 3 : 2], kBehind * 0.85);
    for (int y = 1; y < 4; ++y) {
      if (Rnd(x + 70, y) > 0.25 + 0.15 * y + std::abs(x) / 60.0) c.Put(kCX + x, kFeet + y, R[y < 2 ? 2 : 1], 0.7);
    }
  }
  for (const auto& [z, i] : BackToFront<5>(t)) {
    const Orbit o = At(t, i, 5, 26, kMid - 2, 8);
    const double x = o.x, y = o.y + 3 * sin(kTau * t / kLoop + i * 2.5);
    const Al v = Vis(z);
    Sprite(c, x, y, {"..3..", "..3..", ".32..", ".321.", "3221.", "3221.", ".221.", ".211.", "..1..", "..1.."},
           {{'1', R[z < 0 ? 0 : 1]}, {'2', R[2]}, {'3', R[3]}}, v);
    if ((Int(t * kFps) + i * 16) % 40 < 5) {
      for (int q = -2; q < 3; ++q) {
        c.Put(x + q, y - 3, R[3], v);
        c.Put(x, y - 3 + q, R[3], v);
      }
    }
  }
  for (int i = 0; i < 26; ++i) {  // snow
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i));
    const double x = kCX + (Rnd(i, 1) - 0.5) * 70 + 3 * sin(kTau * (ph * 2 + Rnd(i, 2))), y = kFeet - 58 + ph * 58;
    const Al a = kBehind * sin(ph * kTau / 2);
    c.Put(x, y, R[3], a);
    if (i % 5) continue;
    c.Put(x + 1, y, R[2], a * 0.7);
    c.Put(x - 1, y, R[2], a * 0.7);
    c.Put(x, y + 1, R[2], a * 0.7);
    c.Put(x, y - 1, R[2], a * 0.7);
  }
}

constexpr const char* kRune[8][5] = {
    {"..#..", ".#.#.", "#.#.#", ".#.#.", "..#.."}, {"..#..", "#.#.#", ".###.", "..#..", ".#.#."},
    {"#...#", ".#.#.", "..#..", "..#..", ".###."}, {".###.", "#...#", "#.#.#", "#...#", ".#.#."},
    {"..#..", "..#..", "#####", "..#..", ".#.#."}, {"#.#.#", "#.#.#", ".###.", "..#..", "..#.."},
    {"..##.", ".#...", "#.##.", ".#...", "..##."}, {"#####", "..#..", ".#.#.", "#...#", "..#.."}};
inline void Runes(Canvas& c, double t, const Ramp& R) {
  constexpr int n = 8;
  for (int s = 0; s < 2; ++s) {
    const double y0 = s ? kMid + 9 : kMid - 11, rx = s ? 27 : 22, d = s ? -1 : 1;
    for (int i = 0; i < 90; ++i) {
      const double th = kTau * i / 90, z = sin(th);
      if (i % 3) c.Put(kCX + rx * cos(th), y0 + 5 + 5 * z, R[0], z > 0 ? Al(0.8) : kBehind * 0.4);
    }
    for (int i = 0; i < n; ++i) {
      const double th = kTau * (d * t / kLoop + static_cast<double>(i) / n), z = sin(th);
      const double x = floor(kCX + rx * cos(th)), y = floor(y0 + 5 * z), b = 0.65 + 0.35 * sin(kTau * (t / kLoop * 3 + static_cast<double>(i) / n * 2));
      const Al v = Vis(z) * b;
      const auto& P = kRune[(i + s * 3) % 8];
      const double sq = max(0.35, std::fabs(z));
      for (int pass = 0; pass < 2; ++pass) {
        for (int yy = 0; yy < 5; ++yy) {
          for (int xx = 0; xx < 5; ++xx) {
            if (P[yy][xx] != '#') continue;
            const double px = x + std::nearbyint((xx - 2) * sq), py = y - 2 + yy;
            if (pass) {
              c.Put(px, py, R[b > 0.9 ? 3 : 2], v);
              continue;
            }
            c.Put(px + 1, py, R[1], v * 0.22);
            c.Put(px - 1, py, R[1], v * 0.22);
            c.Put(px, py + 1, R[1], v * 0.22);
            c.Put(px, py - 1, R[1], v * 0.22);
          }
        }
      }
    }
  }
  Motes(c, t, 10, 1, 0, 58, kFeet - 6, 46, R[2]);
}

inline void Skulls(Canvas& c, double t, const Ramp& R) {
  for (const auto& [z, i] : BackToFront<4>(t)) {
    const double th = kTau * (t / kLoop + i / 4.0);
    for (int q = 26; q > 0; --q) {  // smoke behind it
      const double tq = th - q * 0.045, x = kCX + 27 * cos(tq);
      const double y = kMid - 4 + 9 * sin(tq) + 3 * sin(tq * 2 + i) - q * 0.12 + 1.5 * sin(q * 0.6 - kTau * t / kLoop * 5);
      const Al v = Vis(sin(tq)) * (1 - q / 27.0);
      const double r = 2.6 * (1 - q / 30.0);
      for (int yy = -3; yy < 4; ++yy) {
        for (int xx = -3; xx < 4; ++xx) {
          if (xx * xx + yy * yy < r * r) c.Put(x + xx, y + yy, R[q < 10 ? 1 : 0], v * 0.45);
        }
      }
    }
    const double x = kCX + 27 * cos(th), y = kMid - 4 + 9 * z + 3 * sin(th * 2 + i);
    const Al v = Vis(z);
    Glow(c, x, y, 8, R[1], v * 0.4);
    Sprite(c, x, y, {".33332.", "3333332", "3XX3XX2", "3XX3XX2", "3332332", ".32222.", ".3.3.2."},
           {{'3', R[3]}, {'2', R[2]}, {'X', kDark}}, v, -sin(th) < 0);
    c.Put(floor(x) - 2, floor(y), R[1], v);
    c.Put(floor(x) + 1, floor(y), R[1], v);
  }
  for (int i = 0; i < 60; ++i) {
    const double th = kTau * i / 60;
    c.Put(kCX + 20 * cos(th), kFeet + 4 * sin(th), R[0],
          Ground(sin(th), 0.6 + 0.3 * sin(th * 4 + kTau * t / kLoop * 2)));
  }
}

inline void Roses(Canvas& c, double t, const Ramp& R, const Rgb& leaf) {
  for (int i = 0; i < 24; ++i) {
    const double ph = Frac(t / kLoop * (i % 3 == 0 ? 2 : 1) + Rnd(i)), th = kTau * (t / kLoop + Rnd(i, 1)), z = sin(th);
    const double x = kCX + (15 + 16 * Rnd(i, 2) + 6 * ph) * cos(th);
    const double y = kFeet - 58 + ph * 60 + 4 * z + 2 * sin(kTau * (ph * 3 + Rnd(i, 3)));
    const Al v = Vis(z) * min({1.0, ph * 6, (1 - ph) * 5});
    const std::initializer_list<Key> pal = {{'1', R[0]}, {'2', R[1]}, {'3', R[2]}};
    switch (Int(t * kFps / 4 + i) % 4) {
      case 0: Sprite(c, x, y, {"22.", "321", ".1."}, pal, v); break;
      case 1: Sprite(c, x, y, {"321", "..."}, pal, v); break;
      case 2: Sprite(c, x, y, {".22", "321", "11."}, pal, v); break;
      default: Sprite(c, x, y, {"2", "3", "1"}, pal, v); break;
    }
  }
  for (int i = 0; i < 34; ++i) {
    const double x = kCX + (Rnd(i, 5) - 0.5) * 66 * (0.4 + 0.6 * Rnd(i, 7)), y = kFeet + 4 * Rnd(i, 6);
    c.Put(x, y, R[i % 3 == 0 ? 2 : 1], 0.9);
    c.Put(x + 1, y, R[i % 2 ? 0 : 1], 0.9);
  }
  for (int sd = -1; sd < 2; sd += 2) {  // two roses resting at the feet
    Sprite(c, kCX + sd * 21, kFeet - 3, {"..222..", ".23221.", "2212321", "2132121", "1221211", ".11111.", "..g.g.."},
           {{'1', R[0]}, {'2', R[1]}, {'3', R[2]}, {'g', leaf}}, 1.0, sd < 0);
  }
}

inline void Ribbon(Canvas& c, double t, const Ramp& R) {
  const double w = kTau * t / kLoop;
  constexpr int n = 240;
  for (int back = 1; back >= 0; --back) {
    for (int s = 0; s < 2; ++s) {
      for (int i = 0; i < n; ++i) {
        const double u = static_cast<double>(i) / n, th = kTau * (u * 1.35 + s * 0.5 + t / kLoop), z = sin(th);
        if ((z < 0) != (back != 0)) continue;
        const double x = kCX + (19 + 8 * sin(u * kTau / 2) + 2 * sin(w * 2 + u * 9)) * cos(th);
        const double y = kFeet - 3 - u * 34 + 6 * z + 2 * sin(w + u * 7 + s);
        const Al v = Vis(z) * (min({1.0, u * 8, (1 - u) * 5}) * (1 - 0.7 * std::pow(std::fabs(cos(th)), 12)));
        const double wd = 1 + 3.2 * sin(u * kTau / 2) * (0.45 + 0.55 * std::fabs(sin(th * 0.5 + u * 8)));
        for (int q = 0; q < Int(wd) + 1; ++q) {
          c.Put(x, y + q - wd / 2, R[q == 0 ? (z > 0.35 ? 3 : 2) : q < wd * 0.65 ? 1 : 0], v * 0.8);
        }
      }
    }
  }
  for (int i = 0; i < 12; ++i) {
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i)), x = kCX + (Rnd(i, 1) - 0.5) * 54, y = kFeet - 50 + ph * 50;
    const Al a = kBehind * sin(ph * kTau / 2);
    c.Put(x, y, R[2], a);
    c.Put(x, y + 1, R[1], a);
    c.Put(x, y + 2, R[1], a * 0.6);
  }
}

inline void Glass(Canvas& c, double t, const Ramp* ramps) {
  constexpr int n = 10;
  for (int x = -32; x < 33; ++x) {  // coloured light on the floor, like a church window
    for (int y = -6; y < 8; ++y) {
      const double d = std::sqrt((x / 31.0) * (x / 31.0) + ((y - 1) / 5.6) * ((y - 1) / 5.6));
      if (d >= 1) continue;
      const double q = Frac((std::atan2((y - 1) * 6, x) / kTau + 1 + t / kLoop) * 10 / 10) * 10;
      c.Put(kCX + x, kFeet + y, ramps[min(Int(q), 9) % 5][1], kBehind * (0.46 * Smooth((1 - d) * 2.4)));
    }
  }
  for (const auto& [z, i] : BackToFront<n>(t)) {
    const Ramp& R = ramps[i % 5];
    const Orbit o = At(t, i, n, 26 + 3 * (i % 2), kMid - 2 + (i % 2 ? 9 : -9), 6);
    const double x = o.x, y = o.y + 1.5 * sin(kTau * t / kLoop * 2 + i), a = kTau * (t / kLoop * (i % 2 ? 1 : -1) + Rnd(i));
    const Al v = Vis(z);
    double px[3], py[3];
    for (int k = 0; k < 3; ++k) {
      const double b = a + k * kTau / 3 + 0.5 * Rnd(i, k), r = 3.2 + 3 * Rnd(i, k + 4);
      px[k] = cos(b) * r;
      py[k] = sin(b) * r;
    }
    for (int yy = -7; yy < 8; ++yy) {
      for (int xx = -7; xx < 8; ++xx) {
        bool in = true;
        for (int k = 0; k < 3; ++k) {
          const int m = (k + 1) % 3;
          in = in && (px[m] - px[k]) * (yy - py[k]) - (py[m] - py[k]) * (xx - px[k]) >= 0;
        }
        if (in) c.Put(x + xx, y + yy, R[((xx - yy) % 7 + 7) % 7 < 2 ? 2 : 1], v * 0.75);
      }
    }
    for (int k = 0; k < 3; ++k) {
      const int m = (k + 1) % 3;
      Line(c, x + px[k], y + py[k], x + px[m], y + py[m], R[(k + Int(t * kFps / 8) + i) % 3 == 0 ? 3 : 2], v);
    }
  }
}

inline void Eyes(Canvas& c, double t, const Ramp& R, const Rgb& ball) {
  constexpr int P[9][2] = {{-27, -46}, {24, -52}, {-22, -28}, {29, -33}, {-32, -12}, {23, -14}, {-14, -58}, {33, -60}, {-36, -32}};
  const double w = kTau * t / kLoop;
  for (int i = 0; i < 9; ++i) {
    const double x = kCX + P[i][0] + 1.5 * sin(w + i), y = kFeet + P[i][1] + 1.5 * cos(w + i * 2), p = Frac(t / kLoop + Rnd(i));
    double o = min(1.0, max(0.0, sin(p * kTau / 2) * 2.2 - 0.35));
    if (std::fmod(p * kLoop * 2.3, 2.1) < 0.12) o *= 0.1;  // blink
    const double big = i % 2 ? 1 : 0.78, a = 6 * big, b = 3.4 * big * o;
    for (int yy = -7; yy < 8; ++yy) {
      for (int xx = -10; xx < 11; ++xx) {
        const double d = std::hypot(xx / 10.0, yy / 7.0);
        if (d < 1) c.Put(x + xx, y + yy, kDark, kBehind * (0.7 * (1 - d) * min(1.0, o * 3)));
      }
    }
    if (o < 0.08) continue;
    const double lx = 1.6 * (P[i][0] < 0 ? 1 : -1) * (0.6 + 0.4 * sin(w * 2 + i));
    for (int yy = -4; yy < 5; ++yy) {
      for (int xx = -7; xx < 8; ++xx) {
        const double q = xx / (a + 0.6);
        if (std::abs(xx) > a || std::abs(yy) > b * (1 - q * q) + 0.2) continue;
        const double r = std::hypot(xx - lx, yy);
        c.Put(x + xx, y + yy, std::fabs(xx - lx) < 0.8 && r < 2.6 ? kDark : r < 2.7 * big + 0.3 ? R[1] : ball);
      }
    }
    for (int xx = -7; xx < 8; ++xx) {
      if (std::abs(xx) > a + 1) continue;
      const double q = xx / (a + 1.6), h = b * (1 - q * q) + 1;
      c.Put(x + xx, y - h, R[1], 0.9);
      c.Put(x + xx, y + h, R[0], 0.9);
    }
  }
}

inline void Storm(Canvas& c, double t, double sh, const Ramp& R, const Ramp& G) {
  const double w = kTau * t / kLoop, cy = kFeet - sh - 15 + sin(w);
  const int f = Int(t * kFps) % 40;
  const bool flash = (f >= 8 && f <= 11 && f != 10) || f == 11 || f == 30 || f == 31;
  for (int i = 0; i < 26; ++i) {  // rain
    const double ph = Frac(t / kLoop * (5 + i % 3) + Rnd(i)), x = kCX - 20 + 40 * Frac(i * 0.618) - ph * 4;
    const double y = cy + 5 + ph * (kFeet - cy - 5);
    for (int q = 0; q < 4; ++q) c.Put(x + q * 0.3, y - q, R[2], kBehind * (0.65 * (1 - q / 5.0)));
    if (ph > 0.88) {
      c.Put(x - 2, kFeet - 1, R[3], 0.8);
      c.Put(x + 2, kFeet - 1, R[3], 0.8);
    }
  }
  constexpr int B[8][3] = {{-15, 2, 6}, {-7, -2, 8}, {3, -4, 9}, {12, 0, 7}, {18, 3, 5}, {-1, 3, 8}, {9, 4, 6}, {-10, 4, 6}};
  constexpr double L[3][2] = {{1.6, 1.0}, {0.0, 0.92}, {-1.8, 0.72}};
  for (int k = 0; k < 3; ++k) {
    for (int i = 0; i < 8; ++i) {
      const double r = (B[i][2] + 0.7 * sin(w * 2 + i)) * L[k][1];
      for (int yy = -10; yy < 11; ++yy) {
        for (int xx = -10; xx < 11; ++xx) {
          if (xx * xx + yy * yy * 1.7 >= r * r) continue;
          c.Put(kCX + B[i][0] + xx, cy + B[i][1] + L[k][0] + yy - k, flash && k ? R[k == 2 ? 2 : 1] : G[static_cast<size_t>(k)]);
        }
      }
    }
  }
  if (flash) {
    const double s = f < 20 ? 1 : -1;
    double x = kCX + s * 15, y = cy + 8;
    for (int q = 0; y < kFeet; ++q) {
      const double nx = kCX + s * (15 + 6 * (Rnd(q, f) - 0.3)), ny = min<double>(kFeet, y + 7);
      Line(c, x + 1, y, nx + 1, ny, R[1], 0.8);
      Line(c, x, y, nx, ny, R[3]);
      x = nx;
      y = ny;
    }
    for (int q = -5; q < 6; ++q) c.Put(x + q, kFeet, R[2], 1 - std::abs(q) / 7.0);
  }
  for (int j = 0; j < 3; ++j) {
    const double p = Frac(t / kLoop * 4 + j / 3.0), r = 8 + 18 * p;
    Ring(c, r, r * 0.2, kFeet, R[1], 0.55 * (1 - p), 70);
  }
}

inline void Gear(Canvas& c, double x, double y, double r, double a, const Ramp& R, double v, int n) {
  const int m = Int(r) + 3;
  for (int yy = -m; yy <= m; ++yy) {
    for (int xx = -m; xx <= m; ++xx) {
      const double d = std::hypot(xx, yy), th = std::atan2(yy, xx) - a;
      if (d >= r + (cos(th * n) > 0.1 ? 1.9 : 0.0) || d <= r * 0.38) continue;
      if (std::fabs(sin(th * n / 2)) >= 0.3 && d <= r * 0.7) continue;
      c.Put(x + xx, y + yy, R[d > r + 0.6 && yy < 0 ? 3 : xx + yy < 0 ? 2 : d < r ? 1 : 0], v);
    }
  }
}
inline void Clock(Canvas& c, double t, const Ramp& R) {
  Ring(c, 33, 8, kFeet, R[1], 0.95, 240);
  Ring(c, 30, 7, kFeet, R[0], 0.9, 220);
  for (int i = 0; i < 12; ++i) {
    const double th = kTau * i / 12;
    for (int q = 0; q < (i % 3 == 0 ? 4 : 2); ++q) {
      c.Put(kCX + (28 - q) * cos(th), kFeet + (6.6 - q * 0.24) * sin(th), R[i % 3 == 0 ? 3 : 2], Ground(sin(th), 0.95));
    }
  }
  const double hand[2] = {kTau * (Int(t / kLoop * 16) / 16.0), kTau * t / kLoop - 1.2};
  for (int h = 0; h < 2; ++h) {
    for (int q = 6; q < (h ? 17 : 25); ++q) {
      const double x = kCX + q * cos(hand[h]), y = kFeet + q * 0.245 * sin(hand[h]);
      c.Put(x, y, R[h ? 3 : 2], Ground(sin(hand[h]), 0.95));
      c.Put(x, y + 1, R[0], Ground(sin(hand[h]), 0.7));
    }
  }
  constexpr double G[5][5] = {{-25, -36, 6, 1, 8}, {-34, -24, 4, -1.6, 5}, {26, -22, 5.5, -1, 8}, {31, -36, 4, 1.5, 5}, {20, -47, 3.4, -2, 5}};
  for (const auto& g : G) {  // whole teeth per loop, so it repeats cleanly
    Gear(c, kCX + g[0], kFeet + g[1] + 1.5 * sin(kTau * t / kLoop + g[0]), g[2],
         kTau * std::nearbyint(g[3] * 4) / g[4] * t / kLoop, R, 0.95, Int(g[4]));
  }
  Motes(c, t, 8, 1, 0, 60, kFeet, 52, R[3]);
}

inline void Music(Canvas& c, double t, const Ramp& R) {
  const auto path = [&](double u) {
    const double th = kTau * (u * 1.25 + 0.1);
    return Orbit{kCX + (25 + 4 * sin(u * kTau / 2)) * cos(th), kFeet - 10 - u * 34 + 5 * sin(th) + 1.5 * sin(kTau * (t / kLoop + u)), sin(th)};
  };
  for (int i = 0; i < 260; ++i) {  // five-line staff winding round the body, thinner where it turns edge-on
    const double u = i / 260.0;
    const Orbit o = path(u);
    const double v = Vis(o.z).v * min({1.0, u * 6, (1 - u) * 6}) *
                     (1 - 0.8 * std::pow(std::fabs((o.x - kCX) / (25 + 4 * sin(u * kTau / 2))), 9));
    for (int q = 0; q < 5; ++q) c.Put(o.x, o.y + q * 2 - 4, R[q % 4 ? 1 : 2], kBehind * (v * (o.z > 0 ? 0.6 : 0.5)));
  }
  for (int i = 0; i < 8; ++i) {
    const double u = Frac(t / kLoop + i / 8.0);
    const Orbit o = path(u);
    const Al v = Vis(o.z) * min({1.0, u * 8, (1 - u) * 8});
    constexpr int kUp[4] = {-3, 1, -1, 2};
    const double y = o.y + kUp[i % 4] - 1.5 * std::fabs(sin(kTau * t / kLoop * 4 + i));
    const auto note = [&](double dx, double dy, const Rgb& col, Al al) {
      switch (i % 3) {
        case 0: Sprite(c, o.x + dx, y + dy, {"..##", "..#.", "..#.", "..#.", ".##.", "###.", ".#.."}, {{'#', col}}, al); break;
        case 1: Sprite(c, o.x + dx, y + dy, {"..####", "..#..#", "..#..#", "..#..#", ".##.##", "######", ".#..#."}, {{'#', col}}, al); break;
        default: Sprite(c, o.x + dx, y + dy, {"..#..", "..##.", "..#.#", "..#..", ".##..", "###..", ".#..."}, {{'#', col}}, al); break;
      }
    };
    note(1, 0, R[0], v * 0.7);
    note(-1, 0, R[0], v * 0.7);
    note(0, 1, R[0], v * 0.7);
    note(0, -1, R[0], v * 0.7);
    note(0, 0, R[3], v);
  }
  Motes(c, t, 9, 2, 0, 58, kFeet - 10, 48, R[2]);
}

inline void Stars(Canvas& c, double t, const Ramp& R) {
  constexpr int n = 11;
  constexpr int kUp[n] = {-17, 9, -6, 16, -12, 3, -20, 12, -2, -14, 7};
  std::array<Orbit, n> P;
  for (int i = 0; i < n; ++i) {
    P[static_cast<size_t>(i)] = At(t, i, n, 29 - 5 * (i % 2), kFeet - 34, 7);
    P[static_cast<size_t>(i)].y += kUp[i];
  }
  for (int i = 0; i < n; ++i) {
    const Orbit &a = P[static_cast<size_t>(i)], &b = P[static_cast<size_t>((i + 1) % n)];
    const int m = Int(max(std::fabs(b.x - a.x), std::fabs(b.y - a.y))) + 1;
    double k = std::fmod(t / kLoop * n - i, n);
    if (k < 0) k += n;
    for (int q = 0; q < m; ++q) {
      const double u = static_cast<double>(q) / m, v = 0.42 + 0.58 * max(0.0, 1 - std::fabs(k - u) * 1.2);
      c.Put(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, R[v > 0.6 ? 2 : 1], kBehind * (v * (a.z + b.z > 0 ? 1.0 : 0.6)));
    }
  }
  for (int i = 0; i < n; ++i) {
    const Orbit& o = P[static_cast<size_t>(i)];
    const Al v = Vis(o.z);
    const double tw = 0.6 + 0.4 * sin(kTau * (t / kLoop * 3 + Rnd(i)));
    Glow(c, o.x, o.y, 5, R[1], v * (0.5 * tw));
    const int s = i % 3 ? 2 : 3;
    for (int q = -s; q <= s; ++q) {
      const Al a = v * (tw * (1 - std::abs(q) / (s + 1.0)));
      c.Put(o.x + q, o.y, R[2], a);
      c.Put(o.x, o.y + q, R[2], a);
    }
    c.Put(o.x, o.y, R[3], v);
  }
  for (int i = 0; i < 26; ++i) {
    const double a = max(0.0, sin(kTau * (t / kLoop * (1 + i % 2) + Rnd(i))));
    c.Put(kCX + (Rnd(i, 3) - 0.5) * 72, kFeet - 3 - 58 * Rnd(i, 4), R[i % 3 ? 3 : 2], kBehind * (a * 0.8));
  }
}

constexpr const char* kHand[20] = {
    "1..1.....", "1..1..1..", "21.21.1..", "21.21.21.", "21.21.21.", "222222211", "122222221", "122222221", ".1222221.", ".1222211.",
    "..12221..", "..12221..", "..12221..", "..12211..", "..12221..", "..12221..", "..12221..", "..12221..", "..12221..", "..12221.."};
inline void Hands(Canvas& c, double t, const Ramp& R) {
  const double w = kTau * t / kLoop;
  Pool(c, 38, 7, R[0], 0.9, kTau * t / 2);
  Pool(c, 33, 5.2, {14, 8, 26}, 0.95, kTau * t / 2);
  constexpr int H[4][2] = {{-29, 19}, {-17, 27}, {17, 22}, {29, 28}};
  for (int i = 0; i < 4; ++i) {
    const double ph = Frac(t / kLoop + i * 0.37), sway = 2.2 * sin(w * 2 + i * 1.7);
    const int h = Int(H[i][1] * max(0.0, sin(ph * kTau) * 0.45 + 0.55));
    const bool curl = Int(t * kFps / 8 + i) % 3 == 0;
    for (int yy = curl ? 2 : 0; yy < h; ++yy) {
      const char* row = kHand[min(yy, 19)];
      const double shift = sway * std::pow(1 - static_cast<double>(yy) / max(h, 1), 1.3);
      for (int xx = 0; xx < 9; ++xx) {
        const char ch = row[H[i][0] < 0 ? 8 - xx : xx];
        if (ch == '.') continue;
        c.Put(kCX + H[i][0] + xx - 4 + shift, kFeet + 1 - h + yy, R[ch == '1' ? (yy < 9 ? 2 : 1) : 0], 0.95 * (1 - 0.35 * yy / max(h, 8)));
      }
    }
  }
  Motes(c, t, 14, 1, 0, 64, kFeet, 36, R[1]);
}

inline void Blossom(Canvas& c, double x, double y, int k, const Ramp& R, const Rgb& centre, Al al) {
  const std::initializer_list<Key> pal = {{'1', R[1]}, {'2', R[2]}, {'3', R[3]}, {'y', centre}};
  switch (k % 10) {  // one slow tumble
    case 0:
    case 1: Sprite(c, x, y, {"...3.3...", "...323...", "33.222.33", "322212223", "..21y12..", "..22122..", ".322.223.", ".33...33."}, pal, al); break;
    case 2:
    case 9: Sprite(c, x, y, {"...3.3...", "33.323.33", "322212223", "..21y12..", ".3221223.", ".33...33."}, pal, al); break;
    case 3: Sprite(c, x, y, {"...323...", "332222233", ".3221y223", ".332.233."}, pal, al); break;
    case 4:
    case 7: Sprite(c, x, y, {".33...33.", ".3221223.", "..21y12..", "322212223", "33.323.33", "...3.3..."}, pal, al); break;
    case 8: Sprite(c, x, y, {".332.233.", ".3221y223", "332222233", "...323..."}, pal, al); break;
    default: Sprite(c, x, y, {".33...33.", ".322.223.", "..22122..", "..21y12..", "322212223", "33.222.33", "...323...", "...3.3..."}, pal, al); break;
  }
}
inline void Sakura(Canvas& c, double t, const Ramp& R, const Rgb& centre) {
  const double w = kTau * t / kLoop;
  for (int i = 0; i < 46; ++i) {  // petals settled on the floor
    const double a = kTau * Rnd(i, 1), r = std::pow(Rnd(i, 2), 0.6), x = kCX + 34 * r * cos(a), y = kFeet + 0.5 + 4.2 * r * sin(a);
    c.Put(x, y, R[i % 3 ? 2 : 3], kBehind * 0.9);
    c.Put(x + 1, y, R[1], kBehind * 0.9);
  }
  struct Item {
    double z;
    int kind, i;
    double x, y, v;
  };
  std::array<Item, 32> it;
  for (int i = 0; i < 26; ++i) {  // a breeze carries petals round and up, then lets them fall
    const double ph = Frac(t / kLoop + Rnd(i)), a = kTau * (ph * 1.15 + Rnd(i, 4));
    const double r = 17 + 17 * sin(ph * kTau / 2) * (0.5 + 0.5 * Rnd(i, 5)) + 4;
    const double y = kFeet - 6 - 52 * sin(ph * kTau / 2 * 0.86 + 0.12) * (0.45 + 0.55 * Rnd(i, 6)) + 5 * sin(a) + 1.8 * sin(w * 2 + i);
    it[static_cast<size_t>(i)] = {sin(a), 0, i, kCX + r * cos(a), y, min({1.0, ph * 7, (1 - ph) * 6})};
  }
  for (int i = 0; i < 6; ++i) {  // whole blossoms turning slowly round the body
    const double a = kTau * (t / kLoop + i / 6.0), r = 25 + 3 * sin(w + i * 2);
    it[static_cast<size_t>(26 + i)] = {sin(a), 1, i, kCX + r * cos(a), kFeet - (i % 2 ? 38 : 17) + 6 * sin(a) + 2.5 * sin(w * 2 + i * 1.3), 1.0};
  }
  std::sort(it.begin(), it.end(), [](const Item& a, const Item& b) {
    return a.z != b.z ? a.z < b.z : a.kind != b.kind ? a.kind < b.kind : a.i < b.i;
  });
  const std::initializer_list<Key> pal = {{'1', R[1]}, {'2', R[2]}, {'3', R[3]}};
  for (const Item& p : it) {
    const Al v = Vis(p.z) * p.v;
    if (p.kind) {
      Glow(c, p.x, p.y, 8, R[1], v * 0.25);
      Blossom(c, p.x, p.y, Int(t * kFps / 8) + p.i * 3, R, centre, v);
      continue;
    }
    switch (Int(t * kFps / 4 + p.i * 1.7) % 6) {
      case 0: Sprite(c, p.x, p.y, {"..3", ".32", "221", "1.."}, pal, v); break;
      case 1: Sprite(c, p.x, p.y, {".33", "322", "11."}, pal, v); break;
      case 2: Sprite(c, p.x, p.y, {"3..", "223", ".12"}, pal, v); break;
      case 3: Sprite(c, p.x, p.y, {"332", "221"}, pal, v); break;
      case 4: Sprite(c, p.x, p.y, {".3", "32", "21"}, pal, v); break;
      default: Sprite(c, p.x, p.y, {"33.", "122"}, pal, v); break;
    }
  }
  Motes(c, t, 10, 8, 9, 62, kFeet - 4, 52, R[3], 0.8);
}

// Short thin arcs that snap on and off close to the body, 50 steps a second; every other one runs sideways.
inline void Sparks(Canvas& c, double t, double sh, const Ramp& R) {
  constexpr int kPer = 25, kSteps = 200;
  constexpr double kHalo = 0.16, kLen = 3.5;
  const int f = Int(t * 50.0 + 1.0e-6) % kSteps;
  for (int i = 0; i < 3; ++i) {
    const int g = f + Int(Frac(i * 0.618) * kPer), k = (g / kPer) % (kSteps / kPer);
    const int age = g % kPer - Int(Rnd(i, k + 60) * kPer * 0.55), life = 5 + Int(2 * Rnd(i, k + 20));
    if (age < 0 || age >= life) continue;
    const double fade = age < life - 2 ? 1.0 : age < life - 1 ? 0.65 : 0.3;
    if ((i + k) % 2 == 0) {  // bows downwards in front, like a band round the body
      constexpr int n = 6;
      const int s = i * 41 + k * 13 + 3;
      const double al = 0.9 * fade, sd = Rnd(s) > 0.5 ? 1 : -1, y0 = kFeet - 6 - (sh - 9) * Frac(k * 0.618 + i * 0.37);
      const double x0 = kCX - sd * (11 + 3 * Rnd(s, 1)), len = 20 + 7 * Rnd(s, 2), tilt = (Rnd(s, 3) - 0.5) * 7, bow = 2.5 + 2 * Rnd(s, 4);
      double px[n + 1], py[n + 1];
      for (int q = 0; q <= n; ++q) {
        const bool end = q == 0 || q == n;
        const double u = static_cast<double>(q) / n, z = end ? 0.0 : (q % 2 ? 1.7 : -1.7) * (0.5 + 0.8 * Rnd(s + q, 5 + age / 2));
        px[q] = x0 + sd * (len * u + (end ? 0.0 : 1.6 * (Rnd(s + q, 9 + age / 2) - 0.5)));
        py[q] = y0 + tilt * (u - 0.5) + bow * sin(u * kTau / 2) + z;
      }
      const int shown = age < 2 ? max(2, n * (age + 1) / 2) : n;
      for (int q = 0; q < min(shown, n); ++q) {
        if (age == life - 1 && q % 2) continue;
        const int w = Int(max(std::fabs(px[q + 1] - px[q]), std::fabs(py[q + 1] - py[q]))) + 1;
        for (int e = 0; e < w; ++e) {
          const double x = px[q] + (px[q + 1] - px[q]) * e / w, y = py[q] + (py[q + 1] - py[q]) * e / w;
          const double rim = (std::fabs(x - kCX) < 9 ? 0.42 : 0.16) * al;  // so it shows on light clothes
          c.Put(x, y + 1, R[1], rim);
          c.Put(x, y - 1, R[1], rim);
          c.Put(x, y, R[q > 0 && q < n - 1 ? 3 : 2], al);
        }
      }
      continue;
    }
    const int s = i * 37 + k * 11 + 5, m = 4 + Int(2 * Rnd(s));
    const double y0 = kFeet - 4 - (sh - 1) * Frac(k * 0.618 + i * 0.29), sd = 1;  // (i + k) is odd here
    const bool up = (Rnd(s, 3) > 0.4 && y0 > kFeet - sh + 6) || y0 > kFeet - 14;
    double d = (up ? -kTau / 4 : kTau / 4) + sd * (0.6 - 0.4 * Rnd(s, 4)) * (up ? 1 : -1);
    const double bend = -sd * (0.22 + 0.2 * Rnd(s, 6)) * (up ? 1 : -1), al = 0.85 * fade;
    double px = kCX + sd * (5 + 4 * Rnd(s, 2)), py = y0;
    const int shown = age < 2 ? max(1, m * (age + 1) / 2) : m;
    for (int q = 0; q < m; ++q) {
      const double z = (q % 2 ? 0.6 : -0.6) * (0.5 + 0.8 * Rnd(s + q, 5 + age / 2));
      const double nx = px + kLen * cos(d + z), ny = min<double>(kFeet + 1, py + kLen * sin(d + z) * 1.15);
      d += bend;
      if (q < shown && !(age == life - 1 && q % 2)) {
        const int w = Int(max(std::fabs(nx - px), std::fabs(ny - py))) + 1;
        for (int e = 0; e < w; ++e) {
          const double x = px + (nx - px) * e / w, y = py + (ny - py) * e / w;
          c.Put(x + 1, y, R[1], kHalo * al);
          c.Put(x - 1, y, R[1], kHalo * al);
          c.Put(x, y + 1, R[1], kHalo * al);
          c.Put(x, y - 1, R[1], kHalo * al);
          c.Put(x, y, R[q > 0 && q < m - 1 ? 3 : 2], al);
        }
      }
      px = nx;
      py = ny;
    }
  }
}

// ---- The second set: each belongs to a character's own achievement -------------------

// A great cross of light standing behind the back.
inline void HolyCross(Canvas& c, double t, double sh, const Ramp& R) {
  const double w = kTau * t / kLoop, pul = 0.86 + 0.14 * sin(w * 2), my = kFeet - sh * 0.80;
  const int top = Int(my - 32), bottom = kFeet + 1, side = 27;
  for (int y = top - 8; y <= bottom + 4; ++y) {
    for (int x = -side - 8; x <= side + 8; ++x) {
      // distance to either bar; both get wider towards their ends
      const double down = y - my, v_end = down < 0 ? -down / (my - top) : down / (bottom - my), h_end = std::abs(x) / static_cast<double>(side);
      const double vw = 3.2 + 2.6 * std::pow(min(1.0, v_end), 5), hw = 3.2 + 2.6 * std::pow(min(1.0, h_end), 5);
      const double dv = std::hypot(max(0.0, std::abs(x) - vw), max({0.0, static_cast<double>(top - y), static_cast<double>(y - bottom)}));
      const double dh = std::hypot(max(0.0, std::fabs(down) - hw), max(0, std::abs(x) - side));
      const double d = min(dv, dh);
      if (d <= 0) {
        const double in = max(vw - std::abs(x) - (v_end > 1 ? 9 : 0), hw - std::fabs(down) - (h_end > 1 ? 9 : 0));
        const bool gleam = std::fabs(Frac((x + y - top) / 90.0 - t / kLoop * 2) - 0.5) < 0.045;
        c.Put(kCX + x, y, R[in < 1.0 ? 1 : in < 2.3 && !gleam ? 2 : 3], kBehind * (0.94 * pul));
      } else if (d < 8) {
        c.Put(kCX + x, y, R[1], kBehind * (0.42 * pul * std::pow(1 - d / 8, 1.6)));
      }
    }
  }
  for (int i = 0; i < 12; ++i) {  // rays from where the bars meet
    const double a = kTau * (i / 12.0 + 1 / 24.0) + 0.05 * sin(w + i), len = (i % 3 == 1 ? 33 : 25) + 4 * sin(w * 3 + i * 2);
    for (int q = 9; q < Int(len); ++q) c.Put(kCX + q * cos(a), my + q * sin(a), R[q < 17 ? 3 : 2], kBehind * (0.75 * (1 - q / len) * pul + 0.1));
  }
  for (int i = 0; i < 7; ++i) {  // little crosses rising round the body
    const double ph = Frac(t / kLoop + i / 7.0), th = kTau * (ph * 0.8 + i * 0.37), x = kCX + 30 * cos(th), y = kFeet - 4 - ph * 50 + 4 * sin(th);
    Sprite(c, x, y, {"..3..", "..3..", "33333", "..3..", "..2..", "..2.."}, {{'2', R[2]}, {'3', R[3]}}, Vis(sin(th)) * min({1.0, ph * 6, (1 - ph) * 5}));
  }
  Motes(c, t, 12, 1, 3, 60, kFeet - 2, 56, R[3]);
}

constexpr const char* kButterfly[3][9] = {
    {"22..1.1..22", "2442.1.2442", "24332123342", "23332123332", ".222212222.", "..2331332..", ".2343.3432.", ".2332.2332.", "..22...22.."},
    {"...........", ".22.1.1.22.", ".2421.1242.", ".233212332.", "..22212222.", "..2331332..", "..243.342..", "...22.22...", "..........."},
    {"....1.1....", "....2.2....", "...24.42...", "...23132...", "...23132...", "....212....", "...23132...", "...22.22...", "..........."}};
inline void Butterflies(Canvas& c, double t, const Ramp* ramps) {
  const double w = kTau * t / kLoop;
  for (const auto& [z, i] : BackToFront<7>(t)) {
    const Ramp& R = ramps[i % 2];
    const double th = kTau * (t / kLoop + i / 7.0);
    const auto at = [&](double a) {
      return std::pair{kCX + (25 + 5 * sin(a * 2 + i)) * cos(a), kMid - 4.0 + (i % 3 - 1) * 15 + 6 * sin(a) + 4 * sin(a * 3 + i * 2)};
    };
    for (int q = 1; q < 16; ++q) {  // glitter left behind
      const double a = th - q * 0.055;
      const auto [x, y] = at(a);
      if ((q + Int(t * kFps / 2) + i) % 3) continue;
      c.Put(x, y + q * 0.35, R[q < 6 ? 3 : 2], Vis(sin(a)) * (1 - q / 16.0));
    }
    const auto [x, y] = at(th);
    const Al v = Vis(z);
    Glow(c, x, y, 9, R[1], v * (0.34 + 0.06 * sin(w * 3 + i)));
    const auto& f = kButterfly[kFlap[(Int(t * kFps / 2) + i) % 4]];
    Sprite(c, x, y, {f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8]}, {{'1', R[0]}, {'2', R[1]}, {'3', R[2]}, {'4', R[3]}}, {0.8 + 0.2 * Smooth(z + 0.5), v.behind});
  }
  Motes(c, t, 12, 4, 5, 60, kFeet - 2, 50, ramps[0][2], 0.8);
}

// A page from the front or turned away: `turn` = how wide it is seen, `tilt` = one side higher than the other.
inline void Page(Canvas& c, double x, double y, double turn, double tilt, const Ramp& P, const Rgb& ink, Al al) {
  const int half = max(0, Int(std::fabs(turn) * 4.6));
  for (int xx = -half; xx <= half; ++xx) {
    const double dy = tilt * xx + 0.9 * sin(xx * 0.7);
    for (int yy = -6; yy < 6; ++yy) {
      const bool edge = yy == -6 || yy == 5 || xx == -half || xx == half, line = half > 1 && std::abs(xx) < half - 1 && yy > -5 && yy < 4 && yy % 2 == 0;
      c.Put(x + xx, y + yy + dy, line ? ink : P[edge ? 1 : turn > 0 ? 3 : 2], al);
    }
  }
}
inline void Pages(Canvas& c, double t, double sh, const Ramp& P, const Ramp& M) {
  const double w = kTau * t / kLoop;
  for (int i = 0; i < 70; ++i) {  // the circle of light the pages rise from
    const double th = kTau * i / 70;
    c.Put(kCX + 27 * cos(th), kFeet + 5.5 * sin(th), M[i % 7 == 0 ? 3 : 1], Ground(sin(th), 0.55 + 0.3 * sin(th * 4 - w * 2)));
  }
  constexpr int n = 9;
  struct S {
    double z, x, y, turn, tilt, al;
  };
  std::array<S, n> all;
  for (int i = 0; i < n; ++i) {
    const double ph = Frac(t / kLoop + i * (1.0 / n)), th = kTau * (ph * 1.5 + i * 0.13), r = 24 + 7 * sin(ph * kTau / 2);
    all[static_cast<size_t>(i)] = {sin(th), kCX + r * cos(th), kFeet - 5 - ph * 54 + 5 * sin(th), cos(kTau * (ph * 2 + Rnd(i))), 0.35 * sin(kTau * (ph * 2 + Rnd(i, 2))),
                                   min({1.0, ph * 8, (1 - ph) * 6})};
  }
  std::sort(all.begin(), all.end(), [](const S& a, const S& b) { return a.z < b.z; });
  for (const S& p : all) {
    Glow(c, p.x, p.y, 9, M[1], Vis(p.z) * (0.28 * p.al));
    Page(c, p.x, p.y, p.turn, p.tilt, P, M[0], Vis(p.z) * p.al);
  }
  const double by = kFeet - sh - 15 + 1.5 * sin(w);  // the open book over the head
  Glow(c, kCX, by - 1, 17, M[1], kBehind * (0.42 + 0.1 * sin(w * 2)));
  Sprite(c, kCX, by, {"..333333...333333..", ".33LLLL33.33LLLL33.", ".333333323233333333", ".33LLLL33233LLLL33.", ".333333332333333333", ".22222222122222222.", "1222222221222222221",
                      "1111111111111111111", "...11111111111111..."},
         {{'1', M[0]}, {'2', P[1]}, {'3', P[3]}, {'L', M[1]}}, 1.0);
  for (int i = 0; i < 9; ++i) {
    const double ph = Frac(t / kLoop * 2 + Rnd(i));
    c.Put(kCX - 8 + 16 * Rnd(i, 1), by - 5 - ph * 12, M[ph < 0.5 ? 3 : 2], kBehind * (1 - ph));
  }
}

// Hearts as an old console drew them: big pixels, hard steps.
inline void Hearts(Canvas& c, double t, const Ramp& R) {
  constexpr const char* kHeart[6] = {".XX.XX.", "X31X11X", "X11111X", ".X111X.", "..X1X..", "...X..."};
  constexpr int kSteps = 32;  // 8 drawings a second
  const int s = Int(t / kLoop * kSteps + 1.0e-6) % kSteps;
  const double st = s * kLoop / kSteps;
  const auto heart = [&](double x, double y, int size, int beat, Al v) {
    const double x0 = std::floor(x) - 3.5 * size, y0 = std::floor(y) - 3 * size;
    for (int yy = 0; yy < 6; ++yy) {
      for (int xx = 0; xx < 7; ++xx) {
        const char ch = kHeart[yy][xx];
        if (ch == '.') continue;
        for (int q = 0; q < size * size; ++q) {
          c.Put(x0 + xx * size + q % size, y0 + yy * size + q / size, ch == 'X' ? R[0] : ch == '3' ? R[3] : R[beat ? 2 : 1], v);
        }
      }
    }
  };
  for (const auto& [z, i] : BackToFront<8>(st)) {
    const Orbit o = At(st, i, 8, 31, kMid - 1, 9);
    const int beat = (s / 2 + i) % 4 == 0;
    heart(o.x, o.y - (beat ? 2 : 0), i % 2 ? 1 : 2, beat, {z > 0 ? 1.0 : 0.75, z < 0});
  }
  for (int i = 0; i < 6; ++i) {  // small ones float up and blink away
    const int age = (s + Int(i * 5.34)) % kSteps;
    if (age > 24 && age % 2) continue;
    heart(kCX + Int((Rnd(i, 1) - 0.5) * 56) + (age / 3 % 2 ? 1 : -1), kFeet - 20 - age * 1.5, 1, age / 2 % 2, kBehind * (age > 26 ? 0.0 : 0.9));
  }
}

// Spectral swords fanned out behind the back.
inline void Swords(Canvas& c, double t, double sh, const Ramp& R) {
  constexpr int n = 7;
  const double w = kTau * t / kLoop, my = kFeet - sh * 0.5;
  for (int i : {0, 6, 1, 5, 2, 4, 3}) {
    const double a = (i - 3) * 0.47 + 0.03 * sin(w + i), out = 19 + 2.5 * sin(w * 2 + i * 1.1), dx = sin(a), dy = -cos(a);
    const double k = Frac(t / kLoop * 2 - i / static_cast<double>(n)), flash = max(0.0, 1 - k * 4);
    const double len = i == 3 ? 42 : 38;
    for (int yy = -70; yy < 30; ++yy) {
      for (int xx = -66; xx < 67; ++xx) {
        const double along = xx * dx + yy * dy - out, off = -xx * dy + yy * dx, side = std::fabs(off);
        if (along < -1 || along > len + 3 || side > 9) continue;
        int shade = -1;
        if (along < 7) shade = side < 1.1 ? (Int(along) % 2 ? 0 : 1) : along < 1 && side < 2 ? 2 : -1;  // grip and pommel
        else if (along < 9) shade = side < 5.4 ? (along < 8 ? 1 : 3) : -1;  // guard
        else if (along < len) shade = side < 2.1 * min(1.0, (len - along) / 7 + 0.1) ? (side < 0.6 ? 1 : off < 0 ? 3 : 2) : -1;
        if (shade >= 0) {
          c.Put(kCX + xx, my + yy, flash > 0.3 && along > 9 ? R[3] : R[static_cast<size_t>(shade)], kBehind * (0.82 + 0.18 * flash));
        } else if (along > 8 && side < 5) {
          c.Put(kCX + xx, my + yy, R[1], kBehind * ((0.10 + 0.34 * flash) * (1 - side / 5) * min(1.0, (len + 3 - along) / 6)));
        }
      }
    }
  }
  Motes(c, t, 14, 1, 6, 66, kFeet - 4, 50, R[2]);
}

// The thunder god's ring of drums, struck one after the other.
inline void Drums(Canvas& c, double t, double sh, const Ramp& D, const Ramp& V) {
  constexpr int n = 9;
  const double w = kTau * t / kLoop, my = kFeet - sh * 0.62, rad = 37 + 0.6 * sin(w);
  const auto at = [&](double i) {
    const double a = kTau * (0.5 + (i - 1.5) / 12.0);  // from low on the left over the head to low on the right
    return std::pair{kCX + rad * cos(a), my + rad * sin(a)};
  };
  for (int i = 0; i <= 260; ++i) {
    const double a = kTau * (0.5 + (i / 260.0 * (n - 1) - 1.0) / 12.0);
    for (int q = -1; q < 2; ++q) c.Put(kCX + (rad + q) * cos(a), my + (rad + q) * sin(a), D[q > 0 ? 2 : q < 0 ? 0 : 1], kBehind);
  }
  const double beat = t / kLoop * n * 2;  // twice round in a loop
  const int now = Int(beat) % n;
  const double since = Frac(beat);
  for (int i = 0; i < n; ++i) {
    const auto [x, y] = at(i + 0.5);
    const double hit = i == now ? 1 - since : 0.0, r = 6.6 + hit;
    if (hit > 0) Glow(c, x, y, 14, V[1], kBehind * (0.7 * hit));
    for (int yy = -9; yy < 10; ++yy) {
      for (int xx = -9; xx < 10; ++xx) {
        const double d = std::hypot(xx, yy);
        if (d > r) continue;
        const double th = std::atan2(yy, xx);
        const bool comma = d < 4.2 && sin(th * 3 + d * 0.9 + 0.6) > 0.25 && d > 0.9;
        const Rgb face = hit > 0.35 ? V[3] : Rgb{238, 224, 196};
        c.Put(x + xx, y + yy, d > r - 1.1 ? D[0] : d > r - 2.2 ? D[yy < 0 ? 3 : 1] : comma ? (hit > 0.35 ? V[1] : Rgb{150, 30, 34}) : face, kBehind);
      }
    }
  }
  const auto [x0, y0] = at(now + 0.5);
  const auto [x1, y1] = at((now + 1) % n + 0.5);
  if (now + 1 < n && since < 0.75) {  // the bolt jumps on to the next
    double px = x0, py = y0;
    for (int q = 1; q <= 5; ++q) {
      const double u = q / 5.0, nx = x0 + (x1 - x0) * u + (q < 5 ? 7 * (Rnd(now * 5 + q, Int(since * 4)) - 0.5) : 0), ny = y0 + (y1 - y0) * u + (q < 5 ? 7 * (Rnd(now * 5 + q, 3 + Int(since * 4)) - 0.5) : 0);
      Line(c, px + 1, py, nx + 1, ny, V[1], kBehind * 0.8);
      Line(c, px, py, nx, ny, V[3], kBehind);
      px = nx;
      py = ny;
    }
  }
  for (int i = 0; i < 6; ++i) {  // sparks round the struck one
    const double a = kTau * (i / 6.0 + Rnd(now)), r = 9 + 8 * since;
    for (int q = 0; q < 3; ++q) c.Put(x0 + (r + q) * cos(a), y0 + (r + q) * sin(a), V[2], kBehind * (1 - since));
  }
}

// A great glyph standing upright behind the back, its parts turning against each other.
inline void Glyph(Canvas& c, double t, double sh, const Ramp& R, const Ramp& L) {
  const double w = kTau * t / kLoop, my = kFeet - sh * 0.62;
  const auto ring = [&](double r, const Rgb& col, double al) {
    Seen seen;
    for (int i = 0; i < 400; ++i) {
      const int x = Int(std::nearbyint(kCX + r * cos(kTau * i / 400))), y = Int(std::nearbyint(my + r * sin(kTau * i / 400)));
      if (seen.Fresh(x, y)) c.Put(x, y, col, kBehind * al);
    }
  };
  for (int y = -37; y < 38; ++y) {  // soft light in it
    for (int x = -37; x < 38; ++x) {
      const double d = std::hypot(x, y);
      if (d < 37) c.Put(kCX + x, my + y, R[d < 24 ? 0 : 1], kBehind * (0.24 * (1 - d / 48) + 0.06 * sin(w * 2)));
    }
  }
  ring(37, R[1], 0.95);
  ring(36, R[2], 0.95);
  ring(27, R[2], 0.95);
  ring(12, R[2], 0.9);
  for (int k = 0; k < 2; ++k) {  // a star of two triangles
    const double a = w / 3 + (k ? kTau / 2 : 0) - kTau / 4;
    for (int i = 0; i < 3; ++i) {
      const double b = a + i * kTau / 3, e = b + kTau / 3;
      Line(c, kCX + 27 * cos(b), my + 27 * sin(b), kCX + 27 * cos(e), my + 27 * sin(e), R[k ? 1 : 2], kBehind);
    }
  }
  for (int i = 0; i < 4; ++i) {  // and a square turning the other way
    const double b = -w / 4 + i * kTau / 4, e = b + kTau / 4;
    Line(c, kCX + 18 * cos(b), my + 18 * sin(b), kCX + 18 * cos(e), my + 18 * sin(e), R[3], kBehind * 0.85);
  }
  for (int i = 0; i < 12; ++i) {  // signs between the rings
    const double a = kTau * i / 12 - kTau / 4, lit = 0.5 + 0.5 * sin(w * 2 - i * kTau / 6);
    const auto& P = kRune[i % 8];
    for (int yy = 0; yy < 5; ++yy) {
      for (int xx = 0; xx < 5; ++xx) {
        if (P[yy][xx] == '#') c.Put(kCX + 31.5 * cos(a) + xx - 2, my + 31.5 * sin(a) + yy - 2, L[lit > 0.7 ? 3 : 2], kBehind * (0.55 + 0.45 * lit));
      }
    }
  }
  for (int i = 0; i < 3; ++i) {  // lights drawn from it, round the body
    const double th = w + kTau * i / 3;
    for (int q = 18; q >= 0; --q) {
      const double a = th - q * 0.05, x = kCX + 27 * cos(a), y = my + 6 + 9 * sin(a + i);
      const Al v = Vis(sin(a)) * (1 - q / 19.0);
      c.Put(x, y, L[q < 3 ? 3 : q < 9 ? 2 : 1], v);
      if (q < 8) c.Put(x, y + 1, L[q < 2 ? 3 : 1], v * 0.85);
    }
    Glow(c, kCX + 27 * cos(th), my + 6 + 9 * sin(th + i), 6, L[1], Vis(sin(th)) * 0.5);
  }
  Motes(c, t, 10, 2, 8, 60, kFeet - 2, 50, L[2]);
}

// ---- The two that follow the character's outline -----------------------------------

// For every pixel near the character: how far it is from them. `up` and `down` stretch the distance above and below.
inline void Distance(const Shape& s, int reach, double up, double down, std::vector<float>* out) {
  out->assign(static_cast<size_t>(kW * kH), 99.0f);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      if (!s.Body(x, y) || (s.Body(x, y - 1) && s.Body(x, y + 1) && s.Body(x - 1, y) && s.Body(x + 1, y))) continue;
      for (int dy = -reach; dy <= reach; ++dy) {
        for (int dx = -reach; dx <= reach; ++dx) {
          if (!Shape::In(x + dx, y + dy)) continue;
          float& d = (*out)[static_cast<size_t>((y + dy) * kW + x + dx)];
          d = min(d, static_cast<float>(std::hypot(dx, dy * (dy < 0 ? up : down))));
        }
      }
    }
  }
  for (size_t i = 0; i < out->size(); ++i) {
    if (s.body[i]) (*out)[i] = 0.0f;
  }
}

struct Field {
  std::vector<float> d;
  uint64_t key = 0;
};
// Worked out once per picture of the character.
struct Work {
  Field fire, rift, glow;
  std::vector<float> dist, flame;
  uint64_t near_key = 0, flame_key = 0;
};

inline void Outline(Canvas& c, double t, const Ramp& R, Work* work) {
  const Shape& s = *c.shape;
  if (!s.key || work->near_key != s.key || work->dist.empty()) {
    Distance(s, 4, 1.0, 1.0, &work->dist);
    work->near_key = s.key;
  }
  const double pul = 0.5 - 0.5 * cos(kTau * t / 2);  // one slow breath every 2 s
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const double d = work->dist[static_cast<size_t>(y * kW + x)];
      if (d <= 0 || d > 4.3) continue;
      const double al = d <= 1 ? 0.45 + 0.5 * pul : d <= 2 ? 0.16 + 0.34 * pul : d <= 3 ? 0.07 + 0.22 * pul : 0.03 + 0.13 * pul;
      c.Put(x, y, R[d <= 1 ? 2 : 1], kBehind * al);
    }
  }
}

// A flat ragged energy that hugs the character, with low hollow wisps off the top and pieces peeling off the sides.
inline void EnergyRing(Canvas& c, double cx, double cy, double rx, double ry, int s, int seed, double fade, const Rgb& col) {
  const int n = Int(5 * (rx + ry)) + 8;
  for (int i = 0; i < n; ++i) {
    const double u = static_cast<double>(i) / n, th = kTau * u;
    const double k = 1 + 0.22 * sin(th * 3 + seed * 2.1 + s * 0.35) + 0.14 * sin(th * 5 + seed - s * 0.5);
    if (Frac(u * 3 + seed * 0.37) > fade) c.Put(std::nearbyint(cx + rx * k * cos(th)), std::nearbyint(cy + ry * k * sin(th)), col, kBehind);
  }
}
inline void Energy(Canvas& c, double t, const Rgb& col, Work* work) {
  constexpr int kSteps = 60;  // 15 drawings a second
  constexpr double kReach = 3.0, kRough = 0.8, kSide = 3.0, kRise = 0.42;
  const Shape& sh = *c.shape;
  if (!sh.key || work->flame_key != sh.key || work->flame.empty()) {
    Distance(sh, 9, 0.62, 1.25, &work->flame);
    work->flame_key = sh.key;
  }
  const int s = Int(t / kLoop * kSteps + 1.0e-6) % kSteps;
  const double w = kTau * s / kSteps;
  int lo = kW, hi = -1, top = kH, bottom = -1;
  double sum = 0, count = 0;
  std::array<int, kW> tops;
  tops.fill(-1);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      if (sh.Body(x, y)) {
        lo = min(lo, x);
        hi = max(hi, x);
        top = min(top, y);
        bottom = max(bottom, y);
        sum += x;
        ++count;
        if (tops[static_cast<size_t>(x)] < 0) tops[static_cast<size_t>(x)] = y;
      }
      const double reach = work->flame[static_cast<size_t>(y * kW + x)];
      if (reach <= 0 || reach > 9) continue;
      const int X = x - kCX + 56, Y = y - kFeet + 84;  // the waves are fixed to the first drawings' coordinates
      const double n = (sin(X * 0.55 + Y * 0.33 + w * 7) - sin(X * 0.31 - Y * 0.42 - w * 9 + 1.7) + 0.9 * sin(X * 0.93 + Y * 0.61 + w * 13 + 0.6) +
                        0.7 * sin(X * 1.7 - Y * 0.9 - w * 11)) / 3.6;
      const auto q = static_cast<double>((static_cast<int64_t>(X) * 73856093 ^ static_cast<int64_t>(Y) * 19349663 ^ static_cast<int64_t>(s) * 83492791) & 1023);
      if (reach < max(1.1, kReach + kRough * (n * 2.5 + (q / 1023 - 0.5)))) c.Put(x, y, col, kBehind);
    }
  }
  if (hi < 0) return;
  const int mid = Int(sum / count);
  for (int i = 0; i < 4; ++i) {  // hollow wisps off the head and shoulders
    constexpr int kLife = 20;
    const int k = (s + i * 5) / kLife % 3, seed = i * 7 + k * 13;
    const double a = static_cast<double>((s + i * 5) % kLife) / kLife;
    const int x = Int(max<double>(lo + 2, min<double>(hi - 2, mid + (Rnd(seed) - 0.5) * 20)));
    if (x < 0 || x >= kW || tops[static_cast<size_t>(x)] < 0) continue;
    const double y0 = tops[static_cast<size_t>(x)], hh = (5 + 7 * Rnd(seed, 1)) * (0.35 + 0.65 * kRise), rise = a * (9 + 5 * Rnd(seed, 2)) * kRise;
    const double rx = 2.1 + 1.3 * Rnd(seed, 3) - 0.8 * a, ry = hh * (0.55 + 0.45 * sin(min(1.0, a * 1.6) * kTau / 4));
    EnergyRing(c, x + 1.6 * sin(s * 0.5 + i), y0 - (1 + 2 * kRise) - rise - ry * 0.6, rx, ry * 0.75, s, seed, max(0.0, a * 1.6 - 0.8), col);
    if (a <= 0.45) continue;
    for (int q = 0; q < 2; ++q) {
      const double yy = floor(y0 - 8 * (0.4 + 0.6 * kRise) - rise - ry - (3 * q + 6 * (a - 0.45)) * kRise), xx = floor(x + 3 * (Rnd(seed, 5 + q) - 0.5));
      for (int e = 0; e < 1 + q; ++e) c.Put(xx, yy + e, col, kBehind);
    }
  }
  for (int i = 0; i < 6; ++i) {  // little pieces peeling off the sides
    const int life = i % 2 ? 15 : 12, k = (s + i * 4) / life % (kSteps / life), seed = i * 11 + k * 17 + 3, side = i % 2 ? 1 : -1;
    const double a = static_cast<double>((s + i * 4) % life) / life;
    const int row = Int(top + 8 + (bottom - top - 10) * Rnd(seed));
    int edge = -1;
    for (int x = 0; x < kW; ++x) {
      if (sh.Body(x, row) && (edge < 0 || side > 0)) edge = x;
    }
    if (edge < 0) continue;
    const double x = edge + side * (kSide + 6 * a), y = row - Int(7 * a), r = (1.9 + 1.1 * Rnd(seed, 1)) * (1 - 0.35 * a);
    EnergyRing(c, x, y, r, r * 0.85, s, seed, max(0.0, a * 1.5 - 0.6), col);
    if (a < 0.8) c.Put(x + side * (3 + 2 * a), y - 2 - 3 * a, col, kBehind);
  }
}

// ---- Three more that hug the character ----------------------------------------------

inline const std::vector<float>& Near(const Shape& s, Field* f, int reach, double up, double down) {
  if (!s.key || f->key != s.key || f->d.empty()) {
    Distance(s, reach, up, down, &f->d);
    f->key = s.key;
  }
  return f->d;
}

// Pale copies of the character that slip out at both sides and back again.
inline void Afterimage(Canvas& c, double t, const Ramp& A, const Ramp& B) {
  const Shape& s = *c.shape;
  const double w = kTau * t / kLoop;
  for (int k = 3; k >= 1; --k) {
    for (int side = -1; side < 2; side += 2) {
      const Ramp& R = side < 0 ? A : B;
      const double out = 0.5 - 0.5 * cos(w * 2 - k * 0.55 + (side < 0 ? 0.0 : 0.7));
      const int dx = side * Int(std::nearbyint(1 + k * (0.9 + 2.2 * out))), dy = -Int(std::nearbyint(k * 0.7 * sin(w * 2 + k + side)));
      const double al = (0.92 - 0.2 * k) * (0.72 + 0.28 * out);
      for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
          if (!s.Body(x - dx, y - dy)) continue;
          const bool rim = !s.Body(x - dx + side, y - dy) || !s.Body(x - dx, y - dy - 1);
          c.Put(x, y, R[rim ? (k == 1 ? 3 : 2) : k == 3 ? 0 : 1], kBehind * (rim ? al : al * 0.75));
        }
      }
    }
  }
}

// The character burns: tongues of fire run up the body and off the head and shoulders.
inline void Ablaze(Canvas& c, double t, const Ramp& R, Work* work) {
  constexpr int kSteps = 60;  // 15 drawings a second
  const auto& close = Near(*c.shape, &work->fire, 13, 0.42, 1.7);
  const int s = Int(t / kLoop * kSteps + 1.0e-6) % kSteps;
  const double w = kTau * s / kSteps;
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const double d = close[static_cast<size_t>(y * kW + x)];
      if (d <= 0 || d > 8) continue;
      const int X = x - kCX, Y = y - kFeet;
      const double sway = 1.3 * sin(Y * 0.24 + w * 8);
      const double n = 0.55 * sin((X + sway) * 0.95 + 0.5 * sin(Y * 0.13 + w * 4)) + 0.45 * sin((X - sway) * 0.53 + Y * 0.16 + w * 10 + 1.3) + 0.35 * sin(X * 1.9 + Y * 0.38 + w * 15);
      const double reach = 2.7 + 2.1 * n, u = d / max(0.1, reach);
      if (d > max(0.9, reach)) continue;
      c.Put(x, y, R[d < 1.2 && u < 0.5 ? 3 : u < 0.55 ? 2 : u < 0.85 ? 1 : 0], kBehind * 0.96);
    }
  }
  for (int i = 0; i < 12; ++i) {  // sparks straight up
    const double ph = Frac(t / kLoop * (2 + i % 3) + Rnd(i)), x = kCX + (Rnd(i, 1) - 0.5) * 24 + 1.5 * sin(kTau * (ph * 2 + Rnd(i, 2)));
    c.Put(x, kFeet - 12 - ph * 48, R[ph < 0.5 ? 3 : 1], kBehind * min(1.0, (1 - ph) * 2));
  }
}

// A dark tear in the shape of the character, turning round them and drawing light in.
inline void Rift(Canvas& c, double t, double sh, const Ramp& R, Work* work) {
  const auto& close = Near(*c.shape, &work->rift, 9, 1.0, 1.0);
  const double w = kTau * t / kLoop, my = kFeet - sh * 0.5;
  for (int i = 0; i < 18; ++i) {  // sparks are drawn in, faster and faster
    const double ph = Frac(t / kLoop * (1 + i % 2) + Rnd(i)), r = 1 - ph * ph, th = kTau * (Rnd(i, 1) + ph * ph * 0.35);
    for (int q = 0; q < 4; ++q) {
      const double rq = r + q * 0.05 * (1 + ph), a = th - q * 0.06;
      const double y = my + (6 + (sh * 0.5 + 8) * rq) * sin(a);
      if (y < kFeet + 4) c.Put(kCX + (4 + 21 * rq) * cos(a), y, R[q == 0 ? 3 : q < 2 ? 2 : 1], kBehind * (min(1.0, ph * 5) * (1 - q / 5.0)));
    }
  }
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const double d = close[static_cast<size_t>(y * kW + x)];
      if (d <= 0 || d > 9) continue;
      const double X = x - kCX, Y = (y - my) * 0.62, th = std::atan2(Y, X), r = std::hypot(X, Y);
      const double edge = 5.6 + 1.0 * sin(th * 5 + w * 3) + 0.7 * sin(th * 8 - w * 4);
      if (d > edge + 2) continue;
      if (d > edge) {
        c.Put(x, y, R[1], kBehind * (d > edge + 1 ? 0.18 : 0.42));
        continue;
      }
      const double v = sin(th * 3 + r * 0.42 + w * 4);
      c.Put(x, y, d > edge - 1.1 ? R[v > 0.3 ? 3 : 2] : v > 0.75 ? R[2] : v > 0.25 ? R[1] : v > -0.35 ? R[0] : kDark, kBehind * 0.97);
    }
  }
}

// A shadow over the character, deepest at the head and gone at the thighs, with a red glow round it that fades the
// same way, and one red eye whose light stays behind in the air when they move.
inline void Shade(Canvas& c, double t, double sh, const Ramp& G, const Ramp& E, Work* work) {
  const Shape& s = *c.shape;
  const auto& close = Near(s, &work->glow, 6, 1.0, 1.0);
  const double w = kTau * t / kLoop, pul = 0.9 + 0.1 * sin(w * 2);
  const double top = kFeet - sh + 3, end = kFeet - sh * 0.43;
  const auto depth = [&](double y) { return 1 - std::pow(std::clamp((y - top) / (end - top), 0.0, 1.0), 1.7); };
  for (int y = 0; y < kH; ++y) {
    const double deep = depth(y);
    if (deep <= 0) break;
    for (int x = 0; x < kW; ++x) {
      if (s.Body(x, y)) {
        c.Put(x, y, {4, 2, 6}, 0.96 * deep);
        continue;
      }
      const double d = close[static_cast<size_t>(y * kW + x)];
      if (d > 6) continue;
      c.Put(x, y, G[d <= 1 ? 2 : 1], kBehind * (deep * pul * (d <= 1 ? 1.0 : 0.62 * std::pow(1 - (d - 1) / 5.5, 1.5))));
    }
  }
  if (!s.eye.ok) return;
  const double ex = kCX + s.eye.x, ey = kFeet + s.eye.y, face = s.eye.left ? -1 : 1;
  // Where the eye was, oldest first. The light drifts up and back a little, so it also licks when nobody moves.
  constexpr int n = Shape::kTrail;
  const auto& last = s.eye.trail[n - 1];
  const double speed = min(1.0, std::hypot(last.first, last.second) / 14), calm = 0.45 + 0.55 * speed;
  const auto at = [&](int i) {
    const double a = static_cast<double>(i) / (n - 1);
    return std::pair{ex + s.eye.trail[static_cast<size_t>(i)].first - face * 6 * a * calm, ey + s.eye.trail[static_cast<size_t>(i)].second - a * (4.5 + 1.5 * sin(w * 3 - a * 5)) * calm};
  };
  for (int pass = 0; pass < 2; ++pass) {  // its glow, then the light itself
    for (int i = n - 2; i >= 0; --i) {
      const auto [x0, y0] = at(i + 1);
      const auto [x1, y1] = at(i);
      const double a = static_cast<double>(i) / (n - 1), al = std::pow(1 - a, 1.1) * (0.3 + 0.7 * speed);
      const int m = Int(max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
      for (int q = 0; q < m; ++q) {
        const double x = x0 + (x1 - x0) * q / m, y = y0 + (y1 - y0) * q / m;
        const double rim = min({1.0, (x - 2) / 20, (kW - 2 - x) / 20, (y - 2) / 12});  // never cut off at the edge of the canvas
        if (rim <= 0) continue;
        if (pass == 0) {
          c.Put(x, y - 1, E[1], 0.34 * al * rim);
          c.Put(x, y + 1, E[1], 0.34 * al * rim);
          if (a < 0.5) c.Put(x, y + 2, E[0], 0.22 * al * rim);
          continue;
        }
        c.Put(x, y, E[a < 0.22 ? 3 : a < 0.5 ? 2 : 1], al * rim);
        if (a < 0.62) c.Put(x, y + 1, E[a < 0.16 ? 2 : 1], al * rim * min(1.0, (0.62 - a) * 3.5));
        if (a < 0.3) c.Put(x, y - 1, E[1], al * rim * min(1.0, (0.3 - a) * 4));
      }
    }
  }
  Glow(c, ex, ey, 6, E[1], 0.75 * pul);
  for (int q = -1; q < 2; ++q) c.Put(ex + q, ey, E[q == 0 ? 3 : 2], 1.0);
  c.Put(ex, ey + 1, E[2], 1.0);
  c.Put(ex + face, ey - 1, E[1], 0.9);
}

}  // namespace art

// Draws one aura. `seconds` can be any growing time; `colours` = the picks of that aura.
inline void Render(const Look& look, const Colours& colours, double seconds, const Shape& shape, art::Work* work, Canvas* canvas) {
  canvas->Clear();
  canvas->shape = &shape;
  const double t = std::fmod(seconds, kLoop), sh = std::clamp(std::nearbyint(shape.height), 24.0, 72.0);
  std::array<Ramp, kMaxPicks> r;
  bool own[kMaxPicks] = {};
  for (int i = 0; i < look.picks; ++i) {
    const auto k = static_cast<size_t>(i);
    r[k] = MakeRamp(look.pick[k], colours[k]);
    own[k] = (colours[k] & 0xFFFFFFu) != look.pick[k].Default();
  }
  Canvas& c = *canvas;
  switch (look.id) {
    case Id::kCards: return art::Cards(c, t, r.data(), own);
    case Id::kSun: return art::Sun(c, t, sh, r[0]);
    case Id::kWisps: return art::Wisps(c, t, r.data());
    case Id::kBats: return art::Bats(c, t, r[0], r[1]);
    case Id::kMoon: return art::Moon(c, t, sh, r[0], r[1]);
    case Id::kCandles: return art::Candles(c, t, r[0], r[1]);
    case Id::kRavens: return art::Ravens(c, t, sh, r[0]);
    case Id::kChains: return art::Chains(c, t, r[0]);
    case Id::kFrost: return art::Frost(c, t, r[0]);
    case Id::kRunes: return art::Runes(c, t, r[0]);
    case Id::kSkulls: return art::Skulls(c, t, r[0]);
    case Id::kRoses: return art::Roses(c, t, r[0], r[1][1]);
    case Id::kRibbon: return art::Ribbon(c, t, r[0]);
    case Id::kGlass: return art::Glass(c, t, r.data());
    case Id::kEyes: return art::Eyes(c, t, r[0], r[1][1]);
    case Id::kStorm: return art::Storm(c, t, sh, r[0], r[1]);
    case Id::kClock: return art::Clock(c, t, r[0]);
    case Id::kMusic: return art::Music(c, t, r[0]);
    case Id::kStars: return art::Stars(c, t, r[0]);
    case Id::kHands: return art::Hands(c, t, r[0]);
    case Id::kSakura: return art::Sakura(c, t, r[0], r[1][1]);
    case Id::kSparks: return art::Sparks(c, t, sh, r[0]);
    case Id::kOutline: return art::Outline(c, t, r[0], work);
    case Id::kEnergy: return art::Energy(c, t, r[0][1], work);
    case Id::kAfterimage: return art::Afterimage(c, t, r[0], r[1]);
    case Id::kAblaze: return art::Ablaze(c, t, r[0], work);
    case Id::kCross: return art::HolyCross(c, t, sh, r[0]);
    case Id::kButterflies: return art::Butterflies(c, t, r.data());
    case Id::kPages: return art::Pages(c, t, sh, r[0], r[1]);
    case Id::kHearts: return art::Hearts(c, t, r[0]);
    case Id::kSwords: return art::Swords(c, t, sh, r[0]);
    case Id::kRift: return art::Rift(c, t, sh, r[0], work);
    case Id::kShade: return art::Shade(c, t, sh, r[0], r[1], work);
    case Id::kDrums: return art::Drums(c, t, sh, r[0], r[1]);
    case Id::kGlyph: return art::Glyph(c, t, sh, r[0], r[1]);
    case Id::kEcho: return;
  }
}

// The canvas as horizontal strips of one colour: fn(x0, x1, y, r, g, b, a), x and y from the origin. Colours are
// rounded a little, so soft light needs fewer strips.
template <class Fn>
void Strips(const Canvas& c, Fn&& fn) {
  const auto cell = [&](int x, int y) -> uint32_t {
    const float* p = &c.px[static_cast<size_t>((y * kW + x) * 4)];
    const int a = static_cast<int>(p[3] * 31.0f + 0.5f);
    if (a == 0) return 0;
    const auto q = [&](float v) { return static_cast<uint32_t>(std::clamp(v / p[3], 0.0f, 255.0f) / 8.2f); };  // 0..31
    return (static_cast<uint32_t>(a) << 24) | (q(p[0]) << 16) | (q(p[1]) << 8) | q(p[2]);
  };
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW;) {
      const uint32_t v = cell(x, y);
      int end = x + 1;
      while (end < kW && cell(end, y) == v) ++end;
      if (v) {
        const auto out = [](uint32_t q) { return static_cast<int>(q * 255 / 31); };
        fn(x - kCX, end - kCX, y - kFeet, out((v >> 16) & 31), out((v >> 8) & 31), out(v & 31), out(v >> 24));
      }
      x = end;
    }
  }
}

}  // namespace harmony::card_aura
