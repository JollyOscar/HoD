#pragma once

#include <cstddef>
#include <cstdint>

#include <rex/hook.h>

namespace harmony::sorin_slot {

// Soma's three attack-start functions (0x830A15D8, 0x830A1BC8, 0x830A1FF0 = n 0..2) lift two of the
// swords; Sorin's pictures must not be lifted. yamato_wave.cpp wraps those functions and calls this
// after each one, with the attack state it was given. Does nothing for anyone but Sorin.
// Do not wrap them a second time: two wrappers that each save "the function before me" end up
// calling each other forever once one of them is put back.
void AfterAttackStart(size_t n, uint32_t state);

// Is the object with this handle a player who plays Sorin? (sorin_gear.cpp)
bool IsSorinHandle(PPCContext& ctx, uint8_t* base, uint32_t handle);

}  // namespace harmony::sorin_slot
