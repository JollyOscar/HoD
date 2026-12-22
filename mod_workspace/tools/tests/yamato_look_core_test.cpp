// Offline unit test for the Yamato's looks (src/yamato_look_core.h, src/icon_sheet_core.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/yamato_look_core_test.cpp -o yamato_look_core_test   (one line)
//   ./yamato_look_core_test                       no game files needed
//   ./yamato_look_core_test <data folder> <out>   also makes the files from your own copy of the game's
// Exit code 0 = every check passed.

#include "yamato_look_core.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

using namespace harmony::yamato_look;
namespace icon_sheet = harmony::icon_sheet;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

using Bytes = std::vector<uint8_t>;

static Bytes Load(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  Bytes b((std::istreambuf_iterator<char>(in)), {});
  CHECK(!b.empty());
  return b;
}
static void Save(const std::string& path, const Bytes& b) {
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
static bool Is(const uint8_t* p, int r, int g, int b) { return p[0] == b >> 3 && p[1] == g >> 3 && p[2] == r >> 3; }

int main(int argc, char** argv) {
  // Files
  CHECK(FindSprite("d:/data/opd/weapon/wp/p_wpc0.opd")->kind == Sprite::kSomaOpd);
  CHECK(FindSprite("d:/data/opd/weapon/ar/c_arswc0.col")->real == "ar/c_arsw01.col");
  CHECK(!FindSprite("d:/data/opd/weapon/wp/p_wp60.opd") && !FindSprite("d:/data/opd/weapon/ar/p_arsw00.opd"));
  CHECK(!FindSprite("p_wpc0.opd") && !FindSprite("wp/p_wpc0.opd") && !FindSprite("d:/data/opd/shot/wp/p_wpc0.opd") && !FindSprite(""));
  for (const auto& f : kSprites) CHECK(f.asked.size() == f.real.size());

  // Animation file: only the palette's name changes, and only if it is the Muramasa's
  Bytes opd(600, 7);
  const std::string was = "C_ARSW01.COL";
  opd[kOpdPaletteName] = static_cast<uint8_t>(was.size());
  std::copy(was.begin(), was.end(), opd.begin() + kOpdPaletteName + 1);
  Bytes now = opd;
  CHECK(PointOpdAt(now.data(), static_cast<uint32_t>(now.size()), kSprites[3]));
  CHECK(std::string(now.begin() + kOpdPaletteName + 1, now.begin() + kOpdPaletteName + 1 + 12) == "C_ARSWC0.COL");
  std::copy(was.begin(), was.end(), now.begin() + kOpdPaletteName + 1);
  CHECK(now == opd);
  CHECK(!PointOpdAt(now.data(), 200, kSprites[3]) && !PointOpdAt(now.data(), 600, kSprites[1]) && now == opd);

  // Soma: every row he can be drawn with is the same, the others stay
  Bytes col(kColSize);
  for (size_t i = 0; i < col.size(); ++i) col[i] = static_cast<uint8_t>(i * 7 % 13);
  Bytes soma = col;
  RecolourSoma(soma.data());
  CHECK(Is(Row(soma.data(), 247) + 48, 255, 255, 255) && Is(Row(soma.data(), 3) + 4, 120, 208, 255));
  CHECK(std::equal(Row(soma.data(), 8), Row(soma.data(), 240), Row(col.data(), 8)));
  CHECK(std::equal(Row(soma.data(), 0), Row(soma.data(), 1), Row(soma.data(), 241)));
  CHECK(Row(soma.data(), 0)[51] == Row(col.data(), 0)[51]);

  // Alucard: swing rows and their copies; how see-through a colour is stays
  Bytes alu(kColSize, 0);
  for (uint32_t k = 0; k < 7; ++k) {
    for (uint32_t e = 1; e < 16; ++e) {
      uint8_t* p = Row(alu.data(), kAlucardFirstRow + k) + 4 * e;
      p[2] = static_cast<uint8_t>(e * 2), p[3] = static_cast<uint8_t>(e == 5 ? kInvisible : k);
    }
  }
  std::copy_n(Row(alu.data(), 16), kColRow, Row(alu.data(), 90));
  Row(alu.data(), 100)[6] = 31;
  Bytes blue = alu;
  RecolourAlucard(blue.data());
  CHECK(Is(Row(blue.data(), 14) + 4 * 14, 255, 255, 255) && Is(Row(blue.data(), 14) + 4 * 13, 120, 208, 255));
  CHECK(Row(blue.data(), 14)[4 * 5 + 2] == 10);  // not drawn: left alone
  CHECK(std::equal(Row(blue.data(), 16), Row(blue.data(), 17), Row(blue.data(), 90)));
  CHECK(std::equal(Row(blue.data(), 100), Row(blue.data(), 101), Row(alu.data(), 100)));
  for (size_t i = kColHeader + 3; i < alu.size(); i += 4) CHECK(blue[i] == alu[i]);

  // Shared palette: two blank rows, or nothing at all
  Bytes shared(kColSize, 0);
  shared[31] = 1;
  for (size_t i = kColHeader + 1; i < shared.size(); i += 4) shared[i] = 63;
  Bytes wave = shared;
  CHECK(AddWaveRows(wave.data(), kColSize));
  CHECK(Row(wave.data(), kWaveRow)[60] == 63 && Row(wave.data(), kDarkRow)[4] == 92 >> 2);
  CHECK(std::equal(wave.begin(), wave.begin() + kColHeader + kWaveRow * kColRow, shared.begin()));
  CHECK(std::equal(Row(wave.data(), 202), Row(wave.data(), 256), Row(shared.data(), 202)));
  Bytes twice = wave;
  CHECK(AddWaveRows(twice.data(), kColSize) && twice == wave);
  Bytes used = shared;
  Row(used.data(), kDarkRow)[9] = 1;
  const Bytes keep = used;
  CHECK(!AddWaveRows(used.data(), kColSize) && used == keep && !AddWaveRows(wave.data(), 100));
  used = shared, used[31] = 0;
  CHECK(!AddWaveRows(used.data(), kColSize));

  // Menu icon: every letter of the drawing has a colour; the sheet's own transparent pixels stay
  const auto icon = SheetIcon();
  for (size_t i = 0; i < icon.art.size(); ++i) CHECK((kIconArt[i / 16][i % 16] == '.') == (icon.art[i] == 0));
  icon_sheet::Patcher p({icon});
  Bytes sheet(icon_sheet::kFileSize, 0x4E);
  std::copy_n("DDS ", 4, sheet.begin());
  p.OnRead(0, sheet.data(), icon_sheet::kFileSize);
  CHECK(p.Drawn(kIconCell) && sheet[icon_sheet::PixelOffset(kIconCell, 0)] == 0x4E && sheet[icon_sheet::PixelOffset(kIconCell, 28)] == 0x88);

  if (argc == 3) {
    const std::string in = argv[1], out = argv[2];
    for (const auto& f : kSprites) {
      Bytes b = Load(in + "/opd/weapon/" + std::string(f.real));
      if (f.kind == Sprite::kSomaOpd) CHECK(PointOpdAt(b.data(), static_cast<uint32_t>(b.size()), kSprites[1]));
      if (f.kind == Sprite::kAlucardOpd) CHECK(PointOpdAt(b.data(), static_cast<uint32_t>(b.size()), kSprites[3]));
      if (f.kind == Sprite::kSomaCol) RecolourSoma(b.data());
      if (f.kind == Sprite::kAlucardCol) RecolourAlucard(b.data());
      Save(out + "/" + std::string(f.asked.substr(3)), b);
    }
    Bytes b = Load(in + "/opd/common/c_com00.col");
    CHECK(AddWaveRows(b.data(), static_cast<uint32_t>(b.size())));
    Save(out + "/c_com00.col", b);
    b = Load(in + "/gimmick/icon/icon00_weapon.dds");
    p.OnRead(0, b.data(), static_cast<uint32_t>(b.size()));
    CHECK(p.Drawn(kIconCell));
    Save(out + "/icon00_weapon.dds", b);
  }
  std::printf(g_fail ? "%d checks FAILED\n" : "all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
