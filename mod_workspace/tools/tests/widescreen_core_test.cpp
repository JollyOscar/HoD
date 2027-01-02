// Offline test for the experimental aspect ratios' shape math (src/widescreen_core.h) and the ping
// ring inside the picture (src/map_ping_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/widescreen_core_test.cpp -o /tmp/t && /tmp/t
#include "map_ping_core.h"
#include "widescreen_core.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace core = harmony::widescreen::core;

static int g_fail = 0;
#define CHECK(cond, ...)                               \
  do {                                                 \
    if (!(cond)) {                                     \
      ++g_fail;                                        \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
    }                                                  \
  } while (0)

static bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) < eps; }
static bool Same(const core::Rect& a, const core::Rect& b) {
  return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.w, b.w) && Near(a.h, b.h);
}

// widescreen.cpp's FitRatio as it was before the move to widescreen_core.h (v3.2.11), to prove
// the move changed nothing.
static void OldFitRatio(int num, int den, uint32_t width, uint32_t height, uint32_t* out_w, uint32_t* out_h) {
  const auto round_to = [](double value, uint32_t step) {
    return static_cast<uint32_t>((value + step / 2.0) / step) * step;
  };
  const auto fits = [](uint32_t w, uint32_t h) {
    const uint64_t rows = (h / 2 + 15) / 16 * 16;
    return uint64_t(w) * rows * 8 <= 10ull * 1024 * 1024;
  };
  const double ratio = double(num) / den;
  uint32_t start = num * 9 > den * 16 ? height : round_to(double(width) * den / num, 16);
  *out_w = width;
  *out_h = height;
  double best = 1e9;
  uint32_t first = 0;
  for (uint32_t h = start; h >= height / 2; h -= 16) {
    const uint32_t w = round_to(h * ratio, 160);
    if (!fits(w, h)) continue;
    if (!first) first = h;
    if (h + 64 < first) break;
    const double error = std::abs(double(w) / h - ratio) / ratio;
    if (error < best - 0.001) {
      best = error;
      *out_w = w;
      *out_h = h;
    }
  }
}

// The window fits the mod used before (cards.cpp / card_aura.cpp, sorin_crush.cpp).
static core::Rect OldViewFit(float win_w, float win_h, float view_w, float view_h) {
  const float fit = std::min(win_w / view_w, win_h / view_h);
  return {(win_w - view_w * fit) * 0.5f, (win_h - view_h * fit) * 0.5f, view_w * fit, view_h * fit};
}
static core::Rect OldCrushFrame(float win_w, float win_h) {
  constexpr float kGame = 16.0f / 9.0f;
  const float w = win_w / win_h > kGame ? win_h * kGame : win_w;
  const float h = win_w / win_h > kGame ? win_h : win_w / kGame;
  return {(win_w - w) * 0.5f, (win_h - h) * 0.5f, w, h};
}

static core::BackBuffer Resolve(const char* setting, uint32_t w = 1920, uint32_t h = 1080) {
  core::BackBuffer b;
  const bool changed = core::ResolveBackBuffer(setting, w, h, &b);
  CHECK(changed, "%s at %ux%u should change the back buffer", setting, w, h);
  return b;
}

int main() {
  // ---- 1. Back buffer sizes, for every choice in F6 > Settings > Graphics > Aspect ratio -------------------
  {
    core::BackBuffer b;
    CHECK(!core::ResolveBackBuffer("16:9", 1920, 1080, &b), "16:9 leaves it alone");
    CHECK(!core::ResolveBackBuffer("1920x1080", 1920, 1080, &b), "an exact 16:9 size leaves it alone");
    CHECK(!core::ResolveBackBuffer("wide", 1920, 1080, &b), "nonsense leaves it alone");
    CHECK(!core::ResolveBackBuffer("0:9", 1920, 1080, &b), "zero leaves it alone");
    CHECK(!core::ResolveBackBuffer("99999999999:9", 1920, 1080, &b), "a number past int leaves it alone");
    CHECK(!core::ResolveBackBuffer("21:99999", 1920, 1080, &b), "a part past 16384 leaves it alone");
    CHECK(!core::ResolveBackBuffer("-21:9", 1920, 1080, &b), "a negative part leaves it alone");
    CHECK(!core::ResolveBackBuffer("21 :9", 1920, 1080, &b), "a space before the separator leaves it alone");
    {
      int n = 0, d = 0;
      CHECK(core::ParseRatio(" 21: 9", &n, &d) && n == 21 && d == 9, "spaces before each number are read, as before");
      CHECK(core::ParseRatio("16384x16384", &n, &d) && n == 16384, "16384 is the largest part");
    }
  }
  struct Want {
    const char* setting;
    uint32_t mode_w, mode_h, w, h;
  } const wants[] = {
      // 1080p video mode (the default)
      {"16:10", 1920, 1080, 1920, 1200},
      {"1280x800", 1920, 1080, 1280, 800},
      {"21:9", 1920, 1080, 2400, 1032},  // 2.326: a little narrower than a 2560x1080 / 3440x1440 screen
      {"32:9", 1920, 1080, 2880, 808},   // EDRAM: only 808 rows at 32:9, scaled up to the window
      // 720p video mode
      {"16:10", 1280, 720, 1280, 800},
      {"21:9", 1280, 720, 1600, 688},
      {"32:9", 1280, 720, 2560, 720},
  };
  for (const Want& w : wants) {
    const core::BackBuffer b = Resolve(w.setting, w.mode_w, w.mode_h);
    CHECK(b.width == w.w && b.height == w.h, "%s at %ux%u: %ux%u, want %ux%u", w.setting, w.mode_w, w.mode_h,
          b.width, b.height, w.w, w.h);
    CHECK(b.fits_edram, "%s at %ux%u must fit EDRAM", w.setting, w.mode_w, w.mode_h);
    // Width in steps of two 80-pixel tiles; height in 16-row steps (down from the game's own on a
    // wider picture, whole tiles on a taller one).
    CHECK(b.width % 160 == 0 && (b.height % 16 == 0 || (w.mode_h - b.height) % 16 == 0), "%s: %ux%u off the tile steps", w.setting, b.width,
          b.height);
  }
  CHECK(!Resolve("2560x1080").fits_edram, "2560x1080 is too big for EDRAM (the known bottom-rows bug)");
  CHECK(Resolve("2400x1080").fits_edram && Resolve("2400x1080").exact, "2400x1080 fits, as an exact size");

  // The move to widescreen_core.h changed no size: same answers as the old code for many ratios and modes.
  int compared = 0;
  for (uint32_t mode : {720u, 1080u}) {
    const uint32_t mode_w = mode == 720u ? 1280u : 1920u;
    for (int num = 1; num <= 64; ++num) {
      for (int den = 1; den <= 32; ++den) {
        if (num * 9 == den * 16) continue;
        uint32_t ow = 0, oh = 0, nw = 0, nh = 0;
        OldFitRatio(num, den, mode_w, mode, &ow, &oh);
        core::FitRatio(num, den, mode_w, mode, &nw, &nh);
        CHECK(ow == nw && oh == nh, "%d:%d at %u: old %ux%u, new %ux%u", num, den, mode, ow, oh, nw, nh);
        ++compared;
      }
    }
  }
  CHECK(compared > 4000, "compared %d ratios", compared);

  // ---- 2. At 16:9, the frame is what the overlays always used -----------------------------------
  const float windows[][2] = {{1920, 1080}, {1280, 720},  {2560, 1440}, {1280, 800},  {1920, 1200},
                              {2560, 1080}, {3440, 1440}, {5120, 1440}, {3840, 1080}, {800, 600}};
  for (const auto& win : windows) {
    const core::Frame f = core::MakeFrame(win[0], win[1], 0, 0, true);
    CHECK(!f.wide && !f.tall, "16:9 is neither wide nor tall");
    CHECK(Same(f.picture, OldCrushFrame(win[0], win[1])), "16:9 picture in %.0fx%.0f = the old Sorin crush frame",
          win[0], win[1]);
    CHECK(Same(f.ui, f.picture), "16:9: the UI is the whole picture");
    // The world view (1920x1080 units) fits the picture exactly where it fit the window before.
    const core::ViewMap m = core::FitView(f.picture, 1920.0f, 1080.0f);
    CHECK(Same(m.area, OldViewFit(win[0], win[1], 1920.0f, 1080.0f)), "16:9 view in %.0fx%.0f moved", win[0], win[1]);
    CHECK(Near(m.fit, std::min(win[0] / 1920.0f, win[1] / 1080.0f), 1e-4f), "16:9 view scale in %.0fx%.0f", win[0],
          win[1]);
  }
  // A 16:9 window and picture: all three rectangles are the window.
  {
    const core::Frame f = core::MakeFrame(1920, 1080, 0, 0, true);
    const core::Rect win{0, 0, 1920, 1080};
    CHECK(Same(f.picture, win) && Same(f.ui, win), "16:9 in 16:9: everything is the window");
  }
  // Bit for bit, not just within 0.01 px: every 16:9 window size gives back the window itself.
  for (int k = 1; k <= 480; ++k) {
    const float ww = 16.0f * static_cast<float>(k), wh = 9.0f * static_cast<float>(k);
    const core::Rect p = core::MakeFrame(ww, wh, 0, 0, true).picture;
    CHECK(p.x == 0.0f && p.y == 0.0f && p.w == ww && p.h == wh, "%.0fx%.0f: picture %.9g,%.9g %.9gx%.9g", ww, wh,
          p.x, p.y, p.w, p.h);
  }
  // 16:9 on an ultrawide screen (aspect_ratio auto): pillarboxed, black bars at the sides.
  {
    const core::Frame f = core::MakeFrame(3440, 1440, 0, 0, true);
    CHECK(Near(f.picture.w, 2560) && Near(f.picture.h, 1440) && Near(f.picture.x, 440) && Near(f.picture.y, 0),
          "16:9 on 3440x1440: %.0f,%.0f %.0fx%.0f", f.picture.x, f.picture.y, f.picture.w, f.picture.h);
  }

  // ---- 3. Other pictures -----------------------------------------------------------------------
  // 21:9 picture (2400x1032) filling a 2560x1080 screen as closely as it can.
  {
    const core::Frame f = core::MakeFrame(2560, 1080, 2400, 1032, true);
    CHECK(f.wide && !f.tall, "21:9 is wide");
    CHECK(Near(f.picture.h, 1080) && Near(f.picture.w, 1080.0f * 2400.0f / 1032.0f) && f.picture.x > 0.0f &&
              f.picture.x < 40.0f,
          "21:9 on 2560x1080: thin side bars, %.1f px", f.picture.x);
    CHECK(Near(f.ui.h, 1080) && Near(f.ui.w, 1920) && Near(f.ui.CentreX(), 1280), "21:9 UI: 1920x1080 in the middle");
  }
  // 21:9 picture in a 16:9 window: letterboxed (bars top and bottom), UI 16:9 inside the picture.
  {
    const core::Frame f = core::MakeFrame(1920, 1080, 2400, 1032, true);
    CHECK(Near(f.picture.w, 1920) && Near(f.picture.h, 1920.0f * 1032.0f / 2400.0f) && f.picture.y > 100.0f,
          "21:9 in 16:9: letterbox, picture %.0fx%.0f at y %.0f", f.picture.w, f.picture.h, f.picture.y);
    CHECK(Near(f.ui.h, f.picture.h) && Near(f.ui.w, f.picture.h * 16.0f / 9.0f) && Near(f.ui.y, f.picture.y),
          "21:9 in 16:9: UI %.0fx%.0f", f.ui.w, f.ui.h);
    CHECK(f.ui.x > f.picture.x && f.ui.Right() < f.picture.Right(), "the UI sits inside the picture");
  }
  // 32:9 picture (2880x808) on a 5120x1440 screen.
  {
    const core::Frame f = core::MakeFrame(5120, 1440, 2880, 808, true);
    CHECK(f.wide, "32:9 is wide");
    CHECK(Near(f.picture.w, 5120, 1.0f) && f.picture.h < 1440.0f && f.picture.h > 1430.0f,
          "32:9 on 5120x1440: %.0fx%.0f", f.picture.w, f.picture.h);
    CHECK(Near(f.ui.w, f.picture.h * 16.0f / 9.0f) && Near(f.ui.CentreX(), 2560, 1.0f), "32:9 UI in the middle");
  }
  // 16:10 picture (1920x1200) on a 1920x1200 screen: tall, UI keeps the full width.
  {
    const core::Frame f = core::MakeFrame(1920, 1200, 1920, 1200, true);
    CHECK(f.tall && !f.wide, "16:10 is tall");
    CHECK(Same(f.picture, core::Rect{0, 0, 1920, 1200}), "16:10 on 16:10: the picture is the window");
    CHECK(Near(f.ui.w, 1920) && Near(f.ui.h, 1080) && Near(f.ui.y, 60), "16:10 UI: 1920x1080, 60 px from the top");
  }
  // Steam Deck (1280x800 picture on its 1280x800 screen).
  {
    const core::Frame f = core::MakeFrame(1280, 800, 1280, 800, true);
    CHECK(Same(f.picture, core::Rect{0, 0, 1280, 800}) && Near(f.ui.h, 720) && Near(f.ui.y, 40), "Steam Deck frame");
  }
  // aspect_ratio_ui_fix off: the game stretches its UI over the whole picture.
  {
    const core::Frame f = core::MakeFrame(2560, 1080, 2400, 1032, false);
    CHECK(Same(f.ui, f.picture), "UI fix off: the UI is the whole picture");
  }
  // A view that is not the picture's shape keeps its shape, centred in the picture (what the PC
  // check decides: whether 0x8291CFB8 grows with the picture or stays 1920).
  {
    const core::Frame f = core::MakeFrame(2560, 1080, 2400, 1032, true);
    const core::ViewMap narrow = core::FitView(f.picture, 1920.0f, 1080.0f);
    CHECK(Near(narrow.area.h, f.picture.h) && Near(narrow.area.w, f.picture.h * 16.0f / 9.0f),
          "a 1920x1080 view in a 21:9 picture is its 16:9 middle");
    const core::ViewMap wide = core::FitView(f.picture, 2400.0f, 1032.0f);
    CHECK(Same(wide.area, f.picture), "a view as wide as the picture fills it");
  }
  // Degenerate input never yields NaN.
  {
    const core::Frame f = core::MakeFrame(0, 0, 2400, 1032, true);
    CHECK(!f.picture.Valid(), "no window: no picture");
    const core::ViewMap m = core::FitView(f.picture, 1920, 1080);
    CHECK(!m.area.Valid() && std::isfinite(m.fit), "no window: no view");
  }

  // ---- 4. Ping and teammate arrows stay on the picture -------------------------------------------
  {
    const core::Frame f = core::MakeFrame(3440, 1440, 0, 0, true);  // 16:9 on ultrawide: side bars
    const core::Rect& p = f.picture;
    for (int deg = 0; deg < 360; deg += 5) {
      const float rad = deg * 3.14159265f / 180.0f;
      const auto m = harmony::map_ping::PlaceMarkerIn(std::cos(rad) * 5000.0f, std::sin(rad) * 5000.0f, p.x, p.y,
                                                      p.w, p.h);
      CHECK(m.x >= p.x && m.x <= p.Right() && m.y >= p.y && m.y <= p.Bottom(), "%d deg: (%.0f, %.0f) off the picture",
            deg, m.x, m.y);
    }
    const auto here = harmony::map_ping::PlaceMarkerIn(10.0f, 10.0f, p.x, p.y, p.w, p.h);
    CHECK(here.here && Near(here.x, p.CentreX()) && Near(here.y, p.CentreY()), "'here' is the picture's centre");
    // In a full 16:9 window PlaceMarkerIn is PlaceMarker.
    const auto a = harmony::map_ping::PlaceMarker(800.0f, -300.0f, 1920, 1080);
    const auto b = harmony::map_ping::PlaceMarkerIn(800.0f, -300.0f, 0, 0, 1920, 1080);
    CHECK(Near(a.x, b.x) && Near(a.y, b.y) && a.metres == b.metres, "same as before at 16:9");
  }

  if (g_fail) {
    std::printf("%d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("widescreen_core_test: all checks passed\n");
  return 0;
}
