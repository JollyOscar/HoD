// Custom +1/+2 weapons (ids 145..164, appended to the Fuma DLC weapon table by
// mod_workspace/patchers/gear.py) load the base game's weapon graphics.
//
// sub_8246CA28 builds the path of a held weapon's sprite + hitbox file (.opd):
//   "data/opd/weapon/" + "wp/p_wp%.2x.opd" (or ar/P_ARSW / ar/P_ARSH for Alucard, wp/p_rap for
//   slot 6), with the number taken from the weapon record's per-character graphic bytes
//   (record +80, 16 slots x 4 bytes, 0xFF = none).
// It asks sub_8246D800 which weapon table holds the id (out: *r6 = table index, 0 = base table,
// r7 = that DLC package's root). For ids 137..138 and above 142 with a DLC table index it puts the
// DLC package root in front of the path, because Konami's DLC weapons from 143 on ship their own
// sprites (Simon wpaa..ac, Fuma wpad). Our custom weapons copy their graphic bytes from base-game
// weapons (Death Scythe = wp67, Alucard's swords = ar/P_ARSWxx...), so the game looked for
// e.g. <Fuma DLC>/data/opd/weapon/wp/p_wp67.opd, which does not exist: no weapon sprite and no
// hitbox, the character only swings their arms. Shanoa's glyph-based ones (Lapiste/Pneuma/Custos
// +1) have no graphic bytes. How the custom weapons attack is in custom_gear_moves.cpp; since that one
// creates ids 145..164 as their base weapon, this hook matters for the other new weapons (165+).
//
// Fix: for a custom weapon id, report the base table (index 0) so the path stays in the base
// data, where every graphic the custom records use exists. sub_8246CA28 is the only caller of
// sub_8246D800, and the index is only used for that prefix (and a "not found" < 0 check).
// Display only: nothing host-synced changes.

#include "generated/default/harmonyrecomp_init.h"

#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_8246D800);

namespace {
constexpr uint32_t kFirstCustomWeaponId = 145u;  // gear.py: CUSTOM_WEAPONS start at 145
constexpr uint32_t kLastCustomWeaponId = 499u;   // save data holds weapon slots 0..499
std::atomic<bool> g_logged{false};
}  // namespace

// sub_8246D800(r3 table data, r4 table list, r5 weapon id, r6 out table index, r7 out package root)
REX_HOOK_RAW(sub_8246D800) {
  const uint32_t id = ctx.r5.u32;
  const uint32_t out_index = ctx.r6.u32;
  __imp__sub_8246D800(ctx, base);
  if (id < kFirstCustomWeaponId || id > kLastCustomWeaponId || out_index == 0u) return;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;
  auto* slot = mem->TranslateVirtual<uint8_t*>(out_index);
  if (!slot) return;
  const int32_t table = static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(slot));
  if (table <= 0) return;  // not found (-1) stays not found; base already 0
  rex::memory::store_and_swap<uint32_t>(slot, 0u);
  if (!g_logged.exchange(true, std::memory_order_relaxed)) {
    REXLOG_INFO("[mod] custom weapon {} graphics: using base-game sprite (table {} -> base)", id,
                table);
  }
}
