// Reads the game's own menu pictures and fonts from the player's files, without the engine (offline test:
// mod_workspace/tools/tests/game_art_core_test.cpp). Nothing of them is in this repo.
//
//   .dds        128-byte header (little-endian), pixels in the Xbox 360's byte order: DXT1/3/5 with swapped halfwords,
//               A R G B bytes, or big-endian A1R5G5B5.
//   .arc        {magic, version, files, 0}, then per file {name, data, size, packed size} (big-endian); data = zlib.
//   .kbf        font: line height, then the grid of its picture (cell width at byte 13, row height at 15), number of letters
//               at 20, letters from 32: {u32 code, u16 0, u8 w, u8 h, s8 x, s8 y, u8 step, ..}, 16 bytes each, in the
//               order of the cells. A letter lies in the upper left corner of its cell.
//   .csr/.col   a sheet of 128x128 pixels with 16 colours (last 8 KB) and its rows of colours (after 32 bytes: B G R -, 0..63).
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "png_core.h"

namespace harmony::game_art {

using Bytes = std::vector<uint8_t>;

struct Picture {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
};

namespace detail {
inline uint32_t Le32(const Bytes& b, size_t at) {
  return at + 4 <= b.size() ? b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<uint32_t>(b[at + 3]) << 24 : 0u;
}
inline uint32_t Be32(const Bytes& b, size_t at) {
  return at + 4 <= b.size() ? static_cast<uint32_t>(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3] : 0u;
}
using Rgba = std::array<uint8_t, 4>;
inline Rgba From565(uint32_t v) {
  return {static_cast<uint8_t>((v >> 11) * 255u / 31u), static_cast<uint8_t>((v >> 5 & 63u) * 255u / 63u), static_cast<uint8_t>((v & 31u) * 255u / 31u), 255};
}
// One 4x4 block, bytes already in PC order. alpha: 0 none, 3 = DXT3, 5 = DXT5.
inline void Block(const uint8_t* c, const uint8_t* alpha_bytes, int alpha, std::array<Rgba, 16>& out) {
  const uint32_t c0 = c[0] | c[1] << 8, c1 = c[2] | c[3] << 8;
  std::array<Rgba, 4> p = {From565(c0), From565(c1), {}, {}};
  const bool four = c0 > c1 || alpha != 0;
  for (size_t i = 0; i < 3; ++i) {
    const int a = p[0][i], b = p[1][i];
    p[2][i] = static_cast<uint8_t>(four ? (2 * a + b) / 3 : (a + b) / 2);
    p[3][i] = static_cast<uint8_t>(four ? (a + 2 * b) / 3 : 0);
  }
  p[2][3] = 255;
  p[3][3] = four ? 255 : 0;
  const uint32_t bits = c[4] | c[5] << 8 | c[6] << 16 | static_cast<uint32_t>(c[7]) << 24;
  for (size_t i = 0; i < 16; ++i) out[i] = p[bits >> (2 * i) & 3u];
  if (alpha == 3) {
    for (size_t i = 0; i < 16; ++i) out[i][3] = static_cast<uint8_t>((alpha_bytes[i / 2] >> (4 * (i & 1)) & 15) * 17);
  } else if (alpha == 5) {
    const int a0 = alpha_bytes[0], a1 = alpha_bytes[1];
    uint64_t q = 0;
    for (size_t i = 0; i < 6; ++i) q |= static_cast<uint64_t>(alpha_bytes[2 + i]) << (8 * i);
    for (size_t i = 0; i < 16; ++i) {
      const int k = static_cast<int>(q >> (3 * i) & 7u);
      int a = k == 0 ? a0 : a1;
      if (k > 1) a = a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7 : k < 6 ? ((6 - k) * a0 + (k - 1) * a1) / 5 : k == 6 ? 0 : 255;
      out[i][3] = static_cast<uint8_t>(a);
    }
  }
}
}  // namespace detail

// Empty when it isn't one of the three kinds above, or cut short.
inline Picture ReadDds(const Bytes& b) {
  using namespace detail;
  constexpr size_t kHead = 128;
  constexpr uint32_t kMost = 4096;
  if (b.size() < kHead || std::memcmp(b.data(), "DDS ", 4) != 0) return {};
  const uint32_t h = Le32(b, 12), w = Le32(b, 16), bits = Le32(b, 88);
  const std::string_view kind(reinterpret_cast<const char*>(b.data()) + 84, 4);
  if (w == 0 || h == 0 || w > kMost || h > kMost) return {};
  Picture p{static_cast<int>(w), static_cast<int>(h), {}};
  const int alpha = kind == "DXT3" ? 3 : kind == "DXT5" ? 5 : 0;
  if (kind == "DXT1" || alpha != 0) {
    const size_t size = alpha != 0 ? 16u : 8u, across = (w + 3) / 4, down = (h + 3) / 4;
    if (b.size() < kHead + size * across * down) return {};
    p.rgba.resize(static_cast<size_t>(w) * h * 4u);
    std::array<Rgba, 16> px;
    for (size_t by = 0; by < down; ++by) {
      for (size_t bx = 0; bx < across; ++bx) {
        uint8_t raw[16];
        const uint8_t* from = b.data() + kHead + size * (by * across + bx);
        for (size_t i = 0; i < size; ++i) raw[i] = from[i ^ 1u];
        Block(raw + size - 8, raw, alpha, px);
        for (size_t y = 0; y < 4 && by * 4 + y < h; ++y) {
          for (size_t x = 0; x < 4 && bx * 4 + x < w; ++x) {
            std::memcpy(&p.rgba[((by * 4 + y) * w + bx * 4 + x) * 4], px[y * 4 + x].data(), 4);
          }
        }
      }
    }
    return p;
  }
  const size_t count = static_cast<size_t>(w) * h;
  if ((bits != 32 && bits != 16) || b.size() < kHead + count * bits / 8) return {};
  p.rgba.resize(count * 4);
  for (size_t i = 0; i < count; ++i) {
    uint8_t* to = &p.rgba[i * 4];
    if (bits == 32) {
      const uint8_t* from = &b[kHead + i * 4];
      to[0] = from[1], to[1] = from[2], to[2] = from[3], to[3] = from[0];
    } else {
      const uint32_t v = b[kHead + i * 2] << 8 | b[kHead + i * 2 + 1];
      to[0] = static_cast<uint8_t>((v >> 10 & 31u) * 255u / 31u);
      to[1] = static_cast<uint8_t>((v >> 5 & 31u) * 255u / 31u);
      to[2] = static_cast<uint8_t>((v & 31u) * 255u / 31u);
      to[3] = (v & 0x8000u) != 0u ? 255 : 0;
    }
  }
  return p;
}

// One file out of an .arc; its name is the end of the path it has in there.
inline Bytes FromArc(const Bytes& b, std::string_view name) {
  using namespace detail;
  if (Be32(b, 0) != 0x19751120u) return {};
  const uint32_t count = std::min(Be32(b, 8), 4096u);
  for (uint32_t i = 0; i < count; ++i) {
    const size_t e = 16 + 16 * static_cast<size_t>(i), at = Be32(b, e), data = Be32(b, e + 4), size = Be32(b, e + 8), packed = Be32(b, e + 12);
    if (at >= b.size() || data + packed > b.size() || packed < 2 || size > 0x4000000u) continue;
    std::string path;
    for (size_t p = at; p < b.size() && b[p] != 0; ++p) path += static_cast<char>(b[p]);
    if (path.size() < name.size() || path.compare(path.size() - name.size(), name.size(), name) != 0) continue;
    Bytes out;
    out.reserve(size);
    if (!png::detail::Inflate({b.data() + data + 2, b.data() + data + packed}, size, &out) || out.size() != size) return {};
    return out;
  }
  return {};
}

struct Letter {
  int w = 0, h = 0, x = 0, y = 0, step = 0;  // step = how gap to the next letter
  int u = 0, v = 0;                         // in the font's picture
  bool known = false;
};
struct Font {
  int line = 0;
  Picture picture;                  // white, the letters in its alpha
  std::array<Letter, 256> letters;  // Latin-1
};

inline Font ReadFont(const Bytes& kbf, const Bytes& dds) {
  using namespace detail;
  Font f;
  Picture p = ReadDds(dds);
  if (kbf.size() < 32 || std::memcmp(kbf.data(), "kbf", 3) != 0 || p.w == 0) return f;
  const int cell = kbf[13], row = kbf[15];
  if (cell == 0 || row == 0 || cell > p.w) return f;
  for (size_t i = 0; i < p.rgba.size(); i += 4) {
    p.rgba[i + 3] = p.rgba[i];
    p.rgba[i] = p.rgba[i + 1] = p.rgba[i + 2] = 255;
  }
  const int columns = p.w / cell;
  const uint32_t count = Be32(kbf, 20);
  for (uint32_t i = 0; i < count && 32 + 16 * (static_cast<size_t>(i) + 1) <= kbf.size(); ++i) {
    const uint8_t* e = &kbf[32 + 16 * static_cast<size_t>(i)];
    const uint32_t code = Be32(kbf, 32 + 16 * static_cast<size_t>(i));
    if (code >= f.letters.size()) continue;
    const int column = static_cast<int>(i) % columns, down = static_cast<int>(i) / columns;
    f.letters[code] = {e[6], e[7], static_cast<int8_t>(e[8]), static_cast<int8_t>(e[9]), e[10], column * cell, down * row, true};
  }
  f.line = kbf[12];
  f.picture = std::move(p);
  return f;
}

// The game's pictures of its enemies are cut out where the drawn parchment lies on them in the Monster Compendium: thin gaps near the edges.
// Closes them with the colours beside them. Only near the edges, so gaps that belong to the picture stay.
inline void MendCuts(Picture& p) {
  constexpr int kWidest = 9;
  const auto see = [&](const std::vector<uint8_t>& px, int x, int y) { return px[static_cast<size_t>(y * p.w + x) * 4u + 3u] >= 128u; };
  for (int pass = 0; pass < 2; ++pass) {  // the second closes what lay between two cuts
    const std::vector<uint8_t> from = p.rgba;
    for (int y = 0; y < p.h; ++y) {
      const bool edge = y < p.h / 8 || y >= p.h - p.h / 8 + 2;
      for (int x = 0; x < p.w; ++x) {
        if ((!edge && x >= p.w / 13 && x < p.w - p.w / 6) || see(from, x, y)) continue;
        int near_by = kWidest + 1;
        size_t take = 0;
        for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{1, 1}, std::pair{1, -1}}) {
          int gap[2] = {};
          for (int side = 0; side < 2; ++side) {
            const int s = side == 0 ? 1 : -1;
            for (int k = 1; k <= kWidest && gap[side] == 0; ++k) {
              const int to_x = x + s * k * dx, to_y = y + s * k * dy;
              if (to_x < 0 || to_x >= p.w || to_y < 0 || to_y >= p.h) break;
              if (see(from, to_x, to_y)) gap[side] = k;
            }
          }
          if (gap[0] == 0 || gap[1] == 0 || gap[0] + gap[1] > kWidest + 1) continue;
          const int k = std::min(gap[0], gap[1]), s = gap[0] <= gap[1] ? 1 : -1;
          if (k < near_by) near_by = k, take = static_cast<size_t>((y + s * k * dy) * p.w + x + s * k * dx) * 4u;
        }
        if (near_by <= kWidest) std::copy_n(from.begin() + static_cast<std::ptrdiff_t>(take), 4, p.rgba.begin() + static_cast<std::ptrdiff_t>(y * p.w + x) * 4);
      }
    }
  }
}

// A part of a sprite sheet in one row of its colours. Colour 0 is see-through.
inline Picture ReadSprite(const Bytes& csr, const Bytes& col, int row, int x, int y, int w, int h) {
  constexpr int kDim = 128;
  constexpr size_t kPixels = 8192, kColours = 32;
  const size_t from = kColours + static_cast<size_t>(row) * 64u;
  if (csr.size() < kPixels || col.size() < from + 64u || x < 0 || y < 0 || x + w > kDim || y + h > kDim) return {};
  Picture p{w, h, std::vector<uint8_t>(static_cast<size_t>(w * h) * 4u)};
  const uint8_t* px = csr.data() + csr.size() - kPixels;
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      const int at = (y + j) * kDim + x + i;
      const int c = px[at / 2] >> ((at & 1) * 4) & 15;
      if (c == 0) continue;
      const uint8_t* e = &col[from + static_cast<size_t>(c) * 4u];
      uint8_t* to = &p.rgba[static_cast<size_t>(j * w + i) * 4u];
      for (int k = 0; k < 3; ++k) to[k] = static_cast<uint8_t>(std::min<int>(e[2 - k], 63) * 255 / 63);
      to[3] = 255;
    }
  }
  return p;
}

}  // namespace harmony::game_art
