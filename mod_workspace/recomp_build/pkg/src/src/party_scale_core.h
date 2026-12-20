// Party-size boss scaling (v3.2.1): the pure math (no engine, no globals), so it can be tested
// offline (tools/tests/party_scale_core_test.cpp) and used by the enemy update hook.
//
// Vanilla HoD gives a boss the same HP whether 1 or 6 players fight it (EnemyParam.dat and the
// chapter difficulty table have no player-count factor; the bots see the vanilla max HP with 2 and
// 3 players), so a full party melts bosses. Co-op games usually add boss HP per extra player and
// leave damage alone (Diablo II adds +50% monster HP per player, Diablo III dropped its co-op
// damage boost in patch 1.0.4 and kept HP scaling). This mod keeps it gentle and optional:
//   Off (default)  x1.00 at any party size (vanilla)
//   Light          +10% boss HP per extra player (2p x1.10, 4p x1.30, 6p x1.50)
//   Standard       +20% boss HP per extra player (2p x1.20, 4p x1.60, 6p x2.00)
// Only bosses (every form of the chapter's boss) get it; regular enemies and boss damage stay as
// they are, and a solo player is never affected. Even on Standard a bigger party still beats the
// boss faster than a smaller one (party damage grows by a whole player per player).

#pragma once

#include <algorithm>

namespace harmony::party_scale {

constexpr int kModeCount = 3;  // 0 Off, 1 Light, 2 Standard
constexpr int kDefaultMode = 0;
constexpr int kMaxPlayers = 6;

inline int ClampMode(int mode) { return std::clamp(mode, 0, kModeCount - 1); }

// Extra boss HP per player beyond the first, in percent.
inline int PercentPerPlayer(int mode) {
  switch (ClampMode(mode)) {
    case 1: return 10;
    case 2: return 20;
    default: return 0;
  }
}

inline const char* ModeLabel(int mode) {
  switch (ClampMode(mode)) {
    case 1: return "Light (+10% per extra player)";
    case 2: return "Standard (+20% per extra player)";
    default: return "Off (Vanilla)";
  }
}

// Boss HP multiplier for `players` in the stage (counted from the game's own player slots, the
// same on every machine). 0 players (still loading) counts as 1.
inline float BossHpMult(int mode, int players) {
  const int n = std::clamp(players, 1, kMaxPlayers);
  return 1.0f + static_cast<float>(PercentPerPlayer(mode) * (n - 1)) / 100.0f;
}

}  // namespace harmony::party_scale
