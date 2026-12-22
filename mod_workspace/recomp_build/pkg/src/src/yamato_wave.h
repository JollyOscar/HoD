#pragma once

#include <cstdint>

namespace harmony::yamato_wave {

// Lets Soma's and Alucard's attack code ask for the Yamato's wave. Call for every player each
// tick: the player DLLs are loaded per stage, so the wrappers have to be put back after a load.
// Do not wait for a Yamato to show up in player_dll +312: the game fills that in when an attack
// begins, which is too late for a jump attack.
void Install();

}  // namespace harmony::yamato_wave
