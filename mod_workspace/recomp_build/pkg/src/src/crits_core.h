// Critical hits, without the game (offline test: mod_workspace/tools/tests/crits_core_test.cpp).
//
// The game has none of its own. Design by Frank: a crit build should rival a damage build, not beat it, so the
// chance follows LCK, stops at a cap, and the damage goes on top of the finished hit.
//
// The number of a crit is the game's own damage number, a little larger, gold with a dark red outline and with a "!".
// Its colours are a blank row of the shared palette and the "!" goes into a blank place of the digits' sheet, both
// changed in memory while the game reads its files (asset_patch.cpp): nothing is written to disk or shipped.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace harmony::crits {

// ---- Rule --------------------------------------------------------------------------------------------------

constexpr float kPercentPerLuck = 0.25f;  // 1% for every 4 LCK
constexpr float kMaxPercent = 25.0f;      // from 100 LCK on
constexpr float kDamage = 1.5f;

inline float ChancePercent(float luck) { return luck > 0.0f ? std::min(luck * kPercentPerLuck, kMaxPercent) : 0.0f; }

// roll: 0 up to, not including, 1.
inline bool IsCrit(float luck, float roll) { return roll * 100.0f < ChancePercent(luck); }

// ---- The sound ---------------------------------------------------------------------------------------------

// Several crits at once (many enemies, a skill with many hits) are one sound; the next one may cut it off after this.
constexpr int64_t kSoundGapMs = 80;
inline bool SoundDue(int64_t last_ms, int64_t now_ms) { return now_ms - last_ms >= kSoundGapMs; }

// ---- The number --------------------------------------------------------------------------------------------

constexpr float kNumberSize = 1.3f;  // of a normal one
constexpr float kPop = 0.35f;        // how much larger still at the top of its pop
// The game itself unfolds a number in its first 0.25 s; the pop peaks as it comes out of that.
constexpr float kPopTop = 0.2f, kPopEnd = 0.38f;

inline float NumberScale(float age) {
  float more = 0.0f;
  if (age > 0.0f && age < kPopTop) {
    more = age / kPopTop;
  } else if (age >= kPopTop && age < kPopEnd) {
    const float u = 1.0f - (age - kPopTop) / (kPopEnd - kPopTop);
    more = u * u;
  }
  return kNumberSize * (1.0f + kPop * more);
}

// The five places of a number, left to right: a picture each, -1 = empty. A number has four digits at most, so the
// first is free unless it shows a sign. Everything moves one to the left and the "!" goes last.
constexpr uint32_t kPlaces = 5u;
inline bool AddMark(int32_t (&place)[kPlaces], int32_t mark) {
  if (place[0] != -1) return false;
  for (uint32_t i = 0; i + 1u < kPlaces; ++i) place[i] = place[i + 1u];
  place[kPlaces - 1u] = mark;
  return true;
}

// ---- Colours: data/opd/common/c_com00.col -----------------------------------------------------------------

constexpr uint32_t kColHeader = 32u, kColRow = 64u, kColSize = kColHeader + 256u * kColRow;
constexpr uint32_t kRow = 202u;        // 200 and 201 are the Yamato's (yamato_look_core.h)
constexpr uint32_t kDigitTiles = 6u;   // the digits' own row number on their sheet
constexpr uint16_t kPalette = kRow - kDigitTiles;  // what the game adds to it (normal damage: 253, that is row 3)

struct Shade {
  uint32_t entry;
  int r, g, b;  // 0..255
};
// 1 is the outline; the digits use 7 (their foot) to 15 (their top).
constexpr Shade kShades[] = {{1u, 120, 0, 8},   {2u, 150, 60, 0},   {7u, 226, 142, 0}, {9u, 246, 176, 0},
                             {11u, 255, 204, 16}, {13u, 255, 226, 56}, {15u, 255, 250, 178}};

inline void MakeRow(uint8_t (&row)[kColRow]) {  // blue, green, red (6 bits each), 0
  std::memset(row, 0, sizeof(row));
  row[1] = 63;  // entry 0 is never drawn
  const auto put = [&](uint32_t e, int r, int g, int b) {
    row[4u * e] = static_cast<uint8_t>(b >> 2);
    row[4u * e + 1u] = static_cast<uint8_t>(g >> 2);
    row[4u * e + 2u] = static_cast<uint8_t>(r >> 2);
  };
  put(kShades[0].entry, kShades[0].r, kShades[0].g, kShades[0].b);
  for (size_t i = 1; i + 1 < std::size(kShades); ++i) {
    const Shade &a = kShades[i], &c = kShades[i + 1];
    const int n = static_cast<int>(c.entry - a.entry);
    for (int k = 0; k <= n; ++k) {
      put(a.entry + static_cast<uint32_t>(k), a.r + (c.r - a.r) * k / n, a.g + (c.g - a.g) * k / n, a.b + (c.b - a.b) * k / n);
    }
  }
}

// The whole file. False: not as expected or the row is in use, and nothing was changed.
inline bool AddColours(uint8_t* col, uint32_t size) {
  constexpr uint8_t kDepth6[4] = {0, 0, 0, 1};
  if (size != kColSize || std::memcmp(col + kColHeader - 4u, kDepth6, 4) != 0) return false;
  uint8_t ours[kColRow];
  MakeRow(ours);
  uint8_t* row = col + kColHeader + kRow * kColRow;
  if (std::memcmp(row, ours, kColRow) == 0) return true;
  for (uint32_t e = 0; e < 16u; ++e) {
    constexpr uint8_t kBlank[4] = {0, 63, 0, 0};
    if (std::memcmp(row + 4u * e, kBlank, 4) != 0) return false;
  }
  std::memcpy(row, ours, kColRow);
  return true;
}

// ---- The "!": data/opd/common/f_com05*.csr (one per language) and p_com00.opd -------------------------------

// Sheet: 48 bytes, a palette row for each 8x8 tile (u16), then 128 x 128 pixels of 4 bits.
constexpr uint32_t kSheetTiles = 48u, kSheetPixels = 560u, kSheetSize = kSheetPixels + 128u * 128u / 2u;
constexpr uint32_t kMarkU = 104u, kMarkV = 80u, kGlyphW = 8u, kGlyphH = 10u;  // right of the game's "-"

constexpr char kMark[kGlyphH][kGlyphW + 1u] = {
    "..11....", ".1ff1...", ".1fe1...", ".1ed1...", ".1dc1...", ".1cb1...", "..11....", ".1a91...", ".1981...", "..11....",
};

inline uint8_t MarkPixel(uint32_t x, uint32_t y) {
  const char c = kMark[y][x];
  return static_cast<uint8_t>(c == '.' ? 0 : c <= '9' ? c - '0' : c - 'a' + 10);
}

inline bool AddMarkGlyph(uint8_t* sheet, uint32_t size) {
  if (size != kSheetSize) return false;
  const auto byte_at = [&](uint32_t x, uint32_t y) -> uint8_t& { return sheet[kSheetPixels + ((kMarkV + y) * 128u + kMarkU + x) / 2u]; };
  for (uint32_t y = 0; y < kGlyphH; ++y) {
    for (uint32_t x = 0; x < kGlyphW; x += 2u) {
      if (byte_at(x, y) != 0u) return false;
    }
  }
  for (uint32_t y = 0; y < kGlyphH; ++y) {
    for (uint32_t x = 0; x < kGlyphW; x += 2u) byte_at(x, y) = static_cast<uint8_t>(MarkPixel(x, y) << 4 | MarkPixel(x + 1u, y));
  }
  for (uint32_t tile_y = kMarkV / 8u; tile_y <= (kMarkV + kGlyphH - 1u) / 8u; ++tile_y) {
    uint8_t* tile = sheet + kSheetTiles + 2u * (tile_y * 16u + kMarkU / 8u);
    tile[0] = 0u;
    tile[1] = static_cast<uint8_t>(kDigitTiles);
  }
  return true;
}

// The picture that becomes the "!": the "-" of the digits (the last of 0 to 9, ":", "+", "-"), which nothing in the
// game's code asks for.
constexpr uint32_t kMarkFrame = 268u;

inline bool PointFrameAtMark(uint8_t* opd, uint32_t size) {
  const auto u16 = [&](uint32_t at) { return static_cast<uint32_t>(opd[at] << 8 | opd[at + 1u]); };
  const auto u32 = [&](uint32_t at) { return u16(at) << 16 | u16(at + 2u); };
  constexpr uint32_t kFrameHeader = 45u, kHit = 8u, kPart = 22u;
  if (size < 0x50u || u32(0x20u) != size) return false;
  uint32_t at = u32(0x3Cu);
  if (at + 16u > size || u16(at) <= kMarkFrame) return false;
  at += 16u;
  for (uint32_t f = 0;; ++f) {
    if (at + kFrameHeader > size) return false;
    const uint32_t hits = opd[at + 40u], parts = opd[at + 42u];
    if (f == kMarkFrame) {
      if (hits != 0u || parts != 1u) return false;
      at += kFrameHeader;
      break;
    }
    at += kFrameHeader + kHit * hits + kPart * parts;
  }
  // x, y, sheet, u, v, w, h
  constexpr uint8_t kMinus[14] = {0xFF, 0xFC, 0xFF, 0xFC, 0, 5, 0, 96, 0, kMarkV, 0, kGlyphW, 0, kGlyphH};
  if (at + kPart > size || std::memcmp(opd + at, kMinus, sizeof(kMinus)) != 0) return false;
  opd[at + 7u] = static_cast<uint8_t>(kMarkU);
  return true;
}

}  // namespace harmony::crits
