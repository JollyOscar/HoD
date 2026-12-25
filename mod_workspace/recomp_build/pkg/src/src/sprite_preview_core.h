// Which figures of a character's first sprite sheet the palette previews show (F6 > Character > Color
// Palettes, the Customization page, the aura preview), without the game (offline test:
// mod_workspace/tools/tests/sprite_preview_core_test.cpp).
//
// A sheet is 128x128 palette indices (0 = empty). The game's own characters keep their standing
// animation on sheet 0 as separate figures, so the preview takes every standing-sized blob of a
// similar size as one frame (FindFigures). Sorin's sheets are packed by tools/build_sorin_art.py: his
// standing picture (frame 1) always goes first, at the top left of sheet 0, and the rest of the sheet
// holds pieces of other pictures, slashes included. His standing picture is 43 px wide with the
// sheath, wider than the 40 px the size rule allows, so that rule picked a slash. FindCornerFigure
// takes the figure at the top left instead, whatever its size.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace harmony::sprite_preview {

constexpr int kDim = 128;
using Box = std::array<int, 4>;  // x0, y0, x1, y1 (exclusive)

struct Figures {
  std::vector<Box> frames;
  int frame_w = 0;
  int frame_h = 0;
};

struct Blob {
  Box box;
  int pixels;
};

// Connected blobs (8-neighbour) of a kDim x kDim sheet, in scan order.
inline std::vector<Blob> FindBlobs(const uint8_t* idx) {
  std::vector<Blob> out;
  std::vector<uint8_t> seen(kDim * kDim, 0);
  std::vector<int> stack;
  for (int y = 0; y < kDim; ++y) {
    for (int x = 0; x < kDim; ++x) {
      if (!idx[y * kDim + x] || seen[y * kDim + x]) continue;
      int x0 = x, x1 = x, y0 = y, y1 = y, n = 0;
      stack.assign(1, y * kDim + x);
      seen[y * kDim + x] = 1;
      while (!stack.empty()) {
        const int c = stack.back();
        stack.pop_back();
        ++n;
        const int cx = c % kDim, cy = c / kDim;
        x0 = std::min(x0, cx); x1 = std::max(x1, cx);
        y0 = std::min(y0, cy); y1 = std::max(y1, cy);
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int nx = cx + dx, ny = cy + dy;
            if (nx < 0 || ny < 0 || nx >= kDim || ny >= kDim) continue;
            const int ni = ny * kDim + nx;
            if (idx[ni] && !seen[ni]) {
              seen[ni] = 1;
              stack.push_back(ni);
            }
          }
        }
      }
      out.push_back({{x0, y0, x1 + 1, y1 + 1}, n});
    }
  }
  return out;
}

// The game's own characters: standing-figure sized blobs, the first one (top rows first, then left)
// and up to 7 more of about its size as the idle animation.
inline Figures FindFigures(const uint8_t* idx) {
  Figures r;
  std::vector<Box> figs;
  for (const Blob& b : FindBlobs(idx)) {
    const int w = b.box[2] - b.box[0], h = b.box[3] - b.box[1];
    if (h >= 36 && h <= 72 && w >= 10 && w <= 40 && b.pixels >= 150) figs.push_back(b.box);
  }
  if (figs.empty()) return r;
  std::stable_sort(figs.begin(), figs.end(), [](const Box& a, const Box& b) {
    return (a[1] / 16 != b[1] / 16) ? (a[1] / 16 < b[1] / 16) : (a[0] < b[0]);
  });
  const int w0 = figs[0][2] - figs[0][0], h0 = figs[0][3] - figs[0][1];
  for (const Box& f : figs) {
    const int w = f[2] - f[0], h = f[3] - f[1];
    if (std::abs(h - h0) <= 6 && std::abs(w - w0) <= 10 && r.frames.size() < 8) {
      r.frames.push_back(f);
      r.frame_w = std::max(r.frame_w, w);
      r.frame_h = std::max(r.frame_h, h);
    }
  }
  return r;
}

// Sheets built by tools/build_sorin_art.py: one frame, the figure whose box starts nearest the top
// left corner (the packer leaves a one-pixel gap, so it starts at 1,1). A blob at least half inside
// its box (a part drawn apart from the body, such as a blade) joins it: pieces never overlap, so a
// neighbouring piece's blob lies outside the box (at most a sliver of one that spans two pieces).
inline Figures FindCornerFigure(const uint8_t* idx) {
  Figures r;
  const std::vector<Blob> blobs = FindBlobs(idx);
  const Blob* seed = nullptr;
  for (const Blob& b : blobs) {
    if (b.pixels < 150) continue;  // specks of a neighbouring piece
    if (!seed || b.box[0] + b.box[1] < seed->box[0] + seed->box[1]) seed = &b;
  }
  if (!seed) return r;
  Box f = seed->box;
  for (bool grew = true; grew;) {
    grew = false;
    for (const Blob& b : blobs) {
      const Box& o = b.box;
      const bool inside = o[0] >= f[0] && o[1] >= f[1] && o[2] <= f[2] && o[3] <= f[3];
      const int ow = std::min(o[2], f[2]) - std::max(o[0], f[0]), oh = std::min(o[3], f[3]) - std::max(o[1], f[1]);
      const bool mostly_in = ow > 0 && oh > 0 && 2 * ow * oh >= (o[2] - o[0]) * (o[3] - o[1]);
      if (mostly_in && !inside) {
        f = {std::min(f[0], o[0]), std::min(f[1], o[1]), std::max(f[2], o[2]), std::max(f[3], o[3])};
        grew = true;
      }
    }
  }
  const int w = f[2] - f[0], h = f[3] - f[1];
  if (h < 24 || w < 8) return r;  // not a figure: leave the preview empty rather than show a scrap
  r.frames.push_back(f);
  r.frame_w = w;
  r.frame_h = h;
  return r;
}

}  // namespace harmony::sprite_preview
