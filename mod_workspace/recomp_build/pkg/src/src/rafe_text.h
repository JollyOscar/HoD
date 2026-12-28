// Rafe Harrow's name and starting whip for a player without the Fuma DLC, whose files hold both (as Sorin's: sorin_text.h).
// The texts are the ones in mod_workspace/patchers/rafe_gear.py (verify_mod.py compares them).
// No engine: offline test in mod_workspace/tools/tests/rafe_core_test.cpp.
#pragma once

#include <cstdint>
#include <cstring>

namespace harmony::rafe {

constexpr uint32_t kTextPackage = 16u, kTextIndex = 2u;  // categories 6 name, 7 story, 8 short name

inline constexpr const char* kFullName = "Rafe Harrow";
inline constexpr const char* kShortName = "Rafe";
inline constexpr const char* kBio =
    "Son of a travelling card reader. \n"
    "The cards he inherited do what \n"
    "they show, but only in pairs: one \n"
    "says what happens, the other says \n"
    "with what.\n"
    "Rafe learned the whip to keep \n"
    "monsters away long enough to turn \n"
    "the second card.";

// From the way the game splits a text id before it looks it up (TextOfParts in sorin_text.h); nullptr = not one of his.
inline constexpr const char* TextOfParts(uint32_t top, uint32_t category, uint32_t index) {
  if (top != kTextPackage << 4 || index != kTextIndex) return nullptr;
  return category == 6u ? kFullName : category == 7u ? kBio : category == 8u ? kShortName : nullptr;
}

constexpr uint32_t kWeaponGid = 51u;
constexpr uint32_t kStartWhipGid = kWeaponGid + 225u;  // Hunter's Whip
constexpr uint32_t kSpareWhipGid = kWeaponGid + 123u;  // the Vampire Killer of the base game, which it is made from

// data/player/player_default.def (layout: GiveSpareSword in sorin_text.h). True if his starting whip was replaced.
inline bool GiveSpareWhip(uint8_t* def, uint32_t size) {
  const auto u32 = [&](uint32_t at) {
    return uint32_t{def[at]} << 24 | uint32_t{def[at + 1]} << 16 | uint32_t{def[at + 2]} << 8 | def[at + 3];
  };
  if (!def || size < 4u) return false;
  uint32_t at = 4u;
  for (uint32_t n = u32(0); n > 0u; --n) {
    if (at + 140u > size) return false;
    if (u32(at) == 13u) {
      if (u32(at + 44u) != kStartWhipGid) return false;
      const uint8_t gid[4] = {0, 0, kSpareWhipGid >> 8, kSpareWhipGid & 0xFFu};
      std::memcpy(def + at + 44u, gid, 4);
      return true;
    }
    at += 140u + 4u * def[at + 137u];
  }
  return false;
}

}  // namespace harmony::rafe
