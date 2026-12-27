// How Sorin's skills look: every shape here is drawn from the same numbers as its damage box
// (sorin_moves_core.h), in the colours of the sword he holds. Drawing only, included by
// sorin_moves.cpp.

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>

#include <imgui.h>

#include "sorin_fx_art.h"
#include "sorin_ghost_core.h"
#include "sorin_level9_core.h"
#include "sorin_moves_core.h"
#include "sorin_rise_core.h"
#include "sorin_ultimate_core.h"

namespace harmony::sorin {

enum class Fx : uint8_t { kDraw, kPerfect, kFar, kDash, kShot, kAwaken, kState, kHit, kSwing, kFlip, kMiss, kUltimate, kRise, kLift, kGuard, kCount };  // kFlip: only his picture; kMiss: only a sound; kLift: an enemy goes up with him; kGuard: his counter's stance, y1 = its seconds

struct FxItem {
  Fx kind = Fx::kDraw;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int dir = 1;
  std::chrono::steady_clock::time_point at{};
  float ox = 0, oy = 0;  // where he stood
  int pose = 0;
  int sword = 0;
  float delay = 0;
  uint32_t seed = 0;
  bool other = false;  // a teammate's: drawn fainter
  bool nine = false;   // the skill has its extra hit (sorin_level9_core.h)
  float age = 0;  // game time, so effects stay with their boxes when the game slows down or pauses
};

// Teammates' effects are fainter and throw fewer sparks, so a full party does not hide the fight.
// Drawing thread only; set while one player's effects are drawn.
inline constexpr float kOthersAlpha = 0.6f;
inline float g_fade = 1.0f;
struct Fade {
  explicit Fade(bool other) { g_fade = other ? kOthersAlpha : 1.0f; }
  ~Fade() { g_fade = 1.0f; }
};

inline ImU32 Col(Rgb c, float a) {
  return IM_COL32(c.r, c.g, c.b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * g_fade * 255.0f));
}

// A thin crescent from a to b that bulges by `bow` pixels; `w` = thickness in the middle.
inline void Crescent(ImDrawList* dl, ImVec2 a, ImVec2 b, float bow, float w, ImU32 col) {
  constexpr int kSteps = 14;
  const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(std::hypot(dx, dy), 1.0f);
  const float nx = -dy / len, ny = dx / len;
  ImVec2 p0 = a, q0 = a;
  // Soft triangle edges would show as seams between the pieces of a see-through shape.
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  for (int i = 1; i <= kSteps; ++i) {
    const float t = static_cast<float>(i) / kSteps, k = 4.0f * t * (1.0f - t);
    const ImVec2 p(a.x + dx * t + nx * (bow * k), a.y + dy * t + ny * (bow * k));
    const ImVec2 q(p.x + nx * (w * k), p.y + ny * (w * k));
    dl->AddTriangleFilled(p0, p, q, col);
    dl->AddTriangleFilled(p0, q, q0, col);
    p0 = p;
    q0 = q;
  }
  dl->Flags = flags;
}

// A thin crackle of lightning from a to b that jumps to a new path 25 times a second.
inline void Bolt(ImDrawList* dl, ImVec2 a, ImVec2 b, float jump, float w, const SwordLook& l, float alpha) {
  constexpr int kSteps = 9;
  const uint32_t beat = static_cast<uint32_t>(ImGui::GetTime() * 25.0) * 131u;
  const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(std::hypot(dx, dy), 1.0f);
  ImVec2 last = a;
  for (int i = 1; i <= kSteps; ++i) {
    const float t = static_cast<float>(i) / kSteps;
    const float off = i == kSteps ? 0.0f : (Rand01(beat + static_cast<uint32_t>(i) * 17u) - 0.5f) * 2.0f * jump;
    const ImVec2 p(a.x + dx * t - dy / len * off, a.y + dy * t + dx / len * off);
    dl->AddLine(last, p, Col(l.mid, 0.45f * alpha), w * 2.6f);
    dl->AddLine(last, p, Col(l.core, alpha), w);
    last = p;
  }
}

// A cut: soft glow, coloured body, thin white-hot edge (a wide one makes every sword look white). Its outer edge bulges by bow + w.
inline void Cut(ImDrawList* dl, ImVec2 a, ImVec2 b, float bow, float w, const SwordLook& l, float alpha) {
  Crescent(dl, a, b, bow - w * 0.5f, w * 1.5f, Col(l.edge, 0.22f * alpha));
  Crescent(dl, a, b, bow, w, Col(l.edge, 0.7f * alpha));
  Crescent(dl, a, b, bow + w * 0.35f, w * 0.65f, Col(l.mid, 0.85f * alpha));
  Crescent(dl, a, b, bow + w * 0.75f, w * 0.25f, Col(l.core, alpha));
  if (l.spark == Spark::kBolt) Bolt(dl, a, b, std::fabs(w) * 1.1f, std::max(1.0f, std::fabs(w) * 0.12f), l, alpha);
}

// The loaded pictures (sorin_fx.bin); empty = his skills only show their sparks and lines.
inline FxArt g_fx_art;

// Where and how a picture is drawn. x, y = its middle in the room; dir -1 = mirrored; `turn` clockwise as he faces right.
struct Placed {
  float x = 0, y = 0;
  int dir = 1;
  float turn = 0;
  float sx = 1, sy = 1;
  float to = 1;            // how much of the stroke is drawn yet; its front is a point
  float gone = 0;          // RunLeft
  Break how = Break::kCore;
  float spread = 0;        // its streaks drift this far apart (sideways) while it breaks up
  float alpha = 1;
  bool flash = false;      // the instant of the hit: white-hot on ink, nothing between
};
inline void DrawPiece(ImDrawList* dl, const View& v, Piece piece, const Placed& p, const SwordLook& l) {
  const FxPicture& pic = g_fx_art[piece];
  if (p.gone >= 1.0f || p.to <= 0.0f || p.alpha <= 0.0f) return;
  ImU32 col[FxArt::kShades];
  for (int i = 0; i < FxArt::kShades; ++i) {
    col[i] = Col(ShadeOf(l, p.flash ? (i >= 3 ? FxArt::kShades - 1 : 0) : i), p.alpha * (i ? 1.0f : 0.8f));
  }
  const float k = v.Scale(), cs = std::cos(p.turn), sn = std::sin(p.turn), d = static_cast<float>(p.dir);
  const float ox = v.X(p.x), oy = v.Y(p.y), w = static_cast<float>(pic.w), h = static_cast<float>(pic.h);
  const auto at = [&](float x, float y) { return ImVec2(ox + d * k * (x * cs - y * sn), oy + k * (x * sn + y * cs)); };
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  // A cut that grows upwards comes to a point at its front edge: where each row of the picture begins and ends.
  std::array<std::array<float, 2>, 256> row;
  const bool points = p.how == Break::kRise && p.to < 1.0f && pic.h <= row.size();
  if (points) {
    row.fill({w, 0.0f});
    for (const FxRun& r : pic.runs) {
      auto& e = row[r.y];
      e = {std::min(e[0], static_cast<float>(r.x)), std::max(e[1], static_cast<float>(r.x + r.len))};
    }
  }
  for (const FxRun& r : pic.runs) {
    const float left = RunLeft(pic, r, p.how, p.gone);
    if (left <= 0.0f) continue;
    const float mid = static_cast<float>(r.x) + 0.5f * static_cast<float>(r.len), half = 0.5f * static_cast<float>(r.len) * left;
    const float up = (static_cast<float>(r.y) + 0.5f) / h * 2.0f - 1.0f;
    float x0 = mid - half, x1 = mid + half;
    if (p.to < 1.0f) {
      if (p.how == Break::kRise) {
        const float under = (p.to - (0.5f - 0.5f * up)) / 0.17f;  // 0 at the point, 1 where it is all there
        if (under <= 0.0f) continue;
        if (points && under < 1.0f) x0 = std::max(x0, row[r.y][1] - (row[r.y][1] - row[r.y][0]) * under);
      } else if (p.how != Break::kCurve) {
        x1 = std::min(x1, (p.to * 1.35f - 0.35f * std::fabs(up)) * w);
      } else if (AlongCrescent(mid / w, 0.5f + 0.5f * up) > p.to) {
        continue;
      }
    }
    if (x1 <= x0) continue;
    const float a = (x0 - 0.5f * w) * p.sx, b = (x1 - 0.5f * w) * p.sx;
    const float t = (static_cast<float>(r.y) - 0.5f * h) * p.sy + p.spread * p.gone * up;
    const float u = t + p.sy * (0.35f + 0.65f * left);
    dl->AddQuadFilled(at(a, t), at(b, t), at(b, u), at(a, u), col[r.shade]);
  }
  dl->Flags = flags;
}
// A streak of light that hangs in the air where a cut went through and has not opened yet.
inline void Thread(ImDrawList* dl, ImVec2 a, ImVec2 b, float w, const SwordLook& l, float alpha) {
  Crescent(dl, a, b, -w * 1.5f, w * 3.0f, Col(l.mid, 0.5f * alpha));
  Crescent(dl, a, b, -w * 0.5f, w, Col(l.core, alpha));
}

// One of the orbiting blades: a slim katana of light, slightly curved, its white edge on the side it cuts with.
// `turn` = where its point looks.
inline void Blade(ImDrawList* dl, const View& v, float x, float y, float turn, float a, const SwordLook& l) {
  const float k = v.Scale(), half = kTune.blade_size * 0.5f * k, cs = std::cos(turn), sn = std::sin(turn), w = 4.3f * k;
  const ImVec2 c(v.X(x), v.Y(y)), tip(c.x + cs * half * 1.08f, c.y + sn * half * 1.08f), tail(c.x - cs * half, c.y - sn * half);
  const auto along = [&](float t, float off) { return ImVec2(tail.x + (tip.x - tail.x) * t - sn * off, tail.y + (tip.y - tail.y) * t + cs * off); };
  Crescent(dl, along(-0.12f, 0.0f), along(1.12f, 0.0f), -w * 1.1f, w * 3.0f, Col(l.edge, 0.24f * a));
  // The bow of the blade in pieces of the same width, then a point.
  constexpr int kSteps = 8;
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  const auto strip = [&](float in, float out, ImU32 col) {  // across the blade: 0 = its back, 1 = its edge
    for (int i = 0; i < kSteps; ++i) {
      const float t0 = static_cast<float>(i) / kSteps, t1 = static_cast<float>(i + 1) / kSteps;
      const auto at = [&](float t, float across) {
        const float bow = 1.1f * w * 4.0f * t * (1.0f - t) * 0.5f, thick = w * (t > 0.8f ? (1.0f - t) / 0.2f : 1.0f);
        return along(t, bow - 0.35f * w + thick * across);
      };
      dl->AddQuadFilled(at(t0, in), at(t1, in), at(t1, out), at(t0, out), col);
    }
  };
  strip(-0.12f, 1.14f, Col(ShadeOf(l, 0), 0.55f * a));
  strip(0.0f, 0.45f, Col(l.edge, a));
  strip(0.42f, 0.75f, Col(l.mid, a));
  strip(0.72f, 1.0f, Col(ShadeOf(l, 5), a));
  dl->Flags = flags;
}

// What flies off the sword: sparks, ash, petals, frost, embers or leaves.
inline void Burst(ImDrawList* dl, const View& v, float x, float y, const SwordLook& l, uint32_t seed, int n,
                  float age, float aim, float spread, float speed) {
  const float k = v.Scale();
  n = static_cast<int>(static_cast<float>(n) * l.size * g_fade);
  for (int i = 0; i < n; ++i) {
    const uint32_t id = seed + static_cast<uint32_t>(i) * 13u;
    const Mote m = MoteAt(l.spark, id, age, aim, spread, speed);
    if (m.life <= 0.0f) continue;
    const ImVec2 c(v.X(x + m.x), v.Y(y + m.y));
    const float a = std::min(1.0f, m.life * 1.6f), r = 2.6f * m.size * k;
    const float cs = std::cos(m.turn), sn = std::sin(m.turn);
    const ImU32 hot = Col(i % 3 == 0 ? l.core : l.mid, a), cool = Col(l.edge, 0.8f * a);
    const auto diamond = [&](float lng, float wide, ImU32 col) {
      const ImVec2 u(cs * lng, sn * lng), w(-sn * wide, cs * wide);
      dl->AddQuadFilled(ImVec2(c.x + u.x, c.y + u.y), ImVec2(c.x + w.x, c.y + w.y),
                        ImVec2(c.x - u.x, c.y - u.y), ImVec2(c.x - w.x, c.y - w.y), col);
    };
    switch (l.spark) {
      case Spark::kSteel: {  // a short streak along its flight
        const Mote o = MoteAt(l.spark, id, std::max(0.0f, age - 0.025f), aim, spread, speed);
        dl->AddLine(ImVec2(v.X(x + o.x), v.Y(y + o.y)), c, hot, std::max(1.0f, 1.3f * k * m.life));
        break;
      }
      case Spark::kAsh:
        dl->AddCircleFilled(c, r * (0.5f + 0.7f * (1 - m.life)), Col(l.mid, 0.6f * a));
        break;
      case Spark::kEmber:
        diamond(r * 1.7f * m.life, r * 1.1f * m.life, Col(l.edge, 0.4f * a));
        diamond(r * 1.1f * m.life, r * 0.55f * m.life, hot);
        break;
      case Spark::kFrost:  // a splinter of ice
        diamond(r * 1.7f, r * 0.6f, hot);
        break;
      case Spark::kPetal:
      case Spark::kLeaf:  // turns as it falls, so its width breathes
        diamond(r * 1.5f, r * 0.8f * std::fabs(std::sin(m.turn * 0.7f)) + 0.6f, i % 2 ? hot : cool);
        break;
      case Spark::kBolt: {  // a short zigzag
        const ImVec2 u(cs * r * 1.6f, sn * r * 1.6f), z(-sn * r * 0.9f, cs * r * 0.9f);
        const ImVec2 p[4] = {ImVec2(c.x - u.x, c.y - u.y), ImVec2(c.x - u.x * 0.2f + z.x, c.y - u.y * 0.2f + z.y),
                             ImVec2(c.x + u.x * 0.2f - z.x, c.y + u.y * 0.2f - z.y), ImVec2(c.x + u.x, c.y + u.y)};
        dl->AddPolyline(p, 4, hot, 0, std::max(1.0f, 0.9f * k));
        break;
      }
      case Spark::kStar: {  // hangs in the air and twinkles
        const float s = r * (0.7f + 1.3f * std::fabs(std::sin(m.turn * 1.3f)));
        dl->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), hot, std::max(1.0f, 0.7f * k));
        dl->AddLine(ImVec2(c.x, c.y - s), ImVec2(c.x, c.y + s), hot, std::max(1.0f, 0.7f * k));
        dl->AddCircleFilled(c, r * 0.45f, Col(l.core, a));
        break;
      }
      case Spark::kHoly:  // a mote of light that rises, tall and thin
        dl->AddCircleFilled(c, r * 1.3f, Col(l.edge, 0.3f * a));
        dl->AddLine(ImVec2(c.x, c.y - r * 1.9f), ImVec2(c.x, c.y + r * 1.9f), hot, std::max(1.0f, 0.8f * k));
        dl->AddLine(ImVec2(c.x - r * 0.8f, c.y - r * 0.5f), ImVec2(c.x + r * 0.8f, c.y - r * 0.5f), hot, std::max(1.0f, 0.8f * k));
        break;
    }
  }
}

inline constexpr float kFxTail = 0.30f;  // sparks and light that stay after the damage is over

inline float FxLife(const FxItem& f) {
  switch (f.kind) {
    case Fx::kFar: return kTune.far_delay + (IsBigFar(f.x1 - f.x0) ? LastBeat(kFarBigBeats) : LastBeat(kFarBeats)) + kBeatActive + kFxTail;
    case Fx::kDash: return kTune.dash_delay + LastBeat(kDashBeats) + kBeatActive + kFxTail;
    case Fx::kPerfect: return LastBeat(kPerfectBeats) + kBeatActive + kFxTail;
    case Fx::kShot: return f.delay + kTune.blade_shot_time;
    case Fx::kAwaken: return 0.8f;
    case Fx::kHit: return 0.6f;
    case Fx::kSwing: return 0.55f;
    case Fx::kUltimate: return ultimate::kTune.burst + 0.85f;
    case Fx::kRise: return rise::kEndTick * rise::kTick + kFxTail;
    default: return kTune.wave_delay + kTune.wave_time + kFxTail;
  }
}

// A star of light with long level rays, like steel that catches the sun. 0 < size <= 1.
inline void Shine(ImDrawList* dl, ImVec2 c, float size, float k, float turn, const SwordLook& l, float a) {
  const float cs = std::cos(turn), sn = std::sin(turn);
  const auto ray = [&](float lng, float wide, float c1, float s1) {
    const ImVec2 u(c1 * lng * k * size, s1 * lng * k * size), w(-s1 * wide * k * size, c1 * wide * k * size);
    for (const auto& [m, col] : {std::pair{1.0f, Col(l.mid, 0.55f * a)}, std::pair{0.55f, Col(l.core, a)}}) {
      dl->AddQuadFilled(ImVec2(c.x + u.x * m, c.y + u.y * m), ImVec2(c.x + w.x * m, c.y + w.y * m),
                        ImVec2(c.x - u.x * m, c.y - u.y * m), ImVec2(c.x - w.x * m, c.y - w.y * m), col);
    }
  };
  dl->AddCircleFilled(c, 11 * k * size, Col(l.mid, 0.22f * a));
  ray(34, 2.6f, cs, sn);
  ray(17, 2.4f, -sn, cs);
  ray(9, 1.6f, (cs - sn) * 0.707f, (cs + sn) * 0.707f);
  ray(9, 1.6f, (cs + sn) * 0.707f, (sn - cs) * 0.707f);
  dl->AddCircleFilled(c, 3.2f * k * size, Col(l.core, a));
}

// The flying edge of a draw where its damage box is (WaveAt), and the streaks it leaves where it breaks apart at
// its full reach.
inline void DrawEdge(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l, bool perfect) {
  const float age = f.age, d = static_cast<float>(f.dir), end = kTune.wave_delay + kTune.wave_time;
  const float reach = std::fabs(f.x1 - f.x0), h = perfect ? kTune.wave_perfect_half : kTune.wave_half;
  const Piece piece = perfect ? Piece::kWave : Piece::kWaveSmall;
  const FxPicture& pic = g_fx_art[piece];
  if (!pic.h) return;
  Placed p;
  p.dir = f.dir;
  p.y = WaveMid(f.y0, perfect);
  p.how = Break::kFront;
  p.sy = 2.0f * h / static_cast<float>(pic.h);
  const float half = 0.5f * static_cast<float>(pic.w);
  const Wave w = WaveAt(age, age, reach, perfect);
  if (w.live) {
    p.x = f.x0 + d * (w.front - half);
    DrawPiece(dl, v, piece, p, l);
  } else if (age > end && age < end + 0.14f) {
    p.x = f.x1 - d * (half - 40.0f * (age - end));
    p.gone = 0.25f + 0.75f * (age - end) / 0.14f;
    DrawPiece(dl, v, piece, p, l);
  }
}

inline void DrawDraw(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float d = static_cast<float>(f.dir), ahead = f.dir > 0 ? 0.0f : 3.1415927f, mid = WaveMid(f.y0, false);
  DrawEdge(dl, v, f, l, false);
  Burst(dl, v, f.x0 + d * kTune.wave_from, mid, l, f.seed, 9, f.age - kTune.wave_delay, ahead, 1.6f, 250.0f);
  Burst(dl, v, f.x1 - d * 8, mid, l, f.seed + 5000u, 8, f.age - kTune.wave_delay - kTune.wave_time, ahead, 2.6f, 260.0f);
}

// The two echoes of a perfect draw: a cut from corner to corner of their box, then the other corners. The first
// hangs in the air as a thread of light until the heavy one opens both. `u` = -1..1 along the box.
struct Echoes {
  float cx, cy, hw, hh;
};
inline Echoes EchoesOf(const FxItem& f) {
  const Rect r = EchoRect(f.x0, WaveMid(f.y0, true), f.dir, std::fabs(f.x1 - f.x0));
  // Everything after the edge shares one middle, one level and one length, and is the same on both sides of it:
  // from the point of his sword to the full reach.
  const float x0 = f.dir > 0 ? r.x0 : r.x1, x1 = f.dir > 0 ? r.x1 : r.x0;
  return {x0 + (x1 - x0) * 0.58f, (r.y0 + r.y1) * 0.5f, std::fabs(x1 - x0) * 0.41f, (r.y1 - r.y0) * 0.5f};
}

// A perfect draw cuts the air itself: one line of light over its whole reach, which tears open into a black rift.
// The first echo goes through it from corner to corner; the heavy one crosses it, the rift snaps shut and
// bursts into needles. All of it lies inside the boxes of the edge and the echoes.
inline void DrawRift(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l, const Echoes& e) {
  const float age = f.age, k = v.Scale(), d = static_cast<float>(f.dir);
  const float beat1 = kPerfectBeats[1].at, beat2 = kPerfectBeats[2].at;
  const auto len = [](Piece p) { return static_cast<float>(std::max(1, g_fx_art[p].w)); };
  Placed p;
  p.x = e.cx;
  p.y = e.cy;
  p.dir = f.dir;
  const float open = std::clamp((age - 0.05f) / 0.09f, 0.0f, 1.0f), shut = std::clamp((age - beat2) / 0.04f, 0.0f, 1.0f);
  if (open > 0.0f && shut < 1.0f) {  // it springs open a little too far, then trembles
    const float wide = open < 1.0f ? 1.15f * std::sqrt(open) : 1.0f + 0.15f * std::exp(-(age - 0.14f) * 30.0f) + 0.04f * std::sin(age * 90.0f);
    Placed r = p;
    r.sx = 2.0f * e.hw / len(Piece::kRift);
    r.sy = 1.35f * wide * (1.0f - shut);
    DrawPiece(dl, v, Piece::kRift, r, l);
    if (l.spark == Spark::kBolt) Bolt(dl, ImVec2(v.X(e.cx - e.hw), v.Y(e.cy)), ImVec2(v.X(e.cx + e.hw), v.Y(e.cy)), 10.0f * k, 1.2f * k, l, 0.9f);
  }
  if (age < 0.12f) {  // the line that opens it
    Placed r = p;
    r.sx = 2.0f * e.hw / len(Piece::kCut);
    r.sy = 0.75f * (1.0f - open);
    r.to = std::clamp(age / 0.035f, 0.0f, 1.0f);
    r.flash = age < 0.05f;
    DrawPiece(dl, v, Piece::kCut, r, l);
  }
  const float turn = std::atan2(e.hh * 0.9f, e.hw), full = 2.0f * std::hypot(e.hh * 0.9f, e.hw);
  const auto diagonal = [&](float t, float side, float thick) {  // t = seconds since its beat
    if (t < 0.0f || t > kBeatActive + 0.13f) return;
    Placed r = p;
    r.turn = side * turn;
    r.sx = full / len(Piece::kCut);
    r.sy = thick;
    r.to = std::clamp((t + 0.017f) / 0.034f, 0.0f, 1.0f);
    r.flash = t < 0.034f;
    r.gone = std::clamp((t - 0.045f) / (kBeatActive + 0.08f), 0.0f, 1.0f);
    r.spread = 10.0f;
    DrawPiece(dl, v, Piece::kCut, r, l);
  };
  if (age >= beat1 && age < beat2) {
    Thread(dl, ImVec2(v.X(e.cx - d * e.hw), v.Y(e.cy - 0.9f * e.hh)), ImVec2(v.X(e.cx + d * e.hw), v.Y(e.cy + 0.9f * e.hh)), 1.1f * k, l, 0.9f);
  }
  if (const float t = age - beat2; t >= 0.0f && t < 0.26f) {
    Placed r = p;
    r.sx = 2.0f * e.hw / len(Piece::kBurst) * std::min(1.0f, 0.6f + 12.0f * t);
    r.sy = std::min(1.0f, 0.5f + 12.0f * t);
    r.flash = t < 0.02f;
    r.gone = std::clamp((t - 0.05f) / 0.21f, 0.0f, 1.0f);
    r.spread = 8.0f;
    DrawPiece(dl, v, Piece::kBurst, r, l);
  }
  diagonal(age - beat1, 1.0f, 0.6f);
  diagonal(age - beat2, 1.0f, 0.6f);
  diagonal(age - beat2, -1.0f, 0.8f);
}

// The answer of his counter (Down + B): the blow breaks on his blade, then two great crescents, one up, one down, each
// with one slash of his body (animation 138). They fill the box they hit in. No flying edge and no rift.
inline void DrawAnswer(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const Rect box = CounterRect(f.x0, WaveMid(f.y0, true), f.dir, std::fabs(f.x1 - f.x0));
  const Echoes e{(box.x0 + box.x1) * 0.5f, (box.y0 + box.y1) * 0.5f, (box.x1 - box.x0) * 0.5f, (box.y1 - box.y0) * 0.5f};
  const float age = f.age, d = static_cast<float>(f.dir);
  if (age < 0.13f) {  // where he caught it, just in front of him; gone before his first slash is out
    Placed r;
    r.x = f.x0 + d * 15.0f;
    r.y = f.y0 + 1.0f;
    r.dir = f.dir;
    r.sx = r.sy = std::min(1.0f, 0.55f + 9.0f * age);
    r.turn = 0.8f * age;
    r.flash = age < 0.034f;
    r.gone = std::clamp((age - 0.05f) / 0.08f, 0.0f, 1.0f);
    r.spread = 14.0f;
    DrawPiece(dl, v, Piece::kParry, r, l);
  }
  const FxPicture& pic = g_fx_art[Piece::kCounter];
  const auto crescent = [&](float t, float up, float hold) {
    if (t < 0.0f || !pic.w) return;
    Placed r;
    r.x = e.cx;
    r.y = e.cy;
    r.dir = f.dir;
    r.sx = 2.0f * e.hw / static_cast<float>(pic.w);
    r.sy = up * 2.0f * e.hh / static_cast<float>(pic.h);
    r.to = std::clamp((t + 0.017f) / 0.05f, 0.0f, 1.0f);
    r.how = Break::kCurve;
    r.flash = t < 0.034f;
    r.gone = std::clamp((t - hold) / 0.17f, 0.0f, 1.0f);
    r.spread = 6.0f;
    DrawPiece(dl, v, Piece::kCounter, r, l);
  };
  const std::span<const Beat> beats = level9::Counter(f.nine);
  crescent(age - beats.front().at, 1.0f, 0.06f);
  if (f.nine) crescent(age - beats[1].at, 0.3f, 0.02f);  // a light one, flat, between them
  crescent(age - beats.back().at, -1.0f, 0.07f);
}

inline void DrawPerfect(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float age = f.age, k = v.Scale(), d = static_cast<float>(f.dir), ahead = f.dir > 0 ? 0.0f : 3.1415927f;
  const Echoes e = EchoesOf(f);
  const float mid = e.cy, cx = e.cx, gone = age - kPerfectBeats[2].at;
  if (f.pose == kCounterCut) {
    DrawAnswer(dl, v, f, l);
  } else {
    DrawRift(dl, v, f, l, e);
    DrawEdge(dl, v, f, l, true);
    Burst(dl, v, f.x0 + d * kTune.wave_perfect_from, mid, l, f.seed, 12, age - kTune.wave_delay, ahead, 1.2f, 340.0f);
  }
  Burst(dl, v, cx, mid, l, f.seed + 5000u, 10, gone, 0.0f, 6.28f, 420.0f);

  // The flash at the mouth of the sheath, and the wind of it along the ground.
  const Spot mouth = SheathOf(f.pose);
  const ImVec2 p(v.X(f.x0 + d * mouth.x), v.Y(f.y0 + mouth.y));
  if (const float s = age / 0.26f; s < 1.0f) {
    Shine(dl, p, std::min(1.0f, 0.5f + 6.0f * s) * (1.0f - 0.5f * s), 1.25f * k, 0.12f * d + 0.5f * s, l, 1.0f - s * s);
  }
  if (const float t = age / 0.24f; t < 1.0f && f.pose != kPerfectAir) {
    const float a = 1.0f - t, y = v.Y(f.y0 + (f.pose == kPerfectCrouch ? 10.5f : 20.5f)), go = 1.0f - a * a;
    for (const float s : {-1.0f, 1.0f}) {
      const float near = v.X(f.x0 + s * (6.0f + 26.0f * go)), far = v.X(f.x0 + s * (18.0f + 52.0f * go));
      Crescent(dl, ImVec2(near, y), ImVec2(far, y), -s * 2.0f * k, -s * 7.0f * k * a, Col(l.mid, 0.6f * a));
      Crescent(dl, ImVec2(near, y), ImVec2(far, y), 0.0f, -s * 2.5f * k * a, Col(l.core, 0.8f * a));
    }
  }
}

inline void DrawFar(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float k = v.Scale(), cx = (f.x0 + f.x1) * 0.5f, d = static_cast<float>(f.dir);
  const bool big = IsBigFar(f.x1 - f.x0);
  const float hw = (f.x1 - f.x0) * 0.5f, hh = (big ? kTune.far_big_height : kTune.far_height) * 0.5f;
  const std::span<const Beat> beats = level9::Far(f.nine, big);
  const int heavy = static_cast<int>(beats.size()) - 1;
  const ImVec2 c(v.X(cx), v.Y(f.y0));
  if (f.age < kTune.far_delay) {  // where the cut will open: the air is drawn together into one bright seam
    const float g = f.age / kTune.far_delay;
    for (const float s : {-1.0f, 1.0f}) {
      for (int i = -1; i <= 1; ++i) {
        const float in = 1.0f - g * g, y = static_cast<float>(i) * hh * 0.55f * in;
        const float far = 1.0f - 0.35f * static_cast<float>(std::abs(i));
        Crescent(dl, ImVec2(c.x + s * hw * k * far * (0.25f + 0.75f * in), c.y + y * k), ImVec2(c.x + s * hw * k * 0.45f * in, c.y + 0.4f * y * k),
                 0.0f, 2.4f * k, Col(i ? l.mid : l.core, 0.25f + 0.6f * g));
      }
    }
    Shine(dl, c, 0.25f + 0.45f * g, k, 0.0f, l, g);
    return;
  }
  const float on = f.age - kTune.far_delay, last = on - beats.back().at;
  // One cut per light hit, from edge to edge of the box. Each stays as a thread of light until the heavy hit.
  constexpr float kEnds[][2] = {{-1.0f, -0.78f}, {-1.0f, 0.8f}, {-1.0f, -0.12f}, {-0.7f, -1.0f}, {-0.6f, 1.0f}, {-1.0f, 0.36f}, {-0.3f, -1.0f}};
  for (int i = 0; i < std::min(heavy, static_cast<int>(std::size(kEnds))); ++i) {
    const float t = on - beats[static_cast<size_t>(i)].at, ex = kEnds[i][0] * hw * d, ey = kEnds[i][1] * hh;
    if (t < 0.0f || last > 0.05f) continue;
    Thread(dl, ImVec2(v.X(cx + ex), v.Y(f.y0 + ey)), ImVec2(v.X(cx - ex), v.Y(f.y0 - ey)), (last < 0.0f ? 1.0f : 1.8f) * k, l, 1.0f);
    Placed p;
    p.x = cx;
    p.y = f.y0;
    p.dir = f.dir;
    p.turn = std::atan2(-ey, std::fabs(ex));
    p.sx = 2.0f * std::hypot(ex, ey) / static_cast<float>(std::max(1, g_fx_art[Piece::kLine].w));
    p.sy = 0.6f;
    p.to = std::clamp((t + 0.017f) / 0.034f, 0.0f, 1.0f);
    p.flash = t < 0.02f;
    p.gone = std::clamp((t - 0.03f) / 0.09f, 0.0f, 1.0f);
    DrawPiece(dl, v, Piece::kLine, p, l);
  }
  if (last >= 0.0f && last < 0.30f) {  // and the heavy one: a single great crescent through them all
    const FxPicture& pic = g_fx_art[Piece::kCrescent];
    Placed p;
    p.x = cx;
    p.y = f.y0;
    p.dir = f.dir;
    p.sx = 2.0f * hw / static_cast<float>(std::max(1, pic.w));
    p.sy = 2.0f * hh / static_cast<float>(std::max(1, pic.h));
    p.to = std::clamp((last + 0.02f) / 0.05f, 0.0f, 1.0f);
    p.how = Break::kCurve;
    p.flash = last < 0.034f;
    p.gone = std::clamp((last - 0.09f) / 0.21f, 0.0f, 1.0f);
    p.spread = 7.0f;
    DrawPiece(dl, v, Piece::kCrescent, p, l);
  }
  for (int i = 0; i < heavy; ++i) Burst(dl, v, cx, f.y0, l, f.seed + 900u * static_cast<uint32_t>(i), 4, on - beats[static_cast<size_t>(i)].at, 0.0f, 6.28f, 300.0f);
  Burst(dl, v, cx, f.y0, l, f.seed + 9000u, big ? 24 : 16, last, 0.0f, 6.28f, 460.0f);
}

// One cut along the whole path: a thread of light while he sheathes, brighter on the second hit, and on the click
// of the sheath it opens, once, over the full height of the box.
inline void DrawDash(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float k = v.Scale(), hh = kTune.dash_height * 0.5f;
  const float x0 = std::min(f.x0, f.x1) - kTune.dash_past, x1 = std::max(f.x0, f.x1) + kTune.dash_past;
  const float start = f.dir > 0 ? x0 : x1, stop = f.dir > 0 ? x1 : x0;
  if (f.age < kTune.dash_delay) {  // the wind of the dash; the cut has not landed yet
    const float t = f.age / kTune.dash_delay;
    constexpr float kWind[][2] = {{-15.0f, 0.42f}, {-4.0f, 0.0f}, {9.0f, 0.24f}, {18.0f, 0.60f}};  // height, how far behind it starts
    for (const auto& w : kWind) {
      const float from = start + (stop - start) * std::min(0.97f, w[1] + (1.0f - w[1]) * t), y = v.Y(f.y0 + w[0]);
      Crescent(dl, ImVec2(v.X(from), y), ImVec2(v.X(stop), y), 0.0f, (w[1] > 0.0f ? 2.0f : 4.0f) * k * (1.0f - 0.7f * t), Col(w[1] > 0.0f ? l.edge : l.mid, 0.75f * (1.0f - 0.5f * t)));
    }
    Burst(dl, v, f.x0, f.y0 + 20, l, f.seed, 6, f.age, f.dir > 0 ? 3.5f : -0.4f, 1.0f, 200.0f);
    return;
  }
  const std::span<const Beat> beats = level9::Dash(f.nine);
  const float on = f.age - kTune.dash_delay, second = on - beats[1].at, last = on - beats.back().at;
  const float tip = start + (stop - start) * std::clamp((on + 0.017f) / 0.05f, 0.0f, 1.0f);
  if (last < 0.0f) {
    const float hot = second >= 0.0f ? std::max(0.0f, 1.0f - second / 0.09f) : std::max(0.0f, 1.0f - on / 0.07f);
    Thread(dl, ImVec2(v.X(start), v.Y(f.y0)), ImVec2(v.X(tip), v.Y(f.y0)), (1.0f + 1.1f * hot) * k, l, 1.0f);
    if (second >= 0.0f) {  // a glint runs along it
      const float g = std::min(1.0f, second / 0.09f);
      Shine(dl, ImVec2(v.X(start + (stop - start) * g), v.Y(f.y0)), 0.8f * (1.0f - 0.5f * g), k, 0.0f, l, 1.0f - 0.4f * g);
    }
    if (const float third = on - beats[2].at; f.nine && third >= 0.0f) {  // level 9: a second, thinner thread across it
      const float to = start + (stop - start) * std::clamp((third + 0.017f) / 0.034f, 0.0f, 1.0f), slope = 0.45f * hh / (stop - start);
      Thread(dl, ImVec2(v.X(start), v.Y(f.y0 - 0.22f * hh)), ImVec2(v.X(to), v.Y(f.y0 - 0.22f * hh + slope * (to - start))), 0.9f * k, l, 1.0f);
    }
    return;
  }
  Placed p;
  p.x = (x0 + x1) * 0.5f;
  p.y = f.y0;
  p.dir = f.dir;
  p.sx = (x1 - x0) / static_cast<float>(std::max(1, g_fx_art[Piece::kDash].w));
  p.sy = 1.55f - 0.5f * std::min(1.0f, last / 0.06f);
  p.flash = last < 0.034f;
  p.gone = std::clamp((last - 0.07f) / 0.23f, 0.0f, 1.0f);
  p.spread = hh - 12.0f;
  DrawPiece(dl, v, Piece::kDash, p, l);
  for (int i = 0; i < 8; ++i) {  // needles torn off it, up and down to the edge of the box
    const uint32_t id = f.seed + 3100u + static_cast<uint32_t>(i) * 7u;
    const float t = (last - 0.02f * Rand01(id + 4u)) / 0.2f, side = i % 2 ? 1.0f : -1.0f;
    if (t < 0.0f || t > 1.0f) continue;
    const float go = 1.0f - (1.0f - t) * (1.0f - t), x = x0 + (x1 - x0) * (static_cast<float>(i) + 0.5f) / 8.0f + 26.0f * go * f.dir;
    const float y = f.y0 + side * (4.0f + (hh - 8.0f) * go), len = (30.0f + 34.0f * Rand01(id)) * (1.0f - 0.5f * t);
    Crescent(dl, ImVec2(v.X(x - len * 0.5f), v.Y(y)), ImVec2(v.X(x + len * 0.5f), v.Y(y)), 0.0f, 1.8f * k * (1.0f - t), Col(i % 3 ? l.mid : l.core, 1.0f - t * t));
  }
  for (int i = 0; i < 6; ++i) {
    const float n = static_cast<float>(i);
    Burst(dl, v, x0 + (x1 - x0) * (n + 0.5f) / 6.0f, f.y0, l, f.seed + 700u * static_cast<uint32_t>(i), 3, last - 0.012f * n, -1.57f, 3.4f, 280.0f);
  }
}

inline void DrawShot(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float k = v.Scale(), t = std::clamp((f.age - f.delay) / kTune.blade_shot_time, 0.0f, 1.0f);
  const ImVec2 p(v.X(f.x0), v.Y(f.y0)), q(v.X(f.x1), v.Y(f.y1));
  const ImVec2 c(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t);
  const float a = t < 0.85f ? 1.0f : (1.0f - t) / 0.15f;
  if (t > 0.0f) {
    const float back = std::max(0.0f, t - 0.10f);
    const ImVec2 o(p.x + (q.x - p.x) * back, p.y + (q.y - p.y) * back);
    Crescent(dl, o, c, 0.0f, 5 * k, Col(l.edge, 0.45f * a));
    Crescent(dl, o, c, 0.0f, 2.5f * k, Col(l.mid, 0.7f * a));
  } else {
    dl->AddCircle(p, 14 * k * (1.0f - f.age / std::max(f.delay, 0.01f)) + 1, Col(l.core, 0.7f), 20, 1.2f * k);
  }
  Blade(dl, v, f.x0 + (f.x1 - f.x0) * t, f.y0 + (f.y1 - f.y0) * t, std::atan2(q.y - p.y, q.x - p.x), a, l);
}

inline void DrawAwaken(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float k = v.Scale(), t = std::clamp(f.age / 0.6f, 0.0f, 1.0f), a = 1.0f - t * t;
  const ImVec2 p(v.X(f.x0), v.Y(f.y0));
  if (a > 0.0f) {
    for (int i = 0; i < 3; ++i) {
      const float n = static_cast<float>(i);
      dl->AddCircle(p, (14 + (60 + 30 * n) * t) * k, Col(i == 1 ? l.edge : l.mid, a), 48, (6 - n) * k * a + 1);
    }
    for (int i = 0; i < 7; ++i) {  // pillars of light
      const float x = p.x + (static_cast<float>(i) - 3) * 11 * k;
      const float h = (60 + 50 * Rand01(f.seed + static_cast<uint32_t>(i))) * k * std::sin(3.14f * t);
      dl->AddLine(ImVec2(x, p.y + 26 * k), ImVec2(x, p.y + 26 * k - h), Col(i % 2 ? l.core : l.mid, 0.7f * a), 2 * k);
    }
  }
  Burst(dl, v, f.x0, f.y0, l, f.seed, 34, f.age, 0.0f, 6.28f, 480.0f);
}

inline void DrawHit(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float s = std::clamp(f.x1, 0.5f, 2.0f), d = static_cast<float>(f.dir);
  if (f.age < 0.2f) {  // the cut across the enemy, with a small star
    Placed p;
    p.x = f.x0;
    p.y = f.y0;
    p.dir = f.dir;
    p.turn = 0.785f + (Rand01(f.seed) - 0.5f) * 1.2f - 0.5f;  // the picture runs from lower left to upper right
    p.sx = p.sy = (0.62f + 1.2f * f.age) * s;
    p.flash = f.age < 0.02f;
    p.gone = std::clamp((f.age - 0.04f) / 0.15f, 0.0f, 1.0f);
    p.spread = 5.0f;
    DrawPiece(dl, v, Piece::kHit, p, l);
  }
  Burst(dl, v, f.x0, f.y0, l, f.seed, s > 1.2f ? 14 : 7, f.age, d > 0 ? 0.0f : 3.1415927f, 2.4f, 330.0f * s);
}

inline void DrawSwing(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const float d = static_cast<float>(f.dir);
  for (int i = 0; i < 6; ++i) {  // off the tip as the slash comes round, top to front
    const float g = static_cast<float>(i) / 5.0f, ang = -1.1f + 1.6f * g;
    Burst(dl, v, f.x0 + d * std::cos(ang) * 46, f.y0 + std::sin(ang) * 26, l, f.seed + 400u * static_cast<uint32_t>(i), 3,
          f.age - 0.034f - 0.02f * g, f.dir > 0 ? ang + 0.9f : 3.1415927f - ang - 0.9f, 0.9f, 220.0f);
  }
}

inline void DrawFx(ImDrawList* dl, const View& v, const FxItem& f) {
  const SwordLook& l = LookOf(f.sword);
  const Fade fade(f.other);
  switch (f.kind) {
    case Fx::kDraw: DrawDraw(dl, v, f, l); break;
    case Fx::kPerfect: DrawPerfect(dl, v, f, l); break;
    case Fx::kFar: DrawFar(dl, v, f, l); break;
    case Fx::kDash: DrawDash(dl, v, f, l); break;
    case Fx::kShot: DrawShot(dl, v, f, l); break;
    case Fx::kAwaken: DrawAwaken(dl, v, f, l); break;
    case Fx::kHit: DrawHit(dl, v, f, l); break;
    case Fx::kSwing: DrawSwing(dl, v, f, l); break;
    default: break;
  }
}

// Orbiting blades and the awakened aura.
constexpr Rgb kAuraEdge{128, 196, 255}, kAuraMid{168, 216, 255}, kAuraCore{232, 247, 255};

// The awakened aura (Aura in sorin_moves_core.h): a pale blue flame whose licks and sparks take the
// sword's colour. It is drawn over him, so it is thin in the middle and bright along its edge.
inline void DrawAura(ImDrawList* dl, const View& v, const Aura& a, const SwordLook& l) {
  if (a.level <= 0.0f) return;
  const float k = v.Scale(), lv = a.level, breathe = 0.88f + 0.12f * std::sin(a.time * 4.2f);
  constexpr int kRows = 30, kCols = 7;
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  dl->PrimReserve((kRows - 1) * (kCols - 1) * 6, kRows * kCols);
  const unsigned int first = dl->_VtxCurrentIdx;
  for (int r = 0; r < kRows; ++r) {
    const float t = static_cast<float>(r) / (kRows - 1);
    float x, y;
    a.At(t, &x, &y);
    const float lh = a.Half(t, -1), rh = a.Half(t, 1), glow = 7.0f * (1.0f - 0.5f * t);
    const float fade = lv * breathe * std::min(1.0f, t * 5.0f + 0.25f) * (1.0f - 0.35f * t);
    const float px[kCols] = {x - lh - glow, x - lh, x - lh * 0.62f, x, x + rh * 0.62f, x + rh, x + rh + glow};
    const ImU32 col[kCols] = {Col(kAuraEdge, 0), Col(kAuraEdge, 0.78f * fade), Col(kAuraMid, 0.32f * fade),
                              Col(kAuraCore, 0.12f * fade), Col(kAuraMid, 0.32f * fade), Col(kAuraEdge, 0.78f * fade),
                              Col(kAuraEdge, 0)};
    for (int c = 0; c < kCols; ++c) dl->PrimWriteVtx(ImVec2(v.X(px[c]), v.Y(y)), uv, col[c]);
  }
  for (int r = 0; r + 1 < kRows; ++r) {
    for (int c = 0; c + 1 < kCols; ++c) {
      const unsigned int p = first + static_cast<unsigned int>(r * kCols + c);
      for (const unsigned int q : {p, p + 1, p + kCols + 1, p, p + kCols + 1, p + kCols}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(q));
    }
  }
  // Licks that leave the edge and burn out as they rise; they bend with the springs too.
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  for (int i = 0; i < 12; ++i) {
    const float n = static_cast<float>(i), cyc = a.time * (1.1f + 0.35f * Rand01(i * 7u + 3u)) + n * 0.381f;
    const float ph = cyc - std::floor(cyc);
    const uint32_t seed = static_cast<uint32_t>(i) * 31u + static_cast<uint32_t>(cyc) * 97u;
    const int side = i % 2 ? 1 : -1;
    const float t0 = 0.05f + 0.55f * Rand01(seed) + 0.30f * ph, len = 0.22f + 0.20f * Rand01(seed + 5u);
    const float out = 1.0f + 5.0f * std::sin(ph * 3.14159f), al = lv * std::sin(ph * 3.14159f);
    ImVec2 last_in, last_out;
    for (int q = 0; q <= 5; ++q) {
      const float u = static_cast<float>(q) / 5, t = t0 + len * u;
      float x, y;
      a.At(t, &x, &y);
      y -= std::max(0.0f, t - 1.0f) * 60.0f;
      const float e = a.Half(std::min(t, 1.0f), side) + out * std::sin(u * 2.4f), w = 3.4f * (1.0f - u) * std::min(1.0f, u * 3.0f + 0.3f);
      const ImVec2 in(v.X(x + side * (e - w)), v.Y(y)), ou(v.X(x + side * (e + w)), v.Y(y));
      if (q) {
        const ImU32 c = Col(i % 3 ? l.mid : kAuraCore, 0.85f * al * (1.0f - u * 0.7f));
        dl->AddTriangleFilled(last_in, last_out, ou, c);
        dl->AddTriangleFilled(last_in, ou, in, c);
      }
      last_in = in;
      last_out = ou;
    }
  }
  dl->Flags = flags;
  for (int i = 0; i < 9; ++i) {  // sparks carried up inside it
    const float n = static_cast<float>(i), cyc = a.time * 0.8f + n * 0.111f, ph = cyc - std::floor(cyc);
    float x, y;
    a.At(ph, &x, &y);
    x += std::sin(n * 2.4f + a.time * 2.0f) * (24.0f - 12.0f * ph);
    dl->AddCircleFilled(ImVec2(v.X(x), v.Y(y - 14.0f * ph)), (2.2f - 1.6f * ph) * k, Col(i % 2 ? kAuraCore : l.mid, lv * (1 - ph)));
  }
}

// The dancing ghost of his taunt, with two fainter echoes behind it. Everything here is drawn over the game,
// so when it passes behind him it only gets fainter.
inline void DrawGhost(ImDrawList* dl, const View& v, const GhostArt& art, const GhostDance& g, float x, float feet, int dir) {
  const float k = v.Scale();
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  constexpr float kEchoes[][2] = {{12.0f, 0.16f}, {6.0f, 0.28f}, {0.0f, 0.68f}};
  for (const auto& e : kEchoes) {
    const GhostSpot s = GhostAt(g, e[0], art.ticks);
    const auto* f = s.alpha > 0.0f ? art.At(g.tick - e[0]) : nullptr;
    if (!f) continue;
    const float a = e[1] * s.alpha * (1.0f - 0.55f * std::max(0.0f, s.depth));
    for (const GhostRun& r : f->runs) {
      const float light = static_cast<float>(r.light) / 255.0f;
      const Rgb c{static_cast<uint8_t>(70 + 170 * light), static_cast<uint8_t>(110 + 142 * light), static_cast<uint8_t>(165 + 90 * light)};
      const float x0 = x + s.x + static_cast<float>(dir > 0 ? r.x : -r.x - r.len), y0 = feet + s.y + static_cast<float>(r.y);
      dl->AddRectFilled(ImVec2(v.X(x0), v.Y(y0)), ImVec2(v.X(x0) + r.len * k, v.Y(y0) + k), Col(c, a * (0.5f + 0.5f * light)));
    }
  }
  dl->Flags = flags;
}

inline void DrawLasting(ImDrawList* dl, const View& v, float x, float y, int blades, float blade_age, bool awake,
                        float now_s, int sword) {
  const float k = v.Scale();
  const SwordLook& l = LookOf(sword);
  if (awake) {
    dl->AddEllipse(ImVec2(v.X(x), v.Y(y + 26)), ImVec2((26 + 2 * std::sin(now_s * 5)) * k, 5 * k), Col(l.mid, 0.45f), 0.0f,
                   32, 1.5f * k);
  }
  for (int i = 0; i < blades; ++i) {
    float bx, by;
    BladePos(x, y, blade_age, i, &bx, &by, blades);
    float ox = bx, oy = by;
    for (int j = 1; j <= 8; ++j) {  // the ribbon each blade leaves on its circle
      float tx, ty;
      BladePos(x, y, std::max(0.0f, blade_age - 0.022f * static_cast<float>(j)), i, &tx, &ty, blades);
      const float a = 1.0f - static_cast<float>(j) / 9.0f;
      dl->AddLine(ImVec2(v.X(ox), v.Y(oy)), ImVec2(v.X(tx), v.Y(ty)), Col(l.edge, 0.5f * a), 6 * k * a);
      dl->AddLine(ImVec2(v.X(ox), v.Y(oy)), ImVec2(v.X(tx), v.Y(ty)), Col(l.mid, 0.6f * a), 2 * k * a);
      ox = tx;
      oy = ty;
    }
    Blade(dl, v, bx, by, std::atan2(by - y, bx - x), 0.95f, l);
  }
}

}  // namespace harmony::sorin
