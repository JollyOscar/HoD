// Sorin's leveling skills as the game's menus and his save know them: names, buttons, MP, icons, levels and what a
// level does. Pure data and arithmetic, no game memory. Offline test: tools/tests/sorin_skills_core_test.cpp.
//
// To the game they are items it has never heard of: ids at the end of the spirit category (Yoko's, 50 ids, 9 in
// use), so no table, chest or inventory holds them. XP sits in his own row of the save's XP list, which has 50
// entries per character, at the same ids. Ids are save data: never renumber. A new skill goes at the end of Skill,
// with its line in kInfo, kArt and MpOf (sorin_skills.cpp) and its place in kSlotSkill.
#pragma once

#include <cstddef>
#include <cstdint>

#include "icon_sheet_core.h"
#include "skill_levels_core.h"

namespace harmony::sorin_skills {

enum Skill : int { kNone = -1, kDash = 0, kAwaken, kDistant, kBlades, kCounter, kRising, kSkills };

constexpr uint32_t kSorin = 12;                         // his character number
constexpr uint32_t kCategory = 10, kCategoryGid = 2161; // spirits: they level by use
constexpr uint32_t kXpKind = 6;                         // the same in the game's XP function
constexpr uint32_t kFirstId = 40;

// ---- Levels (BALANCE: these three numbers are all of it) ----
// Up to 15 like everybody's (skill_levels_core.h): past 9 with Hard+ unlocked, past 12 with Legend.
constexpr int kMaxLevel = skill_levels::kMax;
// Damage of all but the awakened form (Alex, 2026-12-26): a new skill hits for less than its number in kTune and grows past it at level 7.
constexpr float kPowerFirst = 0.80f, kPowerTop = 1.28f;  // at level 1 and at kMaxLevel, even steps between (level 9: 107%)
constexpr float kDrainPerLevel = 0.02f;  // the awakened form drains this much less MP: -16% at level 9, -28% at 15

constexpr int ClampLevel(int level) { return level < 1 ? 1 : level > kMaxLevel ? kMaxLevel : level; }
constexpr float Power(int level) { return kPowerFirst + (kPowerTop - kPowerFirst) * static_cast<float>(ClampLevel(level) - 1) / static_cast<float>(kMaxLevel - 1); }
constexpr float Drain(int level) { return 1.0f - kDrainPerLevel * static_cast<float>(ClampLevel(level) - 1); }

// Level 1..9 for `xp` (9 = skill_levels goes on from there), from the game's own eight thresholds (the same for every skill that levels by use).
constexpr int LevelOf(uint32_t xp, const uint32_t (&thresholds)[8]) {
  int level = 1;
  for (const uint32_t t : thresholds) {
    if (xp < t) break;
    ++level;
  }
  return level;
}

// ---- Ids ----
constexpr uint32_t IdOf(Skill s) { return kFirstId + static_cast<uint32_t>(s); }
constexpr uint32_t GidOf(Skill s) { return s == kNone ? 0u : kCategoryGid + IdOf(s); }  // 0 = an empty slot
constexpr Skill SkillOfId(uint32_t category, uint32_t id) {
  return category == kCategory && id >= kFirstId && id < kFirstId + kSkills ? static_cast<Skill>(id - kFirstId) : kNone;
}
constexpr Skill SkillOfGid(uint32_t gid) { return gid < kCategoryGid ? kNone : SkillOfId(kCategory, gid - kCategoryGid); }

// ---- Buttons ----
// The game's skill slots: 8 = B, 9 = Up + B, 10 = Forward + B, 11 = Down + B, 12 = RB.
constexpr uint32_t kFirstSlot = 8, kSlots = 5;
// The distant cut has no row there: it is on Y, and the page has no Y row for him. F6 > Sorin's Moves shows its level.
// Up + B stays blank until the rising cut is in the game: then kRising goes there.
constexpr Skill kSlotSkill[kSlots] = {kAwaken, kNone, kDash, kCounter, kBlades};
// counter: the counter draw is on (sorin_counter::On); without it Down + B is the dash cut.
constexpr Skill SkillInSlot(uint32_t slot, bool counter) {
  if (slot < kFirstSlot || slot >= kFirstSlot + kSlots) return kNone;
  const Skill s = kSlotSkill[slot - kFirstSlot];
  return s == kCounter && !counter ? kDash : s;
}

// The rows of the game's Offensive Gear page, from the top (its table at 0x821D29C4): both hands, RB, slot 13, the B row's four.
constexpr uint32_t kRowSlots[8] = {0, 1, 12, 13, 8, 9, 10, 11};
constexpr uint32_t SlotOfRow(uint32_t row) { return row < 8u ? kRowSlots[row] : 0u; }
constexpr bool IsSkillSlot(uint32_t slot) { return slot >= kFirstSlot && slot < kFirstSlot + kSlots; }

// ---- Texts ----
struct Info {
  const char* name;
  const char* text;
};
inline constexpr Info kInfo[kSkills] = {
    {"Dash Cut", "Slides through enemies unharmed.\nThe cut lands once he has stopped."},
    {"Awakened Form", "Spends focus, then drains MP.\nA higher level drains less."},
    {"Distant Cut", "Opens on an enemy across the room.\nPress Y to use it."},
    {"Orbiting Blades", "Four blades circle him. Use it\nagain to fire them. Also Up + Y."},
    {"Counter Draw", "Crouch: a hit taken in the stance\nis answered by a perfect draw."},
    {"Rising Cut", "Cuts upward and leaps with it.\nReaches enemies above him."},
};

// Text ids: package << 26 | category << 16 | index. No text file has package 40, so the game finds nothing there
// and the mod's hook (sorin_slot.cpp) hands out these.
constexpr uint32_t kTextPackage = 40, kNameText = 13, kDescText = 14;
constexpr uint32_t TextId(Skill s, bool name) {
  return kTextPackage << 26 | (name ? kNameText : kDescText) << 16 | static_cast<uint32_t>(s);
}
// From the way the game splits an id before it looks it up (sorin_text.h): top = id >> 22.
constexpr const char* TextOfParts(uint32_t top, uint32_t category, uint32_t index) {
  if (top != kTextPackage << 4 || index >= static_cast<uint32_t>(kSkills)) return nullptr;
  return category == kNameText ? kInfo[index].name : category == kDescText ? kInfo[index].text : nullptr;
}

// ---- Icons, on the game's subweapon sheet (icon00_sub.dds, 256x128, cells 0..36 in use) ----
constexpr uint32_t kFirstCell = 120;  // 126 and 127 stay free for more skills
constexpr uint32_t kSubSheetFile = icon_sheet::kHeader + 2u * icon_sheet::kWidth * 128u;
constexpr uint32_t CellOf(Skill s) { return kFirstCell + static_cast<uint32_t>(s); }

// k outline, w / s / d blade from light to dark, g gold, e / f / h green flame from dark to light
inline constexpr const char* kArt[kSkills][16] = {
    {"................", "................", ".............kk.", "............kwk.", "..eeee.....kwwk.", "..........kwsk..",
     ".eeeeeee.kwsk...", "........kwsk....", "...ffff.kwsk....", ".......kwsk.....", "eeeeee.kwsk.....", "....kk.wsk......",
     ".fffkgkdk.......", "....kggk........", "...kdkkgk.......", "...kk..k........"},
    {".......e........", ".......ee.......", "......eee.......", "..e...efee......", "..ee.eeffe..e...", "..eeeefffee.ee..",
     "..efeffhffeeee..", ".eeffffhhffffe..", ".eefffhhhfffee..", ".eeffhhwhhffee..", ".eeffhwwwhffee..", "..effhwwwhhfe...",
     "..eeffhwwhfee...", "...eeffhhffe....", "....eeeeeee.....", "................"},
    {".............kk.", "............kwk.", "...........kwk..", "..........kwwk..", ".........kwwk...", "...g....kwwsk...",
     "...g...kwwsk....", ".ggwgg.kwsk.....", "...g..kwwsk.....", "...g.kwwsk......", ".....kwsk...g...", "....kwsk....g...",
     "...kwsk...ggwgg.", "..kwsk......g...", ".kwkk.......g...", ".kk............."},
    {".......kk.......", "......kwsk......", "......kwsk......", "......kwsk......", ".......kk.......", "..e..........e..",
     ".kkkk......kkkk.", "kwwwwk.ee.kwwwwk", "ksssdk.ee.ksssdk", ".kkkk......kkkk.", "..e..........e..", ".......kk.......",
     "......kwsk......", "......kwsk......", "......kwsk......", ".......kk......."},
    {"................", "...........g....", "...........g....", ".........ggwgg..", "...........g....", ".........k.g....",
     "........kgk.....", ".......kggk.....", "......kdkkk.....", ".....kdsk.......", "....kdsk...e....", "...kdsk...e.....",
     "..kdsk...ee.e...", ".kdsk...ee.e....", ".kkk...ee.e.....", "................"},
    {"..........h.....", ".......kk..hh...", "......kwsk..hf..", "......kwsk...hf.", "......kwsk...hf.", "......kwsk....hf",
     "......kwsk....hf", "......kwsk....hf", "......kwsk....fe", "......kwsk...hfe", "......kwsk...fe.", "....kggggggk.fe.",
     ".....kkddkk.fe..", "......kddk.fe...", "......kddkee....", ".......kk......."},
};

constexpr icon_sheet::Icon SheetIcon(Skill s) {
  constexpr struct {
    char key;
    uint8_t r, g, b;
  } kColours[] = {
      {'k', 16, 24, 28},   {'w', 248, 252, 255}, {'s', 176, 198, 212}, {'d', 104, 124, 144}, {'g', 236, 192, 84},
      {'e', 20, 104, 72},  {'f', 64, 190, 124},  {'h', 190, 250, 200},
  };
  icon_sheet::Icon icon;
  icon.cell = CellOf(s);
  for (size_t i = 0; i < icon.art.size(); ++i) {
    for (const auto& c : kColours) {
      if (kArt[s][i / 16u][i % 16u] == c.key) icon.art[i] = icon_sheet::Pixel(c.r, c.g, c.b);
    }
  }
  return icon;
}

}  // namespace harmony::sorin_skills
