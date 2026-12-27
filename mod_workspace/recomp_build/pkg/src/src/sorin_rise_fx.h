// How Sorin's rising cut looks: one tall crescent that grows from the ground with the point of his sword, in the
// colours of the sword he holds. As wide and as high as its damage boxes (sorin_rise_core.h). Drawing only.
#pragma once

#include "sorin_moves_fx.h"
#include "sorin_level9_core.h"
#include "sorin_rise_core.h"

namespace harmony::sorin {

// f.x0, f.y0 = his middle as he pressed the button.
inline void DrawRise(ImDrawList* dl, const View& v, const FxItem& f, const SwordLook& l) {
  const auto& t = rise::kTune;
  const float k = v.Scale(), d = static_cast<float>(f.dir), feet = f.y0 + 20.5f, age = f.age;
  const float launch = rise::kLaunchTick * rise::kTick, end = rise::kEndTick * rise::kTick;
  const float up = age - launch;

  // The ground lets him go: wind to both sides, and what flies off his sword.
  if (const float s = up / 0.24f; s >= 0.0f && s < 1.0f) {
    const float a = 1.0f - s, go = 1.0f - a * a, y = v.Y(feet);
    for (const float side : {-1.0f, 1.0f}) {
      const float near = v.X(f.x0 + side * (5.0f + 20.0f * go)), far = v.X(f.x0 + side * (14.0f + 38.0f * go));
      Crescent(dl, ImVec2(near, y), ImVec2(far, y), -side * 1.0f * k, -side * 3.5f * k * a, Col(l.mid, 0.6f * a));
      Crescent(dl, ImVec2(near, y), ImVec2(far, y), 0.0f, -side * 1.5f * k * a, Col(l.core, 0.8f * a));
    }
  }
  // Streaks of air under him while he flies.
  if (up > 0.0f && age < end + 0.10f) {
    const float a = std::min(1.0f, (end + 0.10f - age) / 0.10f), top = feet - rise::HeightAt(age) + 6.0f;
    constexpr float kAir[][2] = {{-13.0f, 34.0f}, {-5.0f, 58.0f}, {4.0f, 42.0f}};  // beside him, length
    for (const auto& w : kAir) {
      const float x = v.X(f.x0 + d * w[0]), low = std::min(feet, top + w[1]);
      if (low > top) Crescent(dl, ImVec2(x, v.Y(top)), ImVec2(x, v.Y(low)), 0.0f, 2.2f * k, Col(l.mid, 0.55f * a));
    }
  }

  const FxPicture& pic = g_fx_art[Piece::kRise];
  if (pic.w && up >= -rise::kTick) {
    Placed p;
    p.x = f.x0 + d * 0.5f * (t.front + t.back);
    p.y = feet - 0.5f * rise::kTop;
    p.dir = f.dir;
    p.sx = (t.front - t.back) / static_cast<float>(pic.w);
    p.sy = rise::kTop / static_cast<float>(pic.h);
    p.how = Break::kRise;
    p.to = rise::DrawnTo(age);
    const float last = age - rise::kCuts[std::size(rise::kCuts) - 1].from * rise::kTick;
    p.flash = up < 0.034f || (last >= 0.0f && last < 0.034f);
    p.gone = std::clamp((age - end + 0.03f) / 0.22f, 0.0f, 1.0f);
    DrawPiece(dl, v, Piece::kRise, p, l);
  }
  const float ahead = f.dir > 0 ? -1.1f : -2.04f;
  const std::span<const rise::Cut> cuts = level9::Rise(f.nine);
  for (size_t i = 0; i < cuts.size(); ++i) {
    const float at = static_cast<float>(cuts[i].from + 1) * rise::kTick;
    const float y = feet - rise::kTop * std::min(0.92f, rise::DrawnTo(at));
    Burst(dl, v, f.x0 + d * 0.75f * t.front, y, l, f.seed + 1700u * static_cast<uint32_t>(i), i > 0 && i + 1 < cuts.size() ? 4 : 9, age - at, ahead, 1.5f, 380.0f);
  }
}

}  // namespace harmony::sorin
