// Offline test of crits_core.h: the chance, the number's size and "!", and the changes to the game's files (made-up ones here).
// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/crits_core_test.cpp
#include <cmath>
#include <cstdio>
#include <vector>

#include "crits_core.h"

using namespace harmony::crits;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++g_failed; } } while (0)

static void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>(v >> (24 - 8 * i));
}

static std::vector<uint8_t> MadeUpOpd(uint8_t u) {
  std::vector<uint8_t> b(0x50 + 16, 0);
  b[0x50] = 270 >> 8, b[0x51] = 270 & 0xFF;
  for (uint32_t f = 0; f < 270; ++f) {
    const uint32_t hits = f != 268 && f % 3 == 1 ? 2 : 0, parts = f == 268 ? 1 : f % 4;
    std::vector<uint8_t> frame(45 + 8 * hits + 22 * parts, 0);
    frame[40] = static_cast<uint8_t>(hits), frame[42] = static_cast<uint8_t>(parts);
    if (f == 268) {
      const uint8_t part[14] = {0xFF, 0xFC, 0xFF, 0xFC, 0, 5, 0, u, 0, 80, 0, 8, 0, 10};
      std::copy(part, part + 14, frame.begin() + 45);
    }
    b.insert(b.end(), frame.begin(), frame.end());
  }
  Put32(b, 0x20, static_cast<uint32_t>(b.size()));
  Put32(b, 0x3C, 0x50);
  return b;
}

int main() {
  CHECK(ChancePercent(0) == 0 && ChancePercent(-5) == 0);
  CHECK(ChancePercent(4) == 1 && ChancePercent(10) == 2.5f && ChancePercent(100) == 25 && ChancePercent(400) == 25);
  CHECK(!IsCrit(0, 0.0f) && IsCrit(100, 0.2499f) && !IsCrit(100, 0.25f) && !IsCrit(500, 0.26f));

  CHECK(NumberScale(0) == kNumberSize && NumberScale(1) == kNumberSize);
  CHECK(std::abs(NumberScale(kPopTop) - kNumberSize * (1 + kPop)) < 1e-5f);
  for (float t = 0; t < 1; t += 0.01f) CHECK(NumberScale(t) >= kNumberSize && NumberScale(t) <= kNumberSize * (1 + kPop) + 1e-5f);

  int32_t three[kPlaces] = {-1, -1, 258, 261, 257}, four[kPlaces] = {-1, 257, 256, 256, 265}, sign[kPlaces] = {-1, 267, 256, 256, 265};
  CHECK(AddMark(three, 268) && three[0] == -1 && three[1] == 258 && three[3] == 257 && three[4] == 268);
  CHECK(AddMark(four, 268) && four[0] == 257 && four[3] == 265 && four[4] == 268);
  sign[0] = 267;
  CHECK(!AddMark(sign, 268) && sign[4] == 265);

  std::vector<uint8_t> col(kColSize, 0);
  CHECK(!AddColours(col.data(), kColSize));  // 5-bit colours
  col[31] = 1;
  CHECK(!AddColours(col.data(), kColSize));  // the row isn't blank
  for (uint32_t e = 0; e < 16; ++e) col[kColHeader + kRow * kColRow + 4 * e + 1] = 63;
  const auto before = col;
  CHECK(!AddColours(col.data(), kColSize - 1));
  CHECK(AddColours(col.data(), kColSize) && AddColours(col.data(), kColSize));
  const uint8_t* row = &col[kColHeader + kRow * kColRow];
  CHECK(row[4 + 2] == 120 >> 2 && row[4 + 1] == 0);                       // the outline
  CHECK(row[60 + 2] == 63 && row[60 + 1] == 62 && row[60] == 178 >> 2);  // the top
  for (uint32_t e = 8; e < 16; ++e) CHECK(row[4 * e + 1] >= row[4 * e - 3]);  // lighter and lighter
  for (uint32_t i = 0; i < kColSize; ++i) {
    if (i < kColHeader + kRow * kColRow || i >= kColHeader + (kRow + 1) * kColRow) CHECK(col[i] == before[i]);
  }
  CHECK(((kPalette + kDigitTiles) & 0xFF) == kRow);

  std::vector<uint8_t> sheet(kSheetSize, 0);
  CHECK(!AddMarkGlyph(sheet.data(), kSheetSize - 1) && AddMarkGlyph(sheet.data(), kSheetSize));
  CHECK(!AddMarkGlyph(sheet.data(), kSheetSize));  // no longer blank
  int drawn = 0;
  for (uint32_t i = kSheetPixels; i < kSheetSize; ++i) drawn += (sheet[i] >> 4 != 0) + ((sheet[i] & 15) != 0);
  int want = 0;
  for (const auto& line : kMark) for (uint32_t x = 0; x < kGlyphW; ++x) want += line[x] != '.';
  CHECK(drawn == want);
  CHECK(sheet[kSheetPixels + (81 * 128 + 106) / 2] == 0xFF);  // row 1: ".1ff1..."
  CHECK(sheet[kSheetTiles + 2 * (10 * 16 + 13) + 1] == 6 && sheet[kSheetTiles + 2 * (11 * 16 + 13) + 1] == 6);
  CHECK(sheet[kSheetTiles + 2 * (12 * 16 + 13) + 1] == 0);

  auto opd = MadeUpOpd(96), changed = opd;
  CHECK(PointFrameAtMark(changed.data(), static_cast<uint32_t>(changed.size())));
  int different = 0;
  for (size_t i = 0; i < opd.size(); ++i) different += opd[i] != changed[i];
  CHECK(different == 1);
  auto other = MadeUpOpd(88);
  CHECK(!PointFrameAtMark(other.data(), static_cast<uint32_t>(other.size())));
  CHECK(!PointFrameAtMark(opd.data(), static_cast<uint32_t>(opd.size()) - 1));

  CHECK(!SoundDue(1000, 1000) && !SoundDue(1000, 1079) && SoundDue(1000, 1080));

  std::printf(g_failed ? "%d checks failed\n" : "all crit checks passed\n", g_failed);
  return g_failed != 0;
}
