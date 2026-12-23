// Sorin's name and starting sword for a player without the Fuma DLC. Both live in that DLC's files, where
// the mod keeps its weapons, so without it the game would show "???" and leave his hand empty.
// The texts are the ones in mod_workspace/patchers/sorin_gear.py (verify_mod.py compares them).
// No engine: offline test in mod_workspace/tools/tests/sorin_text_test.cpp.

#pragma once

#include <cstdint>
#include <cstring>

namespace harmony::sorin {

constexpr uint32_t kTextPackage = 16u, kTextIndex = 1u;  // categories 6 name, 7 story, 8 short name

inline constexpr const char* kFullName = "Sorin Valcrest";
inline constexpr const char* kShortName = "Sorin";
inline constexpr const char* kBio =
    "Last heir of the Valcrests, a \n"
    "hunter family whose hall burned \n"
    "in a single night. He took the \n"
    "sword, left the portraits, and \n"
    "has not discussed it since.\n"
    "Sorin fights with the sword \n"
    "alone. He draws once, expects it \n"
    "to be enough, and is insulted \n"
    "when it is not.";

// His text for a text id's parts, or nullptr when it is not one of his.
inline constexpr const char* TextOf(uint32_t package, uint32_t category, uint32_t index) {
  if (package != kTextPackage || index != kTextIndex) return nullptr;
  return category == 6u ? kFullName : category == 7u ? kBio : category == 8u ? kShortName : nullptr;
}

// The same from the way the game splits a text id before it looks it up: top = id >> 22 (package * 16 +
// a file number that is 0 for his texts), category = (id >> 16) & 63, index = id & 0xFFFF.
inline constexpr const char* TextOfParts(uint32_t top, uint32_t category, uint32_t index) {
  return (top & 15u) == 0u ? TextOf(top >> 4, category, index) : nullptr;
}

constexpr uint32_t kStartSwordGid = 51u + 165u;    // Threadbare Edge
constexpr uint32_t kSpareSwordGid = 51u + 12u;     // the base game's katana it is copied from: always in the shop

// data/player/player_default.def: u32 count, then records of 140 bytes + 4 per mastery entry (their number is
// byte 137); id at +0, 15 starting items (global ids) from +44. True if his starting sword was replaced.
inline bool GiveSpareSword(uint8_t* def, uint32_t size) {
  const auto u32 = [&](uint32_t at) {
    return uint32_t{def[at]} << 24 | uint32_t{def[at + 1]} << 16 | uint32_t{def[at + 2]} << 8 | def[at + 3];
  };
  if (!def || size < 4u) return false;
  uint32_t at = 4u;
  for (uint32_t n = u32(0); n > 0u; --n) {
    if (at + 140u > size) return false;
    if (u32(at) == 12u) {
      if (u32(at + 44u) != kStartSwordGid) return false;
      const uint8_t gid[4] = {0, 0, kSpareSwordGid >> 8, kSpareSwordGid & 0xFFu};
      std::memcpy(def + at + 44u, gid, 4);
      return true;
    }
    at += 140u + 4u * def[at + 137u];
  }
  return false;
}

}  // namespace harmony::sorin
