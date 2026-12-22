#pragma once

namespace harmony::weapon_special {

// Lets Soma's and Alucard's code chain the specials of weapon_special.cpp. Call for every player each
// tick, like yamato_wave::Install: the player DLLs are loaded per stage.
void Install();

}  // namespace harmony::weapon_special
