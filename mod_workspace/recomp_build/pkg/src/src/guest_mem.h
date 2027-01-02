// Reading and writing the game's (guest) memory from mod code, and the game's player list.
// One copy for every module; before, each file kept its own.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

namespace harmony::guest {

// Plausible guest heap pointer. balance_probe.cpp keeps its own, lower limit (0xA0000000, "system
// heap included"): nobody has checked which of the two is right, so both stay as they were.
inline bool IsGuestPtr(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }

// Checked: nullptr / 0 when there is no memory yet or the address is 0.
inline uint8_t* At(uint32_t address) {
  auto* mem = REX_KERNEL_MEMORY();
  return mem && address ? mem->TranslateVirtual<uint8_t*>(address) : nullptr;
}
inline uint32_t U32(uint32_t address) {
  const uint8_t* p = At(address);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}
inline uint32_t U16(uint32_t address) {
  const uint8_t* p = At(address);
  return p ? rex::memory::load_and_swap<uint16_t>(p) : 0u;
}
inline void SetU32(uint32_t address, uint32_t v) {
  if (uint8_t* p = At(address)) rex::memory::store_and_swap<uint32_t>(p, v);
}
inline float AsFloat(uint32_t bits) {
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}
inline uint32_t AsBits(float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  return bits;
}
inline float F32(uint32_t address) { return AsFloat(U32(address)); }

// Unchecked: the caller has checked the address (IsGuestPtr) and that memory is up.
namespace raw {
inline uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
inline uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }
inline float F32(uint32_t a) { return rex::memory::load_and_swap<float>(At(a)); }
inline void PutU32(uint32_t a, uint32_t v) { rex::memory::store_and_swap<uint32_t>(At(a), v); }
inline void PutF32(uint32_t a, float v) { rex::memory::store_and_swap<float>(At(a), v); }
}  // namespace raw

// Whether a world object is an enemy or a boss: its flags at +8 say so. Its record is at +192 then. Not everything the
// enemy hit handlers are called for is one: sub_824F97A8 belongs to shots that can be destroyed (the Yorick's skull),
// and their +192 holds something else, which can look like an address.
inline constexpr uint32_t kEnemyOrBossFlags = 0x44u;
inline bool IsEnemy(uint32_t object) { return (U32(object + 8u) & kEnemyOrBossFlags) != 0u; }

// The game's player manager (sub_8245CD58): +4 / +8 its roster records, +20 the 6 player handles.
inline constexpr uint32_t kPlayerListPtr = 0x8291D968u;
// The object manager: +172 its handle table.
inline constexpr uint32_t kObjectsPtr = 0x8291D9F0u;
inline constexpr uint32_t kPlayerSlots = 6;

// The rival of the curse Hunted (rival.cpp) is a player to the game, but none to the mod.
inline std::atomic<uint32_t> g_not_a_player{0u};

// The player object in a place of the game's player list, or 0.
inline uint32_t PlayerInSlot(uint32_t slot) {
  const uint32_t list = U32(kPlayerListPtr), objects = U32(kObjectsPtr);
  const uint32_t handles = list ? U32(list + 20u) : 0u, table = objects ? U32(objects + 172u) : 0u;
  const uint32_t handle = handles && slot < kPlayerSlots ? U32(handles + 4u * slot) : 0u;
  if (!handle || !table) return 0;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  const uint32_t player = U32(entry) == handle ? U32(entry + 4u) : 0u;
  return player != g_not_a_player.load(std::memory_order_relaxed) ? player : 0u;
}

// The player object behind a handle, or 0 when it isn't a player's.
inline uint32_t PlayerOfHandle(uint32_t handle) {
  const uint32_t list = U32(kPlayerListPtr), handles = list ? U32(list + 20u) : 0u;
  for (uint32_t slot = 0; handle && handles && slot < kPlayerSlots; ++slot) {
    if (U32(handles + 4u * slot) == handle) return PlayerInSlot(slot);
  }
  return 0;
}

// A player in skeleton form: its current OPD (+44) is its skeleton OPD (+52).
inline bool LooksLikeSkeleton(uint32_t player) {
  const uint32_t opd = U32(player + 44u);
  return opd != 0u && opd == U32(player + 52u);
}

}  // namespace harmony::guest
