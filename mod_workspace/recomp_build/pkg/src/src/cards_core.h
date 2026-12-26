// Enemy cards: the rules, without the game (offline test: mod_workspace/tools/tests/cards_core_test.cpp).
//
// Every enemy of the Monster Compendium has one card. It drops from that enemy on Hard+ (1% per kill) and
// Legend (3%), until it is owned: one copy each. Gold cards (bosses) give +1 Luck to every character, green ones
// (Ch10/11 mini bosses) +1.25% MP regen, blue ones count together: card_rewards_core.h.

#pragma once

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>

namespace harmony::cards {

constexpr double kDropRateHardPlus = 0.01;
constexpr double kDropRateLegend = 0.03;

// Chance per kill; hard_tier = mod_tiers::ActiveHardTierLevel(): 0 = Normal and Hard, 1 = Hard+, 2 = Legend.
constexpr double DropRate(int hard_tier) {
  return hard_tier == 2 ? kDropRateLegend : hard_tier == 1 ? kDropRateHardPlus : 0.0;
}

constexpr int kLuckPerGold = 1;
constexpr double kMpRegenPerGreen = 0.0125;  // all 8: MP comes back 10% faster

enum class Kind : uint8_t { kRegular, kMiniBoss, kBoss };  // blue, green, gold

struct Card {
  uint16_t enemy_id;  // record +2 in EnemyParam
  Kind kind;
  const char* name;
};

constexpr uint16_t kDraculaId = 52;  // his compendium entry; 53 and 54 are his other forms

// Exactly the enemies with a compendium page.
constexpr Card kCards[] = {
    {0, Kind::kRegular, "Une"},
    {1, Kind::kRegular, "Ghost"},
    {2, Kind::kRegular, "Bat"},
    {3, Kind::kRegular, "Medusa Head"},
    {4, Kind::kRegular, "Zombie"},
    {5, Kind::kRegular, "Peeping Eye"},
    {6, Kind::kRegular, "Spittle Bone"},
    {7, Kind::kRegular, "Skeleton"},
    {8, Kind::kRegular, "Fleaman"},
    {9, Kind::kRegular, "Specter"},
    {10, Kind::kRegular, "Imp"},
    {11, Kind::kRegular, "Ectoplasm"},
    {12, Kind::kRegular, "Skeleton Gunman"},
    {13, Kind::kRegular, "Dead Warrior"},
    {14, Kind::kRegular, "Yorick"},
    {15, Kind::kRegular, "Merman"},
    {16, Kind::kRegular, "Buer"},
    {17, Kind::kRegular, "Axe Knight"},
    {18, Kind::kRegular, "Amalaric Sniper"},
    {19, Kind::kRegular, "Aliorumnas"},
    {20, Kind::kRegular, "Man-eating Plant"},
    {21, Kind::kRegular, "Harpy"},
    {22, Kind::kRegular, "Frozen Shade"},
    {23, Kind::kRegular, "Persephone"},
    {24, Kind::kRegular, "Mummy"},
    {25, Kind::kRegular, "Moldy Corpse"},
    {26, Kind::kRegular, "Cave Troll"},
    {27, Kind::kRegular, "Bone Pillar"},
    {28, Kind::kRegular, "Witch"},
    {29, Kind::kRegular, "Lerajie"},
    {30, Kind::kRegular, "Gurkha Master"},
    {31, Kind::kRegular, "Nova Skeleton"},
    {32, Kind::kRegular, "Succubus"},
    {33, Kind::kRegular, "White Dragon"},
    {34, Kind::kRegular, "Disc Armor"},
    {35, Kind::kRegular, "Treant"},
    {36, Kind::kRegular, "Sea Demon"},
    {37, Kind::kRegular, "Thunder Demon"},
    {38, Kind::kRegular, "Fire Demon"},
    {39, Kind::kRegular, "Minotaur"},
    {40, Kind::kRegular, "Malachi"},
    {41, Kind::kRegular, "Glasya Labolas"},
    {42, Kind::kRegular, "The Creature"},
    {43, Kind::kRegular, "Mimic"},
    {44, Kind::kRegular, "Dullahan"},
    {45, Kind::kRegular, "Final Guard"},
    {46, Kind::kBoss, "Gergoth"},
    {47, Kind::kBoss, "Puppet Master"},
    {48, Kind::kBoss, "Menace"},
    {49, Kind::kBoss, "Ashtarte"},
    {50, Kind::kBoss, "Brauner"},
    {51, Kind::kBoss, "Death"},
    {52, Kind::kBoss, "Dracula"},
    {66, Kind::kRegular, "Fish Head"},
    {67, Kind::kRegular, "Killer Fish"},
    {68, Kind::kRegular, "Ukoback"},
    {69, Kind::kBoss, "Legion"},
    {76, Kind::kRegular, "Warg"},
    {77, Kind::kRegular, "Slogra"},
    {78, Kind::kRegular, "Gaibon"},
    {79, Kind::kBoss, "Beelzebub"},
    {88, Kind::kRegular, "R. Zombie"},
    {89, Kind::kRegular, "R. Black Knight"},
    {90, Kind::kRegular, "R. Axe-Man"},
    {91, Kind::kRegular, "R. Black Leopard"},
    {92, Kind::kRegular, "R. Ghost"},
    {93, Kind::kRegular, "R. Vampire Bat"},
    {94, Kind::kRegular, "R. Dragon Cannon"},
    {95, Kind::kRegular, "R. Raven"},
    {96, Kind::kRegular, "R. Red Skeleton"},
    {97, Kind::kRegular, "R. Skeleton"},
    {98, Kind::kRegular, "R. Skele-Dragon"},
    {99, Kind::kRegular, "R. Medusa"},
    {100, Kind::kRegular, "R. Hunchback"},
    {101, Kind::kRegular, "R. Fish Man"},
    {102, Kind::kRegular, "R. Eagle"},
    {103, Kind::kMiniBoss, "R. Phantom Bat"},
    {104, Kind::kMiniBoss, "R. Queen Medusa"},
    {105, Kind::kMiniBoss, "R. Mummy Man"},
    {106, Kind::kMiniBoss, "R. The Creature"},
    {107, Kind::kMiniBoss, "R. Grim Reaper"},
    {108, Kind::kBoss, "R. The Count"},
    {109, Kind::kRegular, "Kung Fugu"},
    {110, Kind::kRegular, "Flying Flower"},
    {111, Kind::kRegular, "Hellmont"},
    {112, Kind::kRegular, "Pejora's Mask"},
    {113, Kind::kRegular, "Peepillary"},
    {114, Kind::kRegular, "Gyropyre"},
    {115, Kind::kMiniBoss, "Decapiclops"},
    {116, Kind::kMiniBoss, "Oxocutioner"},
    {117, Kind::kMiniBoss, "Chimyriad"},
    {118, Kind::kBoss, "Ryukotsuki"},
};

constexpr const Card* Find(uint32_t enemy_id) {
  for (const Card& c : kCards) {
    if (c.enemy_id == enemy_id) return &c;
  }
  return nullptr;
}

constexpr Kind KindOf(uint32_t enemy_id) {
  const Card* c = Find(enemy_id);
  return c ? c->kind : Kind::kRegular;
}

using Owned = std::bitset<256>;  // by enemy id; ids without a card are kept but count for nothing

inline int CountOwned(const Owned& owned, Kind kind) {
  int n = 0;
  for (const Card& c : kCards) n += (c.kind == kind && owned.test(c.enemy_id)) ? 1 : 0;
  return n;
}

inline int LuckBonus(const Owned& owned) { return kLuckPerGold * CountOwned(owned, Kind::kBoss); }
inline double MpRegenMult(const Owned& owned) {
  return 1.0 + kMpRegenPerGreen * CountOwned(owned, Kind::kMiniBoss);
}

// One roll, in [0, 1). Only for a card that can drop at all, so the caller asks CanDrop first.
template <class Rng>
bool Roll(Rng& rng, double rate) {
  return std::uniform_real_distribution<double>(0.0, 1.0)(rng) < rate;
}

inline bool CanDrop(const Owned& owned, uint32_t enemy_id, int hard_tier) {
  return DropRate(hard_tier) > 0.0 && Find(enemy_id) != nullptr && !owned.test(enemy_id);
}

// The pickup bubble's text; the card's colour is the icon next to it.
inline std::string BubbleText(const Card& c) { return std::string(c.name) + " Card"; }

// Cells of the game's weapon icon sheet that hold the card icons (card_icon_art.h, asset_patch.cpp).
constexpr uint32_t IconCell(Kind kind) { return 253u + static_cast<uint32_t>(kind); }

// ---- mod_cards.toml --------------------------------------------------------------

inline std::string ToText(const Owned& owned) {
  std::string s =
      "# Enemy cards you own, by enemy id. Written by the game each time a card is won.\n"
      "owned = [";
  bool first = true;
  for (size_t i = 0; i < owned.size(); ++i) {
    if (!owned.test(i)) continue;
    if (!first) s += ", ";
    s += std::to_string(i);
    first = false;
  }
  return s + "]\n";
}

// Nothing when the text is not a complete card file: the caller must keep such a file.
inline std::optional<Owned> FromText(std::string_view text) {
  std::string t;  // without comments and white space
  bool comment = false;
  for (const char c : text) {
    if (c == '\n') comment = false;
    if (c == '#') comment = true;
    if (comment || c == ' ' || c == '\t' || c == '\r') continue;
    t += c == '\n' ? ' ' : c;
  }
  t.erase(std::remove(t.begin(), t.end(), ' '), t.end());
  constexpr std::string_view kHead = "owned=[";
  if (t.size() < kHead.size() + 1 || t.compare(0, kHead.size(), kHead) != 0 || t.back() != ']') {
    return std::nullopt;
  }
  Owned owned;
  size_t i = kHead.size();
  const size_t end = t.size() - 1;
  while (i < end) {
    uint32_t id = 0;
    size_t digits = 0;
    for (; i < end && t[i] >= '0' && t[i] <= '9' && digits < 4; ++i, ++digits) id = id * 10 + uint32_t(t[i] - '0');
    if (digits == 0 || id >= owned.size()) return std::nullopt;
    owned.set(id);
    if (i == end) break;
    if (t[i] != ',') return std::nullopt;
    ++i;
  }
  return owned;
}

// ---- The drop's way down ---------------------------------------------------------

// Pops up from where the enemy died, then falls to `floor_y` (world y grows downwards).
constexpr double kPopSpeed = 130.0, kGravity = 620.0, kMaxFall = 420.0;  // world units per second
inline void Fall(double dt, double floor_y, double* y, double* vy) {
  *vy = std::min(kMaxFall, *vy + kGravity * dt);
  *y += *vy * dt;
  if (*vy > 0.0 && *y >= floor_y) {
    *y = floor_y;
    *vy = 0.0;
  }
}

// ---- The way to the player ---------------------------------------------------------
//
// The motion of the soul an enemy leaves for Soma (sub_82239EB0, numbers from the game): it leaves away from the
// player, up to 45 degrees off, and turns round while it speeds up; from full speed on it turns harder and harder.

constexpr double kRestSeconds = 3.0;  // on the ground before it leaves
constexpr double kFlyStart = 450.0, kFlyAccel = 400.0, kFlyFull = 600.0, kFlyMax = 650.0, kFlyMin = 50.0;
constexpr double kFlyReach = 12.0;    // half the box that has to touch the player
constexpr double kFlySpread = 45.0;   // degrees

struct Flight {
  bool started = false, homing = false;
  double dx = 0.0, dy = 0.0;  // direction, length 1
  double speed = 0.0, time = 0.0;
};

// Turns (dx, dy) towards the unit vector (tx, ty): by the angle to the mix of both, once every `seconds`.
inline void Steer(double tx, double ty, double mix, double dt, double seconds, Flight* f) {
  const double mx = f->dx + (tx - f->dx) * mix, my = f->dy + (ty - f->dy) * mix;
  if (std::hypot(mx, my) < 1.0e-6) return;
  const double angle =
      std::atan2(f->dx * my - f->dy * mx, f->dx * mx + f->dy * my) * std::min(1.0, dt / seconds);
  const double c = std::cos(angle), s = std::sin(angle), dx = f->dx * c - f->dy * s, dy = f->dx * s + f->dy * c;
  const double len = std::hypot(dx, dy);
  f->dx = dx / len;
  f->dy = dy / len;
}

// `spread` -1..1: picks the first direction, used once.
inline void Fly(double dt, double target_x, double target_y, double spread, Flight* f, double* x, double* y) {
  constexpr double kStep = 1.0 / 60.0;  // longer frames are split, so the path is the same at any frame rate
  while (dt > 0.0) {
    const double h = dt > kStep * 1.001 ? kStep : dt;
    dt -= h;
    double tx = target_x - *x, ty = target_y - *y;
    const double dist = std::hypot(tx, ty);
    tx = dist > 1.0e-6 ? tx / dist : 1.0;
    ty = dist > 1.0e-6 ? ty / dist : 0.0;
    if (!f->started) {
      const double a = std::clamp(spread, -1.0, 1.0) * kFlySpread * 3.14159265358979323846 / 180.0;
      f->started = true;
      f->dx = -(tx * std::cos(a) - ty * std::sin(a));
      f->dy = -(tx * std::sin(a) + ty * std::cos(a));
      f->speed = kFlyStart;
    }
    *x += f->dx * f->speed * h;
    *y += f->dy * f->speed * h;
    if (!f->homing) {
      Steer(tx, ty, 0.5, h, 0.4, f);
      f->speed += kFlyAccel * h;
      if (f->speed >= kFlyFull) {
        f->speed = kFlyFull;
        f->homing = true;
      }
      continue;
    }
    f->time += h;
    Steer(tx, ty, 0.5 + 0.5 * std::min(1.0, f->time / 3.0), h, 0.05, f);
    const bool closing = f->dx * tx + f->dy * ty > 0.0;
    f->speed = closing ? std::min(kFlyMax, f->speed + kFlyAccel * h) : std::max(kFlyMin, f->speed - kFlyAccel * h);
  }
}

}  // namespace harmony::cards
