// Sorin's dual crush "Shattered Mirror": the pure part (timeline, damage shares, how the picture
// breaks), no engine and no globals. Offline test: tools/tests/sorin_crush_core_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace harmony::sorin_crush::core {

// --- timeline, seconds since the crush began --------------------------------------------------
// The game's other crushes hold their pair for 180 ticks (3 s; two of them 210 and 240, unionset.dat +26). Sorin's
// borrows Aura Blast (record 8, 80 ticks) and gets the usual 180. The pair can't be hurt meanwhile. Everyone else
// sees the same, so for as long as anything hides the picture (and kGrace after it) enemies stand still and no
// player can be hurt. The picture itself only stands still for the last second: the cuts fall on the live game.
inline constexpr int kHoldTicks = 180;
inline constexpr int kCuts = 16;
// Six single cuts, closer and closer; a flurry of nine; one last heavy one.
inline constexpr std::array<float, kCuts> kCutTimes = {0.10f,  0.34f,  0.56f,  0.76f,  0.93f,  1.07f,  1.19f,  1.24f,
                                                       1.285f, 1.33f,  1.375f, 1.42f,  1.465f, 1.51f,  1.555f, 1.74f};
inline constexpr int kFlurry = 6;          // the first cut of it
inline constexpr float kCutDraw = 0.035f;  // a cut crosses the whole screen in this time
inline constexpr float kCapture = 1.60f;   // the game picture is copied
inline constexpr float kFreeze = 1.82f;    // it stands still, cut into pieces
inline constexpr float kBreak = 2.10f;     // and breaks
inline constexpr float kPicture = 2.85f;   // the last shard is gone
inline constexpr float kObjectEnd = 3.00f; // the game object may go

inline constexpr float kGrace = 0.30f;     // nobody is hurt right after it either
inline constexpr float kEnemyClock = 0.02f; // how fast enemies move meanwhile

// Both run on the game's time, like the hits. Nonsense (NaN) shields nobody.
inline constexpr float ShieldLeft(float age) {
  return age >= 0.0f && age < kPicture + kGrace ? kPicture + kGrace - age : 0.0f;
}

inline constexpr float CutAt(int i) { return kCutTimes[static_cast<size_t>(i)]; }

// --- damage -----------------------------------------------------------------------------------
// Shares in the game's own unit (Bloody Cross 130 x 4 hits, Grand Cross 45 x 13, Thor's Hammer
// 50 x 9): one light hit per cut, the heavy one when the glass breaks.
inline constexpr int kBeats = kCuts + 1;
inline constexpr float kCutPower = 15.0f, kBreakPower = 300.0f;
inline constexpr float kRecordPower = 80.0f;  // unionset.dat record 8, what the game worked out
inline constexpr float kBeatLive = 0.10f;     // a hit area stays this long (at least two frames)
inline constexpr float kBeatRehit = 0.6f;     // and hits each enemy once
inline constexpr float kHalfW = 320.0f, kHalfH = 200.0f;  // world units around the pair

inline constexpr float BeatAt(int i) { return i < kCuts ? CutAt(i) + kCutDraw : kBreak; }
inline constexpr float BeatPower(int i) { return i < kCuts ? kCutPower : kBreakPower; }

// The game's rule: power = P + P * INT / 64 + INT / 4 with the pair's average INT.
inline float PowerWith(float p, float stat) { return p + p * stat / 64.0f + stat * 0.25f; }
// `game_power` is what the game got for its record with `avg_int` (Hard's doubling included). The
// crush uses `avg_stat` instead: INT for everybody, but STR for Sorin when that is higher.
inline float HitPower(float game_power, float avg_int, float avg_stat, float beat_power) {
  if (!std::isfinite(game_power) || !std::isfinite(avg_int) || !std::isfinite(avg_stat)) return 1.0f;
  const float i = std::max(0.0f, avg_int);
  const float p = std::max(0.0f, (game_power - i * 0.25f) / (1.0f + i / 64.0f));
  return std::max(1.0f, PowerWith(p * beat_power / kRecordPower, std::max(0.0f, avg_stat)));
}

// --- the glass ---------------------------------------------------------------------------------
struct P {
  float x = 0, y = 0;
};
using Poly = std::vector<P>;

// Screen space here: y 0..1 from the top, x 0..aspect.
struct Line {
  P a, b;  // where it enters and leaves the screen
  float nx = 0, ny = 0, d = 0;
};
struct Shard {
  Poly poly;
  P c;                      // centre
  float vx = 0, vy = 0;     // screen heights per second
  float spin = 0, tip = 0;  // turning in the picture / towards the viewer, radians per second
  float delay = 0;          // after the break
  float slip_x = 0, slip_y = 0;  // how far its piece slid while the picture stands still
  float glint = 0;
};
// A crack that creeps out of a cut and forks once.
struct Crack {
  std::array<P, 5> main;
  std::array<P, 3> fork;  // from main[2]
  float start = 0;
};
inline constexpr int kCracksPerCut = 3;
struct Glass {
  float aspect = 16.0f / 9.0f;
  std::array<Line, kCuts> cuts;
  std::vector<Shard> shards;
  std::array<Crack, kCuts * kCracksPerCut> cracks;
};

class Rng {
 public:
  explicit Rng(uint32_t seed) : s_(seed * 2654435761u ^ 0x9E3779B9u) {}
  float Unit() {
    s_ ^= s_ << 13;
    s_ ^= s_ >> 17;
    s_ ^= s_ << 5;
    return static_cast<float>(s_ >> 8) / 16777216.0f;
  }
  float Range(float a, float b) { return a + (b - a) * Unit(); }

 private:
  uint32_t s_;
};

inline float Area(const Poly& p) {
  float a = 0;
  for (size_t i = 0; i < p.size(); ++i) {
    const P &u = p[i], &v = p[(i + 1) % p.size()];
    a += u.x * v.y - v.x * u.y;
  }
  return std::fabs(a) * 0.5f;
}

inline P Centre(const Poly& p) {
  P c;
  for (const P& q : p) c.x += q.x, c.y += q.y;
  const float n = p.empty() ? 1.0f : static_cast<float>(p.size());
  return {c.x / n, c.y / n};
}

// Splits a convex polygon along nx*x + ny*y = d. Either side may come out empty.
inline void Split(const Poly& p, float nx, float ny, float d, Poly* neg, Poly* pos) {
  neg->clear();
  pos->clear();
  for (size_t i = 0; i < p.size(); ++i) {
    const P &u = p[i], &v = p[(i + 1) % p.size()];
    const float du = u.x * nx + u.y * ny - d, dv = v.x * nx + v.y * ny - d;
    if (du <= 0) neg->push_back(u);
    if (du >= 0) pos->push_back(u);
    if ((du < 0 && dv > 0) || (du > 0 && dv < 0)) {
      const float t = du / (du - dv);
      const P m{u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t};
      neg->push_back(m);
      pos->push_back(m);
    }
  }
  if (neg->size() < 3) neg->clear();
  if (pos->size() < 3) pos->clear();
}

inline Line MakeLine(P through, float angle, float aspect) {
  Line l;
  const float dx = std::cos(angle), dy = std::sin(angle);
  l.nx = -dy;
  l.ny = dx;
  l.d = through.x * l.nx + through.y * l.ny;
  float t0 = -10.0f, t1 = 10.0f;  // clip the endless line to the screen
  const auto clip = [&](float o, float v, float lo, float hi) {
    if (std::fabs(v) < 1e-5f) return;
    const float a = (lo - o) / v, b = (hi - o) / v;
    t0 = std::max(t0, std::min(a, b));
    t1 = std::min(t1, std::max(a, b));
  };
  clip(through.x, dx, 0.0f, aspect);
  clip(through.y, dy, 0.0f, 1.0f);
  l.a = {through.x + dx * t0, through.y + dy * t0};
  l.b = {through.x + dx * t1, through.y + dy * t1};
  return l;
}

// The cuts split the screen; pieces that are still big break once or twice more, across their
// longer side. All pieces together are exactly the screen, so the still picture has no gaps.
inline Glass Break(uint32_t seed, float aspect) {
  Glass g;
  g.aspect = std::clamp(std::isfinite(aspect) ? aspect : 1.777f, 1.0f, 4.0f);
  Rng rng(seed);
  // Alternating slants, spread over the screen: reads as sword cuts, not as a spider web.
  constexpr float kAngle[kCuts] = {-0.50f, 0.62f, -0.16f, 1.12f, 0.24f, -0.95f, 0.45f, -0.70f,
                                   0.95f,  -0.30f, 0.08f, -1.20f, 0.75f, -0.58f, 0.33f, -0.42f};
  constexpr float kAcross[kCuts] = {0.50f, 0.46f, 0.55f, 0.66f, 0.42f, 0.33f, 0.78f, 0.62f,
                                    0.22f, 0.70f, 0.50f, 0.85f, 0.58f, 0.28f, 0.40f, 0.50f};
  constexpr float kDown[kCuts] = {0.50f, 0.55f, 0.30f, 0.50f, 0.72f, 0.48f, 0.35f, 0.62f,
                                  0.60f, 0.20f, 0.86f, 0.45f, 0.75f, 0.25f, 0.12f, 0.50f};
  for (int i = 0; i < kCuts; ++i) {
    const P at{g.aspect * (kAcross[i] + rng.Range(-0.05f, 0.05f)), kDown[i] + rng.Range(-0.05f, 0.05f)};
    g.cuts[i] = MakeLine(at, kAngle[i] + rng.Range(-0.08f, 0.08f), g.aspect);
    if (i & 1) std::swap(g.cuts[i].a, g.cuts[i].b);
  }
  for (int i = 0; i < kCuts; ++i) {
    const Line& l = g.cuts[i];
    for (int k = 0; k < kCracksPerCut; ++k) {
      Crack& c = g.cracks[static_cast<size_t>(i * kCracksPerCut + k)];
      const float along = (static_cast<float>(k) + rng.Range(0.2f, 0.8f)) / kCracksPerCut, side = rng.Unit() < 0.5f ? -1.0f : 1.0f;
      c.start = CutAt(i) + kCutDraw * along;
      c.main[0] = {l.a.x + (l.b.x - l.a.x) * along, l.a.y + (l.b.y - l.a.y) * along};
      float turn = std::atan2(side * l.ny, side * l.nx) + rng.Range(-0.6f, 0.6f);
      const auto step = [&](P from, float size) {
        turn += rng.Range(-0.55f, 0.55f);
        const float d = size * rng.Range(0.6f, 1.3f);
        return P{from.x + std::cos(turn) * d, from.y + std::sin(turn) * d};
      };
      const float size = i + 1 == kCuts ? 0.055f : 0.034f;
      for (size_t n = 1; n < c.main.size(); ++n) c.main[n] = step(c.main[n - 1], size);
      turn += rng.Unit() < 0.5f ? -1.0f : 1.0f;
      c.fork[0] = c.main[2];
      for (size_t n = 1; n < c.fork.size(); ++n) c.fork[n] = step(c.fork[n - 1], size * 0.7f);
    }
  }
  std::vector<Poly> pieces{{{0, 0}, {g.aspect, 0}, {g.aspect, 1}, {0, 1}}}, next;
  Poly a, b;
  for (const Line& l : g.cuts) {
    next.clear();
    for (const Poly& p : pieces) {
      Split(p, l.nx, l.ny, l.d, &a, &b);
      if (!a.empty()) next.push_back(a);
      if (!b.empty()) next.push_back(b);
    }
    pieces.swap(next);
  }
  const float big = g.aspect * 0.022f;
  for (int round = 0; round < 4; ++round) {
    next.clear();
    for (const Poly& p : pieces) {
      if (Area(p) <= big * rng.Range(0.8f, 1.5f)) {
        next.push_back(p);
        continue;
      }
      size_t tip = 0;
      const P c = Centre(p);
      float best = -1;
      for (size_t i = 0; i < p.size(); ++i) {
        const float d2 = (p[i].x - c.x) * (p[i].x - c.x) + (p[i].y - c.y) * (p[i].y - c.y);
        if (d2 > best) best = d2, tip = i;
      }
      const float turn = std::atan2(p[tip].y - c.y, p[tip].x - c.x) + rng.Range(-0.6f, 0.6f);
      const float nx = std::cos(turn), ny = std::sin(turn);
      Split(p, nx, ny, c.x * nx + c.y * ny, &a, &b);
      if (!a.empty()) next.push_back(a);
      if (!b.empty()) next.push_back(b);
    }
    pieces.swap(next);
  }
  const P mid{g.aspect * 0.5f, 0.5f};
  for (Poly& p : pieces) {
    if (Area(p) < 1e-6f) continue;
    Shard s;
    s.c = Centre(p);
    for (const Line& l : g.cuts) {  // each side of a cut slid a little along it
      const float side = s.c.x * l.nx + s.c.y * l.ny > l.d ? 1.0f : -1.0f;
      s.slip_x += side * l.ny * 0.0020f;
      s.slip_y -= side * l.nx * 0.0020f;
    }
    const float ox = s.c.x - mid.x, oy = s.c.y - mid.y, r = std::max(0.05f, std::hypot(ox, oy));
    const float push = rng.Range(0.25f, 0.75f);
    s.vx = ox / r * push + rng.Range(-0.12f, 0.12f);
    s.vy = oy / r * push * 0.5f + rng.Range(-0.35f, 0.05f);
    s.spin = rng.Range(-3.2f, 3.2f);
    s.tip = rng.Range(2.0f, 6.0f);
    s.delay = std::min(0.10f, r * 0.07f) + rng.Range(0.0f, 0.03f);
    s.glint = rng.Unit();
    s.poly = std::move(p);
    g.shards.push_back(std::move(s));
  }
  return g;
}

// The screen shakes: a short kick across each cut, a hard one when the glass breaks. In screen heights.
inline P ShakeAt(const Glass& g, float t) {
  P s;
  const auto kick = [&](float since, float size, float nx, float ny) {
    if (since < 0.0f || since > 0.45f) return;
    const float k = size * std::exp(-since / 0.07f) * std::cos(since * 75.0f);
    s.x += nx * k;
    s.y += ny * k;
  };
  for (int i = 0; i < kCuts; ++i) kick(t - CutAt(i), i + 1 == kCuts ? 0.014f : i >= kFlurry ? 0.006f : 0.011f, g.cuts[i].nx, g.cuts[i].ny);
  kick(t - kBreak, 0.030f, 0.45f, 0.89f);
  return s;
}
inline constexpr float kMaxShake = 0.045f;

inline constexpr float kGravity = 3.4f;

struct Pose {
  float dx = 0, dy = 0, turn = 0, squash = 1, alpha = 1;
};
// Where a shard is `t` seconds into the crush. Before the break it only slid along the cuts.
inline Pose PoseAt(const Shard& s, float t) {
  Pose p;
  const float slide = std::clamp((t - kFreeze) / 0.05f, 0.0f, 1.0f);
  p.dx = s.slip_x * slide;
  p.dy = s.slip_y * slide;
  const float f = t - kBreak - s.delay;
  if (f > 0) {
    p.dx += s.vx * f;
    p.dy += s.vy * f + 0.5f * kGravity * f * f;
    p.turn = s.spin * f;
    p.squash = std::cos(std::min(1.35f, s.tip * f * 0.5f));
  }
  constexpr float kFade = 0.26f;
  p.alpha = std::clamp((kPicture - t) / kFade, 0.0f, 1.0f);
  return p;
}

// --- who sees how much ------------------------------------------------------------------------
enum class Look { kFull = 0, kLight = 1, kOff = 2 };
// The picture only stands still and turns solid while this player can't be hurt.
struct Strength {
  bool still = false;
  float glass = 0;  // of the shards
  float cuts = 1;   // of the cut lines
  float shake = 1;
  float extras = 0;  // cracks, afterimages, the wave and glass dust of the break
};
inline Strength StrengthFor(Look look, bool safe) {
  if (look == Look::kOff) return {false, 0.0f, 0.45f, 0.0f, 0.0f};
  if (look == Look::kFull && safe) return {true, 1.0f, 1.0f, 1.0f, 1.0f};
  return {false, 0.38f, 0.7f, 0.3f, 0.0f};
}

}  // namespace harmony::sorin_crush::core
