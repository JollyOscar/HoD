// Voice language per player: the one picked stays (the game goes back to its own language after every stage), and
// teammates are heard in the language they picked.
#pragma once

#include <cstddef>
#include <cstdint>

#include <rex/ppc/context.h>

#include "voice_language_core.h"

namespace harmony::voice_language {

inline constexpr uint8_t kPktVoice = 15;  // extras sideband packet type

// The player's own choice, saved in mod_extras.toml. kGame until they pick one.
Voice Choice();
void SetChoice(Voice voice);

// Game thread, every frame, menus and stages.
void OnMainLoopTick(uint8_t* base);
// Every step of every player in a stage (the game steps them on several threads).
void OnPlayer(PPCContext& ctx, uint8_t* base, uint32_t player, bool local, int slot);
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

}  // namespace harmony::voice_language
