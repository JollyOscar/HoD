// The Yamato (kYamatoWeaponId, mod_workspace/patchers/late_gear.py) throws the same wave after its slash
// as the Muramasa it is a copy of, in light blue instead of red.
//
// How the game does it: when an attack starts, the player DLL compares the equipped weapon id
// (player_dll +312) with 6, 7, 10, 141 and 142 and queues a request {weapon id, kind 1, ...} (44
// bytes each, vector at +424/+428). Only the player's own machine queues it. sub_8244CE88 takes the
// requests out, creates the wave and sends the same request to the other players, whose games
// create their copy from the packet. sub_8248A0E0 turns the weapon id into the wave object
// (sub_82584110, constructor sub_825841B8), which reads damage and element from that id's weapon
// record and picks its palette from the id (148 = red for 6 and 142).
//
// What this file changes, for the Yamato only:
//  1. The three attack-start functions of dllsoma and dllalucard see weapon 142 while they run; the
//     requests they queue are changed back to the Yamato's id, so everything after that knows it is a Yamato.
//  2. sub_8248A0E0 creates the wave for the Yamato too, with its own weapon record.
//  3. The wave uses the Yamato's row of the shared palette. This depends on the id in the request, so
//     a Muramasa's wave in the same room stays red.
//
// Sorin with a borrowed sword of that family: the wave keeps its hit but is not drawn. Its curved blades are
// made for Soma's swing and lay over Sorin's own sword and slash. Every client leaves them out for itself.

#include "generated/default/harmonyrecomp_init.h"

#include "asset_patch.h"
#include "sorin_slot.h"
#include "yamato_id.h"
#include "yamato_look_core.h"
#include "yamato_wave.h"

#include <atomic>
#include <cstddef>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_8248A0E0);
extern "C" REX_FUNC(__imp__sub_8248B3F0);
extern "C" REX_FUNC(__imp__sub_825841B8);

namespace {

constexpr uint32_t kYamatoId = harmony::kYamatoWeaponId;
constexpr uint32_t kMuramasaPlusId = 142u;  // the weapon the Yamato copies

constexpr uint32_t kWeaponId = 312u;       // player_dll: equipped weapon
constexpr uint32_t kRequestsBegin = 424u;  // player_dll: queued requests
constexpr uint32_t kRequestsEnd = 428u;
constexpr uint32_t kRequestSize = 44u;

// Palette rows are the sprite part's own number plus this value, modulo 256; the wave's parts have
// 110. The colours: yamato_look_core.h.
constexpr uint32_t kWavePartRow = 110u;
constexpr uint16_t kWavePalette = static_cast<uint16_t>((harmony::yamato_look::kWaveRow - kWavePartRow) & 0xFFu);
constexpr uint32_t kWavePaletteOffset = 404u;  // u16 in the wave object
// f32 in the wave object: seconds gathered towards its next blade. Far below 0 = none in its half second of life;
// the hitbox (sub_82584A50) goes by the object's clock (+368) alone.
constexpr uint32_t kWaveNextBlade = 396u;
constexpr float kNoBlades = -1000.0f;

uint32_t Load(rex::memory::Memory* mem, uint32_t addr) {
  const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

void Store(rex::memory::Memory* mem, uint32_t addr, uint32_t value) {
  if (auto* p = mem->TranslateVirtual<uint8_t*>(addr)) rex::memory::store_and_swap(p, value);
}

// Attack-start functions: r3 = attack object, +4 = player_dll. Wrapped here only (see sorin_slot.h).
constexpr uint32_t kAttackStart[] = {
    0x830A15D8u, 0x830A1BC8u, 0x830A1FF0u,  // dllsoma
    0x83011AB8u, 0x830122C8u, 0x83012740u,  // dllalucard
};
constexpr size_t kAttackStartCount = sizeof(kAttackStart) / sizeof(kAttackStart[0]);
std::atomic<PPCFunc*> g_original[kAttackStartCount]{};

template <size_t N>
void AttackStart(PPCContext& ctx, uint8_t* base) {
  PPCFunc* original = g_original[N].load(std::memory_order_acquire);
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t player_dll = mem && ctx.r3.u32 ? Load(mem, ctx.r3.u32 + 4u) : 0u;
  if (!player_dll || Load(mem, player_dll + kWeaponId) != kYamatoId) {
    const uint32_t state = ctx.r3.u32;
    original(ctx, base);
    if constexpr (N < 3) {  // Soma's module: Sorin runs on it too
      if (player_dll) harmony::sorin_slot::AfterAttackStart(N, state);
    }
    return;
  }
  // Nothing to put right for Sorin here (AfterAttackStart): only the Alucard Sword is lifted.
  const uint32_t queued =
      Load(mem, player_dll + kRequestsEnd) - Load(mem, player_dll + kRequestsBegin);
  Store(mem, player_dll + kWeaponId, kMuramasaPlusId);
  original(ctx, base);
  if (Load(mem, player_dll + kWeaponId) == kMuramasaPlusId) {
    Store(mem, player_dll + kWeaponId, kYamatoId);
  }
  // The vector may have moved while it grew, so start from its current begin.
  const uint32_t end = Load(mem, player_dll + kRequestsEnd);
  for (uint32_t at = Load(mem, player_dll + kRequestsBegin) + queued; at < end;
       at += kRequestSize) {
    if (Load(mem, at) == kMuramasaPlusId) Store(mem, at, kYamatoId);
  }
}

constexpr PPCFunc* kWrapper[kAttackStartCount] = {
    &AttackStart<0>, &AttackStart<1>, &AttackStart<2>,
    &AttackStart<3>, &AttackStart<4>, &AttackStart<5>,
};

}  // namespace

namespace harmony::yamato_wave {

void Install() {
  auto* runtime = rex::Runtime::instance();
  auto* dispatcher = runtime ? runtime->function_dispatcher() : nullptr;
  if (!dispatcher) return;
  for (size_t i = 0; i < kAttackStartCount; ++i) {
    PPCFunc* current = dispatcher->GetFunction(kAttackStart[i]);
    if (!current || current == kWrapper[i]) continue;  // DLL not loaded, or already wrapped
    g_original[i].store(current, std::memory_order_release);
    dispatcher->SetFunction(kAttackStart[i], kWrapper[i]);
    REXLOG_INFO("[mod] Yamato wave: attack function {:08X} wrapped", kAttackStart[i]);
  }
}

}  // namespace harmony::yamato_wave

// sub_8248A0E0(r3 weapon id, r4 owner, r5 position, r6 direction, r7, r8, r9) -> effect object
REX_HOOK_RAW(sub_8248A0E0) {
  if (ctx.r3.u32 != kYamatoId) {
    __imp__sub_8248A0E0(ctx, base);
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  ctx.r6.u64 = kYamatoId;
  ctx.r7.u64 = ctx.r9.u64;
  sub_82584110(ctx, base);
}

// sub_8248B3F0(r3 weapon id) -> 1 when the weapon's effect needs no loading (the wave does not)
REX_HOOK_RAW(sub_8248B3F0) {
  if (ctx.r3.u32 == kYamatoId) ctx.r3.u64 = kMuramasaPlusId;
  __imp__sub_8248B3F0(ctx, base);
}

// sub_825841B8(r3 this, r4 owner, r5 position, r6 direction, r7 weapon id, r8): the wave
REX_HOOK_RAW(sub_825841B8) {
  const uint32_t self = ctx.r3.u32;
  const uint32_t owner = ctx.r4.u32;
  const bool yamato = ctx.r7.u32 == kYamatoId;
  __imp__sub_825841B8(ctx, base);
  if (!yamato && self && harmony::sorin_slot::IsSorinHandle(ctx, base, owner)) {
    if (auto* next = REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(self + kWaveNextBlade)) {
      rex::memory::store_and_swap<float>(next, kNoBlades);
    }
  }
  if (!yamato || !self || !harmony::asset_patch::HasYamatoRows()) return;
  auto* mem = REX_KERNEL_MEMORY();
  auto* palette = mem ? mem->TranslateVirtual<uint8_t*>(self + kWavePaletteOffset) : nullptr;
  if (palette) rex::memory::store_and_swap<uint16_t>(palette, kWavePalette);
}
