#pragma once

#include <cstdint>
#include <string>

// Changes the mod makes to the game's own files while the game reads them: nothing is written to
// disk, and none of the game's art is needed by the build or shipped. Display only, local only.
//   data/gimmick/icon/icon00_weapon.dds   the icons of the enemy cards and the Yamato, in empty cells (icon_sheet_core.h)
//   data/gimmick/icon/icon00_sub.dds      the icons of Sorin's skills, in empty cells (sorin_skills_core.h)
//   data/opd/common/c_com00.col           the Yamato's wave and blades, in blank rows (yamato_look_core.h); a crit's number (crits_core.h)
//   data/opd/common/p_com00.opd, f_com05*.csr   the "!" of a crit's number, in a blank place (crits_core.h)
//   data/player/player_default.def        Sorin's starting sword, without the Fuma DLC only (sorin_text.h)
//   data/opd/weapon/...                   the Yamato's sprites: the Muramasa's files, recoloured (yamato_look_core.h)
namespace harmony::asset_patch {

enum class File : int { kNone = 0, kIconSheet, kSharedPalette, kSomaOpd, kSomaCol, kAlucardOpd, kAlucardCol, kCharacters, kSubIconSheet, kCommonOpd, kDigitSheet };

// Which of those files a guest path is (mod_tiers.cpp asks when a file is opened).
File Identify(const std::string& guest_path);

// A file that does not exist and stands for one of the game's own: the path to open instead, else "".
// What is read from it still counts as the file that was asked for.
std::string Redirect(const std::string& guest_path);

// The game read `size` bytes at `offset` of such a file into `buf`.
void OnRead(File file, uint64_t offset, uint8_t* buf, uint32_t size);

// The mod's icon is in this cell of the sheet the game holds. False: show the item's normal icon.
bool HasIcon(uint32_t cell);

// The Yamato's rows are in the shared palette the game holds. False: leave the game's own colours.
bool HasYamatoRows();

}  // namespace harmony::asset_patch
