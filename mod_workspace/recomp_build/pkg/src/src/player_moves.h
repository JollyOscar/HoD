// What a character of the mod's own needs from the game to do a move: MP, the game's sounds, attack power, a hit box, a push
// sideways, the directions held. For the local player's own object, game thread only. Used by Rafe
// (rafe_cards.cpp); Sorin keeps his own copies in sorin_moves.cpp, so that nothing about him changes. Every call puts the
// caller's registers back.
#pragma once

#include <cstdint>

#include "sorin_moves_core.h"

struct PPCContext;

namespace harmony::player_moves {

// Bits of the game's list of recent inputs, as Directions() gives them.
inline constexpr uint32_t kInLeft = 1u, kInRight = 2u, kInUp = 4u, kInDown = 8u;

float Mp(PPCContext& ctx, uint8_t* base, uint32_t dll);
void AddMp(PPCContext& ctx, uint8_t* base, uint32_t player, float delta);
void PlaySound(PPCContext& ctx, uint8_t* base, uint32_t se, float x, float y);

struct Attack {
  uint32_t weapon = 0xFFFFFFFFu;  // the one in his first hand
  float power = 1.0f;             // the game's ATK for it: STR, gear and mastery included
  uint32_t elements = 0;          // the weapon's own kinds of damage, a bit each
};
Attack ReadAttack(PPCContext& ctx, uint8_t* base, uint32_t player);

inline constexpr uint32_t kPlayerAttack = 0x80000001u;  // flags of every player's hit box
uint32_t ElementFlags(uint32_t elements);               // the hit box flags of such bits

// Puts one hit box into this frame's collision, like the game's own weapon boxes: right after the game built the player's
// (sub_8244A450). `rehit`: seconds until the same `attack_id` hits the same enemy again.
void AddBox(PPCContext& ctx, uint8_t* base, uint32_t player, const sorin::Rect& box, uint32_t flags, int damage, float rehit, uint32_t attack_id);

// Moves him sideways on the engine's next step, up to the first wall. Returns how far.
float Shove(PPCContext& ctx, uint8_t* base, uint32_t player, float dx);

// The directions held, as the game puts them into its list of recent inputs: the pad's cross, else the stick.
uint32_t Directions(PPCContext& ctx, uint8_t* base, uint32_t pad);

// A grimoire is open: the buttons are the book's.
bool BookOpen();

}  // namespace harmony::player_moves
