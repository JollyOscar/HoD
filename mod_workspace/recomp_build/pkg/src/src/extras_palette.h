// Color palettes (#5): the themes, the palette a player picks (PaletteSpec), the skins and hair
// splits, and the color math that turns a palette into the game's 5-bit .COL entries. Shared by
// mod_extras.cpp (the editor, the .COL patcher, co-op sync) and nothing here touches the game.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "skin_fx.h"

namespace harmony::extras::palette {

// #5 Custom Color Palettes
inline constexpr int kThemeCount = 13;
inline constexpr const char* kThemeNames[kThemeCount] = {
    "Vanilla (Default)",
    "Dark Alucard",
    "SotN Richter",
    "Classic Simon",
    "Crimson Soma",
    "Midnight Charlotte",
    "Gilded Shanoa",
    "Frost Yoko",
    "Shadow Julius",
    "Emerald Maria",
    "Neon Cyber",
    "Golden Holy",
    "Custom (pick any colors)",
};

struct PaletteSpec {
  int theme_id = 0;        // 0 = Vanilla (off), 1..11 = curated, 12 = custom sliders
  int target_slot = -1;    // -1 = character's active color slot, or explicit 0..7
  int hue_deg = 0;         // -180..+180
  int sat_pct = 100;       // 0..200
  int bri_pct = 100;       // 30..180
  float tint_rgb[3] = {1.0f, 1.0f, 1.0f};
  int tint_pct = 0;        // 0..100
  bool preserve_skin = true;
  uint16_t override_mask = 0;   // bit i (1..15): entry i is exactly override_rgb[i]
  uint16_t lock_mask = 0;       // bit i (1..15): entry i keeps the original color
  uint8_t override_rgb[16][3] = {};  // 5-bit (0..31) channels
};

// Skins: hand-made palettes for one character, every entry 1..15 set exactly (5-bit R,G,B).
// Picking one is the Custom theme with all 15 entries picked, so it works on any outfit slot and
// reaches co-op peers through the normal palette packet (no wire change).
// A skin can also retouch the character's sprite sheets as the game reads them (`sheet_fx`),
// computed from the player's own game files, so there is nothing extra to install or ship.
// Every client applies it while the skin is in use, by you or by a co-op peer whose synced
// palette matches it, so the whole party sees it.
struct SkinPreset {
  int char_id;
  const char* name;
  const char* note;
  uint8_t rgb[16][3];      // [0] unused (transparent)
  int sheet_fx;            // 0 = palette only, else a SheetFx
};
enum SheetFx : int {
  kSheetFxNone = skin_fx::kNone,
  kSheetFxSomaGreenHair = skin_fx::kSomaGreenHair,
  kSheetFxJonathanHair = skin_fx::kJonathanHair,
  kSheetFxRichterHair = skin_fx::kRichterHair,
  kSheetFxShanoaHair = skin_fx::kShanoaHair,
};

// "Separate hair" in the palette editor: characters whose hair shares its shades with another
// part get a sheet fx that moves the hair onto entries of its own (see skin_fx.h). `entry[k]`
// starts as (and, for outfits without the split, shows) the color of original entry `from[k]`;
// entry[0] is the lightest hair shade. Julius and Alucard are left out: their hair is drawn in
// exactly their coat/cape shades and couldn't be told apart reliably (2026-12-20).
struct HairSplitUi {
  int char_id;
  int fx;
  int n;
  uint8_t entry[3];
  uint8_t from[3];
  const char* label;
  const char* merged;  // what gives up its own color to make room
};
inline constexpr HairSplitUi kHairSplitUi[] = {
    {1, kSheetFxSomaGreenHair, 2, {12, 11, 0}, {2, 5, 0}, "Separate hair from coat",
     "color 11 (a skin tone) merges into 9 and color 12 (small white highlights) into 2"},
    {3, kSheetFxJonathanHair, 3, {10, 14, 7}, {10, 9, 8}, "Separate hair from skin",
     "color 7 (lightest grey) merges into 6 and color 14 (coat highlight) into 13"},
    {5, kSheetFxRichterHair, 2, {4, 15, 0}, {14, 7, 0}, "Separate hair from tunic",
     "color 4 (a trouser grey) merges into 3 and color 15 (a rare red) into 13"},
    {6, kSheetFxShanoaHair, 2, {8, 10, 0}, {12, 11, 0}, "Separate hair from legs",
     "color 8 (dress highlight) merges into 7 and color 10 (lining orange) into 9"},
};
inline const HairSplitUi* HairSplitForChar(int char_id) {
  for (const auto& h : kHairSplitUi) {
    if (h.char_id == char_id) return &h;
  }
  return nullptr;
}
inline const HairSplitUi* HairSplitForFx(int fx) {
  for (const auto& h : kHairSplitUi) {
    if (h.fx == fx) return &h;
  }
  return nullptr;
}
inline uint16_t HairSplitMask(const HairSplitUi& h) {
  uint16_t m = 0;
  for (int k = 0; k < h.n; ++k) m = static_cast<uint16_t>(m | (1u << h.entry[k]));
  return m;
}
// True when a and b are the same palette apart from the hair entries (and the outfit slot).
inline bool SameOutsideHair(const PaletteSpec& a, const PaletteSpec& b, uint16_t hair_mask) {
  if (a.theme_id != b.theme_id || a.hue_deg != b.hue_deg || a.sat_pct != b.sat_pct ||
      a.bri_pct != b.bri_pct || a.tint_pct != b.tint_pct || a.preserve_skin != b.preserve_skin ||
      a.tint_rgb[0] != b.tint_rgb[0] || a.tint_rgb[1] != b.tint_rgb[1] || a.tint_rgb[2] != b.tint_rgb[2]) {
    return false;
  }
  const uint16_t keep = static_cast<uint16_t>(~hair_mask);
  if ((a.override_mask & keep) != (b.override_mask & keep) || (a.lock_mask & keep) != (b.lock_mask & keep)) {
    return false;
  }
  for (int i = 0; i < 16; ++i) {
    if ((hair_mask >> i) & 1u) continue;
    if (std::memcmp(a.override_rgb[i], b.override_rgb[i], 3) != 0) return false;
  }
  return true;
}
// Soma entries (from c_soma.col Color 1): 1 outline, 2..8 coat + hair ramp (light -> dark, shared,
// so hair can't differ from the coat), 9/11/13 skin, 10 coat lining, 12 small highlights,
// 14 lining + face shadow, 15 shirt.
// kSheetFxSomaGreenHair moves Soma's hair onto entries 11 and 12 (their old pixels become 9 and
// 2), so those two can be the green hair. Reference: tools/skin_sheet_fx.py.
inline constexpr SkinPreset kSkinPresets[] = {
    // Reference: Terumi's Color 1 art (orange hooded coat, dark brown lining, charcoal suit,
    // teal accents). Soma's light coat shades (2..4) become the orange coat and hood (his hair
    // shares them, so it reads as the hood); the dark shades (5..8) become the charcoal suit.
    {1, "Dio",
     "Yuki Terumi's Color 1 (BlazBlue): orange hooded coat, dark brown lining, charcoal suit,\n"
     "teal accents, pale skin. Soma's hair shares the coat colors, so it reads as the hood.",
     {{0, 0, 0}, {3, 3, 3}, {31, 25, 8}, {29, 19, 4}, {23, 13, 2}, {11, 10, 10}, {8, 7, 8},
      {5, 5, 6}, {3, 3, 4}, {30, 27, 24}, {9, 6, 3}, {27, 22, 18}, {20, 29, 28}, {22, 17, 15},
      {6, 4, 2}, {7, 7, 8}},
     kSheetFxNone},
    {1, "Yuki Terumi",
     "Dio's colors with Terumi's green hair. Soma's hair is recolored as his sprites load, so\n"
     "it shows once you start a stage from the menu (an F5 restart keeps the old sprites);\n"
     "teammates on this build see it too.",
     {{0, 0, 0}, {3, 3, 3}, {31, 25, 8}, {29, 19, 4}, {23, 13, 2}, {11, 10, 10}, {8, 7, 8},
      {5, 5, 6}, {3, 3, 4}, {30, 27, 24}, {9, 6, 3}, {7, 16, 5}, {14, 25, 9}, {22, 17, 15},
      {6, 4, 2}, {7, 7, 8}},
     kSheetFxSomaGreenHair},
};

// The theme of picked colors (and of every skin).
inline constexpr int kCustomThemeId = kThemeCount - 1;  // "Custom (pick any colors)"
static_assert(kCustomThemeId == 12, "theme 12 is Custom in saved palettes and on the wire");

// A 0..1 color channel as the game's 5-bit channel (0..31).
uint8_t To5Bit(float v);

void RgbToHsv(float r, float g, float b, float* h, float* s, float* v);
void HsvToRgb(float h, float s, float v, float* r, float* g, float* b);
void ClampPaletteRanges(PaletteSpec& p);
int FxCharId(int fx);
int SpecSheetFx(int char_id, const PaletteSpec& spec);
bool SkinPresetActive(const PaletteSpec& spec, const SkinPreset& sk);
const SkinPreset* MatchSkinPreset(int char_id, const PaletteSpec& spec);
void ApplySkinPreset(PaletteSpec& spec, const SkinPreset& sk);
PaletteSpec ResolveThemeParams(const PaletteSpec& raw);
bool LooksLikeSkin5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b);
void TransformPaletteColor5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b, const PaletteSpec& raw, uint8_t* out_r, uint8_t* out_g, uint8_t* out_b);
void TransformPaletteEntry(int entry, uint8_t in_r, uint8_t in_g, uint8_t in_b, const PaletteSpec& spec, uint8_t* out_r, uint8_t* out_g, uint8_t* out_b);
void SwapColRedBlue(uint8_t* entries, size_t count);
void TransformPaletteSlot64(const uint8_t* src64, uint8_t* dst64, const PaletteSpec& spec);

}  // namespace harmony::extras::palette
