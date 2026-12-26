// harmonyrecomp - experimental: other picture aspect ratios (16:10, 21:9, 32:9).
//
// The game picks its back buffer size once at startup from the video mode:
// 1920x1080 or 1280x720 (sub_825C7210 in 2.04), stores it at 0x8291CC70 /
// 0x8291CC6C and creates the Direct3D device with it. Two mid-asm hooks
// (harmonyrecomp_config_tu2.toml) run right before those stores and replace
// the size, so the game renders a wider (or taller) picture; the presenter
// letterboxes it into the window. What the game does with the extra room
// (camera, HUD) is what this experiment is for.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "widescreen.h"

REXCVAR_DEFINE_STRING(aspect_ratio, "auto", "Video",
                      "Experimental: the game's picture aspect ratio, e.g. 16:10, 21:9, 32:9, or "
                      "an exact size like 1280x800 (16:9 is the original; auto = 16:9, on a "
                      "Steam Deck its screen's 1280x800; needs a restart)");

REXCVAR_DEFINE_BOOL(aspect_ratio_ui_fix, true, "Video",
                    "With another aspect_ratio: draw HUD and menus in their real shape, centred "
                    "(false: stretched over the whole width like the game does)");

namespace {

namespace core = harmony::widescreen::core;

// Steam sets SteamDeck=1 for games it starts on a Steam Deck; started from
// the desktop without Steam, the board name tells (Jupiter: LCD, Galileo: OLED).
bool IsSteamDeck() {
  const char* env = std::getenv("SteamDeck");
  if (env && std::string(env) == "1") return true;
#if !defined(_WIN32)
  if (FILE* f = std::fopen("/sys/devices/virtual/dmi/id/product_name", "r")) {
    char name[64] = {};
    const bool read = std::fgets(name, sizeof(name), f) != nullptr;
    std::fclose(f);
    const std::string product = read ? name : "";
    return product.rfind("Jupiter", 0) == 0 || product.rfind("Galileo", 0) == 0;
  }
#endif
  return false;
}

// The picture the game renders, once HarmonyBackBufferSize changed it (0: unchanged). Written
// once at startup on the game's thread, read by the mod's overlays on the UI thread.
std::atomic<uint32_t> g_width{0};
std::atomic<uint32_t> g_height{0};

// The last world view NoteWorldView logged.
std::atomic<uint64_t> g_view_logged{0};

}  // namespace

// r11 = back buffer width, r10 = height (the values the game is about to store).
void HarmonyBackBufferSize(PPCRegister& r10, PPCRegister& r11) {
  const uint32_t width = r11.u32;
  const uint32_t height = r10.u32;
  std::string setting = REXCVAR_GET(aspect_ratio);
  if (setting == "auto") {
    // On a Steam Deck: render at its screen's native 1280x800 (16:10)
    // instead of 16:9 with black bars.
    setting = IsSteamDeck() ? "1280x800" : "16:9";
  }
  core::BackBuffer size;
  if (!core::ResolveBackBuffer(setting, width, height, &size)) return;
  const uint32_t new_width = size.width;
  const uint32_t new_height = size.height;
  if (size.exact && !size.fits_edram) {
    REXLOG_WARN("[widescreen] {}x{} is too big for the game's EDRAM tiling: the bottom "
                "rows will show a copy of the top", new_width, new_height);
  }
  REXLOG_INFO("[widescreen] back buffer {}x{} -> {}x{} ({}:{})", width, height, new_width,
              new_height, size.num, size.den);
  r11.u64 = new_width;
  r10.u64 = new_height;
  g_width.store(new_width);
  g_height.store(new_height);
  // The presenter shapes the picture by the video mode (16:9); make it use the
  // picture's own shape, so it is letterboxed instead of squeezed (SDK change 31).
  rex::cvar::SetFlagByName("present_guest_aspect", "true");
}

// The game's scene layers (sub_82471B10 builds them once at startup; names in
// a table at 0x828F55C4): the world layers are projected with the real back
// buffer size, but the UI layers (SRN2D_UI_GAME, _UI_BG, _UI_FG) with a fixed
// 1920x1080 orthographic projection, scale (1/960, 1/540, ...) from
// 0x821F9A70, and SRN2D_UI_PERS with a fixed 16:9 aspect (0.5625 at
// 0x821DF9B4). On a wider picture that stretched the HUD, the menus and the
// title pictures. The hooks give them the picture's real shape, centred like
// before.

// Right after "lvx128 v63,r0,r23" (0x82471D88) loaded the UI scale vector
// (1/960, 1/540, ...). A wider picture gets a wider UI span (the UI keeps its
// 1080 rows), a taller one (16:10) a taller span (it keeps its 1920 columns),
// so nothing of the UI is cut off.
void HarmonyUiOrthoScale(PPCVRegister& v63) {
  const uint32_t pic_w = g_width.load(), pic_h = g_height.load();
  if (!pic_w || !pic_h || !REXCVAR_GET(aspect_ratio_ui_fix)) return;
  const double aspect = double(pic_w) / double(pic_h);
  const bool wider = aspect * 9.0 > 16.0;
  const float find = wider ? 1.0f / 960.0f : 1.0f / 540.0f;
  const float half = wider ? float(540.0 * aspect) : float(960.0 / aspect);
  for (float& value : v63.f32) {
    if (std::abs(value - find) < 1e-7f) {
      value = 1.0f / half;
      REXLOG_INFO("[widescreen] UI layers: {:.0f}x{:.0f} units instead of 1920x1080",
                  wider ? 2 * half : 1920.0f, wider ? 1080.0f : 2 * half);
      return;
    }
  }
  REXLOG_WARN("[widescreen] UI scale vector not found: the UI stays stretched");
}

// Right before "fmuls f0,f13,f0" (0x82471E1C): f0 is the 16:9 aspect factor
// that turns the vertical scale into the horizontal one. Only for wider
// pictures: on a taller one this would cut the sides off.
void HarmonyUiPerspectiveAspect(PPCRegister& f0) {
  const uint32_t pic_w = g_width.load(), pic_h = g_height.load();
  if (!pic_w || !pic_h || !REXCVAR_GET(aspect_ratio_ui_fix)) return;
  if (uint64_t(pic_w) * 9 <= uint64_t(pic_h) * 16) return;
  if (std::abs(f0.f64 - 0.5625) > 1e-6) {
    REXLOG_WARN("[widescreen] UI perspective: unexpected factor {}", f0.f64);
    return;
  }
  f0.f64 = double(pic_h) / double(pic_w);
}

// ---- For the mod's overlays (widescreen.h) ------------------------------------------------------

namespace harmony::widescreen {

core::Frame FrameFor(float window_w, float window_h) {
  return core::MakeFrame(window_w, window_h, g_width.load(), g_height.load(), REXCVAR_GET(aspect_ratio_ui_fix));
}

void NoteWorldView(float view_w, float view_h, float zoom) {
  // Also keeps the float -> uint32_t casts below defined (a garbage read can be inf or huge).
  constexpr float kMax = 1.0e6f;
  if (!(view_w > 0.0f && view_w < kMax) || !(view_h > 0.0f && view_h < kMax) || !(zoom > 0.0f && zoom < kMax)) return;
  const uint64_t key = (uint64_t(uint32_t(view_w)) << 40) ^ (uint64_t(uint32_t(view_h)) << 20) ^
                       uint64_t(uint32_t(zoom * 1000.0f));
  if (g_view_logged.exchange(key) == key) return;
  REXLOG_INFO("[widescreen] world view {:.0f}x{:.0f} zoom {:.3f}, picture {}x{} ({})", view_w, view_h, zoom,
              g_width.load(), g_height.load(), g_width.load() ? "aspect_ratio set" : "16:9");
}

}  // namespace harmony::widescreen
