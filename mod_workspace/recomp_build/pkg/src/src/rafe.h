#pragma once

#include <cstdint>

#include <rex/hook.h>

// Rafe Harrow (character 13), off unless the data build put him in the roster ("rafe" in mod_config.json).
// The functions he needs are already hooked for Sorin or in mod_tiers: those hooks call these.
namespace harmony::rafe {

// sub_826565F0: loads his base character's module when the path is dllRafe.dll. False = not his.
bool LoadModule(PPCContext& ctx, uint8_t* base);
// sub_824457B8, before and after the game's constructor.
bool IsHisModule(uint32_t path);
void AfterConstruct(uint32_t player);
// sub_8246E108: his slot of a held weapon's record gets his own whip pictures, or those of his base character.
void SetWeaponPicture(uint32_t record, uint32_t weapon_id);
// sub_82446AD8, around the game's step of a player.
void BeforePlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t object, bool is_local, float dt);
void AfterPlayerStep(uint32_t player, uint32_t object, bool is_local, float dt);

// sub_8244A450, before the game builds a player's own hit boxes: tells his cards where the whip's far end is.
void BeforeHitboxes(uint32_t player);
// sub_823C4C40, every box the game adds: r3 its shape, r4 its flags, r6 its owner, and where it was called from.
void OnBox(uint8_t* base, uint32_t shape, uint32_t flags, uint32_t owner, uint32_t from);

// sub_8244A250: the animation of his sprite file to show instead of the one the game wants: whip while running, cards, rushes.
uint32_t PoseAnim(uint32_t player, uint32_t anim);
// Test builds: the animation of his sprite file the game plays, logged when it changes.
void OnAnim(uint32_t player, uint32_t anim);

}  // namespace harmony::rafe
