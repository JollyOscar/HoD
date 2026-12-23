// harmonyrecomp - Hard+ and Legend in the game's own menus: LB / RB on chapter select goes through
// Normal, Hard, Hard+ and Legend, and the screens that say "Hard" say which one it is.

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace harmony::menu_tiers {

// Every step of the solo (page 40) and host (page 12) preparation screens, before the game's own:
// they write the difficulty once when they open, so a change in F6 has to be shown here.
void OnPrepTick(PPCContext& ctx, uint8_t* base, uint32_t screen, int page);

}  // namespace harmony::menu_tiers
