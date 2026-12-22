// The game's picture files, changed as they are read: see asset_patch.h.

#include "asset_patch.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <string_view>

#include <rex/logging.h>

#include "card_icon_art.h"
#include "icon_sheet_core.h"

namespace harmony::asset_patch {
namespace {

std::mutex g_mutex;

icon_sheet::Patcher& Icons() {  // every icon of the mod on that sheet
  static icon_sheet::Patcher patcher({
      card_icons::SheetIcon(cards::Kind::kRegular),
      card_icons::SheetIcon(cards::Kind::kMiniBoss),
      card_icons::SheetIcon(cards::Kind::kBoss),
  });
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

}  // namespace

File Identify(const std::string& guest_path) {
  const std::string path = Normal(guest_path);
  if (path.ends_with("/gimmick/icon/icon00_weapon.dds")) return File::kIconSheet;
  return File::kNone;
}

void OnRead(File file, uint64_t offset, uint8_t* buf, uint32_t size) {
  if (!buf || size == 0u || file != File::kIconSheet) return;
  std::lock_guard lock(g_mutex);
  auto& icons = Icons();
  icons.OnRead(offset, buf, size);
  if (offset + size < icon_sheet::kFileSize) return;
  size_t drawn = 0;
  for (const auto& icon : icons.icons()) drawn += icons.Drawn(icon.cell) ? 1u : 0u;
  if (drawn == icons.icons().size()) {
    REXLOG_INFO("[mod] icon sheet: {} icons drawn", drawn);
  } else {
    REXLOG_WARN("[mod] icon sheet: {} of {} icons drawn, the others show the item's normal icon", drawn,
                icons.icons().size());
  }
}

bool HasIcon(uint32_t cell) {
  std::lock_guard lock(g_mutex);
  return Icons().Drawn(cell);
}

}  // namespace harmony::asset_patch
