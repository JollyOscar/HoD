// The words of Rafe's move list (F6 > Character > Rafe's Cards) and of his pages in the database, built from the numbers his cards
// use (rafe_cards_core.h, rafe_moves_core.h, rafe_found_core.h), so a page can't say something the game doesn't do. No engine: offline
// test in mod_workspace/tools/tests/rafe_movelist_core_test.cpp. Buttons are the game's defaults.
#pragma once

#include <string>
#include <vector>

#include "rafe_found_core.h"
#include "sorin_movelist_core.h"

namespace harmony::rafe::movelist {

using sorin::movelist::Num;
using sorin::movelist::Pct;
using sorin::movelist::Secs;
using sorin::movelist::Times;

inline constexpr const char* kInput[kArcanas] = {"B, no direction", "Left / right + B", "Up + B", "Down + B, held"};
inline constexpr const char* kNotYet = "Not finished yet: it can't be played.";

struct Move {
  std::string input, name, cost, what;
};

inline std::string PairName(Arcana a, Suit s) { return std::string(kInfo[CardOf(a)].name) + " + " + kInfo[CardOf(s)].name; }

// What a pair does, with its numbers.
inline std::string PairText(Arcana a, Suit s) {
  const Pair& p = kPairs[a][s];
  std::string t = p.text;
  if (!p.ready) return t + " " + kNotYet;
  t += " " + Times(p.power) + " his attack a hit.";
  if (a == kMagician) t += " Lasts " + Secs(kTune.mode_time) + ", also when he changes Suits.";
  if (a == kMagician && s == kFrost) t += " He lashes at " + Pct(kTune.frost_speed) + " of the speed.";
  if (a == kChariot && s == kFlame) t += " The trail burns for " + Secs(kTune.trail_time) + ", " + Times(kTune.trail_power) + " his attack each time.";
  if (a == kChariot) t += " Hold the direction and he keeps the speed into a run, a jump or a lash.";
  return t;
}

inline std::vector<Move> Moves() {
  std::vector<Move> m;
  m.push_back({"X", "Lash", "", "The whip in his hand. He can walk on while he lashes: hold the direction he faces."});
  m.push_back({"Up + X", "Subweapon", "its own MP",
               "Throws the subweapon he wears, one at a time: all those of the other whip users, which level up by use. With none worn he lashes."});
  m.push_back({"RB / Y", "Next / previous Suit", "", "Turns the Suit in his hand. It decides the element of the next card he plays."});
  for (int a = 0; a < kArcanas; ++a) {
    for (int s = 0; s < kSuits; ++s) {
      const auto arcana = static_cast<Arcana>(a);
      const auto suit = static_cast<Suit>(s);
      if (Ready(arcana, suit)) m.push_back({kInput[a], PairName(arcana, suit), Num(MpOf(arcana, suit)) + " MP", PairText(arcana, suit)});
    }
  }
  return m;
}

inline std::vector<std::string> Notes() {
  return {
      "Two cards make one move: the Arcana (B and a direction) says what happens, the Suit in his hand with which element.",
      "His subweapon is the row under RB on the Offensive Gear page.",
      "Copies of a card are its level, up to " + std::to_string(kMostCopies) + ". Each one past the first adds " + Pct(kPowerPerCopy) +
          " damage to every pair the card is in.",
      "Bosses give cards when he helps to beat them: " + Pct(kBossAgain) + " for one more copy. Any other enemy has a card " + Num(kAnyEnemy * 100.0) + "% of the time.",
      "The rows that are missing here are pairs that are not finished yet.",
  };
}

// Where a card comes from. `boss`: the name of BossOf(card) in the player's game.
inline std::vector<std::string> SourcesOf(int card, const std::string& boss) {
  std::vector<std::string> s;
  if (!Usable(card)) return {"Nowhere yet: the moves it is part of are not finished."};
  if (StartsWith(card)) s.push_back("He starts with one.");
  for (const BossCard& b : kBossCards) {
    if (b.card != card) continue;
    if (b.certain) s.push_back(boss + ": certain the first time Rafe beats it.");
    s.push_back(boss + ": " + Pct(kBossAgain) + " for one more copy, on every difficulty.");
  }
  s.push_back("Any enemy that is no boss: " + Num(kAnyEnemy * 100.0) + "% for a card, any of those he can use.");
  return s;
}

}  // namespace harmony::rafe::movelist
