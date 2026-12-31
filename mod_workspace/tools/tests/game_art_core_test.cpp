// Offline unit test for reading the game's pictures and fonts (src/game_art_core.h). No game files: everything is made up here.
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/game_art_core_test.cpp -o game_art_core_test   (one line)
// Exit code 0 = every check passed.

#include "game_art_core.h"

#include <cstdio>
#include <string>

using namespace harmony::game_art;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

static void PutBe(Bytes& b, size_t at, uint32_t v) {
  for (size_t i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>(v >> (24 - 8 * i));
}

static Bytes Dds(int w, int h, const char* kind, int bits, const Bytes& pixels) {
  Bytes b(128);
  std::memcpy(b.data(), "DDS ", 4);
  b[12] = static_cast<uint8_t>(h), b[16] = static_cast<uint8_t>(w);
  std::memcpy(&b[84], kind, 4);
  b[88] = static_cast<uint8_t>(bits);
  b.insert(b.end(), pixels.begin(), pixels.end());
  return b;
}

static bool Is(const Picture& p, int x, int y, std::array<int, 4> want) {
  const uint8_t* at = &p.rgba[static_cast<size_t>(y * p.w + x) * 4u];
  for (size_t i = 0; i < 4; ++i) {
    if (at[i] != want[i]) return false;
  }
  return true;
}

static void TestDds() {
  // Red, green, a third and two thirds between them, in the first row; the rest red. Halfwords swapped, as in the game's files.
  const Bytes colour = {0xF8, 0x00, 0x07, 0xE0, 0x00, 0xB4, 0x00, 0x00};
  Picture p = ReadDds(Dds(4, 4, "DXT1", 0, colour));
  CHECK(p.w == 4 && p.h == 4);
  CHECK(Is(p, 0, 0, {255, 0, 0, 255}));
  CHECK(Is(p, 1, 0, {0, 255, 0, 255}));
  CHECK(Is(p, 2, 0, {85, 170, 0, 255}));
  CHECK(Is(p, 3, 0, {170, 85, 0, 255}));
  CHECK(Is(p, 0, 3, {255, 0, 0, 255}));
  // The first colour not above the second: the fourth is see-through.
  p = ReadDds(Dds(4, 4, "DXT1", 0, {0x07, 0xE0, 0xF8, 0x00, 0x00, 0x03, 0x00, 0x00}));
  CHECK(Is(p, 0, 0, {0, 0, 0, 0}));
  CHECK(Is(p, 1, 0, {0, 255, 0, 255}));

  Bytes block(8, 0);  // DXT3: 4 bits each; the first pixel full, the second half
  block[1] = 0x8F;    // byte 0 after the swap
  block.insert(block.end(), colour.begin(), colour.end());
  p = ReadDds(Dds(4, 4, "DXT3", 0, block));
  CHECK(Is(p, 0, 0, {255, 0, 0, 255}));
  CHECK(Is(p, 1, 0, {0, 255, 0, 136}));
  CHECK(p.rgba[2 * 4 + 3] == 0);

  block.assign(8, 0);  // DXT5: from 200 to 100
  block[1] = 200, block[0] = 100;
  block[3] = 0b00010001;  // pixels: 1, 2, 0 ..
  block.insert(block.end(), colour.begin(), colour.end());
  p = ReadDds(Dds(4, 4, "DXT5", 0, block));
  CHECK(p.rgba[3] == 100);
  CHECK(p.rgba[7] == (6 * 200 + 100) / 7);
  CHECK(p.rgba[11] == 200);

  p = ReadDds(Dds(2, 1, "\0\0\0", 32, {128, 1, 2, 3, 255, 4, 5, 6}));  // A R G B
  CHECK(Is(p, 0, 0, {1, 2, 3, 128}));
  CHECK(Is(p, 1, 0, {4, 5, 6, 255}));
  p = ReadDds(Dds(2, 1, "\0\0\0", 16, {0xFC, 0x00, 0x00, 0x1F}));  // A1R5G5B5
  CHECK(Is(p, 0, 0, {255, 0, 0, 255}));
  CHECK(Is(p, 1, 0, {0, 0, 255, 0}));

  // Not a picture, or cut short.
  CHECK(ReadDds({}).w == 0);
  CHECK(ReadDds(Bytes(200, 1)).w == 0);
  CHECK(ReadDds(Dds(8, 4, "DXT1", 0, colour)).w == 0);
  CHECK(ReadDds(Dds(2, 2, "\0\0\0", 32, {1, 2, 3, 4})).w == 0);
}

static Bytes Arc() {
  const std::string name = "font/test.kbf", text = "hello";
  // zlib with one stored block
  Bytes packed = {0x78, 0x01, 0x01, 5, 0, 0xFA, 0xFF};
  packed.insert(packed.end(), text.begin(), text.end());
  packed.insert(packed.end(), 4, 0);  // the check sum, not looked at
  Bytes b(32);
  PutBe(b, 0, 0x19751120u), PutBe(b, 8, 1);
  PutBe(b, 16, 32), PutBe(b, 20, static_cast<uint32_t>(32 + name.size() + 1));
  PutBe(b, 24, 5), PutBe(b, 28, static_cast<uint32_t>(packed.size()));
  b.insert(b.end(), name.begin(), name.end());
  b.push_back(0);
  b.insert(b.end(), packed.begin(), packed.end());
  return b;
}

static void TestArc() {
  Bytes b = Arc();
  const Bytes got = FromArc(b, "test.kbf");
  CHECK(std::string(got.begin(), got.end()) == "hello");
  CHECK(FromArc(b, "other.kbf").empty());
  b.resize(b.size() - 8);
  CHECK(FromArc(b, "test.kbf").empty());
  CHECK(FromArc({}, "test.kbf").empty());
}

static void TestFont() {
  Bytes kbf(32 + 2 * 16);
  std::memcpy(kbf.data(), "kbf", 3);
  kbf[12] = 20, kbf[13] = 2, kbf[15] = 1;
  PutBe(kbf, 20, 2);
  PutBe(kbf, 32, 'A'), PutBe(kbf, 48, 'g');
  const uint8_t g[] = {2, 1, 0xFF, 3, 5};
  std::memcpy(&kbf[54], g, 5);
  const Bytes dds = Dds(2, 2, "\0\0\0", 32, {255, 10, 10, 10, 255, 20, 20, 20, 255, 30, 30, 30, 255, 40, 40, 40});
  Font f = ReadFont(kbf, dds);
  CHECK(f.line == 20);
  CHECK(f.letters['A'].known && f.letters['g'].known && !f.letters['b'].known);
  const Letter& l = f.letters['g'];
  CHECK(l.w == 2 && l.h == 1 && l.x == -1 && l.y == 3 && l.step == 5);
  CHECK(l.u == 1 && l.v == 2);  // one cell per row, so the second letter is below the first; a cell starts with an empty row and column
  CHECK(Is(f.picture, 1, 1, {255, 255, 255, 40}));
  kbf[13] = 3;  // a cell wider than the picture
  CHECK(ReadFont(kbf, dds).picture.w == 0);
  CHECK(ReadFont({}, dds).picture.w == 0);
}

static void TestSprite() {
  Bytes csr(560 + 8192), col(32 + 2 * 64);
  csr[560 + 64 * 5 + 1] = 0x12;  // y 5: x 2 = colour 1, x 3 = colour 2
  const uint8_t red[] = {0, 0, 63}, over[] = {255, 63, 0};  // B G R
  std::memcpy(&col[32 + 64 + 4], red, 3);
  std::memcpy(&col[32 + 64 + 8], over, 3);
  const Picture p = ReadSprite(csr, col, 1, 2, 5, 3, 1);
  CHECK(p.w == 3 && p.h == 1);
  CHECK(Is(p, 0, 0, {255, 0, 0, 255}));
  CHECK(Is(p, 1, 0, {0, 255, 255, 255}));
  CHECK(Is(p, 2, 0, {0, 0, 0, 0}));
  CHECK(ReadSprite(csr, col, 2, 0, 0, 8, 8).w == 0);    // no such row of colours
  CHECK(ReadSprite(csr, col, 0, 124, 0, 8, 8).w == 0);  // over the edge
}

static void TestFigure() {
  // One sheet; picture 0 has one part, picture 1 two: the first on top, the second turned round and in other colours.
  Bytes csr(560 + 8192), col(32 + 2 * 64);
  csr[560] = 0x12;  // the first two pixels: colours 1, 2
  col[32 + 4 + 2] = 63, col[32 + 8 + 1] = 63, col[32 + 64 + 4] = 63;  // row 0: red, green; row 1: blue, black
  constexpr size_t kSheets = 80, kPictures = kSheets + 16 + 38;
  Bytes opd(kPictures + 16 + 2 * 45 + 8 + 3 * 22);
  const auto p16 = [&](size_t at, int v) { opd[at] = static_cast<uint8_t>(v >> 8), opd[at + 1] = static_cast<uint8_t>(v); };
  p16(0x36, kSheets), p16(0x3E, kPictures), p16(kSheets, 1), p16(kPictures, 2);
  opd[kSheets + 16] = 5, std::memcpy(&opd[kSheets + 17], "A.CSR", 5);
  const auto part = [&](size_t at, int x, int row, int flips) {
    p16(at, x), p16(at + 2, -1), p16(at + 10, 2), p16(at + 12, 1), opd[at + 14] = static_cast<uint8_t>(row), opd[at + 15] = static_cast<uint8_t>(flips);
  };
  const size_t first = kPictures + 16, second = first + 45 + 8 + 22;
  opd[first + 40] = 1, opd[first + 42] = 1, opd[second + 42] = 2;
  part(first + 45 + 8, 0, 0, 0), part(second + 45, -1, 0, 0), part(second + 45 + 22, 0, 1, 2);
  const auto sheet = [&](const std::string& name) { return name == "A.CSR" ? csr : Bytes{}; };
  const Picture p = ReadFigure(opd, 1, col, sheet);
  CHECK(p.w == 3 && p.h == 1);
  CHECK(Is(p, 0, 0, {255, 0, 0, 255}) && Is(p, 1, 0, {0, 255, 0, 255}) && Is(p, 2, 0, {0, 0, 255, 255}));
  CHECK(ReadFigure(opd, 0, col, sheet).w == 2 && ReadFigure(opd, 2, col, sheet).w == 0 && ReadFigure(opd, -1, col, sheet).w == 0);
  CHECK(ReadFigure(opd, 1, col, [](const std::string&) { return Bytes{}; }).w == 0);
  for (size_t n = opd.size(); n-- > 0;) {  // cut short: nothing, never a crash
    opd.resize(n);
    CHECK(ReadFigure(opd, 1, col, sheet).w == 0);
  }
}

static void TestOnScreen() {
  // Measured on the game's own prompts: the picture's colour and what is on the screen.
  Picture p{3, 1, {32, 78, 145, 255, 131, 174, 197, 200, 0, 255, 172, 0}};
  AsOnScreen(p);
  constexpr int kSeen[] = {17, 65, 133, 255, 119, 166, 191, 200, 0, 255, 164, 0};
  for (size_t i = 0; i < p.rgba.size(); ++i) CHECK(std::abs(static_cast<int>(p.rgba[i]) - kSeen[i]) <= 2);
}

static void TestSoften() {
  Picture p{4, 1, {200, 0, 0, 255, 200, 0, 0, 255, 9, 9, 9, 0, 9, 9, 9, 0}};
  Soften(p);
  CHECK(Is(p, 0, 0, {200, 0, 0, 255}));  // even stays even, also at the edge of the picture
  CHECK(p.rgba[7] == 191 && p.rgba[11] == 64 && p.rgba[15] == 0);  // a hard edge becomes a soft one,
  CHECK(p.rgba[4] == 200 && p.rgba[8] == 200 && p.rgba[9] == 0);   // and what can't be seen doesn't colour it
  Picture none;
  Soften(none);
}

static void TestCuts() {
  Picture p{100, 80, std::vector<uint8_t>(100 * 80 * 4)};
  const auto set = [&](int x, int y, uint8_t r, uint8_t a) { p.rgba[static_cast<size_t>(y * 100 + x) * 4] = r, p.rgba[static_cast<size_t>(y * 100 + x) * 4 + 3] = a; };
  for (int y = 0; y < 80; ++y) {
    for (int x = 20; x < 80; ++x) set(x, y, y < 74 ? 10 : 20, 255);
  }
  for (int x = 20; x < 80; ++x) {
    for (const int y : {40, 41, 72, 73, 74, 75}) set(x, y, 0, 0);
  }
  MendCuts(p);
  CHECK(Is(p, 50, 40, {0, 0, 0, 0}));     // a gap in the middle belongs to the picture
  CHECK(Is(p, 50, 72, {10, 0, 0, 255}));  // a cut near the edge gets the colour on its nearer side
  CHECK(Is(p, 50, 75, {20, 0, 0, 255}));
  CHECK(Is(p, 10, 75, {0, 0, 0, 0}));  // nothing beside it: stays empty
  Picture none;
  MendCuts(none);
}

int main() {
  TestDds();
  TestOnScreen();
  TestSoften();
  TestCuts();
  TestArc();
  TestFont();
  TestSprite();
  TestFigure();
  std::printf(g_fail == 0 ? "game_art_core_test: all checks passed\n" : "game_art_core_test: %d checks failed\n", g_fail);
  return g_fail == 0 ? 0 : 1;
}
