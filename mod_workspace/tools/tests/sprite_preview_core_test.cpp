// Offline unit test for the figures the palette previews show (src/sprite_preview_core.h).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/sprite_preview_core_test.cpp -o sprite_preview_core_test   (one line)
//   ./sprite_preview_core_test                         no game files needed
//   ./sprite_preview_core_test <sheet.csr> [corner]    also reads sheet 0 of your own copy of a sheet
//                                                      (f_soma00.csr, the built f_sorin00.csr ...) and
//                                                      prints what the preview takes from it
// Exit code 0 = every check passed.

#include "sprite_preview_core.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace harmony::sprite_preview;

static int g_fail = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      ++g_fail;                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                               \
  } while (0)

using Sheet = std::vector<uint8_t>;

static Sheet Empty() { return Sheet(kDim * kDim, 0); }

static void Fill(Sheet& s, int x0, int y0, int w, int h, uint8_t v) {
  for (int y = y0; y < y0 + h; ++y)
    for (int x = x0; x < x0 + w; ++x) s[y * kDim + x] = v;
}

// A rough standing figure: head, body, legs, all one blob.
static void Figure(Sheet& s, int x0, int y0, int w, int h, uint8_t v = 3) {
  Fill(s, x0 + w / 2 - 4, y0, 8, 10, v);           // head
  Fill(s, x0, y0 + 10, w, h / 2, v);               // body and arms
  Fill(s, x0 + 2, y0 + 10 + h / 2, w - 4, h - 10 - h / 2, v);  // legs
}

// A crescent-ish slash: a thin diagonal band.
static void Slash(Sheet& s, int x0, int y0, int w, int h) {
  for (int y = 0; y < h; ++y) {
    const int c = x0 + y * (w - 5) / (h - 1);
    Fill(s, c, y0 + y, 5, 1, 15);
  }
}

static bool Same(const Box& a, int x0, int y0, int x1, int y1) {
  return a[0] == x0 && a[1] == y0 && a[2] == x1 && a[3] == y1;
}

// The preview's figure finder exactly as it was in mod_extras.cpp before sprite_preview_core.h, so the
// game's own characters provably keep what they showed.
static Figures Legacy(const uint8_t* idx) {
  Figures r;
  std::vector<uint8_t> seen(kDim * kDim, 0);
  std::vector<int> stack;
  std::vector<Box> figs;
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
      const int w = x1 + 1 - x0, h = y1 + 1 - y0;
      if (h >= 36 && h <= 72 && w >= 10 && w <= 40 && n >= 150) figs.push_back({x0, y0, x1 + 1, y1 + 1});
    }
  }
  if (figs.empty()) return r;
  std::stable_sort(figs.begin(), figs.end(), [](const auto& a, const auto& b) {
    return (a[1] / 16 != b[1] / 16) ? (a[1] / 16 < b[1] / 16) : (a[0] < b[0]);
  });
  const int w0 = figs[0][2] - figs[0][0], h0 = figs[0][3] - figs[0][1];
  for (const auto& f : figs) {
    const int w = f[2] - f[0], h = f[3] - f[1];
    if (std::abs(h - h0) <= 6 && std::abs(w - w0) <= 10 && r.frames.size() < 8) {
      r.frames.push_back(f);
      r.frame_w = std::max(r.frame_w, w);
      r.frame_h = std::max(r.frame_h, h);
    }
  }
  return r;
}

static bool Equal(const Figures& a, const Figures& b) {
  return a.frames == b.frames && a.frame_w == b.frame_w && a.frame_h == b.frame_h;
}

// Sheet 0 of a .csr as LoadSpritePreview reads it: 560-byte header, 128x128 4bpp, high nibble first.
static bool ReadCsr(const char* path, Sheet& s) {
  std::ifstream in(path, std::ios::binary);
  std::vector<char> raw(560 + 8192);
  if (!in || !in.read(raw.data(), static_cast<std::streamsize>(raw.size()))) return false;
  s = Empty();
  for (int i = 0; i < kDim * kDim; ++i) {
    const uint8_t b = static_cast<uint8_t>(raw[560 + i / 2]);
    s[i] = (i & 1) ? static_cast<uint8_t>(b & 15u) : static_cast<uint8_t>(b >> 4);
  }
  return true;
}

static void Print(const char* what, const Figures& f) {
  std::printf("%s: %zu frame(s), %d x %d\n", what, f.frames.size(), f.frame_w, f.frame_h);
  for (const Box& b : f.frames) std::printf("  at %d,%d to %d,%d\n", b[0], b[1], b[2], b[3]);
}

int main(int argc, char** argv) {
  // 1. The game's own characters: a row of idle frames, plus pieces that aren't figures. Same as before.
  {
    Sheet s = Empty();
    for (int i = 0; i < 4; ++i) Figure(s, 2 + i * 30, 2, 24, 50, static_cast<uint8_t>(1 + i));
    Fill(s, 2, 70, 90, 12, 5);   // wide piece: not a figure
    Fill(s, 100, 70, 6, 6, 7);   // speck
    Figure(s, 100, 80, 22, 46);  // similar size, lower row: a later frame
    const Figures now = FindFigures(s.data()), old = Legacy(s.data());
    CHECK(Equal(now, old));
    CHECK(now.frames.size() == 5);
    CHECK(Same(now.frames[0], 2, 2, 26, 52));
  }
  // ... and on noisy sheets of every density, figure-sized or not.
  {
    uint32_t seed = 12345u;
    auto rnd = [&](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % n); };
    for (int t = 0; t < 300; ++t) {
      Sheet s = Empty();
      const int shapes = 1 + rnd(12);
      for (int k = 0; k < shapes; ++k) {
        const int kind = rnd(3);
        const int w = (kind == 2 ? 4 : 10) + rnd(50), h = (kind == 2 ? 4 : 24) + rnd(80);
        const int x = rnd(kDim - w), y = rnd(kDim - h);
        if (kind == 0) Slash(s, x, y, w, h);
        else if (kind == 1) Figure(s, x, y, w, h, static_cast<uint8_t>(1 + rnd(15)));
        else Fill(s, x, y, w, h, static_cast<uint8_t>(1 + rnd(15)));
      }
      CHECK(Equal(FindFigures(s.data()), Legacy(s.data())));
    }
  }
  // 2. Sorin's sheet 0 as build_sorin_art.py packs it: his standing picture (43 x 53 with the sheath)
  //    at the top left, a slash piece (19 x 41) at the top right, wide pieces of other poses below.
  Sheet sorin = Empty();
  Figure(sorin, 1, 1, 43, 53);
  Slash(sorin, 102, 0, 19, 41);
  Fill(sorin, 1, 56, 88, 35, 4);
  Fill(sorin, 93, 53, 33, 74, 6);  // 74 tall: no figure either
  {
    const Figures old = FindFigures(sorin.data());
    CHECK(old.frames.size() == 1 && Same(old.frames[0], 102, 0, 121, 41));  // the bug: only the slash fits
    const Figures f = FindCornerFigure(sorin.data());
    CHECK(f.frames.size() == 1);
    CHECK(f.frames.size() == 1 && Same(f.frames[0], 1, 1, 44, 54));
    CHECK(f.frame_w == 43 && f.frame_h == 53);
  }
  // 3. A part drawn apart from the body (a blade beside the head), mostly inside its box, joins it;
  //    a neighbouring piece does not, nor a blob of two other pieces that only clips its corner.
  {
    Sheet s = Empty();
    Figure(s, 1, 1, 30, 50);     // box 1,1 to 31,51; the head is 8 wide at the top
    Fill(s, 22, 3, 14, 2, 9);    // blade right of the head, apart from it, 9 of 14 columns inside
    Fill(s, 38, 1, 30, 60, 2);   // next piece
    Fill(s, 32, 51, 40, 30, 4);  // a blob below and right that spans two pieces ...
    Fill(s, 30, 49, 3, 2, 4);    // ... with a sliver reaching into the corner of the figure's box
    CHECK(s[49 * kDim + 30] == 4 && s[50 * kDim + 28] != 0 && s[50 * kDim + 29] == 0);  // apart from the legs
    const Figures f = FindCornerFigure(s.data());
    CHECK(f.frames.size() == 1 && Same(f.frames[0], 1, 1, 36, 51));
  }
  // 4. Nothing figure-like at all: no frame, so the preview stays empty instead of showing a scrap.
  {
    Sheet s = Empty();
    CHECK(FindCornerFigure(s.data()).frames.empty());
    Fill(s, 1, 1, 60, 10, 3);  // a flat piece: too low
    CHECK(FindCornerFigure(s.data()).frames.empty());
    CHECK(FindFigures(Empty().data()).frames.empty());
  }
  // 4b. Sorin's frame origin from his .opd: the aura preview stands him on it, not on his box's middle
  //     (the sheath made his body sit off the aura).
  {
    std::vector<uint8_t> b(0x50 + 16 + 2 * 45 + 8 + 3 * 22, 0);
    const auto put16 = [&](size_t o, int v) { b[o] = static_cast<uint8_t>((v >> 8) & 0xFF); b[o + 1] = static_cast<uint8_t>(v & 0xFF); };
    const auto put32 = [&](size_t o, uint32_t v) { put16(o, static_cast<int>(v >> 16)); put16(o + 2, static_cast<int>(v & 0xFFFF)); };
    put32(0x20, static_cast<uint32_t>(b.size()));
    put32(0x20 + 7 * 4, 0x50);       // frame section
    put16(0x50, 2);                  // two frames
    size_t p = 0x50 + 16;
    b[p + 42] = 1;                   // frame 0: one part
    p += 45;
    put16(p + 4, 0); put16(p + 6, 70); put16(p + 8, 70);
    p += 22;
    const size_t h1 = p;
    put16(h1 + 33, 3);               // frame 1: header offset 3, one hit box, two parts
    b[h1 + 40] = 1;
    b[h1 + 42] = 2;
    p += 45 + 8;
    put16(p, static_cast<uint16_t>(-30)); put16(p + 4, 1); put16(p + 6, 0); put16(p + 8, 0);  // on sheet 1
    p += 22;
    put16(p, static_cast<uint16_t>(-20)); put16(p + 4, 0); put16(p + 6, 1); put16(p + 8, 1);  // sheet 0, top left
    CHECK(OpdFrameOriginColumn(b.data(), b.size(), 1) == 1 + 20 + 3);
    CHECK(OpdFrameOriginColumn(b.data(), b.size(), 0) == 70);
    CHECK(OpdFrameOriginColumn(b.data(), b.size(), 2) == -1);                 // no such frame
    CHECK(OpdFrameOriginColumn(b.data(), b.size() - 1, 1) == -1);             // size field wrong: not an opd
    CHECK(OpdFrameOriginColumn(b.data(), 0x40, 1) == -1);
  }
  // 5. Optional: your own sheet.
  if (argc >= 2) {
    Sheet s;
    if (!ReadCsr(argv[1], s)) {
      std::printf("FAIL: can't read %s\n", argv[1]);
      return 1;
    }
    const bool corner = argc >= 3 && std::string(argv[2]) == "corner";
    const Figures f = corner ? FindCornerFigure(s.data()) : FindFigures(s.data());
    Print(corner ? "corner figure (Sorin)" : "standing figures", f);
    CHECK(!f.frames.empty());
    if (!corner) CHECK(Equal(f, Legacy(s.data())));
    if (corner && !f.frames.empty()) {
      CHECK(f.frames[0][0] == 1 && f.frames[0][1] == 1);  // the packer's first piece, one-pixel gap
      CHECK(f.frame_h >= 36 && f.frame_h <= 124);
    }
    if (corner) Print("what the old size rule picked", FindFigures(s.data()));
  }
  if (g_fail) {
    std::printf("%d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("sprite_preview_core_test: all checks passed\n");
  return 0;
}
