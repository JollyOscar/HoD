#pragma once

#include <cstdint>

struct PPCContext;

// Rewards for blue enemy cards (steps and numbers: card_rewards_core.h), for the local player's own characters only.
// Every client works out its own player's hits, HP, experience and drops, so nothing is sent and nothing is host-synced.
namespace harmony::card_rewards {

// cards.cpp: how many blue cards are owned (counts at once), and how many of them the player has seen come in
// (a step is announced then, so the message follows the card and not the kill).
void SetOwned(int blue, bool at_start);
void OnCardsShown(int blue);

int OwnedNow();
int MaxHpNow();

// Game thread. The finished damage of a hit by `attack_handle`: on an enemy (or another thing that can be hit), and on
// the local player. Returns the damage with the rewards.
double Dealt(uint8_t* base, double damage, uint32_t target, uint32_t attack_handle);
double Taken(uint8_t* base, double damage, uint32_t player, uint32_t attack_handle);

// sub_8245D008: how many more times to add this hit's experience.
int ExtraXp(PPCContext& ctx, uint8_t* base, uint32_t attacker_handle, uint32_t kind, uint32_t id, int times);
// sub_82243248: what to add to the luck of a soul roll.
int SoulLuck(uint8_t* base, uint32_t enemy, float luck, float rings);
// sub_823CA1E8: percent on top of the chance; `shot` = the spell being absorbed, 0 for a glyph.
int AbsorbPercent(uint8_t* base, uint32_t shot);

// Game thread, every frame of the local player in a stage: a new step's HP counts at once.
void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t player, bool skeleton);

void Draw();  // the message

void TestSetBlue(int blue);   // test driver: as if this many blue cards were owned, -1 = the real number
void TestShow(int blue);      // the message for a step

}  // namespace harmony::card_rewards
