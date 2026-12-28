// Rafe Harrow's cards (character 13): two cards make one move. The Arcana says what happens, the Suit with which element.
// Names, ids, buttons, numbers and texts, without the game; menus, database and achievements read them from here, so a changed
// number changes everywhere. Offline test: tools/tests/rafe_cards_core_test.cpp. How a move runs: rafe_moves_core.h.
// Cards he owns and where they come from: rafe_found_core.h. Engine side: rafe_cards.cpp.
//
//   B Magician   side + B Chariot   Up + B Tower   Down + B Moon   RB next Suit   Y previous Suit
//   None of them is a motion, and quarter circle + X stays free for the weapons' specials.
//
// Not the enemy cards of cards_core.h: his are always called Arcana and Suits.
// BALANCE: every number here is a proposal for Dennis.
#pragma once

#include <cstddef>
#include <cstdint>

namespace harmony::rafe {

constexpr uint32_t kRafe = 13;  // his character number

enum Arcana : int { kNoArcana = -1, kMagician = 0, kChariot, kTower, kMoon, kArcanas };
enum Suit : int { kNoSuit = -1, kFlame = 0, kFrost, kStorm, kSuits };
constexpr bool Is(Arcana a) { return a > kNoArcana && a < kArcanas; }
constexpr bool Is(Suit s) { return s > kNoSuit && s < kSuits; }

// Every card in one row: the four Arcana, then the three Suits.
constexpr int kCards = static_cast<int>(kArcanas) + static_cast<int>(kSuits);
constexpr int CardOf(Arcana a) { return Is(a) ? static_cast<int>(a) : -1; }
constexpr int CardOf(Suit s) { return Is(s) ? static_cast<int>(kArcanas) + static_cast<int>(s) : -1; }
constexpr Arcana ArcanaOfCard(int card) { return card >= 0 && card < kArcanas ? static_cast<Arcana>(card) : kNoArcana; }
constexpr Suit SuitOfCard(int card) { return card >= kArcanas && card < kCards ? static_cast<Suit>(card - kArcanas) : kNoSuit; }

// ---- Ids ----
// To the game's menus a card is an entry of the spirit category, as Sorin's skills are (sorin_skills_core.h: 40..45). No table,
// chest or inventory holds these ids. Never renumber them; 27..31 are spare.
constexpr uint32_t kCategory = 10, kCategoryGid = 2161, kFirstId = 20;
constexpr uint32_t IdOf(int card) { return kFirstId + static_cast<uint32_t>(card); }
constexpr uint32_t IdOf(Arcana a) { return IdOf(CardOf(a)); }
constexpr uint32_t IdOf(Suit s) { return IdOf(CardOf(s)); }
constexpr int CardOfId(uint32_t id) { return id >= kFirstId && id < kFirstId + static_cast<uint32_t>(kCards) ? static_cast<int>(id - kFirstId) : -1; }
constexpr Arcana ArcanaOfId(uint32_t id) { return ArcanaOfCard(CardOfId(id)); }
constexpr Suit SuitOfId(uint32_t id) { return SuitOfCard(CardOfId(id)); }

// ---- Buttons ----
// The game's skill slots: 8 = B, 9 = Up + B, 10 = Forward + B, 11 = Down + B, 12 = RB (the Suit in hand).
constexpr uint32_t kFirstSlot = 8, kSuitSlot = 12;
constexpr Arcana kSlotArcana[] = {kMagician, kTower, kChariot, kMoon};
constexpr Arcana ArcanaInSlot(uint32_t slot) { return slot >= kFirstSlot && slot < kSuitSlot ? kSlotArcana[slot - kFirstSlot] : kNoArcana; }

// ---- Names ----
struct Info {
  const char* key;   // in his file: never change one
  const char* name;
  const char* text;  // two lines of up to 33 letters, as the game's own item texts
};
inline constexpr Info kInfo[kCards] = {
    {"magician", "The Magician", "B: changes how the whip works\nfor a while."},
    {"chariot", "The Chariot", "Side + B: a rush that keeps its\nspeed into a jump or a lash."},
    {"tower", "The Tower", "Up + B: strikes upwards."},
    {"moon", "The Moon", "Down + B, held: spins the whip\nas a guard that stops shots."},
    {"flame", "Flame", "Suit of fire. Change Suits with\nRB and Y."},
    {"frost", "Frost", "Suit of ice. Change Suits with\nRB and Y."},
    {"storm", "Storm", "Suit of lightning. Change Suits\nwith RB and Y."},
};

// ---- The twelve pairs ----
struct Pair {
  const char* text;
  float mp;     // to play it
  float power;  // of one hit, times his attack
  float wait;   // seconds before the same Arcana can be played again
  bool ready;   // the move exists: a pair that doesn't can't be played
};
inline constexpr Pair kPairs[kArcanas][kSuits] = {
    {{"The tip of the whip explodes: strongest at full reach.", 12.0f, 0.60f, 0.5f, true},
     {"The whip freezes stiff: slow, heavy swings that also hit above him.", 12.0f, 0.90f, 0.5f, true},
     {"The whip latches on: hold X and the current keeps flowing while he moves.", 12.0f, 0.25f, 0.5f, false}},
    {{"A rush that leaves a burning trail.", 9.0f, 0.90f, 0.7f, true},
     {"A rush low on ice, under attacks.", 9.0f, 1.10f, 0.7f, true},
     {"A rush through enemies. The hit follows.", 9.0f, 1.20f, 0.7f, false}},
    {{"A pillar of fire.", 14.0f, 1.40f, 0.8f, false},
     {"Ice spikes from the floor.", 14.0f, 1.40f, 0.8f, false},
     {"A spark climbs the whip and bursts overhead.", 14.0f, 1.40f, 0.8f, false}},
    {{"Stops shots. Letting go throws the spin forward as a burning ring.", 6.0f, 1.00f, 0.6f, false},
     {"Stops shots. They freeze and drop.", 6.0f, 0.60f, 0.6f, false},
     {"Stops shots. Each one charges the next lash.", 6.0f, 0.60f, 0.6f, false}},
};
constexpr const Pair* PairOf(Arcana a, Suit s) { return Is(a) && Is(s) ? &kPairs[a][s] : nullptr; }
constexpr float MpOf(Arcana a, Suit s) { return Is(a) && Is(s) ? kPairs[a][s].mp : 0.0f; }
constexpr bool Ready(Arcana a, Suit s) { return Is(a) && Is(s) && kPairs[a][s].ready; }

// A card that is part of no finished pair yet isn't given to anybody (rafe_found_core.h).
constexpr bool Usable(int card) {
  const Arcana a = ArcanaOfCard(card);
  const Suit s = SuitOfCard(card);
  for (int i = 0; i < kArcanas; ++i) {
    for (int k = 0; k < kSuits; ++k) {
      if (kPairs[i][k].ready && (i == static_cast<int>(a) || k == static_cast<int>(s))) return true;
    }
  }
  return false;
}

// ---- Copies ----
// A card's level is how many copies he has. Each one past the first makes the pairs it is in stronger.
constexpr int kMostCopies = 9;
constexpr float kPowerPerCopy = 0.02f;  // both cards at nine: +32%
constexpr int Extra(int copies) { return copies <= 1 ? 0 : (copies > kMostCopies ? kMostCopies : copies) - 1; }
constexpr float CopyPower(int arcana_copies, int suit_copies) {
  return 1.0f + kPowerPerCopy * static_cast<float>(Extra(arcana_copies) + Extra(suit_copies));
}

// ---- Which boss has which card ----
// Enemy ids of the compendium, all in the chapters of the base game. `certain`: the first win against that boss as Rafe gives the
// card for sure. He starts with the others.
struct BossCard {
  uint16_t boss;
  int card;
  bool certain;
};
inline constexpr BossCard kBossCards[] = {
    {46, CardOf(kStorm), true},      // Gergoth, chapter 1
    {47, CardOf(kMagician), false},  // Puppet Master, chapter 2
    {48, CardOf(kTower), true},      // Menace, chapter 3
    {50, CardOf(kMoon), true},       // Brauner, chapter 4
    {51, CardOf(kFrost), false},     // Death, chapter 5
    {51, CardOf(kChariot), false},
    {52, CardOf(kFlame), false},     // Dracula, chapter 6
};
constexpr bool StartsWith(int card) {
  for (const BossCard& b : kBossCards) {
    if (b.card == card) return !b.certain;
  }
  return false;
}
constexpr uint16_t BossOf(int card) {
  for (const BossCard& b : kBossCards) {
    if (b.card == card) return b.boss;
  }
  return 0xFFFFu;
}

}  // namespace harmony::rafe
