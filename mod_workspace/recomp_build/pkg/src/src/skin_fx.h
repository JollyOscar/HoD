// harmonyrecomp - sprite sheet retouches for palette skins (header-only, no game state).
//
// A player sprite sheet (.CSR) is 8752 bytes: a 560-byte header, then 128x128 pixels at 4 bits
// per pixel (row-major, even pixel in the high nibble, index 0 transparent). A skin's sheet fx
// rewrites palette indices in those pixels as the game reads the file, so a palette skin can
// recolor a part that shares its colors with another part (Soma's hair shares the coat ramp).
// Reference implementation + preview: mod_workspace/tools/skin_sheet_fx.py (same output).
// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src
//                   mod_workspace/tools/tests/skin_fx_test.cpp

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace harmony::skin_fx {

constexpr int kDim = 128;
constexpr size_t kCsrHeader = 560;
constexpr size_t kCsrPixelBytes = kDim * kDim / 2;
constexpr size_t kCsrFileSize = kCsrHeader + kCsrPixelBytes;

// Hair splits: the hair moves onto entries of its own so it can be recolored apart from the part
// it shares shades with. kSomaGreenHair is Soma's (also used by the Yuki Terumi skin).
enum Fx : int { kNone = 0, kSomaGreenHair = 1, kJonathanHair = 2, kRichterHair = 3, kShanoaHair = 4 };

// A generic hair split. Per figure (8-connected blob of >= 150 px), an anchor is taken from the
// face entries; hair = `hair_src` pixels within sqrt(r2) px of it and no more than `below` rows
// under it. Hair pixels are renumbered by hair_to (0 = keep), all other pixels by other_to (which
// merges two near-identical shades to free the entries the hair now uses).
struct HairSplit {
  int fx;
  int char_id;
  uint16_t face;        // entries of the face (anchor)
  uint16_t hair_src;    // entries the hair is drawn with
  uint16_t excl_hair;   // optional: entries only the hair uses ...
  uint16_t excl_other;  // ... and only the other part uses; shared pixels go to the nearer one
  // 0: centre of the face cluster that starts highest, at its top rows (a face over a bare chest).
  // 1: centre of the face cluster with the most `score` pixels within sqrt(r2) (skips raised fists).
  int anchor;
  uint16_t score;
  int r2;
  int below;
  // Anchor 1 only: a blob under piece_px pixels is a loose body part (the double-jump somersault
  // draws the head as its own piece, sometimes two heads in one blob), so every face cluster in it
  // with >= piece_score score pixels within sqrt(r2) anchors hair too. A piece under 150 px with
  // no face pixel, >= piece_score score pixels and at least half its pixels in hair_src is the back
  // of the head: all its hair-side shades are hair. 0 = off.
  int piece_px;
  int piece_score;
  // Anchor 0 only. small_fig: blobs from small_fig to 149 px anchor too (a loose head piece), but only
  // if their topmost face cluster has >= 5 px and a hair pixel >= 2 rows over its top row within 4
  // columns ("under hair"). extra_dx: frames drawn touching make one blob, so a face cluster under
  // hair is another head if it starts within extra_dy rows of the topmost one and >= extra_dx
  // columns from every head so far (side by side), or if the face pixels around its top match the
  // topmost face's (>= 80% overlap in a 13x11 window) and it is >= extra_dx columns or >= 8 rows
  // from every head so far (the same pose again, also stacked). 0 = off.
  int small_fig;
  int extra_dx;
  int extra_dy;
  uint8_t hair_to[16];
  uint8_t other_to[16];
  // The entries the hair ends up on, each with the original entry whose color it starts from
  // (and keeps for outfits that don't use the split). Up to 3, 0 = unused.
  uint8_t hair_entry[3];
  uint8_t hair_from[3];
};

// Mapped from every sprite sheet of each character (2026-12-20): see tools/skin_sheet_fx.py.
constexpr HairSplit kHairSplits[] = {
    // Jonathan: hair and skin share 8/9 (10 = hair only, 11 = skin only). 7 -> 6 and 14 -> 13 free
    // two entries: hair 8 -> 7, hair 9 -> 14.
    {kJonathanHair, 3, 1u << 11, (1u << 8) | (1u << 9) | (1u << 10), 1u << 10, 1u << 11, 1, 1u << 10, 144, 99,
     300, 2, 0, 0, 0,
     {0, 0, 0, 0, 0, 0, 0, 0, 7, 14, 0, 0, 0, 0, 0, 0},
     {0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 13, 0},
     {7, 14, 10}, {8, 9, 10}},
    // Richter: hair is the tunic's dark navy 7 with 6/14 highlights. 15 -> 13 and 4 -> 3 free two
    // entries: hair 7 -> 15, hair 6/14 -> 4.
    {kRichterHair, 5, (1u << 9) | (1u << 10) | (1u << 11) | (1u << 12), (1u << 6) | (1u << 7) | (1u << 14), 0, 0,
     0, 0, 64, 1, 0, 0, 0, 0, 0,
     {0, 0, 0, 0, 0, 0, 4, 15, 0, 0, 0, 0, 0, 0, 4, 0},
     {0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 13},
     {15, 4, 0}, {7, 14, 0}},
    // Shanoa: hair and legs share 11/12/13. 10 -> 9 and 8 -> 7 free two entries: hair 11 -> 10,
    // hair 12/13 -> 8. Her taunt, one idle frame and some attack frames are drawn touching another
    // frame (beside or under it), and one pose has a loose head piece: small_fig/extra_dx give
    // those heads their own anchor.
    {kShanoaHair, 6, (1u << 14) | (1u << 15), (1u << 11) | (1u << 12) | (1u << 13), 0, 0, 0, 0, 400, 6, 0, 0,
     100, 20, 3,
     {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 8, 8, 0, 0},
     {0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 9, 0, 0, 0, 0, 0},
     {10, 8, 0}, {11, 12, 0}},
};

// Hand-mapped hair, on top of the anchor rule: hair_src pixels inside a rect are hair, on the one
// vanilla sheet whose 16384 pixel indices hash (FNV-1a 64) to `sheet` (any other sheet is untouched).
// Only Shanoa's swept-hair slashes (f_rplay0a/0d/10/12) need it: a raised hand or the blade is her
// topmost face-coloured piece, the hair streams 20-30 px from her face, or a frame is drawn touching
// the one above. A rect with hair = false is never hair (it wins over every other rule).
// Same list as HAIR_RECTS in tools/skin_sheet_fx.py.
struct HairRect {
  int fx;
  uint64_t sheet;
  int x0, y0, x1, y1;  // inclusive
  bool hair = true;
};
constexpr HairRect kHairRects[] = {
    // f_rplay0a
    {kShanoaHair, 0x9D214E260C4CA4BEull, 4, 5, 30, 21},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 21, 48, 47, 61},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 35, 62, 41, 64},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 100, 116, 127, 127},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 64, 3, 76, 17},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 103, 2, 116, 16},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 76, 55, 79, 57},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 115, 59, 118, 61},
    {kShanoaHair, 0x9D214E260C4CA4BEull, 102, 49, 109, 49},
    // f_rplay0d
    {kShanoaHair, 0x44F043E91CEA8D70ull, 4, 5, 30, 21},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 5, 64, 31, 77},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 20, 78, 25, 80},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 105, 79, 119, 82},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 100, 116, 127, 127},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 64, 3, 76, 17},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 103, 2, 116, 16},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 68, 39, 71, 41},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 106, 43, 109, 45},
    // f_rplay0d: a frame's top hair row (touching the feet above); in the unused lower half (no
    // frame of p_rplay.opd draws rows 64-100) two loose strands + the lying-down frame's legs
    {kShanoaHair, 0x44F043E91CEA8D70ull, 95, 33, 100, 33},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 70, 71, 70, 72},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 95, 75, 95, 78},
    {kShanoaHair, 0x44F043E91CEA8D70ull, 44, 83, 75, 95, false},
    // f_rplay10
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 86, 110, 96, 124},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 104, 110, 127, 124},
    // f_rplay10: the first frame's hair below the anchor's reach (mass down her back, the strand
    // down her spine, the loops), two swept tips
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 10, 21, 18, 29},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 26, 21, 27, 23},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 21, 24, 24, 29},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 31, 21, 32, 26},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 86, 12, 86, 12},
    {kShanoaHair, 0xFD01FDAF8CD4E643ull, 124, 7, 124, 7},
    // f_rplay12
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 40, 40, 60, 63},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 60, 63, 65, 65},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 80, 40, 98, 56},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 80, 57, 87, 59},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 44, 86, 69, 102},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 78, 86, 101, 102},
    // f_rplay12: a swept tip, a strand beside a face down to the neck, the hair over the shoulder of
    // the front-facing standing frame, a frame's top hair rows (under the feet of the one above)
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 23, 1, 24, 1},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 88, 22, 91, 23},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 109, 57, 117, 61},
    {kShanoaHair, 0xF5A9D4E01F6A3DFCull, 8, 85, 20, 88},
};

inline const HairSplit* FindHairSplit(int fx) {
  for (const auto& h : kHairSplits) {
    if (h.fx == fx) return &h;
  }
  return nullptr;
}

namespace detail {

// 8-connected components of pixels where pred(idx) is true, in scan order (first pixel order),
// each listed in depth-first visiting order. Matches the Python reference exactly.
template <typename Pred>
std::vector<std::vector<int>> Components(const std::array<uint8_t, kDim * kDim>& idx, Pred pred) {
  std::vector<std::vector<int>> out;
  std::vector<uint8_t> seen(kDim * kDim, 0);
  std::vector<int> stack;
  for (int s = 0; s < kDim * kDim; ++s) {
    if (!pred(idx[s]) || seen[s]) continue;
    std::vector<int> comp;
    stack.assign(1, s);
    seen[s] = 1;
    while (!stack.empty()) {
      const int p = stack.back();
      stack.pop_back();
      comp.push_back(p);
      const int x = p % kDim, y = p / kDim;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if (nx < 0 || ny < 0 || nx >= kDim || ny >= kDim) continue;
          const int q = ny * kDim + nx;
          if (!seen[q] && pred(idx[q])) {
            seen[q] = 1;
            stack.push_back(q);
          }
        }
      }
    }
    out.push_back(std::move(comp));
  }
  return out;
}

inline bool IsSomaSkin(uint8_t v) { return v == 9 || v == 11 || v == 13; }
inline bool IsSomaRamp(uint8_t v) { return (v >= 2 && v <= 8) || v == 12; }

// Soma's hair: for every figure (8-connected sprite blob of >= 150 px), the face is its skin
// cluster with the smallest mean y; hair = coat-ramp pixels of that figure within sqrt(30) px of
// the face's centre and no lower than one row under it. Hair light shades (2, 3, 12) -> 12,
// mid shades (4, 5, 6) -> 11, dark shades (7, 8) stay. Elsewhere 11 -> 9 and 12 -> 2, so
// entries 11 and 12 are left to the hair alone.
inline void SomaGreenHair(std::array<uint8_t, kDim * kDim>& idx) {
  const auto figs = Components(idx, [](uint8_t v) { return v != 0; });
  std::vector<int> fig_of(kDim * kDim, -1);
  for (size_t f = 0; f < figs.size(); ++f) {
    if (figs[f].size() < 150) continue;
    for (int p : figs[f]) fig_of[p] = static_cast<int>(f);
  }
  // Skin clusters never cross figures (a figure is a whole connected blob).
  const auto skins = Components(idx, IsSomaSkin);
  std::vector<uint8_t> hair(kDim * kDim, 0);
  for (size_t f = 0; f < figs.size(); ++f) {
    if (figs[f].size() < 150) continue;
    const std::vector<int>* face = nullptr;
    double face_cy = 0.0;
    for (const auto& c : skins) {
      if (fig_of[c.front()] != static_cast<int>(f)) continue;
      double sy = 0.0;
      for (int p : c) sy += p / kDim;
      const double cy = sy / static_cast<double>(c.size());
      if (!face || cy < face_cy) {  // strict: ties keep the earlier cluster (stable sort)
        face = &c;
        face_cy = cy;
      }
    }
    if (!face) continue;
    double sx = 0.0;
    for (int p : *face) sx += p % kDim;
    const double cx = sx / static_cast<double>(face->size());
    for (int p : figs[f]) {
      const int x = p % kDim, y = p / kDim;
      const double ddx = x - cx, ddy = y - face_cy;
      if (IsSomaRamp(idx[p]) && ddx * ddx + ddy * ddy <= 30.0 && y <= face_cy + 1.0) hair[p] = 1;
    }
  }
  for (int i = 0; i < kDim * kDim; ++i) {
    uint8_t& v = idx[i];
    if (hair[i]) {
      if (v == 2 || v == 3 || v == 12) v = 12;
      else if (v == 4 || v == 5 || v == 6) v = 11;
    } else if (v == 11) {
      v = 9;
    } else if (v == 12) {
      v = 2;
    }
  }
}

// Shared pixels (in `shared`) take the label of the nearest pixel of `a` (1) or `b` (2), by an
// 8-neighbour breadth-first walk through shared pixels; a/b pixels themselves get their label.
inline std::vector<uint8_t> NearestLabel(const std::array<uint8_t, kDim * kDim>& idx, uint16_t a,
                                         uint16_t b, uint16_t shared) {
  std::vector<uint8_t> lab(kDim * kDim, 0);
  std::vector<int> dist(kDim * kDim, 1 << 30);
  std::deque<int> q;
  for (int i = 0; i < kDim * kDim; ++i) {
    if ((a >> idx[i]) & 1u) {
      lab[i] = 1;
      dist[i] = 0;
      q.push_back(i);
    } else if ((b >> idx[i]) & 1u) {
      lab[i] = 2;
      dist[i] = 0;
      q.push_back(i);
    }
  }
  while (!q.empty()) {
    const int p = q.front();
    q.pop_front();
    const int x = p % kDim, y = p / kDim;
    for (int dy = -1; dy <= 1; ++dy) {
      for (int dx = -1; dx <= 1; ++dx) {
        const int nx = x + dx, ny = y + dy;
        if (nx < 0 || ny < 0 || nx >= kDim || ny >= kDim) continue;
        const int r = ny * kDim + nx;
        if (((shared >> idx[r]) & 1u) && dist[r] > dist[p] + 1) {
          dist[r] = dist[p] + 1;
          lab[r] = lab[p];
          q.push_back(r);
        }
      }
    }
  }
  return lab;
}

inline void ApplyHairSplit(const HairSplit& h, std::array<uint8_t, kDim * kDim>& idx) {
  const auto figs = Components(idx, [](uint8_t v) { return v != 0; });
  std::vector<int> fig_of(kDim * kDim, -1);
  std::vector<int> fig_any(kDim * kDim, -1);  // every blob, also the small ones
  const size_t min_fig = h.small_fig > 0 ? static_cast<size_t>(h.small_fig) : 150;
  for (size_t f = 0; f < figs.size(); ++f) {
    for (int p : figs[f]) {
      fig_any[p] = static_cast<int>(f);
      if (figs[f].size() >= min_fig) fig_of[p] = static_cast<int>(f);
    }
  }
  // Anchor per figure (see HairSplit::anchor), plus head-piece anchors (HairSplit::piece_px).
  std::vector<int> best_key(figs.size(), 0);
  std::vector<double> ax(figs.size(), 0.0), ay(figs.size(), 0.0);
  std::vector<uint8_t> has(figs.size(), 0);
  std::vector<uint8_t> tried(figs.size(), 0);  // small_fig blobs whose topmost face failed
  struct ExtraHead {
    double x, y;
    int top;  // its hair starts no higher than this row
  };
  std::vector<std::vector<ExtraHead>> extra(figs.size());  // extra_dx heads
  std::vector<std::vector<std::pair<int, int>>> first_shape(figs.size());  // topmost face window
  // Face pixels of figure f in a 13x11 window under p0, relative to p0, sorted.
  auto face_window = [&](int f, int p0) {
    std::vector<std::pair<int, int>> w;
    const int x0 = p0 % kDim, y0 = p0 / kDim;
    for (int p : figs[f]) {
      const int dx = p % kDim - x0, dy = p / kDim - y0;
      if (((h.face >> idx[p]) & 1u) && dx >= -6 && dx <= 6 && dy >= 0 && dy <= 10) w.emplace_back(dx, dy);
    }
    std::sort(w.begin(), w.end());
    return w;
  };
  auto same_face = [](const std::vector<std::pair<int, int>>& a, const std::vector<std::pair<int, int>>& b) {
    size_t i = 0, j = 0, both = 0;
    while (i < a.size() && j < b.size()) {
      if (a[i] == b[j]) {
        ++both;
        ++i;
        ++j;
      } else if (a[i] < b[j]) {
        ++i;
      } else {
        ++j;
      }
    }
    const size_t any = a.size() + b.size() - both;
    return 5 * both >= 4 * any;
  };
  auto hair_over = [&](int f, double cx, int my) {
    for (int p : figs[f]) {
      if (((h.hair_src >> idx[p]) & 1u) && p / kDim <= my - 2 && std::abs(p % kDim - cx) <= 4.0) return true;
    }
    return false;
  };
  std::vector<int> score_px;
  if (h.anchor == 1) {
    for (int i = 0; i < kDim * kDim; ++i) {
      if ((h.score >> idx[i]) & 1u) score_px.push_back(i);
    }
  }
  const auto faces = Components(idx, [&](uint8_t v) { return ((h.face >> v) & 1u) != 0; });
  std::vector<std::vector<std::pair<double, double>>> pieces(figs.size());
  for (const auto& c : faces) {
    if (h.anchor == 1 && h.piece_px > 0 &&
        figs[fig_any[c.front()]].size() < static_cast<size_t>(h.piece_px)) {
      const int fa = fig_any[c.front()];
      double sx = 0.0, sy = 0.0;
      for (int p : c) {
        sx += p % kDim;
        sy += p / kDim;
      }
      const double cx = sx / static_cast<double>(c.size()), cy = sy / static_cast<double>(c.size());
      int sc = 0;
      for (int i : score_px) {
        if (fig_any[i] != fa) continue;
        const double ddx = i % kDim - cx, ddy = i / kDim - cy;
        if (ddx * ddx + ddy * ddy <= h.r2) ++sc;
      }
      if (sc >= h.piece_score) pieces[fa].emplace_back(cx, cy);
    }
    const int f = fig_of[c.front()];
    if (f < 0) continue;
    if (h.anchor == 0) {
      if (c.size() < 3) continue;
      int my = kDim;
      for (int p : c) my = std::min(my, p / kDim);
      double sx = 0.0;
      int n = 0;
      for (int p : c) {
        if (p / kDim <= my + 3) {
          sx += p % kDim;
          ++n;
        }
      }
      const double cx = sx / n;
      if (figs[f].size() < 150 && !has[f]) {
        if (tried[f] || c.size() < 5 || !hair_over(f, cx, my)) {
          tried[f] = 1;
          continue;
        }
      }
      if (h.extra_dx > 0 && has[f]) {
        // Components come in scan order, so the first face of a figure is its topmost one.
        bool side = my <= best_key[f] + h.extra_dy && std::abs(cx - ax[f]) >= h.extra_dx;
        bool twin_far = std::abs(cx - ax[f]) >= h.extra_dx || std::abs(my + 2 - ay[f]) >= 8.0;
        for (const auto& e : extra[f]) {
          side = side && std::abs(cx - e.x) >= h.extra_dx;
          twin_far = twin_far && (std::abs(cx - e.x) >= h.extra_dx || std::abs(my + 2 - e.y) >= 8.0);
        }
        const bool twin = twin_far && same_face(face_window(f, c.front()), first_shape[f]);
        if ((side || twin) && hair_over(f, cx, my)) {
          // Its hair rises no higher over its face than the topmost head's does over its own
          // (keeps a stacked frame's head off the feet of the frame above it).
          int fig_top = kDim;
          for (int p : figs[f]) fig_top = std::min(fig_top, p / kDim);
          extra[f].push_back({cx, my + 2.0, my - (best_key[f] - fig_top)});
        }
        continue;
      }
      if (has[f]) continue;
      if (h.extra_dx > 0) first_shape[f] = face_window(f, c.front());
      has[f] = 1;
      best_key[f] = my;
      ax[f] = cx;
      ay[f] = my + 2;
    } else {
      double sx = 0.0, sy = 0.0;
      for (int p : c) {
        sx += p % kDim;
        sy += p / kDim;
      }
      const double cx = sx / static_cast<double>(c.size()), cy = sy / static_cast<double>(c.size());
      int sc = 0;
      for (int i : score_px) {
        if (fig_of[i] != f) continue;
        const double ddx = i % kDim - cx, ddy = i / kDim - cy;
        if (ddx * ddx + ddy * ddy <= h.r2) ++sc;
      }
      if (has[f] && sc <= best_key[f]) continue;
      has[f] = 1;
      best_key[f] = sc;
      ax[f] = cx;
      ay[f] = cy;
    }
  }
  std::vector<uint8_t> base;
  if (h.excl_hair) base = NearestLabel(idx, h.excl_hair, h.excl_other, h.hair_src);
  std::vector<uint8_t> back(figs.size(), 0);
  if (h.anchor == 1 && h.piece_px > 0 && h.excl_hair) {
    for (size_t f = 0; f < figs.size(); ++f) {
      if (figs[f].size() >= 150) continue;
      int n_face = 0, n_score = 0, n_src = 0;
      for (int p : figs[f]) {
        n_face += (h.face >> idx[p]) & 1u;
        n_score += (h.score >> idx[p]) & 1u;
        n_src += (h.hair_src >> idx[p]) & 1u;
      }
      back[f] = n_face == 0 && n_score >= h.piece_score && 2 * n_src >= static_cast<int>(figs[f].size());
    }
  }
  uint64_t sheet = 0xCBF29CE484222325ull;
  for (uint8_t v : idx) sheet = (sheet ^ v) * 0x100000001B3ull;
  std::vector<const HairRect*> rects;
  for (const auto& r : kHairRects) {
    if (r.fx == h.fx && r.sheet == sheet) rects.push_back(&r);
  }
  for (int i = 0; i < kDim * kDim; ++i) {
    uint8_t& v = idx[i];
    bool hair = false;
    if ((h.hair_src >> v) & 1u) {
      const int f = fig_of[i];
      const bool cand = h.excl_hair ? base[i] == 1 : true;
      auto within = [&](double x0, double y0) {
        const double ddx = i % kDim - x0, ddy = i / kDim - y0;
        return ddx * ddx + ddy * ddy <= h.r2 && i / kDim <= y0 + h.below;
      };
      bool in_rect = false, no_hair = false;
      for (const HairRect* r : rects) {
        const int x = i % kDim, y = i / kDim;
        const bool in = x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
        (r->hair ? in_rect : no_hair) |= in;
      }
      if (no_hair) {
        hair = false;
      } else if (cand && (back[fig_any[i]] || in_rect)) {
        hair = true;
      } else if (cand) {
        for (const auto& [px, py] : pieces[fig_any[i]]) hair = hair || within(px, py);
        if (f >= 0 && has[f]) {
          hair = hair || within(ax[f], ay[f]);
          for (const auto& e : extra[f]) hair = hair || (i / kDim >= e.top && within(e.x, e.y));
        }
      }
    }
    if (hair) {
      if (h.hair_to[v]) v = h.hair_to[v];
    } else if (h.other_to[v]) {
      v = h.other_to[v];
    }
  }
}

}  // namespace detail

// Applies `fx` to a sheet's 8192 pixel bytes in place.
inline void ApplyToPixels(int fx, uint8_t* px) {
  if (fx == kNone || !px) return;
  std::array<uint8_t, kDim * kDim> idx{};
  for (int i = 0; i < kDim * kDim; ++i) {
    const uint8_t b = px[i / 2];
    idx[i] = (i & 1) ? static_cast<uint8_t>(b & 15u) : static_cast<uint8_t>(b >> 4);
  }
  switch (fx) {
    case kSomaGreenHair: detail::SomaGreenHair(idx); break;
    default:
      if (const HairSplit* h = FindHairSplit(fx)) {
        detail::ApplyHairSplit(*h, idx);
        break;
      }
      return;
  }
  for (size_t i = 0; i < kCsrPixelBytes; ++i) {
    px[i] = static_cast<uint8_t>(((idx[2 * i] & 15u) << 4) | (idx[2 * i + 1] & 15u));
  }
}

}  // namespace harmony::skin_fx
