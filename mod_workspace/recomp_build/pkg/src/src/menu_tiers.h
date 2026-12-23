// harmonyrecomp - Hard+ and Legend in the game's own menus: LB / RB on chapter select goes through
// Normal, Hard, Hard+ and Legend, and the screens that say "Hard" say which one it is.

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace harmony::menu_tiers {

// Every step of the solo (page 40) and host (page 12) preparation screens, before the game's own:
// they write the difficulty once when they open, so a change in F6 has to be shown here.
void OnPrepTick(PPCContext& ctx, uint8_t* base, uint32_t screen, int page);

// For the Boss Rush and Endless rows (menu_modes). Decides: solo or host, who picks the chapter for real.
bool Decides(uint8_t* base);
bool Survival(uint8_t* base);
// No normal chapter: Survival, or a solo stage the game itself marks (SaveManager +4040). In a stage and on its results.
bool SpecialStage(uint8_t* base);
int CurrentStep(uint8_t* base);                  // the next stage's difficulty: 0 Normal .. 3 Legend
int ShownStep(uint8_t* base, uint32_t select);   // the one chapter select shows now, picked or not

}  // namespace harmony::menu_tiers
