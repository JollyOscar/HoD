// Sorin's sounds: the touch each sword adds to the game's slash, his skills, the fire of the awakened form,
// the music of his taunt, and his voice in place of Soma's (he runs on Soma's module, so the game asks for
// Soma's lines). Heard on every PC for every Sorin; nothing is sent for it. The clips are played by weapon_sound.
#pragma once

#include <cstdint>

namespace harmony::sorin_sound {

// Game threads (any of them), every step of every player in a stage. `slot` 0..5 = the game's player slot, -1 unknown.
void OnPlayer(uint32_t player, bool sorin, bool local, int slot, float x, float y, float dt);
// Every step of a Sorin on his feet: what lasts (blades around him, awakened, taunting).
struct Lasting {
  bool blades = false, awake = false, taunt = false;
};
void OnLasting(uint32_t player, bool local, const Lasting& now, float x, float y, float dt);

// One of his clips (weapon_sound.h), false = not there: the game's own sound should play.
bool Play(uint32_t clip, uint32_t player, float x, float y, float delay = 0.0f);
void Slash(uint32_t player, uint32_t weapon, uint32_t look, float x, float y);
void Perfect(uint32_t player);
bool Awaken(uint32_t player, float x, float y);
// These two start a dual crush with a Sorin in it: for a moment neither shouts the name of an attack.
void OnCrush(uint32_t player, uint32_t partner);
void CrushShout(uint32_t player);  // its last cut; nothing for anyone but a Sorin

}  // namespace harmony::sorin_sound
