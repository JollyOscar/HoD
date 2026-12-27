// Offline unit test for the mod's icons on the weapon icon sheet (src/icon_sheet_core.h, src/card_icon_art.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/icon_sheet_core_test.cpp -o icon_sheet_core_test   (one line)
//   ./icon_sheet_core_test                      no game files needed
//   ./icon_sheet_core_test <sheet.dds> <out>    also draws the icons on your own copy of the sheet
// Exit code 0 = every check passed.

#include "card_icon_art.h"
#include "icon_sheet_core.h"
#include "sorin_sword_icons.h"
#include "yamato_look_core.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>

using namespace harmony;
using harmony::cards::Kind;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

using Bytes = std::vector<uint8_t>;

static icon_sheet::Patcher Cards() {
  return icon_sheet::Patcher({card_icons::SheetIcon(Kind::kRegular), card_icons::SheetIcon(Kind::kMiniBoss),
                              card_icons::SheetIcon(Kind::kBoss)});
}

static void Read(icon_sheet::Patcher& p, Bytes& file, size_t piece) {
  for (size_t at = 0; at < file.size(); at += piece) {
    p.OnRead(at, file.data() + at, static_cast<uint32_t>(std::min(piece, file.size() - at)));
  }
}

int main(int argc, char** argv) {
  Bytes sheet(icon_sheet::kFileSize);
  for (size_t i = icon_sheet::kHeader; i < sheet.size(); i += 2) sheet[i] = 0x4E, sheet[i + 1] = 0x70;  // transparent
  std::copy_n("DDS ", 4, sheet.begin());
  CHECK(icon_sheet::Pixel(255, 255, 255) == 0xFFFF && icon_sheet::Pixel(8, 16, 24) == (0x8000 | 1 << 10 | 2 << 5 | 3));
  CHECK(icon_sheet::PixelOffset(255, 255) == icon_sheet::kFileSize - 2);

  // Whole, and in pieces that cut through pixels: the same picture, only the three cells touched
  auto p = Cards();
  CHECK(!p.Drawn(253));
  Bytes whole = sheet;
  Read(p, whole, whole.size());
  std::set<size_t> own;
  for (uint32_t cell = 253; cell < 256; ++cell) {
    CHECK(p.Drawn(cell));
    for (uint32_t i = 0; i < icon_sheet::kPixels; ++i) {
      own.insert(icon_sheet::PixelOffset(cell, i));
      own.insert(icon_sheet::PixelOffset(cell, i) + 1);
    }
  }
  for (size_t i = 0; i < sheet.size(); ++i) CHECK(own.count(i) != 0 || whole[i] == sheet[i]);
  const size_t frame = icon_sheet::PixelOffset(255, 3 * 16 + 7);  // gold card, second row
  CHECK(whole[frame] == (icon_sheet::Pixel(0xEC, 0xB2, 0x34) >> 8));
  for (const size_t piece : {size_t{4096}, size_t{1001}, size_t{65536}}) {
    auto q = Cards();
    Bytes cut = sheet;
    Read(q, cut, piece);
    CHECK(cut == whole && q.Drawn(253) && q.Drawn(254) && q.Drawn(255));
  }

  // Drawn already (an older build changed the file): fine. The game reads it again: fine.
  Bytes again = whole;
  Read(p, again, again.size());
  CHECK(again == whole && p.Drawn(253));

  // Somebody else's icon in a cell: left alone, the other two are drawn
  Bytes used = sheet;
  const size_t at = icon_sheet::PixelOffset(254, 40);
  used[at] = 0xFF, used[at + 1] = 0xFF;
  Bytes before = used;
  Read(p, used, used.size());
  CHECK(!p.Drawn(254) && p.Drawn(253) && p.Drawn(255));
  for (uint32_t i = 0; i < icon_sheet::kPixels; ++i) {
    CHECK(used[icon_sheet::PixelOffset(254, i)] == before[icon_sheet::PixelOffset(254, i)]);
  }

  // Half a file, or something that is no picture: no icon
  p.OnRead(0, Bytes(sheet).data(), 70000);
  CHECK(!p.Drawn(253));
  Bytes other(icon_sheet::kFileSize, 0);
  Read(p, other, other.size());
  CHECK(!p.Drawn(253) && other == Bytes(icon_sheet::kFileSize, 0));

  // Sorin's swords: one icon each, in cells nobody else uses, all of them drawn
  {
    std::vector<icon_sheet::Icon> icons;
    std::set<uint32_t> cells{253, 254, 255, yamato_look::kIconCell};
    std::set<icon_sheet::Art> art;
    for (uint32_t n = 0; n < sorin_icons::kCount; ++n) {
      icons.push_back(sorin_icons::SheetIcon(n));
      CHECK(icons.back().cell >= 140 && cells.insert(icons.back().cell).second);
      CHECK(art.insert(icons.back().art).second);
    }
    CHECK(sorin_icons::kCount == 30);
    icon_sheet::Patcher swords(icons);
    Bytes drawn = sheet;
    Read(swords, drawn, 4096);
    for (const auto& icon : icons) CHECK(swords.Drawn(icon.cell));
  }

  if (argc == 3) {
    std::ifstream in(argv[1], std::ios::binary);
    Bytes file((std::istreambuf_iterator<char>(in)), {});
    Read(p, file, file.size());
    CHECK(p.Drawn(253) && p.Drawn(254) && p.Drawn(255));
    std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
  }
  std::printf(g_fail ? "%d checks FAILED\n" : "all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
