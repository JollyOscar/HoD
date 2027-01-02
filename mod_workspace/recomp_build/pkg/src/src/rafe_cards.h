// Rafe Harrow's cards in the game (character 13): reads B, Y and RB, plays the pairs, keeps what he owns, tells friends. The cards
// and their numbers: rafe_cards_core.h; how the moves run: rafe_moves_core.h; finding and saving: rafe_found_core.h; packets:
// rafe_net_core.h. His body (character slot, whip, running lash) is rafe.h. Inert unless a player in the stage is Rafe.
//
// Damage goes through the game's own hit code on his owner's PC only, as for every player's attack; friends are shown the effects
// and play his slower lash (extras packet 18). Host-synced: yes, both sides need the same version of him.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include "rafe_cards_core.h"

struct ImGuiIO;
struct PPCContext;

namespace harmony::rafe_cards {

using rafe::Arcana;
using rafe::Suit;

void Init(const std::filesystem::path& user_data_root);  // reads user_data/mod_rafe.toml
void OnPrestige();                                       // his cards go back to level 1
void OnStageChange();                                    // a stage begins or ends: writes what is not on disk yet

// ---- For the menus, any thread. `card`: 0..6, rafe::CardOf().
bool Owned(int card);
int Level(int card);  // how many copies, 0..9
Suit SuitInHand();
bool SetSuit(Suit suit);  // false = he doesn't have it

// ---- For the achievements, called on the game thread; set once at startup.
inline void (*g_on_pair)(Arcana, Suit) = nullptr;                      // this PC's player played a pair
inline void (*g_on_pair_hit)(Arcana, Suit, uint32_t enemy) = nullptr;  // one of its hits took HP

// ---- For his body (rafe.cpp) and his pictures, game thread.
// Each step of this PC's player while he lashes, and once with live = false when the lash is over; before the hit boxes are built.
struct WhipStep {
  bool live = false;            // the whip's own boxes are out
  float tip_x = 0, tip_y = 0;  // its far end in the stage
};
void OnWhip(const WhipStep& whip);

struct Whip {
  Suit suit = rafe::kFlame;   // in hand: what the whip glows in
  Suit mode = rafe::kNoSuit;  // The Magician has changed it with this Suit; it glows in this one then
  float speed = 1.0f;         // his lash plays this fast
};
Whip WhipOf(uint32_t player);  // any player's Rafe

enum class Pose : uint8_t { kNone, kCast, kRush, kSlide };  // kCast: he holds up the two cards
struct Move {
  Pose pose = Pose::kNone;
  Suit suit = rafe::kNoSuit;
  float t = 0, length = 0;  // seconds
};
Move MoveOf(uint32_t player);  // any player's Rafe

// ---- Called from the hooks other files have.
bool ReadInput(PPCContext& ctx, uint8_t* base, uint32_t player);  // sub_824495E8. True = it was his, and the game has read its pad
// The game asks for a button, `press` = pressed this frame, else held. -1 = not one of his: its own answer counts. 0 no, 1 yes.
int Answer(uint32_t button, bool press);
void AfterPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool is_local, float dt);
void AfterHitboxes(PPCContext& ctx, uint8_t* base, uint32_t player);  // sub_8244A450
int BodyHeight(uint32_t player);                                      // how high he can be hit, 0 = as he is
void OnKill(uint32_t enemy_id);                                       // the kill count of the compendium (cards.cpp)
bool Plays();                                                         // this PC's player is Rafe, in a stage
void OnLocalHit(uint32_t enemy, float damage, bool by_player);       // by_player: not a whip, shot or crush
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);
void Draw(ImGuiIO& io);

// Test driver
void TestSetCopies(int card, int copies);  // not saved
std::string DescribeForTest();             // counters since the last call

}  // namespace harmony::rafe_cards
