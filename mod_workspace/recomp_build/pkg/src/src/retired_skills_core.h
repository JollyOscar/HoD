// The +1 / +2 skills of v3.2.6 to v3.2.8 (Getsu Fuma, Charlotte, Yoko), which the levels 10 to 15 replaced. Players' saves and
// loadout presets may still hold them, so their ids must never be used for anything else.
// Arithmetic on a copy of savedata.dat as the game keeps it in memory (big-endian). Offline test: tools/tests/retired_skills_core_test.cpp.
#pragma once

#include <cstdint>

#include "skill_levels_core.h"

namespace harmony::retired_skills {

struct Family {
  uint32_t character, category, first, count;  // the retired ids of a category are first .. first + count - 1, all +1 and then all +2
  uint32_t base[6];                            // the normal skills they were made from, in the same order
};
constexpr Family kFamilies[] = {
    {11, skill_levels::kSubweapon, 20, 6, {17, 18, 19}},            // War Drum, Hexplosives, Throwing Star
    {7, skill_levels::kSpell, 26, 12, {11, 12, 13, 20, 19, 22}},    // Flame Shot, Ice Fang, Thunderbolt, Energy Flow, Dark Inferno, Sickle Moon
    {8, skill_levels::kSpirit, 3, 6, {0, 1, 2}},                    // Holy Flames, Blue Splash, Holy Lightning
};

// The normal skill a retired one was made from (id in its category); any other id is its own.
constexpr uint32_t BaseOf(uint32_t category, uint32_t id) {
  for (const Family& f : kFamilies) {
    if (f.category == category && id >= f.first && id - f.first < f.count) return f.base[(id - f.first) % (f.count / 2u)];
  }
  return id;
}
constexpr bool Retired(uint32_t category, uint32_t id) { return BaseOf(category, id) != id; }

constexpr uint32_t BaseGid(uint32_t gid) {
  const skill_levels::Item item = skill_levels::ItemOf(gid);
  return item.category == 0u ? gid : skill_levels::GidOf({item.category, BaseOf(item.category, item.id)});
}

// Where savedata.dat keeps the copies of an item (upper half of the byte), a character's 15 equipped items and 50 experience counts.
constexpr uint32_t kGearSlots = 15u;
constexpr uint32_t CopiesAt(uint32_t gid) { return 1000u + gid; }
constexpr uint32_t GearAt(uint32_t character, uint32_t slot) { return 40u + ((character - 1u) * kGearSlots + slot) * 4u; }
constexpr uint32_t XpAt(uint32_t character, uint32_t id) { return (2446u + (character - 1u) * 50u + id) * 4u; }

// Puts the normal skill in the place of every retired one among a character's equipped items; a slot stays empty if it is worn already.
template <typename Get, typename Set>
constexpr bool ReplaceWorn(Get get, Set set) {
  bool changed = false;
  for (uint32_t slot = 0; slot < kGearSlots; ++slot) {
    const uint32_t gid = get(slot), base = BaseGid(gid);
    if (gid == base) continue;
    bool worn = false;
    for (uint32_t other = 0; other < kGearSlots; ++other) worn |= get(other) == base;
    set(slot, worn ? 0u : base);
    changed = true;
  }
  return changed;
}

// Takes the retired skills out of a save. Whoever had one owns at least one copy of the normal skill afterwards; its level stays
// what it was. Returns how many different ones were owned or worn; 0 = nothing was touched.
constexpr int CleanSave(uint8_t* save) {
  const auto load = [&](uint32_t at) {
    return uint32_t{save[at]} << 24 | uint32_t{save[at + 1]} << 16 | uint32_t{save[at + 2]} << 8 | uint32_t{save[at + 3]};
  };
  const auto store = [&](uint32_t at, uint32_t value) {
    for (uint32_t i = 0; i < 4u; ++i) save[at + i] = static_cast<uint8_t>(value >> (24u - 8u * i));
  };
  int found = 0;
  for (const Family& f : kFamilies) {
    for (uint32_t id = f.first; id < f.first + f.count; ++id) {
      const uint32_t gid = skill_levels::GidOf({f.category, id});
      bool had = save[CopiesAt(gid)] >> 4 != 0;
      for (uint32_t slot = 0; slot < kGearSlots; ++slot) had |= load(GearAt(f.character, slot)) == gid;
      if (!had) continue;
      ++found;
      save[CopiesAt(gid)] = 0;
      if (!skill_levels::ByCopies(f.category)) store(XpAt(f.character, id), 0u);
      uint8_t& normal = save[CopiesAt(BaseGid(gid))];
      if (normal >> 4 == 0) normal = static_cast<uint8_t>(0x10u | normal);
    }
    if (found) {
      ReplaceWorn([&](uint32_t slot) { return load(GearAt(f.character, slot)); },
                  [&](uint32_t slot, uint32_t gid) { store(GearAt(f.character, slot), gid); });
    }
  }
  return found;
}

}  // namespace harmony::retired_skills
