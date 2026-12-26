// Color math for the palettes (#5): see extras_palette.h.
#include "extras_palette.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace harmony::extras::palette {

void RgbToHsv(float r, float g, float b, float* h, float* s, float* v) {
  const float mx = std::max({r, g, b});
  const float mn = std::min({r, g, b});
  const float d = mx - mn;
  *v = mx;
  *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
  if (d <= 1e-5f) {
    *h = 0.0f;
  } else if (mx == r) {
    *h = 60.0f * std::fmod(((g - b) / d), 6.0f);
  } else if (mx == g) {
    *h = 60.0f * (((b - r) / d) + 2.0f);
  } else {
    *h = 60.0f * (((r - g) / d) + 4.0f);
  }
  if (*h < 0.0f) *h += 360.0f;
}

void HsvToRgb(float h, float s, float v, float* r, float* g, float* b) {
  h = std::fmod(h, 360.0f);
  if (h < 0.0f) h += 360.0f;
  const float c = v * s;
  const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  const float m = v - c;
  float rr = 0.0f, gg = 0.0f, bb = 0.0f;
  if (h < 60.0f) { rr = c; gg = x; bb = 0.0f; }
  else if (h < 120.0f) { rr = x; gg = c; bb = 0.0f; }
  else if (h < 180.0f) { rr = 0.0f; gg = c; bb = x; }
  else if (h < 240.0f) { rr = 0.0f; gg = x; bb = c; }
  else if (h < 300.0f) { rr = x; gg = 0.0f; bb = c; }
  else { rr = c; gg = 0.0f; bb = x; }
  *r = std::clamp(rr + m, 0.0f, 1.0f);
  *g = std::clamp(gg + m, 0.0f, 1.0f);
  *b = std::clamp(bb + m, 0.0f, 1.0f);
}


uint8_t To5Bit(float v) { return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v * 31.0f)), 0, 31)); }

// Every field of a palette into its valid range: what a saved palette or a teammate's packet may hold.
void ClampPaletteRanges(PaletteSpec& p) {
  p.theme_id = std::clamp(p.theme_id, 0, kThemeCount - 1);
  p.target_slot = std::clamp(p.target_slot, -1, 7);
  p.hue_deg = std::clamp(p.hue_deg, -180, 180);
  p.sat_pct = std::clamp(p.sat_pct, 0, 200);
  p.bri_pct = std::clamp(p.bri_pct, 30, 180);
  for (float& c : p.tint_rgb) c = std::clamp(c, 0.0f, 1.0f);
  p.tint_pct = std::clamp(p.tint_pct, 0, 100);
  p.override_mask &= 0xFFFEu;  // entry 0 is never a color
  p.lock_mask &= 0xFFFEu;
  for (auto& rgb : p.override_rgb) {
    for (uint8_t& c : rgb) c = std::min<uint8_t>(c, 31);
  }
}

// A palette's sprite sheet fx rides in the unused entry 0 (override_rgb[0][0], 0 = none), so it
// goes over the existing palette packet, is kept in saved palettes and survives single-color
// tweaks. Builds without skins ignore entry 0 (it is the transparent color). Only the Custom
// theme carries one, and only on the character the fx was made for.
int FxCharId(int fx) {
  const HairSplitUi* h = HairSplitForFx(fx);
  return h ? h->char_id : 0;
}

int SpecSheetFx(int char_id, const PaletteSpec& spec) {
  if (spec.theme_id != kCustomThemeId) return kSheetFxNone;
  const int fx = spec.override_rgb[0][0];
  if (fx == kSheetFxNone || FxCharId(fx) != char_id) return kSheetFxNone;
  // The retouch gives the hair entries of its own: only use it while all of them are picked.
  const uint16_t hair = HairSplitMask(*HairSplitForFx(fx));
  return ((spec.override_mask & hair) == hair) ? fx : kSheetFxNone;
}

bool SkinPresetActive(const PaletteSpec& spec, const SkinPreset& sk) {
  if (spec.theme_id != kCustomThemeId || spec.override_mask != 0xFFFEu || spec.lock_mask != 0u) {
    return false;
  }
  if (SpecSheetFx(sk.char_id, spec) != sk.sheet_fx) return false;
  for (int i = 1; i < 16; ++i) {
    for (int c = 0; c < 3; ++c) {
      if (spec.override_rgb[i][c] != sk.rgb[i][c]) return false;
    }
  }
  return true;
}

// The skin preset this palette is (all 15 picked colors equal), or nullptr.
const SkinPreset* MatchSkinPreset(int char_id, const PaletteSpec& spec) {
  if (spec.theme_id != kCustomThemeId) return nullptr;
  for (const auto& sk : kSkinPresets) {
    if (sk.char_id == char_id && SkinPresetActive(spec, sk)) return &sk;
  }
  return nullptr;
}

// Keeps the outfit slot the player chose; everything else becomes the skin's exact colors.
void ApplySkinPreset(PaletteSpec& spec, const SkinPreset& sk) {
  const int slot = spec.target_slot;
  spec = PaletteSpec{};
  spec.target_slot = slot;
  spec.theme_id = kCustomThemeId;
  spec.override_mask = 0xFFFEu;
  for (int i = 1; i < 16; ++i) {
    for (int c = 0; c < 3; ++c) spec.override_rgb[i][c] = std::min<uint8_t>(sk.rgb[i][c], 31);
  }
  spec.override_rgb[0][0] = static_cast<uint8_t>(sk.sheet_fx);
}

PaletteSpec ResolveThemeParams(const PaletteSpec& raw) {
  if (raw.theme_id <= 0 || raw.theme_id == kCustomThemeId) return raw;
  PaletteSpec p = raw;
  p.hue_deg = 0;
  p.sat_pct = 100;
  p.bri_pct = 100;
  p.tint_pct = 0;
  switch (raw.theme_id) {
    case 1:  // Dark Alucard (obsidian black cloak, crisp silver & crimson accent)
      p.sat_pct = 45; p.bri_pct = 62; p.tint_rgb[0] = 0.25f; p.tint_rgb[1] = 0.14f; p.tint_rgb[2] = 0.28f; p.tint_pct = 42;
      break;
    case 2:  // SotN Richter (royal cobalt blue coat & bright highlights)
      p.hue_deg = 15; p.sat_pct = 135; p.bri_pct = 108; p.tint_rgb[0] = 0.12f; p.tint_rgb[1] = 0.36f; p.tint_rgb[2] = 0.96f; p.tint_pct = 48;
      break;
    case 3:  // Classic Simon (warm NES bronze leather & crimson accents)
      p.hue_deg = -20; p.sat_pct = 130; p.bri_pct = 100; p.tint_rgb[0] = 0.85f; p.tint_rgb[1] = 0.42f; p.tint_rgb[2] = 0.16f; p.tint_pct = 48;
      break;
    case 4:  // Crimson Soma (deep blood-red coat)
      p.sat_pct = 145; p.bri_pct = 92; p.tint_rgb[0] = 0.92f; p.tint_rgb[1] = 0.14f; p.tint_rgb[2] = 0.18f; p.tint_pct = 55;
      break;
    case 5:  // Midnight Charlotte (deep royal indigo & violet)
      p.hue_deg = -45; p.sat_pct = 125; p.bri_pct = 86; p.tint_rgb[0] = 0.36f; p.tint_rgb[1] = 0.18f; p.tint_rgb[2] = 0.86f; p.tint_pct = 52;
      break;
    case 6:  // Gilded Shanoa (jet charcoal & antique gold)
      p.sat_pct = 115; p.bri_pct = 104; p.tint_rgb[0] = 0.94f; p.tint_rgb[1] = 0.72f; p.tint_rgb[2] = 0.20f; p.tint_pct = 46;
      break;
    case 7:  // Frost Yoko (glacial ice cyan & silver)
      p.sat_pct = 110; p.bri_pct = 112; p.tint_rgb[0] = 0.35f; p.tint_rgb[1] = 0.82f; p.tint_rgb[2] = 1.00f; p.tint_pct = 54;
      break;
    case 8:  // Shadow Julius (smoky dark slate & crimson)
      p.sat_pct = 55; p.bri_pct = 72; p.tint_rgb[0] = 0.48f; p.tint_rgb[1] = 0.18f; p.tint_rgb[2] = 0.22f; p.tint_pct = 44;
      break;
    case 9:  // Emerald Maria (rich forest emerald & gold)
      p.sat_pct = 135; p.bri_pct = 98; p.tint_rgb[0] = 0.14f; p.tint_rgb[1] = 0.78f; p.tint_rgb[2] = 0.36f; p.tint_pct = 54;
      break;
    case 10: // Neon Cyber (electric magenta/cyan pop)
      p.hue_deg = 125; p.sat_pct = 175; p.bri_pct = 112; p.tint_rgb[0] = 0.25f; p.tint_rgb[1] = 0.92f; p.tint_rgb[2] = 0.98f; p.tint_pct = 38;
      break;
    case 11: // Golden Holy (radiant ivory & holy gold)
      p.sat_pct = 95; p.bri_pct = 122; p.tint_rgb[0] = 1.00f; p.tint_rgb[1] = 0.88f; p.tint_rgb[2] = 0.46f; p.tint_pct = 50;
      break;
    default:
      break;
  }
  return p;
}

bool LooksLikeSkin5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b) {
  float h = 0.0f, s = 0.0f, v = 0.0f;
  RgbToHsv(in_r / 31.0f, in_g / 31.0f, in_b / 31.0f, &h, &s, &v);
  return h >= 8.0f && h <= 42.0f && s >= 0.16f && s <= 0.62f && v >= 0.40f;
}

void TransformPaletteColor5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b, const PaletteSpec& raw,
                               uint8_t* out_r, uint8_t* out_g, uint8_t* out_b) {
  if (raw.theme_id == 0) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }
  // Keep transparent / deep black sprite outlines crisp!
  if (in_r <= 2 && in_g <= 2 && in_b <= 2) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }

  float r = std::clamp(in_r / 31.0f, 0.0f, 1.0f);
  float g = std::clamp(in_g / 31.0f, 0.0f, 1.0f);
  float b = std::clamp(in_b / 31.0f, 0.0f, 1.0f);

  float h = 0.0f, s = 0.0f, v = 0.0f;
  RgbToHsv(r, g, b, &h, &s, &v);

  // Preserve warm natural skin tones when enabled (warm orange/peach hue 8..42, medium sat, bright)
  if (raw.preserve_skin && LooksLikeSkin5Bit(in_r, in_g, in_b)) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }

  const PaletteSpec p = ResolveThemeParams(raw);
  h += static_cast<float>(p.hue_deg);
  s = std::clamp(s * (static_cast<float>(p.sat_pct) / 100.0f), 0.0f, 1.0f);
  v = std::clamp(v * (static_cast<float>(p.bri_pct) / 100.0f), 0.0f, 1.0f);
  HsvToRgb(h, s, v, &r, &g, &b);

  if (p.tint_pct > 0) {
    const float t = std::clamp(static_cast<float>(p.tint_pct) / 100.0f, 0.0f, 1.0f);
    // Luminance-preserving color blend so shading depth stays crisp!
    const float lum = std::clamp(0.299f * r + 0.587f * g + 0.114f * b, 0.08f, 1.0f);
    const float tr = std::clamp(p.tint_rgb[0] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    const float tg = std::clamp(p.tint_rgb[1] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    const float tb = std::clamp(p.tint_rgb[2] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    r = r * (1.0f - t) + tr * t;
    g = g * (1.0f - t) + tg * t;
    b = b * (1.0f - t) + tb * t;
  }

  *out_r = To5Bit(r);
  *out_g = To5Bit(g);
  *out_b = To5Bit(b);
}

// One palette entry: a locked entry keeps the original, a picked entry is exactly the picked
// color, everything else goes through the theme / sliders.
void TransformPaletteEntry(int entry, uint8_t in_r, uint8_t in_g, uint8_t in_b,
                           const PaletteSpec& spec, uint8_t* out_r, uint8_t* out_g,
                           uint8_t* out_b) {
  if (spec.theme_id != 0 && entry >= 1 && entry < 16) {
    if ((spec.lock_mask >> entry) & 1u) {
      *out_r = in_r; *out_g = in_g; *out_b = in_b;
      return;
    }
    if ((spec.override_mask >> entry) & 1u) {
      *out_r = std::min<uint8_t>(spec.override_rgb[entry][0], 31);
      *out_g = std::min<uint8_t>(spec.override_rgb[entry][1], 31);
      *out_b = std::min<uint8_t>(spec.override_rgb[entry][2], 31);
      return;
    }
  }
  TransformPaletteColor5Bit(in_r, in_g, in_b, spec, out_r, out_g, out_b);
}

// .COL entries are stored B,G,R,A (5-bit channels), checked against the outfit colors the game
// shows (Soma Color 5 is red: bytes 12,15,31). Everything in this file works in R,G,B, so convert
// when palettes come in from a file and when they go back into the game's buffer.
void SwapColRedBlue(uint8_t* entries, size_t count) {
  for (size_t i = 0; i < count; ++i) std::swap(entries[i * 4 + 0], entries[i * 4 + 2]);
}

void TransformPaletteSlot64(const uint8_t* src64, uint8_t* dst64, const PaletteSpec& spec) {
  // Entry 0 is transparent/key color in Konami .COL files; transform entries 1..15!
  std::memcpy(dst64, src64, 4);
  for (int i = 1; i < 16; ++i) {
    uint8_t rr = 0, gg = 0, bb = 0;
    TransformPaletteEntry(i, src64[i * 4 + 0], src64[i * 4 + 1], src64[i * 4 + 2], spec,
                          &rr, &gg, &bb);
    dst64[i * 4 + 0] = rr;
    dst64[i * 4 + 1] = gg;
    dst64[i * 4 + 2] = bb;
    dst64[i * 4 + 3] = src64[i * 4 + 3];
  }
}

}  // namespace harmony::extras::palette
