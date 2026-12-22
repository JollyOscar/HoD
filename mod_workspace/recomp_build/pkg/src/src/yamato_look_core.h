// The Yamato's looks, without the game (offline test: mod_workspace/tools/tests/yamato_look_core_test.cpp).
//
// It moves and hits like the Muramasa, so it uses the Muramasa's own files, recoloured in memory while the
// game reads them (asset_patch.cpp). Nothing is written to disk or shipped.
//   Sprites  The game builds a held weapon's file name from the graphic byte in its record, one per
//            character. The Yamato's byte (kGraphic) names files that do not exist: the open goes to the
//            Muramasa's file instead, and the .opd read under that name points at a palette of its own,
//            which goes to the Muramasa's palette in the same way. The game keeps files by the name it
//            asked for, so a real Muramasa in the same room keeps its own colours.
//   Icon     our own drawing in an empty cell of the icon sheet (icon_sheet_core.h).
//   Wave     two blank rows of the shared palette data/opd/common/c_com00.col: kWaveRow for the wave after the
//            slash (yamato_wave.cpp) and every other blade of the command special, kDarkRow for the rest
//            (weapon_special.cpp).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

#include "icon_sheet_core.h"

namespace harmony::yamato_look {

struct Rgb {
  uint8_t r, g, b;
};
constexpr Rgb kWhite{255, 255, 255}, kPale{216, 240, 255}, kLightBlue{120, 208, 255}, kBlue{56, 128, 208};

// ---- Files ------------------------------------------------------------------------
// verify_mod.py checks these against the Yamato's record and the Muramasa's.

constexpr uint32_t kGraphic = 0xC0u;         // the Yamato's graphic byte, for both characters
constexpr uint32_t kSomaGraphic = 0x60u;     // the Muramasa's
constexpr uint32_t kAlucardGraphic = 0x00u;
constexpr uint32_t kAlucardFirstRow = 14u;   // weapon record +66: first palette row of Alucard's swing

enum class Sprite : uint8_t { kNone, kSomaOpd, kSomaCol, kAlucardOpd, kAlucardCol };
struct SpriteFile {
  Sprite kind;
  std::string_view asked, real;  // below data/opd/weapon/, lower case
};
constexpr SpriteFile kSprites[] = {
    {Sprite::kSomaOpd, "wp/p_wpc0.opd", "wp/p_wp60.opd"},
    {Sprite::kSomaCol, "wp/c_wpc0.col", "wp/c_wp60.col"},
    {Sprite::kAlucardOpd, "ar/p_arswc0.opd", "ar/p_arsw00.opd"},
    {Sprite::kAlucardCol, "ar/c_arswc0.col", "ar/c_arsw01.col"},  // the palette p_arsw00.opd names
};

// path: lower case, forward slashes
constexpr const SpriteFile* FindSprite(std::string_view path) {
  constexpr std::string_view kDir = "/opd/weapon/";
  for (const SpriteFile& f : kSprites) {
    if (path.size() < kDir.size() + f.asked.size()) continue;
    const auto tail = path.substr(path.size() - f.asked.size() - kDir.size());
    if (tail.substr(0, kDir.size()) == kDir && tail.substr(kDir.size()) == f.asked) return &f;
  }
  return nullptr;
}

// ---- Animation file (.opd) ----------------------------------------------------------

constexpr uint32_t kOpdPaletteName = 0x119u;  // length byte, then the palette's file name

inline bool PointOpdAt(uint8_t* opd, uint32_t size, const SpriteFile& palette) {
  const auto file = [](std::string_view path) { return path.substr(path.find('/') + 1); };
  const std::string_view from = file(palette.real), to = file(palette.asked);
  if (from.size() != to.size() || size < kOpdPaletteName + 1u + from.size() || opd[kOpdPaletteName] != from.size()) return false;
  uint8_t* name = opd + kOpdPaletteName + 1u;
  for (size_t i = 0; i < from.size(); ++i) {
    const char c = static_cast<char>(name[i]);
    if ((c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c) != from[i]) return false;
  }
  const bool upper = name[0] == 'C';
  for (size_t i = 0; i < to.size(); ++i) {
    name[i] = static_cast<uint8_t>(upper && to[i] >= 'a' && to[i] <= 'z' ? to[i] - 32 : to[i]);
  }
  return true;
}

// ---- Palettes (.col): 256 rows of 16 colours, 4 bytes each (blue, green, red, how see-through) --------

constexpr uint32_t kColHeader = 32u, kColRow = 64u, kColSize = kColHeader + 256u * kColRow;
constexpr uint8_t kInvisible = 15u;  // 4th byte: 0 = solid .. 15 = not drawn

inline uint8_t* Row(uint8_t* col, uint32_t row) { return col + kColHeader + row * kColRow; }
inline void Set5(uint8_t* p, int r, int g, int b) {  // 5 bits per colour
  p[0] = static_cast<uint8_t>(b >> 3), p[1] = static_cast<uint8_t>(g >> 3), p[2] = static_cast<uint8_t>(r >> 3);
}

// Soma: row 0 with the blade white and the slash around it light blue, in every row a player is drawn with.
inline void RecolourSoma(uint8_t* col) {
  constexpr struct {
    uint32_t entry;
    Rgb c;
  } kEntries[] = {{12, kWhite}, {2, kPale}, {3, kLightBlue}, {1, kLightBlue}, {6, kLightBlue}};
  for (const auto& e : kEntries) Set5(Row(col, 0) + 4u * e.entry, e.c.r, e.c.g, e.c.b);
  for (uint32_t i = 1; i < 8u; ++i) std::memcpy(Row(col, i), Row(col, 0), kColRow);
  for (uint32_t i = 240; i < 248u; ++i) std::memcpy(Row(col, i), Row(col, 0), kColRow);
}

// Alucard: his slash fades out through 7 rows (and their copies elsewhere in the file). The blade (entries 14,
// 15) turns white, everything else drawn goes from blue to light blue by its old brightness; how
// see-through it is stays.
inline void RecolourAlucard(uint8_t* col) {
  constexpr uint32_t kRows = 7u;
  std::array<std::array<uint8_t, kColRow>, kRows> used;
  for (uint32_t k = 0; k < kRows; ++k) std::memcpy(used[k].data(), Row(col, kAlucardFirstRow + k), kColRow);
  for (uint32_t i = 0; i < 256u; ++i) {
    uint8_t* row = Row(col, i);
    if (std::none_of(used.begin(), used.end(), [&](const auto& u) { return std::memcmp(u.data(), row, kColRow) == 0; })) continue;
    const auto blade = [](uint32_t e) { return e == 14u || e == 15u; };
    const auto sum = [&](uint32_t e) { return row[4u * e] + row[4u * e + 1u] + row[4u * e + 2u]; };
    int top = 1;
    for (uint32_t e = 1; e < 16u; ++e) {
      if (!blade(e) && row[4u * e + 3u] < kInvisible) top = std::max(top, sum(e));
    }
    for (uint32_t e = 1; e < 16u; ++e) {
      if (blade(e)) {
        Set5(row + 4u * e, 255, 255, 255);
      } else if (row[4u * e + 3u] < kInvisible) {
        const double t = static_cast<double>(sum(e)) / top;
        const auto mix = [t](int d, int l) { return static_cast<int>(std::nearbyint(d + (l - d) * t)); };
        Set5(row + 4u * e, mix(kBlue.r, kLightBlue.r), mix(kBlue.g, kLightBlue.g), mix(kBlue.b, kLightBlue.b));
      }
    }
  }
}

// ---- Shared palette ---------------------------------------------------------------------

constexpr uint32_t kWaveRow = 200u, kDarkRow = 201u;

struct Stop {
  int entry;
  Rgb c;
};
constexpr Stop kWaveColours[] = {{1, kBlue}, {5, kLightBlue}, {10, kPale}, {15, kWhite}};
constexpr Stop kDarkColours[] = {{1, {0, 8, 92}}, {5, {4, 24, 132}}, {10, {12, 48, 184}}, {15, {48, 96, 232}}};

template <size_t N>
void MakeRow(const Stop (&stops)[N], uint8_t* out) {  // 6 bits per colour here; the entries between stops blended
  for (int e = 0; e < 16; ++e) out[4 * e] = 0, out[4 * e + 1] = 63, out[4 * e + 2] = 0, out[4 * e + 3] = 0;
  for (size_t i = 0; i + 1 < N; ++i) {
    const Stop &a = stops[i], &b = stops[i + 1];
    for (int e = a.entry; e <= b.entry; ++e) {
      const auto mix = [&](int x, int y) {
        return static_cast<int>(std::nearbyint(x + static_cast<double>((y - x) * (e - a.entry)) / (b.entry - a.entry))) >> 2;
      };
      out[4 * e] = static_cast<uint8_t>(mix(a.c.b, b.c.b));
      out[4 * e + 1] = static_cast<uint8_t>(mix(a.c.g, b.c.g));
      out[4 * e + 2] = static_cast<uint8_t>(mix(a.c.r, b.c.r));
    }
  }
}

// The whole file. False: it is not as expected or one of the rows is in use, and nothing was changed.
inline bool AddWaveRows(uint8_t* col, uint32_t size) {
  constexpr uint8_t kDepth6[4] = {0, 0, 0, 1};  // header +28
  if (size != kColSize || std::memcmp(col + kColHeader - 4u, kDepth6, 4) != 0) return false;
  uint8_t wave[kColRow], dark[kColRow];
  MakeRow(kWaveColours, wave);
  MakeRow(kDarkColours, dark);
  const auto free = [](const uint8_t* row, const uint8_t* ours) {
    if (std::memcmp(row, ours, kColRow) == 0) return true;  // an older build of the mod changed the file
    for (uint32_t e = 0; e < 16u; ++e) {
      constexpr uint8_t kBlank[4] = {0, 63, 0, 0};  // what a row nobody uses holds
      if (std::memcmp(row + 4u * e, kBlank, 4) != 0) return false;
    }
    return true;
  };
  if (!free(Row(col, kWaveRow), wave) || !free(Row(col, kDarkRow), dark)) return false;
  std::memcpy(Row(col, kWaveRow), wave, kColRow);
  std::memcpy(Row(col, kDarkRow), dark, kColRow);
  return true;
}

// ---- Menu icon -----------------------------------------------------------------------------

constexpr uint32_t kIconCell = 140u;         // weapon record +44
constexpr uint32_t kMuramasaIconCell = 6u;

// Half-drawn from its sheath, blue sparks around it
constexpr const char* kIconArt[16] = {
    "................", "............kk..", "...........kngk.", "......d...knhnk.",
    "..b...d.kknwnk..", "...bc..kgyhnk...", "..d.bc.kswgk....", "...d.bkswkgk....",
    ".....kswk.k.....", "....kswk........", "...kggk.bc..d...", "..kdygkd.bc..d..",
    ".kdhnk....b.....", "kghnk...d..b....", "kggk............", ".kk.............",
};

constexpr icon_sheet::Icon SheetIcon() {
  constexpr struct {
    char key;
    Rgb c;
  } kColours[] = {
      {'k', {16, 16, 41}},   {'n', {24, 33, 99}},   {'h', {49, 58, 140}},    // outline, wrap and sheath
      {'g', {239, 189, 66}}, {'y', {255, 239, 148}},                         // gold fittings
      {'s', {181, 222, 247}}, {'w', kWhite},                                 // blade
      {'d', {24, 66, 189}},  {'b', {74, 165, 247}}, {'c', {132, 222, 255}},  // sparks
  };
  icon_sheet::Icon icon;
  icon.cell = kIconCell;
  icon.clear_rest = false;
  for (size_t i = 0; i < icon.art.size(); ++i) {
    for (const auto& k : kColours) {
      if (kIconArt[i / 16u][i % 16u] == k.key) icon.art[i] = icon_sheet::Pixel(k.c.r, k.c.g, k.c.b);
    }
  }
  return icon;
}

}  // namespace harmony::yamato_look
