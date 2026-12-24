// Which extra skills raise a character's weapon attack, and by how much.
// Pure logic, no game memory. Offline test: tools/tests/mastery_growth_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::mastery_growth {

constexpr uint32_t kMaxLevel = 9;

// Skills of one item category (sub ids first..first+count-1) missing from the game's own list.
struct Extra {
  uint32_t category = 0;  // 5 subweapon, 8 spell, 9 glyph, 11 beast
  uint32_t first = 0;
  uint32_t count = 0;
  float total = 0.0f;  // what all of them at level 9 add, as a part of the weapon's vanilla growth;
                       // 0 = each level is worth the same as a level of a listed skill
  uint32_t no_xp = 0xFFFFFFFFu;  // sub id of the skill that does no damage, so it never gains XP: once
                                 // owned it counts at the average level of the listed skills
};

constexpr Extra ExtraFor(uint32_t char_id) {
  switch (char_id) {
    case 3:   // Jonathan
    case 4:   // Julius
    case 5:   // Richter
      // Javelin, R. Boomerang, R. Fire Bomb, R. Axe, R. Dagger: all together take the Vampire Killer (3..60) to 80
      return {5, 12, 5, 20.0f / 57.0f};
    case 10:  // Simon: same five; his Vampire Killer is 10..60, also to 80
      return {5, 12, 5, 20.0f / 50.0f};
    case 6:  // Shanoa: same rate would double her growth, so all of them together give 25%
      return {9, 4, 4, 0.25f, 4};  // Magnes, Globus, Acerbatus, Luminatio
    case 7:  // Charlotte: a copy of an R. spell counts like one of a listed spell, so her book ends at 68 instead of 60
      return {8, 23, 3, 0.0f};  // R. Fireball, R. Summon Skeleton, R. Deathscythe
    case 9:  // Maria
      return {11, 3, 1, 0.0f, 3};  // Xuan Wu
    default:
      return {};
  }
}

// Level an extra skill counts at. `growth` = part of the vanilla growth the listed skills reached (0..1).
constexpr float LevelOf(const Extra& e, uint32_t sub, uint32_t level, float growth) {
  if (level == 0u || sub != e.no_xp) return static_cast<float>(level);
  return growth * static_cast<float>(kMaxLevel);
}

// Part of the weapon's vanilla growth (atk2 - atk1) to add for `level_sum` levels of extra skills.
// `listed_max` = 9 * number of skills in the game's own list.
constexpr float Growth(const Extra& e, float level_sum, uint32_t listed_max) {
  if (e.count == 0u || listed_max == 0u) return 0.0f;
  const uint32_t extra_max = e.count * kMaxLevel;
  const float cap = static_cast<float>(extra_max);
  const float levels = level_sum < cap ? level_sum : cap;
  return e.total > 0.0f ? e.total * levels / static_cast<float>(extra_max)
                        : levels / static_cast<float>(listed_max);
}

}  // namespace harmony::mastery_growth
