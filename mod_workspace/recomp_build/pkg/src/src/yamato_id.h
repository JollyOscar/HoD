// The Yamato's weapon id, for everything that is keyed on it. Must match YAMATO_ID in
// mod_workspace/patchers/gear.py (verify_mod.py checks it). It is save data: never change it once
// the weapon has shipped. The attack packets carry weapon ids as one byte, so 255 is the last usable id.

#pragma once

#include <cstdint>

namespace harmony {
inline constexpr uint32_t kYamatoWeaponId = 240u;
}  // namespace harmony
