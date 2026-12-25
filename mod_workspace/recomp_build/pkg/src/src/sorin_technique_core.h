// Valcrest Techniques, first test (#146, idea 1a): one of Sorin's skills, the distant cut, as an item in his B slots
// that levels up, the way the other characters' skills do. Off unless user_data/mod_sorin_tech.toml says
// `enabled = true` AND the data build added the item (mod_config.json "sorin": {"techniques_test": true}, or
// HOD_SORIN_TECH=1). With it off nothing here runs and his skills are exactly what they were.
//
// The item is a soul record appended to soulset.dat (patchers/sorin_techniques.py): his B slots are soul slots,
// because he runs on Soma's module, so the equipment page and the save already know them.
// Every number in kTune is a placeholder for Dennis (#141): with them as they are, turning the test on changes
// no damage at all, it only counts experience and levels.
//
// Pure arithmetic, no game memory. Offline test: tools/tests/sorin_technique_core_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "skill_levels_core.h"

namespace harmony::sorin_technique {

constexpr uint32_t kCharId = 12;

// ---- the items: soul ids from 90 on (skill_levels_core.h kSouls: the game's souls are 0..89), appended, never renumbered
enum class Move : uint32_t { kFar = 0 };  // more come after it, in this order (#146 idea 1a: dash, blades, awakened form)
constexpr uint32_t kCount = 1;
constexpr uint32_t kFirstId = skill_levels::kSouls;
constexpr uint32_t kFirstGid = skill_levels::kFirstGid[skill_levels::kSoul - skill_levels::kSubweapon] + kFirstId;  // 1741

constexpr uint32_t GidOf(Move m) { return kFirstGid + static_cast<uint32_t>(m); }
constexpr bool IsTechnique(uint32_t gid) { return gid >= kFirstGid && gid < kFirstGid + kCount; }
constexpr Move MoveOf(uint32_t gid) { return static_cast<Move>(gid - kFirstGid); }

// Only he holds them, and only while the test is on (sub_823C98B0 answers this for every character).
constexpr bool CanHold(uint32_t character, bool on) { return on && character == kCharId; }

// ---- his B slots: the four skill slots of the 15 (skill_levels.cpp kFirstSkillSlot)
constexpr uint32_t kFirstBSlot = 8, kBSlots = 4;

// Is the item in one of his B slots? gear(slot) = the global id in gear slot 0..14.
template <typename Gear>
constexpr bool Equipped(Gear gear, uint32_t gid) {
  for (uint32_t slot = kFirstBSlot; slot < kFirstBSlot + kBSlots; ++slot) {
    if (gear(slot) == gid) return true;
  }
  return false;
}

// Where the save keeps a character's gear and use experience (retired_skills_core.h has the same; the save has
// room for 16 characters, docs/research/engine_notes.md). Offsets into savedata.dat.
constexpr uint32_t GearAt(uint32_t slot) { return 40u + ((kCharId - 1u) * 15u + slot) * 4u; }
constexpr uint32_t XpAt(Move m) { return (2446u + (kCharId - 1u) * 50u + static_cast<uint32_t>(m)) * 4u; }

// ---- levels
// By use (the doc's proposal): experience in his own experience slot, the game's steps to 9, then skill_levels'.
// By copies: like Soma's souls, each copy found is a level; the game holds nine of a soul.
enum class Growth { kUse, kCopies };

constexpr uint32_t kGameSteps[] = {16, 64, 256, 1024, 4096, 16384, 32768, skill_levels::kGameMaxXp};  // table 0x821D4878 + 72

constexpr int LevelOfXp(uint32_t xp, int cap) {
  if (xp >= skill_levels::kGameMaxXp) return skill_levels::LevelOf(xp, cap);
  int level = 1;
  for (const uint32_t step : kGameSteps) level += xp >= step ? 1 : 0;
  return std::min(level, cap);
}

// Experience stops where the highest unlocked level begins; what is there already is never taken away.
constexpr uint32_t AddXp(uint32_t xp, uint32_t gain, int cap) { return skill_levels::Add(xp, gain, cap); }

constexpr int LevelOfCopies(int copies, int cap) { return std::clamp(copies, 1, std::min(cap, skill_levels::kGameMax)); }

constexpr int Level(Growth growth, uint32_t xp, int copies, int cap) {
  return growth == Growth::kCopies ? LevelOfCopies(copies, cap) : LevelOfXp(xp, cap);
}

// ---- their names. A record points at text indexes that no text file of the game has (base package, any category:
// name = kTextIndex + 2 * move, description = the one after it); sorin_slot.cpp's text hook writes these instead.
// Wording is a proposal like the numbers.
constexpr uint32_t kTextIndex = 0xF000;
struct Text {
  const char* name;
  const char* desc;
};
inline constexpr Text kTexts[kCount] = {
    {"Distant Cut", "A Valcrest technique. The cut opens\nwhere he looks. Practice sharpens it."},
};

constexpr uint32_t NameIndex(Move m) { return kTextIndex + 2u * static_cast<uint32_t>(m); }
constexpr uint32_t DescIndex(Move m) { return NameIndex(m) + 1u; }

// The text for the parts the game splits a text id into (sorin_text.h TextOfParts): top = id >> 22, index = id & 0xFFFF.
constexpr const char* TextOfParts(uint32_t top, uint32_t index) {
  if (top != 0u || index < kTextIndex || index >= kTextIndex + 2u * kCount) return nullptr;
  const Text& t = kTexts[(index - kTextIndex) / 2u];
  return (index - kTextIndex) % 2u == 0u ? t.name : t.desc;
}

// ---- numbers: placeholders, all Dennis's call (#141). As they are, a level changes nothing.
struct Tuning {
  uint32_t xp_per_use = 1;  // experience per distant cut (proposal in the PR); game steps: 16 uses to level 2
  // Power of the skill at levels 1..15, in % of today's. All 100: the test counts levels and changes no damage.
  std::array<int, skill_levels::kMax> power_pct = {100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100};
};
inline constexpr Tuning kTune{};

// What multiplies the move's power. `test_step_pct` (mod_sorin_tech.toml, for tests only) adds that much per level
// on top of kTune, so a bot can see the level reach the damage; 0 = kTune alone. Not equipped = level 1.
constexpr float PowerScale(int level, int test_step_pct) {
  const int at = std::clamp(level, 1, skill_levels::kMax);
  const int pct = kTune.power_pct[at - 1] + std::max(test_step_pct, 0) * (at - 1);
  return static_cast<float>(pct) / 100.0f;
}

}  // namespace harmony::sorin_technique
