// Picture shape math for the experimental aspect ratios (src/widescreen.cpp), kept free of the
// SDK and ImGui so it can be tested offline (mod_workspace/tools/tests/widescreen_core_test.cpp,
// plain g++).
//
// Three rectangles matter once the picture is not 16:9:
// - the window: what ImGui calls io.DisplaySize, the whole client area;
// - the picture: where the presenter draws the game's back buffer inside the window, in the
//   back buffer's own shape (present_guest_aspect), letterboxed or pillarboxed;
// - the UI area: where the game draws its HUD and menus. With aspect_ratio_ui_fix on, a 16:9
//   area in the middle of a wider picture (the full picture width on a taller one, 16:10);
//   with it off, the whole picture (stretched).
// At 16:9 in a 16:9 window all three are the same, which is why the mod's overlays could use
// the window until now.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace harmony::widescreen::core {

// ---- The back buffer size (moved here unchanged from widescreen.cpp) ------------------------

// "21:9" -> 21, 9; "1280x800" -> 1280, 800; false for anything else. Each part is 1 to
// kMaxRatioPart: no picture is bigger, and the size math below stays inside its integers
// (sscanf's %d had no limit: "99999999999:9" was undefined behaviour).
constexpr long kMaxRatioPart = 16384;
inline bool ParseRatio(const std::string& text, int* num, int* den) {
  const char* p = text.c_str();
  char* end = nullptr;
  const long a = std::strtol(p, &end, 10);
  if (end == p || (*end != ':' && *end != 'x')) return false;
  const char* q = end + 1;
  const long b = std::strtol(q, &end, 10);
  if (end == q || a <= 0 || b <= 0 || a > kMaxRatioPart || b > kMaxRatioPart) return false;
  *num = static_cast<int>(a);
  *den = static_cast<int>(b);
  return true;
}

inline uint32_t RoundTo(double value, uint32_t step) {
  return static_cast<uint32_t>((value + step / 2.0) / step) * step;
}

// The Xbox 360 renders into 10 MB of EDRAM. The game always splits the screen into two horizontal
// strips (predicated tiling), each of which must fit with 8 bytes per pixel (colour + depth): at
// 2560 wide only 512 of 540 rows fit, and the missing bottom rows showed a copy of the top.
// 2400x1080 fits.
constexpr uint64_t kEdramBytes = 10ull * 1024 * 1024;
inline bool FitsEdram(uint32_t width, uint32_t height) {
  const uint64_t rows = (height / 2 + 15) / 16 * 16;  // one strip, in whole 16-row tiles
  return uint64_t(width) * rows * 8 <= kEdramBytes;
}

// The biggest picture of the ratio num:den that fits, starting at the game's own size: width in
// steps of 160 (two 80-pixel tiles), height in steps of 16. Of the heights that fit (up to 64
// rows below the first), the one whose rounded width comes closest to the ratio wins.
inline void FitRatio(int num, int den, uint32_t width, uint32_t height, uint32_t* out_w, uint32_t* out_h) {
  const double ratio = double(num) / den;
  uint32_t start = num * 9 > den * 16 ? height : RoundTo(double(width) * den / num, 16);
  *out_w = width;
  *out_h = height;
  double best = 1e9;
  uint32_t first = 0;
  for (uint32_t h = start; h >= height / 2; h -= 16) {
    const uint32_t w = RoundTo(h * ratio, 160);
    if (!FitsEdram(w, h)) continue;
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

// What HarmonyBackBufferSize does with the game's size: false when it stays as it is (16:9, or a
// setting it can't read). `setting` is the aspect_ratio cvar, "auto" already resolved.
struct BackBuffer {
  uint32_t width = 0, height = 0;
  int num = 16, den = 9;
  bool exact = false;      // an exact size like "2400x1080"
  bool fits_edram = true;  // false: the bottom rows show a copy of the top
};
inline bool ResolveBackBuffer(const std::string& setting, uint32_t width, uint32_t height, BackBuffer* out) {
  int num = 16, den = 9;
  if (!ParseRatio(setting, &num, &den) || num * 9 == den * 16) return false;
  out->num = num;
  out->den = den;
  if (num >= 320 && den >= 180) {
    out->width = static_cast<uint32_t>(num);
    out->height = static_cast<uint32_t>(den);
    out->exact = true;
  } else {
    FitRatio(num, den, width, height, &out->width, &out->height);
  }
  out->fits_edram = FitsEdram(out->width, out->height);
  return true;
}

// ---- Where things are in the window -----------------------------------------------------------

struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  float Right() const { return x + w; }
  float Bottom() const { return y + h; }
  float CentreX() const { return x + w * 0.5f; }
  float CentreY() const { return y + h * 0.5f; }
  bool Valid() const { return w > 0.0f && h > 0.0f && std::isfinite(x) && std::isfinite(y); }
};

// A box of the shape aspect (w / h), as large as fits in `outer`, centred.
inline Rect FitAspect(const Rect& outer, float aspect) {
  if (!outer.Valid() || !(aspect > 0.0f)) return outer;
  Rect r;
  if (outer.w / outer.h > aspect) {
    r.h = outer.h;
    r.w = outer.h * aspect;
  } else {
    r.w = outer.w;
    r.h = outer.w / aspect;
  }
  r.x = outer.x + (outer.w - r.w) * 0.5f;
  r.y = outer.y + (outer.h - r.h) * 0.5f;
  return r;
}

constexpr float kGameAspect = 16.0f / 9.0f;

struct Frame {
  Rect window;   // io.DisplaySize
  Rect picture;  // the game's picture in it
  Rect ui;       // the game's HUD and menus in it
  float picture_aspect = kGameAspect;
  bool wide = false;  // the picture is wider than 16:9 (21:9, 32:9)
  bool tall = false;  // the picture is taller than 16:9 (16:10, Steam Deck)
};

// picture_w / picture_h: the back buffer once widescreen changed it, 0 when it is the game's own
// (16:9). ui_fix: the aspect_ratio_ui_fix cvar.
inline Frame MakeFrame(float window_w, float window_h, uint32_t picture_w, uint32_t picture_h, bool ui_fix) {
  Frame f;
  f.window = {0.0f, 0.0f, window_w, window_h};
  if (picture_w && picture_h) f.picture_aspect = float(picture_w) / float(picture_h);
  // Integer test, the same as widescreen.cpp's, so 1920x1080 counts as exactly 16:9.
  if (picture_w && picture_h) {
    f.wide = uint64_t(picture_w) * 9 > uint64_t(picture_h) * 16;
    f.tall = uint64_t(picture_w) * 9 < uint64_t(picture_h) * 16;
  }
  f.picture = FitAspect(f.window, f.picture_aspect);
  // HarmonyUiOrthoScale keeps 1080 rows on a wider picture and 1920 columns on a taller one;
  // HarmonyUiPerspectiveAspect only acts on a wider one. Either way the UI is 16:9 and centred.
  f.ui = ui_fix ? FitAspect(f.picture, kGameAspect) : f.picture;
  return f;
}

// The game's world view (view_w x view_h units, from 0x8291CFB8 / 0x8291CFAC) drawn into the
// picture. Fit keeps the view's shape (what cards.cpp and card_aura.cpp did with the window);
// at 16:9 it is the picture itself. Whether the game widens view_w with the picture is one of
// the things the PC check reads (the "[widescreen] world view" log line).
struct ViewMap {
  float org_x = 0, org_y = 0, fit = 1;  // window = org + view units * fit
  Rect area;                            // the view's area in the window (clip to it)
};
inline ViewMap FitView(const Rect& picture, float view_w, float view_h) {
  ViewMap m;
  if (!picture.Valid() || !(view_w > 0.0f) || !(view_h > 0.0f)) return m;
  m.area = FitAspect(picture, view_w / view_h);
  m.fit = m.area.w / view_w;
  m.org_x = m.area.x;
  m.org_y = m.area.y;
  return m;
}

}  // namespace harmony::widescreen::core
