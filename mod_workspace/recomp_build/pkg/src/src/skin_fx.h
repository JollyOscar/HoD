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
#include <cstddef>
#include <cstdint>
#include <vector>

namespace harmony::skin_fx {

constexpr int kDim = 128;
constexpr size_t kCsrHeader = 560;
constexpr size_t kCsrPixelBytes = kDim * kDim / 2;
constexpr size_t kCsrFileSize = kCsrHeader + kCsrPixelBytes;

enum Fx : int { kNone = 0, kSomaGreenHair = 1 };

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
    default: return;
  }
  for (size_t i = 0; i < kCsrPixelBytes; ++i) {
    px[i] = static_cast<uint8_t>(((idx[2 * i] & 15u) << 4) | (idx[2 * i + 1] & 15u));
  }
}

}  // namespace harmony::skin_fx
