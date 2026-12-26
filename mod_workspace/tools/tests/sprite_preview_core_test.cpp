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

// An animation file with only what ReadStanding looks at (layout: tools/opd_tool.py).
struct TestPart {
  int x, y, sheet, u, v, w, h, flip;
};
struct TestPicture {
  int origin_x, origin_y, hits;
  std::vector<TestPart> parts;
};
static std::vector<uint8_t> MakeOpd(const std::vector<std::string>& sheets, const std::vector<TestPicture>& pictures,
                                    const std::vector<std::vector<std::array<int, 2>>>& anims) {
  std::vector<uint8_t> b(0x118, 0);
  const auto set16 = [&](size_t o, int v) { b[o] = static_cast<uint8_t>((v >> 8) & 255); b[o + 1] = static_cast<uint8_t>(v & 255); };
  const auto set32 = [&](size_t o, size_t v) { set16(o, static_cast<int>(v >> 16)); set16(o + 2, static_cast<int>(v & 0xFFFF)); };
  const auto add = [&](size_t n) { const size_t o = b.size(); b.resize(o + n, 0); return o; };
  const auto table = [&](size_t field, size_t count) { const size_t o = add(16); set32(field, o); set16(o, static_cast<int>(count)); };
  table(0x34, sheets.size());
  for (const auto& name : sheets) {
    const size_t o = add(38);
    b[o] = static_cast<uint8_t>(name.size());
    std::copy(name.begin(), name.end(), b.begin() + static_cast<long>(o) + 1);
  }
  table(0x3C, pictures.size());
  for (const auto& f : pictures) {
    const size_t o = add(45 + 8 * static_cast<size_t>(f.hits));
    set16(o + 33, f.origin_x);
    set16(o + 35, f.origin_y);
    b[o + 40] = static_cast<uint8_t>(f.hits);
    b[o + 42] = static_cast<uint8_t>(f.parts.size());
    for (const TestPart& q : f.parts) {
      const size_t e = add(22);
      const int v[] = {q.x, q.y, q.sheet, q.u, q.v, q.w, q.h};
      for (size_t k = 0; k < 7; ++k) set16(e + 2 * k, v[k]);
      b[e + 15] = static_cast<uint8_t>(q.flip);
    }
  }
  table(0x44, anims.size());
  for (const auto& a : anims) {
    b[add(39) + 34] = static_cast<uint8_t>(a.size());
    for (const auto& step : a) {
      const size_t o = add(21);
      set16(o, step[0]);
      set16(o + 2, step[1]);
    }
  }
  set32(0x20, b.size());
  return b;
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
  // 5. The standing animation from an animation file: a body and a head from another sheet, mirrored, with a sword to the
  //    left; the second picture stands one pixel lower. What the figure stands on is in the middle of the box.
  {
    Sheet body = Empty(), head = Empty();
    Fill(body, 10, 20, 12, 30, 4);
    Fill(body, 10, 40, 1, 10, 5);  // left edge: on the right when mirrored
    Fill(body, 60, 0, 30, 2, 9);   // sword
    Fill(head, 0, 0, 8, 10, 7);
    const std::vector<TestPicture> pictures = {
        {0, 0, 0, {{-60, -60, 0, 0, 0, 128, 128, 0}}},  // not in the animation
        {100, 50, 2, {{94, 20, 0, 10, 20, 12, 30, 2}, {96, 10, 1, 0, 0, 8, 10, 0}, {64, 30, 0, 60, 0, 30, 2, 0}}},
        {0, 0, 1, {{-6, -30, 0, 10, 20, 12, 30, 0}, {-4, -39, 1, 0, 0, 8, 10, 0}}}};
    const auto opd = MakeOpd({"A.CSR", "b.csr"}, pictures, {{{0, 5}}, {{1, 60}, {2, 6}, {1, 30}}});
    const Standing st = ReadStanding(opd.data(), opd.size(), 1);
    CHECK(st.sheets.size() == 2 && st.sheets[0] == "A.CSR" && st.sheets[1] == "b.csr");
    CHECK(st.pictures.size() == 2 && st.steps.size() == 3 && st.steps[2].picture == 0 && st.steps[1].ticks == 6);
    CHECK(st.pictures[0].size() == 3 && st.pictures[0][0].x == -6 && st.pictures[0][0].y == -30 && st.pictures[0][0].flip_x);
    const auto sheet = [&](int i) { return i == 0 ? body.data() : i == 1 ? head.data() : nullptr; };
    std::vector<uint8_t> idx;
    const Figures f = BuildStanding(st, sheet, &idx);
    // 36 px of sword to the left, so 36 to the right as well; 40 high. A second shown, a moment, half a second.
    CHECK(f.frame_w == 72 && f.frame_h == 40 && f.frames.size() == 4 + 1 + 2);
    if (f.frames.size() == 7) {
      CHECK(f.frames[0] == f.frames[3] && f.frames[0] == f.frames[5] && f.frames[4] != f.frames[0]);
      const auto at = [&](const Box& b, int x, int y) { return idx[static_cast<size_t>((b[1] + y) * kDim + b[0] + x)]; };
      const Box &one = f.frames[0], &two = f.frames[4];
      CHECK(at(one, 36, 0) == 7 && at(one, 32, 0) == 7 && at(one, 31, 0) == 0 && at(one, 40, 0) == 0);  // head, round the middle
      CHECK(at(one, 41, 39) == 5 && at(one, 30, 39) == 4 && at(one, 0, 20) == 9);
      CHECK(at(two, 30, 39) == 5 && at(two, 41, 39) == 4 && at(two, 0, 20) == 0 && at(two, 36, 0) == 0 && at(two, 36, 1) == 7);
      // Nothing of one picture in the other, and a gap between them, so each stays a figure by itself.
      CHECK(one[2] < two[0] || one[3] < two[1]);
      CHECK(FindBlobs(idx.data()).size() == 2);
    }
    // More pictures than the sheet has room for: the first ones, never a cut one.
    std::vector<TestPicture> many;
    std::vector<std::array<int, 2>> steps;
    for (int i = 0; i < 20; ++i) {
      many.push_back(pictures[2]);
      steps.push_back({i, 6});
    }
    const auto big = MakeOpd({"A.CSR", "b.csr"}, many, {steps});
    const Figures g = BuildStanding(ReadStanding(big.data(), big.size(), 0), sheet, &idx);
    CHECK(g.frame_w == 12 && g.frame_h == 39 && g.frames.size() == 20);
    for (const Box& b : g.frames) CHECK(b[0] >= 0 && b[1] >= 0 && b[2] <= kDim && b[3] <= kDim);
    std::vector<TestPicture> wide(9, pictures[1]);
    const auto wide_opd = MakeOpd({"A.CSR", "b.csr"}, wide, {{{0, 6}, {1, 6}, {2, 6}, {3, 6}, {4, 6}, {5, 6}}});
    CHECK(BuildStanding(ReadStanding(wide_opd.data(), wide_opd.size(), 0), sheet, &idx).frames.size() == 3);
    // Not there, cut off or not such a file: nothing, so the search on the first sheet is used.
    CHECK(ReadStanding(opd.data(), opd.size(), 2).steps.empty() && ReadStanding(opd.data(), opd.size(), -1).steps.empty());
    CHECK(ReadStanding(opd.data(), opd.size() - 1, 1).steps.empty() && ReadStanding(nullptr, 0, 0).steps.empty());
    CHECK(BuildStanding(Standing{}, sheet, &idx).frames.empty());
    CHECK(BuildStanding(st, [&](int i) { return i == 0 ? body.data() : nullptr; }, &idx).frames.empty());
    auto bad = opd;
    for (size_t i = 0x24; i < bad.size(); ++i) {  // any damaged byte: no crash, no read outside
      const uint8_t was = bad[i];
      bad[i] = 0xFF;
      const Standing s = ReadStanding(bad.data(), bad.size(), 1);
      const Figures d = BuildStanding(s, sheet, &idx);
      for (const Box& b : d.frames) CHECK(b[0] >= 0 && b[1] >= 0 && b[2] <= kDim && b[3] <= kDim);
      bad[i] = was;
    }
    std::vector<uint8_t> csr(560 + kDim * kDim / 2, 0);
    csr[560] = 0x3A;
    const auto px = SheetPixels(csr);
    CHECK(px.size() == static_cast<size_t>(kDim * kDim) && px[0] == 3 && px[1] == 10 && px[2] == 0);
    csr.pop_back();
    CHECK(SheetPixels(csr).empty());
  }
  // 6. Optional: your own sheet.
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
