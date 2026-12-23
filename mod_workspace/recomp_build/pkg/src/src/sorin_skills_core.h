// Sorin's four skills as the game's menus and his save know them: names, buttons, MP, icons, levels and what a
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

namespace harmony::sorin_skills {

enum Skill : int { kNone = -1, kDash = 0, kAwaken, kDistant, kBlades, kSkills };

constexpr uint32_t kSorin = 12;                         // his character number
constexpr uint32_t kCategory = 10, kCategoryGid = 2161; // spirits: they level by use
constexpr uint32_t kXpKind = 6;                         // the same in the game's XP function
constexpr uint32_t kFirstId = 40;

// ---- Levels (BALANCE: these two numbers are all of it) ----
constexpr int kMaxLevel = 9;
constexpr float kPowerPerLevel = 0.02f;  // damage of dash cut, distant cut, orbiting blades: +16% at level 9
constexpr float kDrainPerLevel = 0.02f;  // the awakened form drains this much less MP: -16% at level 9

constexpr int ClampLevel(int level) { return level < 1 ? 1 : level > kMaxLevel ? kMaxLevel : level; }
constexpr float Power(int level) { return 1.0f + kPowerPerLevel * static_cast<float>(ClampLevel(level) - 1); }
constexpr float Drain(int level) { return 1.0f - kDrainPerLevel * static_cast<float>(ClampLevel(level) - 1); }

// Level 1..9 for `xp`, from the game's own eight thresholds (the same for every skill that levels by use).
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
constexpr uint32_t GidOf(Skill s) { return kCategoryGid + IdOf(s); }
constexpr Skill SkillOfId(uint32_t category, uint32_t id) {
  return category == kCategory && id >= kFirstId && id < kFirstId + kSkills ? static_cast<Skill>(id - kFirstId) : kNone;
}
constexpr Skill SkillOfGid(uint32_t gid) { return gid < kCategoryGid ? kNone : SkillOfId(kCategory, gid - kCategoryGid); }

// ---- Buttons ----
// The game's skill slots: 8 = B, 9 = Up + B, 10 = Forward + B, 11 = Down + B, 12 = RB.
constexpr uint32_t kFirstSlot = 8, kSlots = 5, kRbSlot = 12;
constexpr Skill kSlotSkill[kSlots] = {kDash, kAwaken, kDash, kBlades, kDistant};
// The slot B means while a direction is held, in the game's own order of preference. Forward makes no difference:
// B is the dash cut, standing or running.
constexpr uint32_t SlotOfB(bool up, bool down) { return up ? 9u : down ? 11u : 8u; }
constexpr Skill SkillInSlot(uint32_t slot) {
  return slot >= kFirstSlot && slot < kFirstSlot + kSlots ? kSlotSkill[slot - kFirstSlot] : kNone;
}

// ---- Texts ----
struct Info {
  const char* name;
  const char* text;
};
inline constexpr Info kInfo[kSkills] = {
    {"Dash Cut", "Slides through enemies unharmed.\nThe cut lands once he has stopped."},
    {"Awakened Form", "Spends focus, then drains MP.\nA higher level drains less."},
    {"Distant Cut", "Opens on an enemy across the room.\nAlso on Y."},
    {"Orbiting Blades", "Four blades circle him. Use it\nagain to fire them. Also Up + Y."},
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
constexpr uint32_t kFirstCell = 120;  // 124..127 stay free for more skills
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
