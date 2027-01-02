// Which vanilla weapon each custom +1/+2 weapon is made from. Pure data, no game memory.
// Must match base_id in mod_workspace/patchers/gear.py CUSTOM_WEAPONS and LATE_WEAPONS (verify_mod.py checks it).
// Offline test: tools/tests/custom_gear_core_test.cpp.
#pragma once

#include <cstdint>

namespace harmony::custom_gear {

constexpr uint32_t kFirstWeapon = 145;
constexpr uint32_t kBaseWeapon[] = {
    0,    // 145 Death Scythe +1
    72,   // 146 Nebula +1
    60,   // 147 Mjollnjr +1
    124,  // 148 Gungner +1
    19,   // 149 Badelaire +1
    120,  // 150 Heaven's Sword +1
    115,  // 151 Estoc +1
    68,   // 152 RPG +1
    34,   // 153 Vorpal Blade +1
    52,   // 154 Fist of Tulkas +1
    133,  // 155 Lapiste +1
    134,  // 156 Pneuma +1
    137,  // 157 Dextro Custos +1
    138,  // 158 Sinestro Custos +1
    139,  // 159 Valmanway +2
    140,  // 160 Claimh Solais +2
    141,  // 161 Yasutsuna +2
    142,  // 162 Muramasa +2
    135,  // 163 Alucard Sword +2
    136,  // 164 Kaiser Knuckle +2
};
constexpr uint32_t kWeaponCount = sizeof(kBaseWeapon) / sizeof(kBaseWeapon[0]);

// After the ids kept for Sorin and the Yamato (240, which has its own attack code)
constexpr uint32_t kFirstLateWeapon = 241;
constexpr uint32_t kLateBaseWeapon[] = {
    1,    // 241 Golden Axe +1
    114,  // 242 Kris Naga +1
    125,  // 243 Longinus +1
    18,   // 244 Kaladbolg +1
    127,  // 245 Brionac +1
    8,    // 246 Osafune +1
    106,  // 247 Shotel +1
    62,   // 248 Moon Rod +1
    85,   // 249 Daybreak +1
    82,   // 250 Dainslef +1
    81,   // 251 Ascalon +1
    80,   // 252 Balmung +1
    92,   // 253 Alucard Shield +1
};
constexpr uint32_t kLateWeaponCount = sizeof(kLateBaseWeapon) / sizeof(kLateBaseWeapon[0]);

// Rafe's whips (patchers/rafe_gear.py), all made from the Vampire Killer.
constexpr uint32_t kFirstWhip = 225, kWhips = 5, kBaseWhip = 123;

constexpr uint32_t kBadelaire = 19;  // the game grows this one with play time, by its id

// The vanilla weapon `id` is made from; any other weapon (vanilla, Sorin's swords, the Yamato) is its own base.
constexpr uint32_t BaseOf(uint32_t id) {
  if (id >= kFirstLateWeapon && id - kFirstLateWeapon < kLateWeaponCount) return kLateBaseWeapon[id - kFirstLateWeapon];
  if (id >= kFirstWhip && id - kFirstWhip < kWhips) return kBaseWhip;
  return id >= kFirstWeapon && id - kFirstWeapon < kWeaponCount ? kBaseWeapon[id - kFirstWeapon] : id;
}

// The weapon really held when the game asks about `id` (a base weapon id coming back from an attack):
// `hand0` / `hand1` = equipped weapon ids. `attack_hand` (0, 1, or -1 = unknown) decides when one hand
// holds the vanilla weapon itself and the other the custom one.
constexpr uint32_t HeldFor(uint32_t id, uint32_t hand0, uint32_t hand1, int attack_hand) {
  const bool custom0 = hand0 != id && BaseOf(hand0) == id;
  const bool custom1 = hand1 != id && BaseOf(hand1) == id;
  if (!custom0 && !custom1) return id;
  if (hand0 == id || hand1 == id) {
    if (attack_hand == 0 && custom0) return hand0;
    if (attack_hand == 1 && custom1) return hand1;
    return id;
  }
  if (custom0 && custom1) return attack_hand == 1 ? hand1 : hand0;
  return custom0 ? hand0 : hand1;
}

// Attack of a custom weapon that grows like its base: same part of the way from atk1 to atk2.
constexpr double GrowLike(double base_now, int base1, int base2, int atk1, int atk2) {
  if (base2 <= base1) return atk1;
  return atk1 + (atk2 - atk1) * (base_now - base1) / (base2 - base1);
}

}  // namespace harmony::custom_gear
