// Mastery level-up popup (local only: no packets, nothing host-synced).
//
// Use-based mastery (Jonathan / Julius / Richter / Simon subweapons, Shanoa's glyphs, Yoko's
// spells, Maria's beasts: item categories 5, 9, 10, 11) gains XP only in sub_8245D008, which
// mod_tiers hooks. The hook reads the item's level before and after the game adds the XP and
// calls OnMasteryLevelUp when it rose, so a level gained from a duplicate copy (a chest, a drop,
// the shop) never shows: those go through other code. Copy-based items (Soma's souls, Alucard's
// dark magic, Charlotte's spells) have no XP and never show either.
//
// The game only adds XP for this client's own player (the save it writes is local), so teammates'
// level ups are not shown.

#pragma once

#include <cstdint>

struct ImGuiIO;

namespace harmony::level_up {

// Game thread: the use-based item with global id `gid` reached `level` (2..9) through XP.
void OnMasteryLevelUp(uint32_t gid, int level);

// Settings (persisted by mod_extras in its extras TOML, F6 > HUD). Atomic.
bool Enabled();
void SetEnabled(bool on);

// ImGui thread, outside the extras mutex: draws the popup ("##hrmod_level_up" in ui_layout).
void Draw(ImGuiIO& io);

// Test bed: level ups seen since start (counted even when the popup is off).
int TestCount();

}  // namespace harmony::level_up
