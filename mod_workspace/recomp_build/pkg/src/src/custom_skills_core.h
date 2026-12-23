// The mod's +1 / +2 subweapons and spells (Getsu Fuma, Charlotte, Yoko) and the vanilla skill each one
// is made from. Pure data and arithmetic, no game memory.
// Must match mod_workspace/patchers/custom_skills.py (verify_mod.py checks it).
// Offline test: tools/tests/custom_skills_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::custom_skills {

constexpr uint32_t kSubweapon = 5, kSpell = 8, kSpirit = 10;  // item categories (SWPN, LERN, SPRT)

// First global item id of the three categories (game table 0x821D4878) and of the one after each.
constexpr uint32_t kSubweaponGid = 1551, kSubweaponEnd = 1651;
constexpr uint32_t kSpellGid = 1861, kSpellEnd = 2061;
constexpr uint32_t kSpiritGid = 2161, kSpiritEnd = 2211;

constexpr uint32_t kFirstSubweapon = 20;
constexpr uint32_t kSubweaponBase[] = {
    17, 18, 19,  // 20..22 War Drum, Hexplosives, Throwing Star +1
    17, 18, 19,  // 23..25 the same three, +2
};
constexpr uint32_t kFirstSpell = 26;
constexpr uint32_t kSpellBase[] = {
    11, 12, 13, 20, 19, 22,  // 26..31 Flame Shot, Ice Fang, Thunderbolt, Energy Flow, Dark Inferno, Sickle Moon +1
    11, 12, 13, 20, 19, 22,  // 32..37 the same six, +2
};
constexpr uint32_t kFirstSpirit = 3;
constexpr uint32_t kSpiritBase[] = {
    0, 1, 2,  // 3..5 Holy Flames, Blue Splash, Holy Lightning +1
    0, 1, 2,  // 6..8 the same three, +2
};

template <uint32_t N>
constexpr uint32_t Pick(const uint32_t (&base)[N], uint32_t first, uint32_t id) {
  return id >= first && id - first < N ? base[id - first] : id;
}

// The vanilla skill `id` is made from; every other skill is its own base.
constexpr uint32_t BaseOf(uint32_t category, uint32_t id) {
  switch (category) {
    case kSubweapon: return Pick(kSubweaponBase, kFirstSubweapon, id);
    case kSpell: return Pick(kSpellBase, kFirstSpell, id);
    case kSpirit: return Pick(kSpiritBase, kFirstSpirit, id);
    default: return id;
  }
}

// What Charlotte learns from an enemy's attack that holds the vanilla spell `id`: its +1 on Hard+ (tier 1), its +2 on
// Legend (tier 2), else the spell itself.
constexpr uint32_t LearnedSpell(uint32_t id, int tier) {
  constexpr uint32_t kEach = sizeof(kSpellBase) / sizeof(kSpellBase[0]) / 2;
  if (tier < 1 || tier > 2) return id;
  for (uint32_t i = 0; i < kEach; ++i) {
    if (kSpellBase[i] == id) return kFirstSpell + i + (tier == 2 ? kEach : 0u);
  }
  return id;
}

struct Item {
  uint32_t category = 0, first_gid = 0;
};

constexpr Item ItemOf(uint32_t gid) {
  if (gid >= kSubweaponGid && gid < kSubweaponEnd) return {kSubweapon, kSubweaponGid};
  if (gid >= kSpellGid && gid < kSpellEnd) return {kSpell, kSpellGid};
  if (gid >= kSpiritGid && gid < kSpiritEnd) return {kSpirit, kSpiritGid};
  return {};
}

constexpr uint32_t GidOf(uint32_t category, uint32_t id) {
  return id + (category == kSubweapon ? kSubweaponGid : category == kSpell ? kSpellGid : kSpiritGid);
}

// The same for global item ids.
constexpr uint32_t BaseGid(uint32_t gid) {
  const Item item = ItemOf(gid);
  return item.category == 0 ? gid : item.first_gid + BaseOf(item.category, gid - item.first_gid);
}

// The one character that can use a category's +1 / +2 skills (the game's numbers, from 1): Fuma, Charlotte, Yoko.
constexpr uint32_t CharacterOf(uint32_t category) { return category == kSubweapon ? 11u : category == kSpell ? 7u : 8u; }

// The game's skill kinds (attack requests, power, sprite loading) -> item category, 0 = not one of ours.
constexpr uint32_t CategoryOfKind(uint32_t kind) {
  return kind == 1 ? kSubweapon : kind == 6 ? kSpirit : kind == 8 ? kSpell : 0;
}

// Two of Charlotte's spells throw the shot of a Soma soul, and the game asks for that soul's power
// (kind 0): soul 39 = Flame Shot, soul 3 = Dark Inferno. -> spell id, or kNoSpell.
constexpr uint32_t kNoSpell = 0xFFFFFFFFu;
constexpr uint32_t SpellOfSoulShot(uint32_t kind, uint32_t id) {
  return kind != 0 ? kNoSpell : id == 39 ? 11u : id == 3 ? 19u : kNoSpell;
}

// Charlotte's spells also grow with the share of all spell copies she owns (0..1, `most` = the copies that make it 1).
// The game counts her vanilla spells only: for the power of a +1 / +2 its own copies stand in for the vanilla spell's.
constexpr float Collection(float owned, uint32_t own, uint32_t vanilla, uint32_t most) {
  if (most == 0u || own <= vanilla) return owned;
  const float share = owned + static_cast<float>(own - vanilla) / static_cast<float>(most);
  return share < 1.0f ? share : 1.0f;
}

// The six vanilla skills that level by use (Fuma's subweapons, Yoko's spirits) -> 0..5, or kNoUseLevel.
constexpr uint32_t kUseLevelled = 6, kNoUseLevel = 0xFFFFFFFFu;
constexpr uint32_t UseLevelIndex(uint32_t base_gid) {
  if (base_gid >= kSubweaponGid + 17 && base_gid < kSubweaponGid + 20) return base_gid - (kSubweaponGid + 17);
  if (base_gid >= kSpiritGid && base_gid < kSpiritGid + 3) return base_gid - kSpiritGid + 3;
  return kNoUseLevel;
}

// The skill a hit levels. A +1 / +2 skill has a level of its own and must never level the vanilla skill, whose level
// raises weapon attack for good. `last` = what the player last used that attacks like the vanilla skill `gid`.
// `upgrade` = the +1 / +2 of it used most recently, `ms_since` ago (0 = none): its shot may still be flying when
// the vanilla skill is cast, so for a while hits count for the +1 / +2.
constexpr int64_t kShotLifeMs = 6000;
constexpr uint32_t XpGid(uint32_t gid, uint32_t last, uint32_t upgrade, int64_t ms_since) {
  if (last != 0 && last != gid && BaseGid(last) == gid) return last;
  return upgrade != 0 && BaseGid(upgrade) == gid && ms_since < kShotLifeMs ? upgrade : gid;
}

// The skill really used when an attack comes back as the vanilla skill `gid`. `last` = what the player
// last used that attacks like it (0 = unknown); otherwise the four skill slots decide.
template <uint32_t N>
constexpr uint32_t UsedFor(uint32_t gid, uint32_t last, const uint32_t (&slots)[N]) {
  if (last != 0 && BaseGid(last) == gid) return last;
  uint32_t found = gid;
  for (const uint32_t slot : slots) {
    if (slot == gid) return gid;
    if (BaseGid(slot) == gid) found = slot;
  }
  return found;
}

}  // namespace harmony::custom_skills
