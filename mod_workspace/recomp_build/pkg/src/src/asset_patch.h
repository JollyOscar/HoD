#pragma once

#include <cstdint>
#include <string>

// Changes the mod makes to the game's own picture files while the game reads them: nothing is written to
// disk, and none of the game's art is needed by the build or shipped. Display only, local only.
//   data/gimmick/icon/icon00_weapon.dds   the enemy card icons, in empty cells (icon_sheet_core.h)
namespace harmony::asset_patch {

enum class File : int { kNone = 0, kIconSheet };

// Which of those files a guest path is (mod_tiers.cpp asks when a file is opened).
File Identify(const std::string& guest_path);

// The game read `size` bytes at `offset` of such a file into `buf`.
void OnRead(File file, uint64_t offset, uint8_t* buf, uint32_t size);

// The mod's icon is in this cell of the sheet the game holds. False: show the item's normal icon.
bool HasIcon(uint32_t cell);

}  // namespace harmony::asset_patch
