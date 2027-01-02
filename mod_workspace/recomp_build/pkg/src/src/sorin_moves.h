// Sorin Valcrest's skills (character 12): quickdraw, distant cut, dash cut, orbiting blades, the
// awakened form and his focus meter. Rules and numbers: sorin_moves_core.h.
//
//   attack: tap = the game's own sword swing; hold until the glint, release = quickdraw
//           (released right on the glint = perfect draw: stronger, longer, +1 focus)
//           Pressed while he runs, he runs on; a tap then swings as the button is let go.
//   Y: distant cut, held until it is ready = a bigger one      Up + Y or RB: orbiting blades (again = fire them early)
//   B + side: dash cut   B alone: awakened form (costs 5 focus, drains MP; twice quickly = end it)
//   Up + B: rising cut (sorin_rise_core.h), once before he lands again   Down + B: counter (sorin_counter_core.h)
//   All of it also in the air. B alone there is the dash cut while neither the form nor the ultimate is ready.
//   Awakened, perfect draws earn bright diamonds; with 5 of them B alone is his ultimate (sorin_ultimate_core.h)
//   Dash cut, rising cut, awakened form, distant cut, blades and counter level up with use: sorin_skills.h
//   hold Up while standing: taunt, his ghost dances around him (drawing only)
//
// Only his own player's input is read, after the game's button remapping; every other character
// plays exactly as before. Damage goes through the game's own hit code with Sorin as the
// attacker, on his owner's machine only (as for every other player attack), so DEF, resistances,
// damage numbers and co-op enemy HP work as usual. Friends get his slashes drawn from extras
// sideband packets (type 11).

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

struct ImGuiIO;
struct PPCContext;

namespace harmony::sorin_moves {

inline constexpr uint8_t kPktSorin = 11;  // extras sideband packet type

// Loads the taunt ghost's pictures (hrmod/sorin_ghost.bin); without them he only looks bored.
void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);

// Game thread, stage_flow's sub_82445228 hook: the local Sorin's skill buttons are read here and
// hidden from the game. True = handled (r3 is set).
bool OnButtonPressed(PPCContext& ctx, uint8_t* base);

// How far a player could be moved sideways, up to dx or the first wall, looking `lift` higher than he stands.
float Reach(PPCContext& ctx, uint8_t* base, uint32_t player, float dx, float lift = 0.0f);
// Moves a player sideways on the engine's next step, up to the first wall.
void Shove(PPCContext& ctx, uint8_t* base, uint32_t player, float dx);

// Game thread, after the player's step (sub_82446AD8), for every player.
void AfterPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t player_dll,
                     bool is_local, float dt);
// Right after the game built a player's hitboxes for this frame (sub_8244A450).
void AfterHitboxes(PPCContext& ctx, uint8_t* base, uint32_t player);
// His own sprite animations. PoseAnim: the animation to show instead of `anim` (sub_8244A250),
// or `anim`. OnlyBodyBox: his poses never add the game's own weapon box (sub_8225B9F0).
uint32_t PoseAnim(uint32_t player, uint32_t anim);
bool OnlyBodyBox(uint32_t player);
// While he waits for a hit in his counter's stance he can be hit where he would stand, not only crouched (sub_823D34E0).
bool StandsToCounter(uint32_t player);
inline constexpr int kStandingBody = 39;  // how high that box is
// A hit on a player (sub_8244BF10). True = ignore it (he is dashing, or his counter takes it). `flags`: the kind of attack,
// 0 = poison at work; `owner`: handle of who did it.
bool OnTakeDamage(uint32_t player, double damage, uint32_t flags, uint32_t owner);
// Right after the game's own TakeDamage ran: only a hit that took HP stops his draw and costs a
// focus pip (the game turns some away inside the call). hp < 0 = not read.
void AfterTakeDamage(uint32_t player, double damage, float hp_before, float hp_after);
// Is this the local Sorin (his HP is worth reading around a hit)?
bool IsLocalSorin(uint32_t player);

// Enemy positions for aiming, from the enemy update loop.
bool WantsEnemies();
// Game thread: how long this PC's Sorin has been in his rising cut, false = he is in none (sorin_lift.cpp).
bool RiseTime(float* t);
void OnEnemyUpdate(uint32_t obj);

// The local player's attack landed on this enemy (damage_meter's hit handlers): sparks.
void OnLocalHit(uint32_t enemy, float damage);
// The local Sorin's last hit on this enemy (achievements: One Draw). ago < 0 = he hasn't hit it in this stage.
struct LastHit {
  float ago = -1.0f;     // seconds
  bool perfect = false;  // a cut of a perfect draw
};
LastHit LastLocalHitOn(uint32_t enemy);

// The game's slap of a hit (SE_HIT_...) starts now, but the hit is his ultimate's, whose own sound has it already.
bool HitSoundIsOurs();

// The camera hook (sorin_crush.cpp): adds the shake of his own ultimate, in heights of the view.
void UltimateShake(float* x, float* y);

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);
void Draw(ImGuiIO& io);

// Test bed: give the local character Sorin's moves whoever it is; counters since the last call.
void TestActAs(bool on);
void TestShowBoxes(bool on);  // outline his live damage boxes
void TestSetFocus(int pips);
void TestSetBright(int n);  // diamonds of the awakened form
void TestCounterWindow(float seconds);  // how long the counter's stance lasts from now on, 0 = as shipped
void TestFreeze(float seconds);         // the game stands still that long, once (as in the pause menu)
void TestSetLook(int look);  // the colours of sword look N, -1 = what he holds
float TestCharge();  // seconds of game time the current quickdraw was held
std::string DescribeForTest();

}  // namespace harmony::sorin_moves
