// A text of the mod's own on one of the game's menu pages, in the game's letters (database_row.cpp, prestige_rows.cpp).
// Game thread only. Who makes one frees it with its page, and stops touching it when the game destroyed it (Rows in database_row_core.h).
#pragma once

#include <bit>
#include <cstring>
#include <string>

#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "database_row_core.h"

namespace harmony::game_text {

using database_row::Text;

inline constexpr uint32_t kTexts = 0x8291D8F8u;  // the game's list of texts; 0 = there is none
inline constexpr uint32_t kVisible = 14u, kHolder = 16u;
inline constexpr uint32_t kSetPosition = 0u, kSetColour = 12u;  // methods of a text
inline constexpr uint32_t kBigFont = 0u, kRowFont = 1u, kBuffer = 64u;
inline constexpr float kUnits = 2.0f / 3.0f;  // the units of the game's tables to the screen's

inline float LoadF32(uint8_t* base, uint32_t address) { return std::bit_cast<float>(REX_LOAD_U32(address)); }
inline void StoreF32(uint8_t* base, uint32_t address, float value) { REX_STORE_U32(address, std::bit_cast<uint32_t>(value)); }

template <class... Args>
uint32_t Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  const PPCContext saved = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)..., 0u};
  constexpr size_t kCount = sizeof...(args);
  if constexpr (kCount > 0) ctx.r3.u64 = values[0];
  if constexpr (kCount > 1) ctx.r4.u64 = values[1];
  if constexpr (kCount > 2) ctx.r5.u64 = values[2];
  function(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  return result;
}

inline uint32_t Buffer() {
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
  return buffer;
}

// Only a text that is still ours: never writes into memory the game has given to something else.
inline void Show(uint8_t* base, const Text& text, bool shows) {
  if (!text.object || REX_LOAD_U32(text.widget + kHolder) != text.holder || REX_LOAD_U32(text.holder) != text.object) return;
  REX_STORE_U8(text.widget + kVisible, shows ? 1u : 0u);
}

// What a text looks like: +48/+52 place, +60/+64 scale, +68 spacing, +120 alignment
inline uint32_t LookOf(uint8_t* base, uint32_t text) {
  const uint32_t holder = text ? REX_LOAD_U32(text + kHolder) : 0u;
  const uint32_t object = holder ? REX_LOAD_U32(holder) : 0u;
  return object ? REX_LOAD_U32(object + 4u) : 0u;
}

// x, y in the screen's units
inline void Move(PPCContext& ctx, uint8_t* base, uint32_t text, float x, float y) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = text;
  ctx.f1.f64 = x;
  ctx.f2.f64 = y;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(text) + kSetPosition));
  ctx = saved;
}

// A hidden text like the game's own `like`. x, y in the units of the game's tables. object 0 = it could not be made whole.
inline Text Make(PPCContext& ctx, uint8_t* base, uint32_t like, const std::string& words, float x, float y, uint32_t rgba, uint32_t font = kRowFont) {
  if (words.size() >= kBuffer) return {};
  std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<char*>(Buffer()), words.c_str(), words.size() + 1u);
  const uint32_t text = Call(ctx, base, sub_82370628, Buffer(), font, 0u);
  if (!text) return {};
  const uint32_t from = LookOf(base, like), to = LookOf(base, text);
  if (from && to) {
    for (const uint32_t part : {60u, 64u, 68u, 120u}) REX_STORE_U32(to + part, REX_LOAD_U32(from + part));
  }
  Move(ctx, base, text, x * kUnits, y * kUnits);
  REX_STORE_U32(Buffer(), rgba);
  const PPCContext saved = ctx;
  ctx.r3.u64 = text;
  ctx.r4.u64 = Buffer();
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(text) + kSetColour));
  ctx = saved;
  REX_STORE_U8(text + kVisible, 0u);
  const uint32_t holder = REX_LOAD_U32(text + kHolder);
  return {text, holder, holder ? REX_LOAD_U32(holder) : 0u};
}

}  // namespace harmony::game_text
