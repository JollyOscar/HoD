// The game's own files, changed as they are read: see asset_patch.h.

#include "asset_patch.h"
#include "rafe_menu_core.h"
#include "rafe_text.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <string_view>
#include <vector>

#include <rex/logging.h>

#include "card_icon_art.h"
#include "crits.h"
#include "crits_core.h"
#include "dlc.h"
#include "icon_sheet_core.h"
#include "sorin_skills_core.h"
#include "sorin_sword_icons.h"
#include "sorin_text.h"
#include "yamato_look_core.h"

namespace harmony::asset_patch {
namespace {

std::mutex g_mutex;
std::atomic<bool> g_yamato_rows{false};

icon_sheet::Patcher& Icons() {  // every icon of the mod on that sheet
  static icon_sheet::Patcher patcher([] {
    std::vector<icon_sheet::Icon> icons{
        card_icons::SheetIcon(cards::Kind::kRegular),
        card_icons::SheetIcon(cards::Kind::kMiniBoss),
        card_icons::SheetIcon(cards::Kind::kBoss),
        yamato_look::SheetIcon(),
    };
    for (uint32_t n = 0; n < sorin_icons::kCount; ++n) icons.push_back(sorin_icons::SheetIcon(n));
    return icons;
  }());
  return patcher;
}

icon_sheet::Patcher& SubIcons() {  // the same for the subweapon sheet
  using namespace sorin_skills;
  static icon_sheet::Patcher patcher([] {
    std::vector<icon_sheet::Icon> icons{SheetIcon(kDash), SheetIcon(kAwaken), SheetIcon(kDistant), SheetIcon(kBlades), SheetIcon(kCounter), SheetIcon(kRising)};
    for (int card = 0; card < rafe::kCards; ++card) icons.push_back(rafe_menu::SheetIcon(card));
    return icons;
  }());
  return patcher;
}

// Lower case, forward slashes
std::string Normal(const std::string& path) {
  std::string out = path;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return c == '\\' ? '/' : static_cast<char>(std::tolower(c));
  });
  return out;
}

using yamato_look::Sprite;
File FileOf(Sprite s) { return static_cast<File>(static_cast<int>(File::kSomaOpd) + static_cast<int>(s) - 1); }
static_assert(static_cast<int>(File::kAlucardCol) - static_cast<int>(File::kSomaOpd) ==
              static_cast<int>(Sprite::kAlucardCol) - static_cast<int>(Sprite::kSomaOpd));

void OnIconSheet(icon_sheet::Patcher& icons, uint32_t file_size, uint64_t offset, uint8_t* buf, uint32_t size) {
  std::lock_guard lock(g_mutex);
  icons.OnRead(offset, buf, size);
  if (offset + size < file_size) return;
  size_t drawn = 0;
  for (const auto& icon : icons.icons()) drawn += icons.Drawn(icon.cell) ? 1u : 0u;
  if (drawn == icons.icons().size()) {
    REXLOG_INFO("[mod] icon sheet: {} icons drawn", drawn);
  } else {
    REXLOG_WARN("[mod] icon sheet: {} of {} icons drawn, the others show the item's normal icon", drawn,
                icons.icons().size());
  }
}

// The game reads these files in one piece. If it ever did not, the Yamato would look like the Muramasa.
bool RecolourSprite(File file, uint8_t* buf, uint32_t size) {
  const auto& f = yamato_look::kSprites;
  switch (file) {
    case File::kSomaOpd: return yamato_look::PointOpdAt(buf, size, f[1]);
    case File::kAlucardOpd: return yamato_look::PointOpdAt(buf, size, f[3]);
    case File::kSomaCol:
      if (size != yamato_look::kColSize) return false;
      yamato_look::RecolourSoma(buf);
      return true;
    case File::kAlucardCol:
      if (size != yamato_look::kColSize) return false;
      yamato_look::RecolourAlucard(buf);
      return true;
    default: return false;
  }
}

}  // namespace

File Identify(const std::string& guest_path) {
  const std::string path = Normal(guest_path);
  if (path.ends_with("/gimmick/icon/icon00_weapon.dds")) return File::kIconSheet;
  if (path.ends_with("/gimmick/icon/icon00_sub.dds")) return File::kSubIconSheet;
  if (path.ends_with("/opd/common/c_com00.col")) return File::kSharedPalette;
  if (path.ends_with("/opd/common/p_com00.opd")) return File::kCommonOpd;
  if (path.ends_with(".csr") && path.find("/opd/common/f_com05") != std::string::npos) return File::kDigitSheet;
  if (path.ends_with("/player/player_default.def")) return File::kCharacters;
  if (const auto* sprite = yamato_look::FindSprite(path)) return FileOf(sprite->kind);
  return File::kNone;
}

std::string Redirect(const std::string& guest_path) {
  const auto* sprite = yamato_look::FindSprite(Normal(guest_path));
  if (!sprite) return {};
  const size_t slash = sprite->asked.find('/') + 1;
  return guest_path.substr(0, guest_path.size() - (sprite->asked.size() - slash)) + std::string(sprite->real.substr(slash));
}

void OnRead(File file, uint64_t offset, uint8_t* buf, uint32_t size) {
  if (!buf || size == 0u || file == File::kNone) return;
  if (file == File::kIconSheet) return OnIconSheet(Icons(), icon_sheet::kFileSize, offset, buf, size);
  if (file == File::kSubIconSheet) return OnIconSheet(SubIcons(), sorin_skills::kSubSheetFile, offset, buf, size);
  if (file == File::kCharacters) {
    if (offset == 0u && !HasFumaDlc() && sorin::GiveSpareSword(buf, size)) {
      REXLOG_INFO("[sorin] no Fuma DLC: he starts with a sword of the base game");
    }
    if (offset == 0u && !HasFumaDlc() && rafe::GiveSpareWhip(buf, size)) {
      REXLOG_INFO("[rafe] no Fuma DLC: he starts with a whip of the base game");
    }
    return;
  }
  if (file == File::kSharedPalette) {
    const bool done = offset == 0u && yamato_look::AddWaveRows(buf, size);
    g_yamato_rows.store(done, std::memory_order_relaxed);
    if (!done) REXLOG_WARN("[mod] Yamato: no room in the shared palette, its wave keeps the game's colours");
    const bool crits = offset == 0u && crits::AddColours(buf, size);
    crits::SetColoursLoaded(crits);
    if (!crits) REXLOG_WARN("[mod] crits: no room in the shared palette, their numbers look like any other");
    return;
  }
  if (file == File::kCommonOpd || file == File::kDigitSheet) {
    const bool sheet = file == File::kDigitSheet;
    const bool mark = offset == 0u && (sheet ? crits::AddMarkGlyph(buf, size) : crits::PointFrameAtMark(buf, size));
    crits::SetMarkLoaded(sheet, mark);
    if (mark) REXLOG_INFO("[mod] crits: the \"!\" is in the {}", sheet ? "digits' sheet" : "common sprites");
    else REXLOG_WARN("[mod] crits: {} not as expected (offset {}, {} bytes), numbers without \"!\"", sheet ? "digits' sheet" : "common sprites", offset, size);
    return;
  }
  const bool done = offset == 0u && RecolourSprite(file, buf, size);
  if (done) {
    REXLOG_INFO("[mod] Yamato: sprite file {} made from the Muramasa's", static_cast<int>(file));
  } else {
    REXLOG_WARN("[mod] Yamato: sprite file {} is not as expected (offset {}, {} bytes), it looks like the Muramasa",
                static_cast<int>(file), offset, size);
  }
}

bool HasYamatoRows() { return g_yamato_rows.load(std::memory_order_relaxed); }

bool HasIcon(uint32_t cell) {
  std::lock_guard lock(g_mutex);
  return Icons().Drawn(cell);
}

}  // namespace harmony::asset_patch
