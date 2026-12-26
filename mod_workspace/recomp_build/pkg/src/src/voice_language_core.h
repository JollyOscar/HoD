// Voice language: what a player's voice cue is called in each language, and which language a teammate is
// heard in. No game code (offline test: tools/tests/voice_language_core_test.cpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace harmony::voice_language {

enum class Voice : int8_t { kGame = -1, kEnglish = 0, kJapanese = 1 };  // kGame: by the game's own language

inline constexpr int kSlots = 6;

constexpr uint32_t Bit(int voice) { return 1u << (voice & 1); }

// "VX_SOM2_ATK1", "VXJ_SOM2_ATK1": the third player's place is 2 and so on; "VX_SOM_SELECT" has none.
inline bool IsVoiceCue(std::string_view name) { return name.starts_with("VX_") || name.starts_with("VXJ_"); }

// The place in the game's player list (0..5) of who says it, -1 = the cue doesn't tell.
inline int SlotOfCue(std::string_view name) {
  if (!IsVoiceCue(name)) return -1;
  name.remove_prefix(name[2] == '_' ? 3 : 4);
  const size_t end = name.find('_');
  if (end != 4u) return -1;  // three letters and the number; enemies have longer or shorter names
  const char n = name[3];
  return n >= '1' && n <= '0' + kSlots ? n - '1' : -1;
}

// The same line in the other or the same language. Only for IsVoiceCue names.
inline std::string CueIn(std::string_view name, int voice) {
  name.remove_prefix(name[2] == '_' ? 3 : 4);
  return std::string(voice ? "VXJ_" : "VX_").append(name);
}

// One player in the stage: the languages asked for so far and the one in use.
struct Loaded {
  uint32_t asked = 0;  // Bit()
  int heard = 0;

  // The voices to load as the player is made. `wanted` = Bit()s of everyone it could be, 0 = nobody known.
  void Begin(uint32_t wanted, int own) {
    asked = wanted ? wanted : Bit(own);
    heard = (asked & Bit(own)) ? own & 1 : (own & 1) ^ 1;
  }
  // Every step, once it is known who it is. True = load `voice` now. It is used when nothing is loading any more,
  // so a player keeps the old voice until the new one is there.
  bool Step(int voice, bool loading) {
    if (!(asked & Bit(voice))) {
      asked |= Bit(voice);
      return true;
    }
    if (!loading) heard = voice & 1;
    return false;
  }
};

// The pick on character select: RT held with A changes the language, A alone keeps it.
constexpr int AfterPick(int now, bool rt_held) { return rt_held ? now ^ 1 : now; }

}  // namespace harmony::voice_language
