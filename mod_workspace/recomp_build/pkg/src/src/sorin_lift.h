// Enemies carried up by Sorin's rising cut: rules in sorin_lift_core.h. Every PC moves its own copy of the enemy; the one that
// plays Sorin says which one, by the number the game itself uses to send damage (halfword at enemy +552).
#pragma once

#include <cstdint>
#include <string>

namespace harmony::sorin_lift {

struct Caught {
  uint16_t number = 0;
  float x = 0, y = 0;  // where it stood
};
// Game thread. A cut of this PC's Sorin took HP off `enemy` at `t` seconds of his move. False = it stays where it is.
bool Catch(uint32_t enemy, float t, float cap, Caught* out);
// Network thread: the same on a friend's PC.
void OnRemote(const Caught& who, float t, float cap);

// Game thread, the actor update loop (enemy_speed.cpp), round an enemy's own update.
bool Wanted();
float Before(uint32_t enemy, const std::string* codename, float dt);  // the share of its time it gets
void After(uint32_t enemy);

}  // namespace harmony::sorin_lift
