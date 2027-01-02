// Levels 10 to 15 for everybody's skills: subweapons, glyphs, spirits and beasts, which level by use, and souls,
// dark magic and spells, which level by the copies owned.
// Pure arithmetic, no game memory. Offline test: tools/tests/skill_levels_core_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace harmony::skill_levels {

// Item categories (SWPN, SOUL, DKMG, LERN, GLYP, SPRT, BST4) and the global id of the first item of each.
constexpr uint32_t kSubweapon = 5, kSoul = 6, kDarkMagic = 7, kSpell = 8, kGlyph = 9, kSpirit = 10, kBeast = 11;
constexpr uint32_t kFirstGid[] = {1551, 1651, 1851, 1861, 2061, 2161, 2211, 2221};  // of kSubweapon..kBeast, then the end

// Souls without an attack: they raise a stat or do something else, in 1 to 9 steps, and stay at nine copies.
constexpr uint32_t kPassiveSouls[] = {4, 10, 12, 14, 19, 27, 30, 35, 36, 38, 42, 45, 46, 47, 52, 63, 67, 77};
constexpr uint32_t kSouls = 90;

constexpr bool AttackSoul(uint32_t id) {
  for (const uint32_t passive : kPassiveSouls) {
    if (id == passive) return false;
  }
  return id < kSouls;
}

// Whether this character's skill (id in its category) goes past level 9. Left out are two skills without an attack
// (Magnes, Xuan Wu) and Charlotte's Heal. Alucard's spells all go on, the two that heal too (Frank's wish).
constexpr bool Has(uint32_t character, uint32_t category, uint32_t id) {
  switch (category) {
    case kSubweapon:  // the first 17 are the whip users' (Jonathan, Julius, Richter, Simon, Rafe), the rest Getsu Fuma's
      return id < 17 ? character == 3 || character == 4 || character == 5 || character == 10 || character == 13 : character == 11 && id < 20;
    case kSoul: return character == 1 && AttackSoul(id);
    case kDarkMagic: return character == 2 && id < 5;
    case kSpell: return character == 7 && id < 26 && id != 2;
    case kGlyph: return character == 6 && id < 8 && id != 4;
    case kSpirit: return character == 8 ? id < 3 : character == 12 && id >= 40 && id < 46;  // 12: Sorin's own (sorin_skills_core.h)
    case kBeast: return character == 9 && id < 5 && id != 3;
    default: return false;
  }
}

// These level by the copies owned, all others by use.
constexpr bool ByCopies(uint32_t category) { return category == kSoul || category == kDarkMagic || category == kSpell; }

struct Item {
  uint32_t category = 0, id = 0;
};

constexpr Item ItemOf(uint32_t gid) {
  for (uint32_t i = 0; i <= kBeast - kSubweapon; ++i) {
    if (gid >= kFirstGid[i] && gid < kFirstGid[i + 1]) return {kSubweapon + i, gid - kFirstGid[i]};
  }
  return {};
}
constexpr uint32_t GidOf(Item item) { return kFirstGid[item.category - kSubweapon] + item.id; }

constexpr bool HasGid(uint32_t character, uint32_t gid) {
  const Item item = ItemOf(gid);
  return Has(character, item.category, item.id);
}

// The game's skill kinds (attack requests, power, experience) -> item category, 0 = none of these.
constexpr uint32_t CategoryOfKind(uint32_t kind) {
  switch (kind) {
    case 0: return kSoul;
    case 1: return kSubweapon;
    case 2: return kDarkMagic;
    case 3: return kGlyph;
    case 6: return kSpirit;
    case 7: return kBeast;
    case 8: return kSpell;
    default: return 0;
  }
}

// What a player asks for when they cast (sub_8244CA98) has kinds of its own: 2..8 are the categories above in order. Others = 0.
constexpr uint32_t CategoryOfRequest(uint32_t kind) { return kind >= 2 && kind <= 8 ? kind + 3 : 0; }

// Some skills throw a shot that belongs to another skill, and the game asks for the power (and Maria's experience) of that
// one: {character, kind and id of the shot, the skill it really is}. For shots made after the cast; those made in it are known
// by the request (Soma's Astarte borrows too, and Buer's shot is Une's).
struct Borrowed {
  uint32_t character, kind, id;
  Item skill;
};
constexpr Borrowed kBorrowed[] = {
    {1, 8, 12, {kSoul, 7}},      // Sea Demon
    {1, 8, 5, {kSoul, 16}},      // Glasya Labolas
    {1, 8, 13, {kSoul, 21}},     // Thunder Demon
    {1, 3, 3, {kSoul, 25}},      // Nova Skeleton
    {1, 8, 15, {kSoul, 48}},     // Moldy Corpse
    {2, 0, 3, {kDarkMagic, 2}},  // Hellfire's last shots
    {7, 0, 39, {kSpell, 11}},    // Flame Shot
    {7, 0, 3, {kSpell, 19}},     // Dark Inferno
    {7, 0, 40, {kSpell, 7}},     // Ice Needle
    {7, 0, 22, {kSpell, 10}},    // Demonseed
    {7, 0, 32, {kSpell, 14}},    // Featherblades
    {7, 2, 2, {kSpell, 18}},     // Hellfire
    {7, 3, 3, {kSpell, 6}},      // Piercing Beam
    {9, 1, 1, {kBeast, 1}},      // Zhu Que: the Axe
};
constexpr Item SkillOf(uint32_t character, uint32_t kind, uint32_t id) {
  for (const Borrowed& b : kBorrowed) {
    if (b.character == character && b.kind == kind && b.id == id) return b.skill;
  }
  return {CategoryOfKind(kind), id};
}

// Tetra Spirit calls four of Summon Spirit's ghosts, and each asks for the power of a Summon Spirit.
constexpr Item kSummonSpirit{kDarkMagic, 1}, kTetraSpirit{kDarkMagic, 3};

constexpr int kGameMax = 9, kHardPlusMax = 12, kMax = 15;

// Alucard's two healing spells. The game heals the same at every level (Soul Steal 1 HP for each soul that comes back, Dark
// Metamorphosis what the blood he touches holds), so from level 10 on each level heals a sixth more: twice as much at 15.
constexpr Item kDarkMetamorphosis{kDarkMagic, 0}, kSoulSteal{kDarkMagic, 4};
constexpr double kSoulHeal = 1.0;
// What a heal of `hp` becomes, in whole HP; `sixths` keeps what is left over for the next one.
constexpr int Heal(int hp, int level, int* sixths) {
  const int all = hp * (kMax - kGameMax + std::clamp(level - kGameMax, 0, kMax - kGameMax)) + *sixths;
  *sixths = all % (kMax - kGameMax);
  return all / (kMax - kGameMax);
}

// Experience at which each level begins. The game's own count stops at kGameMaxXp, exactly where level 9 begins, so
// everybody goes on from the same point. The count stays in the game's save (a u32 per character and skill).
constexpr uint32_t kGameMaxXp = 99999;
constexpr std::array<uint32_t, kMax - kGameMax> kLevelXp = {120000, 140000, 160000, 190000, 220000, 250000};

// The highest level a player can reach: blue ones with Hard+ unlocked, red ones with Legend.
constexpr int Cap(bool hard_plus, bool legend) { return legend ? kMax : hard_plus ? kHardPlusMax : kGameMax; }

constexpr uint32_t XpOf(int level) { return level <= kGameMax ? kGameMaxXp : kLevelXp[std::min(level, kMax) - kGameMax - 1]; }

// Level for an experience count of at least kGameMaxXp; anything less is up to the game.
constexpr int LevelOf(uint32_t xp, int cap) {
  int level = kGameMax;
  while (level < cap && xp >= XpOf(level + 1)) ++level;
  return level;
}

// Experience stops where the highest unlocked level begins. What is there already is never taken away.
constexpr uint32_t Add(uint32_t xp, uint32_t gain, int cap) {
  const uint32_t most = std::max(xp, XpOf(cap));
  return gain < most - xp ? xp + gain : most;
}

// Copies: the save has four bits for them, so 15 is also the most it can hold.
constexpr int LevelOfCopies(int copies, int cap) { return std::min(copies, cap); }
// How many copies of an item the game may hold, `owned` of them there already: those are never taken away.
constexpr int MostCopies(int cap, int owned) { return std::min(std::max(cap, owned), kMax); }

// The same for lists, without the unlocks: what "all of them" means for an item.
constexpr int FullStack(uint32_t category, uint32_t id) {
  return Has(1, category, id) || Has(2, category, id) || Has(7, category, id) ? kMax : kGameMax;
}

// ---- the bar in the equipment menu: one part per level after the first
constexpr int kParts = kMax - 1;

// How much of part `part` (0 = level 2) is filled. `growth` = the game's own bar, 0..1 for level 1 to 9.
constexpr float Filled(int part, float growth, uint32_t xp, int cap) {
  constexpr int kGameParts = kGameMax - 1;
  if (part < kGameParts) return std::clamp(growth * kGameParts - static_cast<float>(part), 0.0f, 1.0f);
  const int level = part + 2;
  if (level > cap || xp <= XpOf(level - 1)) return 0.0f;
  return std::min(1.0f, static_cast<float>(xp - XpOf(level - 1)) / static_cast<float>(XpOf(level) - XpOf(level - 1)));
}

// The same for a skill that levels by copies: whole parts only.
constexpr float FilledByCopies(int part, int copies, int cap) { return part + 2 <= LevelOfCopies(copies, cap) ? 1.0f : 0.0f; }

constexpr uint32_t kGreen = 0x009132FFu, kBlue = 0x1E5FD7FFu, kRed = 0xC8191EFFu;  // RGBA; the green is the game's
constexpr uint32_t kFrame = 0x000000FFu, kEmpty = 0x84705AFFu, kLocked = 0x26211CFFu;

constexpr uint32_t FillColour(int part) { return part + 2 <= kGameMax ? kGreen : part + 2 <= kHardPlusMax ? kBlue : kRed; }
constexpr uint32_t BackColour(int part, int cap) { return part + 2 <= cap ? kEmpty : kLocked; }

}  // namespace harmony::skill_levels
