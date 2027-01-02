// Curses: handicaps the host (or a solo player) switches on before a stage; each one improves the loot. The pure rules
// (no engine, no globals): what each curse does and gives. Offline test tools/tests/curses_core_test.cpp.
//
// All numbers here are proposals for Dennis, not measured balance.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace harmony::curses {

// Bit numbers of the set the host sends (TIER payload byte [29]): never change or reuse one, add new ones at the end.
enum class Curse : uint8_t { kSwiftFoes, kCruelFoes, kNoHealing, kHunted, kCount };
using Set = uint8_t;

struct Info {
  const char* name;
  const char* text;
  int loot_steps;
};
inline constexpr std::array<Info, static_cast<size_t>(Curse::kCount)> kInfos = {{
    {"Swift Foes", "Every enemy and boss moves and attacks faster.", 1},
    {"Cruel Foes", "Every hit you take hurts more.", 1},
    {"No Healing", "Nothing restores HP.", 1},
    {"Hunted", "Another hero comes after you. Beat them for one more item from the boss.", 1},
}};

inline constexpr float kSwiftSpeed = 1.2f;
inline constexpr float kCruelDamage = 1.5f;
inline constexpr int kLuckPerStep = 5, kMostLuck = 20;

constexpr Set Bit(Curse c) { return static_cast<Set>(1u << static_cast<unsigned>(c)); }
constexpr bool Has(Set set, Curse c) { return (set & Bit(c)) != 0u; }
inline constexpr Set kAll = static_cast<Set>((1u << static_cast<unsigned>(Curse::kCount)) - 1u);
constexpr Set Known(int set) { return static_cast<Set>(static_cast<unsigned>(set) & kAll); }  // drops what this build doesn't know

constexpr float EnemySpeed(Set set) { return Has(set, Curse::kSwiftFoes) ? kSwiftSpeed : 1.0f; }
// On the damage that is left after the player's DEF, so good armour doesn't make the curse worse.
constexpr float DamageTaken(Set set) { return Has(set, Curse::kCruelFoes) ? kCruelDamage : 1.0f; }

// A gain of HP is refused, except for a player who is down: being revived is not healing.
constexpr bool RefusesHeal(Set set, double hp_change, float hp_now, bool skeleton) {
  return Has(set, Curse::kNoHealing) && hp_change > 0.0 && hp_now > 0.0f && !skeleton;
}

constexpr int LootSteps(Set set) {
  int steps = 0;
  for (size_t i = 0; i < kInfos.size(); ++i) steps += Has(set, static_cast<Curse>(i)) ? kInfos[i].loot_steps : 0;
  return steps;
}
// LCK on top for everyone in the stage. None with God Mode on: a curse that can't hurt earns nothing.
constexpr int LuckBonus(Set set, bool god_mode) { return god_mode ? 0 : std::min(LootSteps(set) * kLuckPerStep, kMostLuck); }

inline std::string Names(Set set) {
  std::string out;
  for (size_t i = 0; i < kInfos.size(); ++i) {
    if (Has(set, static_cast<Curse>(i))) out += (out.empty() ? "" : ", ") + std::string(kInfos[i].name);
  }
  return out;
}

}  // namespace harmony::curses
