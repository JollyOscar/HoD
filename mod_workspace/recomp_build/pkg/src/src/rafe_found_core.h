// Which cards Rafe has: what he starts with, what a boss gives him, how many copies, and his file. Without the game; offline test:
// tools/tests/rafe_cards_core_test.cpp. Each player's own game decides for its own player; nothing of it is sent.
// BALANCE: the chances are proposals for Dennis.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

#include "rafe_moves_core.h"

namespace harmony::rafe {

constexpr double kBossAgain = 0.25;        // a boss gives one more copy of its card, after the certain one
constexpr double kAnyEnemy = 1.0 / 400.0;  // every enemy: any card he can use

struct Found {
  Copies copies{};
  uint32_t won = 0;  // bit per card: its boss has given the certain one
  Suit hand = kFlame;

  bool operator==(const Found&) const = default;
};

constexpr Found Fresh() {
  Found f;
  for (int i = 0; i < kCards; ++i) f.copies[static_cast<size_t>(i)] = StartsWith(i) ? 1 : 0;
  return f;
}

// He never has less than what he starts with, and his hand holds a Suit he has.
constexpr Found Mended(Found f) {
  for (int i = 0; i < kCards; ++i) {
    int& n = f.copies[static_cast<size_t>(i)];
    n = std::clamp(n, StartsWith(i) ? 1 : 0, kMostCopies);
  }
  if (!Is(f.hand) || !Has(f.copies, CardOf(f.hand))) f.hand = kFlame;  // he starts with it
  return f;
}

// A Prestige takes the levels and leaves the cards, like every other skill.
constexpr Found AfterPrestige(Found f) {
  for (int& n : f.copies) n = std::min(n, 1);
  return f;
}

// An enemy he helped to beat is counted. `luck` and `pick`: two numbers from 0 up to 1. The card he gets, or -1.
// The certain card comes once, even if luck has given him one before; a card of no finished pair waits until it has one.
constexpr int OnBeaten(Found& f, uint32_t enemy, double luck, double pick) {
  const auto give = [&](int card) {
    f.copies[static_cast<size_t>(card)] = std::min(f.copies[static_cast<size_t>(card)] + 1, kMostCopies);
    return card;
  };
  const auto wants = [&](int card) { return Usable(card) && f.copies[static_cast<size_t>(card)] < kMostCopies; };
  bool boss = false;
  int from[kCards] = {}, n = 0;
  for (const BossCard& b : kBossCards) {
    if (b.boss != enemy) continue;
    boss = true;
    if (b.certain && Usable(b.card) && !(f.won & (1u << b.card))) {
      f.won |= 1u << b.card;
      return give(b.card);
    }
    if (wants(b.card)) from[n++] = b.card;
  }
  if (!boss) {
    for (int i = 0; i < kCards; ++i) {
      if (wants(i)) from[n++] = i;
    }
  }
  if (n == 0 || !(luck < (boss ? kBossAgain : kAnyEnemy))) return -1;
  return give(from[std::clamp(static_cast<int>(pick * n), 0, n - 1)]);
}

// ---- mod_rafe.toml ----

inline std::string ToText(const Found& f) {
  std::string s = "# Rafe Harrow's cards: how many of each you have. Written by the game.\n";
  for (int i = 0; i < kCards; ++i) s += std::string(kInfo[i].key) + " = " + std::to_string(f.copies[static_cast<size_t>(i)]) + "\n";
  s += "won = " + std::to_string(f.won) + "\nhand = " + std::to_string(static_cast<int>(f.hand)) + "\n";
  return s;
}

// Nothing when a line is no `name = number`: such a file is kept beside the new one. Names it doesn't know (a newer version's) are
// passed over, a card without a line is one he doesn't have.
inline std::optional<Found> FromText(std::string_view text) {
  Found f;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);  // an editor's mark
  while (!text.empty()) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string line;
    for (const char c : text.substr(0, end)) {
      if (c == '#') break;
      if (c != ' ' && c != '\t' && c != '\r') line += c;
    }
    text.remove_prefix(std::min(end + 1, text.size()));
    if (line.empty()) continue;
    const size_t eq = line.find('=');
    if (eq == 0 || eq == std::string::npos || eq + 1 >= line.size() || line.size() - eq > 8) return std::nullopt;
    int v = 0;
    for (size_t i = eq + 1; i < line.size(); ++i) {
      if (line[i] < '0' || line[i] > '9') return std::nullopt;
      v = v * 10 + (line[i] - '0');
    }
    const std::string_view key = std::string_view(line).substr(0, eq);
    for (int i = 0; i < kCards; ++i) {
      if (key == kInfo[i].key) f.copies[static_cast<size_t>(i)] = v;
    }
    if (key == "won") f.won = static_cast<uint32_t>(v);
    if (key == "hand") f.hand = v < kSuits ? static_cast<Suit>(v) : kFlame;
  }
  return Mended(f);
}

// Reads his file and never throws: the game must start whatever is there. No file = what he starts with, `bad` = it is damaged
// (and he starts with that too).
struct Loaded {
  Found found = Fresh();
  bool bad = false;
};
inline Loaded Load(const std::filesystem::path& path) {
  constexpr size_t kMost = 16u * 1024u;  // ours has about 200 bytes
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) return {};
  std::string text(kMost, '\0');
  std::ifstream in;
  if (std::filesystem::is_regular_file(path, ec)) in.open(path, std::ios::binary);
  if (!in.is_open()) return {Fresh(), true};
  in.read(text.data(), static_cast<std::streamsize>(kMost));
  const size_t got = static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0));
  if (in.bad() || got == kMost) return {Fresh(), true};
  const auto found = FromText(std::string_view(text).substr(0, got));
  return found ? Loaded{*found, false} : Loaded{Fresh(), true};
}

}  // namespace harmony::rafe
