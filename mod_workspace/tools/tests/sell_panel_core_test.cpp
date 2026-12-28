// Offline test for the place of the Sell Extras panel (src/sell_panel_core.h). Plain g++, no game files:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sell_panel_core_test.cpp -o /tmp/t && /tmp/t
#include "sell_panel_core.h"

#include <cstdio>

#include "widescreen_core.h"

namespace sp = harmony::sell_panel;
namespace ws = harmony::widescreen::core;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

static bool Apart(const sp::Box& a, const sp::Box& b) {
  return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

// Eight items with long names, more behind them.
static sp::Content Full(int names = 8, bool rest = true) {
  sp::Content c;
  c.line = 17.0f, c.separator = 5.0f, c.pad_x = 10.0f, c.pad_y = 7.0f;
  c.gap = 16.0f, c.title = 260.0f, c.hint = 300.0f, c.total = 130.0f, c.key = 140.0f;
  c.names = names, c.rest = rest, c.widest = 175.0f;
  return c;
}

static float High(const sp::Fit& f, const sp::Content& c) {
  const int rows = (f.names + f.columns - 1) / f.columns + (f.more ? 1 : 0) + (f.hint ? 2 : 0);
  const int fixed = (f.one_line ? 2 : 3) + c.extra;
  return c.pad_y * 2.0f + c.separator * (f.names > 0 ? 2.0f : 1.0f) + c.line * f.text * static_cast<float>(rows + fixed);
}
static float Wide(const sp::Fit& f, const sp::Content& c) {
  float w = std::max(c.title, f.one_line ? c.total + c.gap + c.key : std::max(c.total, c.key));
  if (f.names > 0) w = std::max(w, c.widest * static_cast<float>(f.columns) + c.gap * static_cast<float>(f.columns - 1));
  if (f.hint) w = std::max(w, c.hint);
  return w * f.text + c.pad_x * 2.0f;
}

int main() {
  // 16:9, 4:3, 16:10 and ultrawide windows, all three screens: beside the cards and inside its place, whatever is in it.
  constexpr float kWindows[][2] = {{1280, 720}, {1920, 1080}, {3840, 2160}, {1024, 768}, {1600, 1200}, {1280, 800}, {3440, 1440}};
  for (const auto& w : kWindows) {
    const ws::Rect r = ws::MakeFrame(w[0], w[1], 0, 0, true).ui;
    const sp::Box ui{r.x, r.y, r.w, r.h};
    const float s = ui.w / 1280.0f;
    const sp::Box cards{ui.x + sp::kCards.x * s, ui.y + sp::kCards.y * s, sp::kCards.w * s, sp::kCards.h * s};
    for (const int page : {12, 13, 40}) {
      const sp::Box place = sp::PlaceFor(page, ui);
      CHECK(Apart(place, cards));
      CHECK(place.x >= ui.x && place.y >= ui.y && place.x + place.w <= ui.x + ui.w && place.y + place.h <= ui.y + ui.h);
      for (int names = 0; names <= 8; ++names) {
        for (int extra = 0; extra <= 2; ++extra) {
          sp::Content c = Full(names, names == 8);
          c.extra = extra;
          const sp::Fit f = sp::FitTo(place, c);
          CHECK(High(f, c) <= place.h + 0.01f);
          CHECK(Wide(f, c) <= place.w + 0.01f);
          CHECK(f.names <= names && (f.names == names || f.more || f.names == 0));
        }
      }
    }
  }
  // Same place on the host's and the guest's screen, another one in single player.
  const sp::Box hd{0.0f, 0.0f, 1280.0f, 720.0f};
  CHECK(sp::PlaceFor(12, hd).x == sp::PlaceFor(13, hd).x && sp::PlaceFor(12, hd).x != sp::PlaceFor(40, hd).x);
  // A big screen has room for everything, a small one lists less and says so.
  const sp::Fit big = sp::FitTo(sp::PlaceFor(12, {0.0f, 0.0f, 1920.0f, 1080.0f}), Full());
  CHECK(big.names == 8 && big.more && big.hint && big.columns == 2 && big.text == 1.0f);
  const sp::Fit small = sp::FitTo(sp::PlaceFor(12, {0.0f, 96.0f, 1024.0f, 576.0f}), Full());
  CHECK(small.names < 8 && small.more);
  // A tiny window: smaller text, still the total and the key.
  CHECK(sp::FitTo({0.0f, 0.0f, 200.0f, 60.0f}, Full()).text < 1.0f);
  if (g_fail) return 1;
  std::printf("sell_panel_core: all checks passed\n");
  return 0;
}
