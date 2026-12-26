// How Sorin's ultimate looks (rules and times: sorin_ultimate_core.h), in the colours of the sword he holds.
// Drawing only, included by sorin_moves.cpp after sorin_moves_fx.h. The darkness and the flash are for his own
// player's screen only; teammates see fewer and fainter lines, as with all his effects.

#pragma once

#include "sorin_moves_fx.h"
#include "sorin_ultimate_core.h"

namespace harmony::sorin {

// A diamond of the awakened form under his feet: an empty frame, or a lit stone. All five = they glitter in turn.
inline void DrawBright(ImDrawList* dl, ImVec2 c, float k, bool lit, bool full, float now, const SwordLook& l) {
  const auto stone = [&](float r, ImU32 col) {
    dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), col);
  };
  stone(6.2f * k, Col(l.edge, lit ? 0.55f : 0.35f));
  stone(5.0f * k, lit ? Col(l.mid, 1.0f) : IM_COL32(8, 12, 22, 200));
  if (!lit) return;
  stone(2.7f * k, Col(l.core, 1.0f));
  if (!full) return;
  const float beat = now * 1.6f - std::floor(now * 1.6f);
  if (beat < 0.4f) Shine(dl, c, 0.5f * std::sin(beat / 0.4f * 3.1415927f), k, 0.0f, l, 0.95f);
}

inline void DrawUltimate(ImDrawList* dl, const View& v, const FxItem& f) {
  using namespace ultimate;
  const auto& t = ultimate::kTune;
  const SwordLook& l = LookOf(f.sword);
  const Fade fade(f.other);
  const float age = f.age, k = v.Scale(), d = static_cast<float>(f.dir), open = age - t.burst;
  const Rect area = Area(f.x0, f.y0);
  const float mid = (area.y0 + area.y1) * 0.5f;
  const auto at = [&](float x, float y) { return ImVec2(v.X(x), v.Y(y)); };
  const auto ramp = [](float now, float from, float to) { return std::clamp((now - from) / (to - from), 0.0f, 1.0f); };

  // The room goes dark while he cuts, darker in the silence, and is lit up again as the lines open.
  if (!f.other) {
    const ImVec2 a(v.win_x, v.win_y), b(v.win_x + v.win_w, v.win_y + v.win_h);
    const float dark = (0.34f * ramp(age, 0.0f, 0.35f) + 0.22f * ramp(age, kCuts[kCutCount - 1], t.hush + 0.08f)) *
                       (1.0f - ramp(open, 0.0f, 0.30f));
    if (dark > 0.0f) dl->AddRectFilled(a, b, IM_COL32(4, 5, 14, static_cast<int>(dark * 255.0f)));
    if (open >= 0.0f && open < 0.16f) dl->AddRectFilled(a, b, Col(l.core, 0.26f * (1.0f - open / 0.16f)));
  }

  // He takes the hilt: his five diamonds run into the sheath and a ring closes on it.
  const ImVec2 hilt(v.X(f.x0 + d * kSheathStand.x), v.Y(f.y0 + kSheathStand.y));
  if (const float g = age / kCuts[0]; g < 1.0f) {
    const float in = g * g;
    dl->AddCircle(hilt, (74.0f * (1.0f - in) + 4.0f) * k, Col(l.mid, 0.25f + 0.6f * g), 48, 1.6f * k);
    for (int i = 0; i < t.cost; ++i) {
      const float turn = 1.2566f * static_cast<float>(i) - 1.5708f + 3.2f * in, r = 58.0f * (1.0f - in) * k;
      DrawBright(dl, ImVec2(hilt.x + std::cos(turn) * r, hilt.y + std::sin(turn) * r), k * (1.0f - 0.5f * in), true, false, 0.0f, l);
    }
  }

  // The cuts. Each one flashes from edge to edge and leaves a thin line hanging in the air.
  for (int i = 0; i < kCutCount; ++i) {
    if (f.other && i % 4 >= 2) continue;  // a friend's: about half of them, still leaning both ways
    const float since = age - kCuts[i];
    if (since < 0.0f) break;
    const Line c = CutLine(i, f.seed, f.x0, f.y0);
    const ImVec2 a = at(c.x0, c.y0), b = at(c.x1, c.y1);
    if (const float s = since / 0.13f; s < 1.0f) {
      const float w = (i % 3 == 0 ? 12.0f : 8.5f) * k * (1.0f - s * s), grow = std::min(1.0f, 0.35f + 5.0f * s);
      Cut(dl, a, ImVec2(a.x + (b.x - a.x) * grow, a.y + (b.y - a.y) * grow), (i % 2 ? 5.0f : -5.0f) * k, w, l, 1.0f - s * s);
      Burst(dl, v, (c.x0 + c.x1) * 0.5f, (c.y0 + c.y1) * 0.5f, l, f.seed + 300u * static_cast<uint32_t>(i), 4, since,
            std::atan2(c.y1 - c.y0, c.x1 - c.x0), 0.7f, 520.0f);
    }
    if (open < 0.0f) {
      // In the silence the lines go thin and white, and tremble just before they give.
      const float calm = ramp(age, t.hush, t.burst), tense = calm * calm * calm;
      const float shake = 1.6f * tense * k * std::sin(age * 170.0f + 2.1f * static_cast<float>(i));
      const ImVec2 p(a.x, a.y + shake), q(b.x, b.y - shake);
      Crescent(dl, p, q, -1.6f * k, 3.2f * k, Col(l.edge, 0.42f));
      Crescent(dl, p, q, -0.6f * k, 1.2f * k, Col(calm > 0.0f ? l.core : l.mid, 0.70f + 0.30f * tense));
      if (const float run = (age - t.hush - 0.012f * static_cast<float>(i)) / 0.22f; run > 0.0f && run < 1.0f) {  // a glint runs along each
        Shine(dl, ImVec2(p.x + (q.x - p.x) * run, p.y + (q.y - p.y) * run), 0.42f, k, std::atan2(q.y - p.y, q.x - p.x), l, 1.0f - run);
      }
      continue;
    }
    // The click: every line is torn open, dark inside with burning lips, and closes again.
    const float late = open - 0.004f * static_cast<float>(i);
    const float wide = ramp(late, 0.0f, 0.05f) * (1.0f - ramp(late, 0.10f, 0.34f)), gone = 1.0f - ramp(late, 0.22f, 0.40f);
    if (gone <= 0.0f || late < 0.0f) continue;
    const float gap = 7.0f * k * wide, lip = (1.2f + 2.6f * wide) * k;
    const Rgb deep{static_cast<uint8_t>(l.edge.r / 7), static_cast<uint8_t>(l.edge.g / 7), static_cast<uint8_t>(l.edge.b / 7)};
    Crescent(dl, a, b, -gap, 2.0f * gap, Col(deep, 0.85f * gone));
    for (const float s : {-1.0f, 1.0f}) {
      Crescent(dl, a, b, s * gap, s * lip * 2.6f, Col(l.edge, 0.30f * gone));
      Crescent(dl, a, b, s * gap, s * lip * 1.7f, Col(l.mid, 0.85f * gone));
      Crescent(dl, a, b, s * gap, s * lip * 0.7f, Col(l.core, gone));
    }
    for (int j = 1; j <= 3; ++j) {  // light thrown off along the whole of it
      const float u = 0.25f * static_cast<float>(j);
      Burst(dl, v, c.x0 + (c.x1 - c.x0) * u, c.y0 + (c.y1 - c.y0) * u, l, f.seed + 9000u + 300u * static_cast<uint32_t>(i) + 40u * static_cast<uint32_t>(j),
            3, late, 0.0f, 6.28f, 430.0f);
    }
  }
  if (open < 0.0f) return;

  // The guard clicks: a star at the sheath, and a ring that runs out to the edge of what was hit.
  if (const float s = open / 0.34f; s < 1.0f) Shine(dl, hilt, std::min(1.0f, 0.6f + 5.0f * s) * (1.0f - 0.4f * s), 1.9f * k, 0.12f * d, l, 1.0f - s * s);
  if (const float s = open / 0.42f; s < 1.0f) {
    const float go = 1.0f - (1.0f - s) * (1.0f - s) * (1.0f - s);
    dl->AddEllipse(at(f.x0, mid), ImVec2(t.half_w * go * k, (area.y1 - area.y0) * 0.5f * go * k), Col(l.mid, 0.8f * (1.0f - s)), 0.0f, 72,
                   (7.0f * (1.0f - s) + 1.0f) * k);
    dl->AddEllipse(at(f.x0, mid), ImVec2(t.half_w * 0.8f * go * k, (area.y1 - area.y0) * 0.4f * go * k), Col(l.core, 0.6f * (1.0f - s)), 0.0f, 72,
                   2.0f * k);
  }
  // The last hit: one level cut through everything, from edge to edge.
  const float last = open - (LastBeat(kBeats) - t.burst);
  if (const float s = last / 0.26f; s >= 0.0f && s < 1.0f) {
    const float grow = std::min(1.0f, 0.3f + 7.0f * s), w = 30.0f * k * (1.0f - s * s), half = t.half_w * grow;
    Cut(dl, at(f.x0 - half, mid), at(f.x0 + half, mid), -0.5f * w, w, l, 1.0f - s * s);
    Shine(dl, at(f.x0, mid), 1.0f, 2.6f * k * (1.0f - 0.5f * s), 0.0f, l, 1.0f - s * s);
  }
  Burst(dl, v, f.x0, mid, l, f.seed + 20000u, 40, last, 0.0f, 6.28f, 760.0f);
}

}  // namespace harmony::sorin
