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
//
// Five of the game's characters keep something else on that sheet (Alucard's cape turning, two rows of
// Maria, Simon and Fuma so close that two figures make one blob, Shanoa's attacks): for them the
// standing animation is read from their animation file (ReadStanding, BuildStanding).

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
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

// ---- The standing animation from a character's animation file (.opd, layout: tools/opd_tool.py) ----

// The pixels of a sheet file (.csr): 4 bits each after a 560-byte header, the left one in the high half.
inline std::vector<uint8_t> SheetPixels(const std::vector<uint8_t>& csr) {
  constexpr size_t kHeader = 560;
  std::vector<uint8_t> out;
  if (csr.size() < kHeader + kDim * kDim / 2) return out;
  out.resize(static_cast<size_t>(kDim * kDim));
  for (size_t i = 0; i < out.size(); ++i) {
    const uint8_t two = csr[kHeader + i / 2];
    out[i] = (i & 1) ? static_cast<uint8_t>(two & 15u) : static_cast<uint8_t>(two >> 4);
  }
  return out;
}

struct StandPart {  // a piece of a sheet, placed from the point the character stands on
  int x = 0, y = 0, sheet = 0, u = 0, v = 0, w = 0, h = 0;
  bool flip_x = false, flip_y = false;
};
struct Standing {
  std::vector<std::string> sheets;             // file names, in the animation file's order
  std::vector<std::vector<StandPart>> pictures;  // each different one once
  struct Step {
    int picture, ticks;  // 1/60 s
  };
  std::vector<Step> steps;
};

// Animation `anim` of the file `b`. Empty when it isn't there or the file isn't one.
inline Standing ReadStanding(const uint8_t* b, size_t n, int anim) {
  const auto u8 = [&](size_t o) -> int { return o < n ? b[o] : 0; };
  const auto u16 = [&](size_t o) -> int { return (u8(o) << 8) | u8(o + 1); };
  const auto s16 = [&](size_t o) -> int { return static_cast<int16_t>(u16(o)); };
  const auto u32 = [&](size_t o) -> size_t { return (static_cast<size_t>(u16(o)) << 16) | static_cast<size_t>(u16(o + 2)); };
  constexpr size_t kTable = 16, kSheet = 38, kPicture = 45, kHit = 8, kPart = 22, kAnim = 39, kStep = 21;
  Standing r;
  if (!b || n < 0x50 || u32(0x20) != n || anim < 0) return r;
  const size_t sheets = u32(0x34), pictures = u32(0x3C), anims = u32(0x44);
  if (sheets >= n || pictures >= n || anims >= n || anim >= u16(anims)) return r;

  size_t p = anims + kTable;
  for (int i = 0; i < anim && p < n; ++i) p += kAnim + kStep * static_cast<size_t>(u8(p + 34));
  const int steps = u8(p + 34);
  if (steps == 0 || p + kAnim + kStep * static_cast<size_t>(steps) > n) return r;
  std::vector<int> used;  // numbers in the file
  for (int i = 0; i < steps; ++i) {
    const size_t s = p + kAnim + kStep * static_cast<size_t>(i);
    const auto at = std::find(used.begin(), used.end(), u16(s));
    r.steps.push_back({static_cast<int>(at - used.begin()), u16(s + 2)});
    if (at == used.end()) used.push_back(u16(s));
  }

  r.pictures.resize(used.size());
  p = pictures + kTable;
  const int last = *std::max_element(used.begin(), used.end());
  if (last >= u16(pictures)) return {};
  for (int i = 0; i <= last; ++i) {
    const size_t parts = p + kPicture + kHit * static_cast<size_t>(u8(p + 40)), count = static_cast<size_t>(u8(p + 42));
    if (parts + kPart * count > n) return {};
    const auto at = std::find(used.begin(), used.end(), i);
    for (size_t k = 0; at != used.end() && k < count; ++k) {
      const size_t q = parts + kPart * k;
      const int flip = u8(q + 15);
      r.pictures[static_cast<size_t>(at - used.begin())].push_back(
          {s16(q) - s16(p + 33), s16(q + 2) - s16(p + 35), u16(q + 4), u16(q + 6), u16(q + 8), u16(q + 10), u16(q + 12),
           (flip & 2) != 0, (flip & 1) != 0});
    }
    p = parts + kPart * count;
  }
  for (int i = 0; i < u16(sheets); ++i) {
    const size_t e = sheets + kTable + kSheet * static_cast<size_t>(i), len = static_cast<size_t>(u8(e));
    if (len >= kSheet || e + 1 + len > n) return {};
    r.sheets.emplace_back(reinterpret_cast<const char*>(b + e + 1), len);
  }
  return r;
}

// Puts the pictures side by side on a sheet of their own (`idx`, kDim x kDim). Every box has the same size
// and the standing point in its middle, so a figure stays where it stands from picture to picture and is
// centred on its feet, not on its cape or sword. `frames` = what to show every 1/4 s, as long as the game
// does. `sheet(i)` = the pixels of sheet i, or null.
template <typename SheetFn>
Figures BuildStanding(const Standing& s, SheetFn&& sheet, std::vector<uint8_t>* idx) {
  constexpr int kPerSecond = 4, kTicks = 60, kMostFrames = 64;
  constexpr int kReach = 64;  // the standing point is in the middle of a kDim x kDim picture, 1/4 above its lower edge
  constexpr int kFloor = kDim - kDim / 4;
  std::vector<std::vector<uint8_t>> drawn;
  int half = 0, top = kDim, bottom = 0;
  for (const auto& parts : s.pictures) {
    auto& px = drawn.emplace_back(static_cast<size_t>(kDim * kDim), uint8_t{0});
    for (const StandPart& p : parts) {
      const uint8_t* from = sheet(p.sheet);
      if (!from || p.u + p.w > kDim || p.v + p.h > kDim) return {};
      for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
          const uint8_t c = from[(p.v + (p.flip_y ? p.h - 1 - y : y)) * kDim + p.u + (p.flip_x ? p.w - 1 - x : x)];
          const int tx = kReach + p.x + x, ty = kFloor + p.y + y;
          if (!c || tx < 0 || ty < 0 || tx >= kDim || ty >= kDim) continue;
          px[static_cast<size_t>(ty * kDim + tx)] = c;
          half = std::max(half, std::max(kReach - tx, tx + 1 - kReach));
          top = std::min(top, ty);
          bottom = std::max(bottom, ty + 1);
        }
      }
    }
  }
  const int w = 2 * half, h = bottom - top;
  if (w < 8 || h < 24) return {};  // not a figure
  idx->assign(static_cast<size_t>(kDim * kDim), uint8_t{0});
  // A free row and column between them: a hair split works on each figure by itself (skin_fx.h).
  const int across = (kDim + 1) / (w + 1), room = across * ((kDim + 1) / (h + 1));
  std::vector<Box> boxes;
  for (size_t i = 0; i < drawn.size() && static_cast<int>(i) < room; ++i) {
    const int x0 = static_cast<int>(i) % across * (w + 1), y0 = static_cast<int>(i) / across * (h + 1);
    for (int y = 0; y < h; ++y) {
      const auto row = drawn[i].begin() + (top + y) * kDim + kReach - half;
      std::copy(row, row + w, idx->begin() + (y0 + y) * kDim + x0);
    }
    boxes.push_back({x0, y0, x0 + w, y0 + h});
  }
  Figures r;
  r.frame_w = w;
  r.frame_h = h;
  for (const Standing::Step& step : s.steps) {
    if (step.picture >= static_cast<int>(boxes.size())) continue;  // no room for it
    const int times = std::max(1, (step.ticks * kPerSecond + kTicks / 2) / kTicks);
    for (int k = 0; k < times && static_cast<int>(r.frames.size()) < kMostFrames; ++k) {
      r.frames.push_back(boxes[static_cast<size_t>(step.picture)]);
    }
  }
  return r;
}

}  // namespace harmony::sprite_preview
