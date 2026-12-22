// harmonyrecomp - DLC packages the player provides.
//
// Harmony of Despair finds downloadable characters and chapters with
// XamContentCreateEnumerator (marketplace content, type 2), mounts each package
// with XamContentCreateEx and loads character modules from it with
// XexLoadImage. The SDK serves that from its content folder
// (<user data>/content/0000000000000000/58410A7A/00000002/<package>/), so the
// packages from dlc/ are unpacked there once with the SDK's STFS reader, which
// also records the package license. The code modules in the packages are
// recompiled at build time (scripts/build.py, step_dlc).
//
// Only packages listed in dlc_packages.txt next to the exe are installed: the
// build writes the packages whose code it recompiled. Any other package (added
// after the build, or one the recompiler could not handle) would crash the
// game as soon as it loads that code, so it is skipped, and an earlier
// installed copy is removed again.

#include "dlc.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/user_module.h>
#include <rex/system/xam/content_manager.h>
#include <rex/system/xcontent.h>

namespace harmony {
namespace {

constexpr uint32_t kTitleId = 0x58410A7A;
constexpr uint32_t kMarketplaceContent = 0x00000002;
constexpr uint32_t kTitleUpdate = 0x000B0000;

struct PackageInfo {
  uint32_t title_id = 0;
  uint32_t content_type = 0;
};

uint32_t ReadBe32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

bool ReadPackageInfo(const std::filesystem::path& path, PackageInfo* info) {
  std::ifstream file(path, std::ios::binary);
  std::array<uint8_t, 0x400> header{};
  if (!file.read(reinterpret_cast<char*>(header.data()), header.size())) return false;
  const bool stfs = (header[0] == 'L' && header[1] == 'I' && header[2] == 'V' && header[3] == 'E') ||
                    (header[0] == 'P' && header[1] == 'I' && header[2] == 'R' && header[3] == 'S') ||
                    (header[0] == 'C' && header[1] == 'O' && header[2] == 'N' && header[3] == ' ');
  if (!stfs) return false;
  info->content_type = ReadBe32(&header[0x344]);
  info->title_id = ReadBe32(&header[0x360]);
  return true;
}

std::vector<std::filesystem::path> DlcFolders(const std::filesystem::path& game_data_root) {
  std::vector<std::filesystem::path> folders;
  auto add = [&](const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return;
    auto canonical = std::filesystem::weakly_canonical(dir, ec);
    for (const auto& known : folders) {
      if (known == canonical) return;
    }
    folders.push_back(canonical);
  };
  // dlc/ next to assets/ in the project, or next to the exe.
  if (!game_data_root.empty()) add(game_data_root.parent_path() / "dlc");
  add(rex::filesystem::GetExecutableFolder() / "dlc");
  return folders;
}

// Packages the build recompiled. Empty if the list is missing (a build from
// before the list existed): then nothing is installed.
// dlc_packages.txt: one "<package file> <id>" line per package (older builds
// wrote the file name only); returns file name -> id.
std::map<std::string, std::string> BuiltList(bool* found) {
  std::map<std::string, std::string> packages;
  std::ifstream file(rex::filesystem::GetExecutableFolder() / "dlc_packages.txt");
  *found = file.is_open();
  std::string line;
  while (std::getline(file, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty()) continue;
    // "<package file>\t<id>"; the file name may contain spaces (renamed
    // packages), older builds wrote the name alone.
    const auto tab = line.find('\t');
    std::string name = line.substr(0, tab);
    std::string id = tab == std::string::npos ? name : line.substr(tab + 1);
    packages[name] = id.empty() ? name : id;
  }
  return packages;
}

std::set<std::string> BuiltPackages(bool* found) {
  std::set<std::string> names;
  for (const auto& [name, id] : BuiltList(found)) names.insert(name);
  return names;
}

// Expansion mod: the mod's edited files for a DLC package that was not unpacked yet
// when the mod was installed or updated are staged by update_mod.ps1 in
// <user data>/hrmod/dlc_overlay/<package>/ (writing them into the package folder
// itself would make the folder look installed, so it would never be unpacked).
// Copy them over the package right after it is unpacked, before the game reads it,
// so the very first session already matches everyone else's data.
void ApplyStagedModFiles(const std::filesystem::path& user_root, const std::string& name) {
  if (user_root.empty()) return;
  std::error_code ec;
  const auto stage = user_root / "hrmod" / "dlc_overlay" / name;
  if (!std::filesystem::is_directory(stage, ec)) return;
  const auto dest = user_root / "0000000000000000" / "58410A7A" / "00000002" / name;
  int copied = 0;
  int failed = 0;
  for (auto it = std::filesystem::recursive_directory_iterator(stage, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    std::error_code fec;
    if (!it->is_regular_file(fec)) continue;
    const auto rel = std::filesystem::relative(it->path(), stage, fec);
    if (fec || rel.empty() || *rel.begin() == std::filesystem::path("..")) {
      ++failed;
      continue;
    }
    const auto out = dest / rel;
    std::filesystem::create_directories(out.parent_path(), fec);
    std::filesystem::copy_file(it->path(), out, std::filesystem::copy_options::overwrite_existing,
                               fec);
    if (fec) {
      ++failed;
    } else {
      ++copied;
    }
  }
  if (failed) {
    REXLOG_WARN("[dlc] applied {} staged mod file(s) to {}, {} failed", copied, name, failed);
  } else {
    REXLOG_INFO("[dlc] applied {} staged mod file(s) to {}", copied, name);
  }
}

rex::system::xam::XCONTENT_AGGREGATE_DATA ContentData(const std::string& name) {
  rex::system::xam::XCONTENT_AGGREGATE_DATA data;
  data.device_id = 1;  // hard drive
  data.content_type = rex::system::XContentType::kMarketplaceContent;
  data.title_id = kTitleId;
  data.xuid = 0;
  data.set_file_name(name);
  return data;
}

std::mutex g_installed_mutex;
std::set<std::string> g_installed;  // package numbers (file names with an older build's list)

}  // namespace

bool HasFumaDlc() {
  // Its number, or its file name: the lists of older builds have no numbers.
  std::lock_guard lock(g_installed_mutex);
  return g_installed.count("package16") != 0 ||
         g_installed.count("4409D8560E8F59DEDB448006A29C59A848CD5EE358") != 0;
}

void InstallDlcPackages(rex::Runtime* runtime) {
  auto* kernel_state = runtime ? runtime->kernel_state() : nullptr;
  auto* content = kernel_state ? kernel_state->content_manager() : nullptr;
  if (!content || !kernel_state->GetExecutableModule()) return;  // title ID needs the game

  bool have_list = false;
  const auto built = BuiltPackages(&have_list);
  if (!have_list) {
    REXLOG_WARN("[dlc] dlc_packages.txt missing next to the exe; no DLC is installed");
  }
  // Installed earlier (by an older build, or with DLC that is no longer part
  // of this build) but not recompiled now: remove, or the game finds it and
  // crashes loading its code. The packages themselves stay in the DLC folder.
  for (const auto& data : content->ListContent(1, 0, rex::system::XContentType::kMarketplaceContent,
                                               kTitleId)) {
    const auto name = data.file_name();
    if (built.count(name)) continue;
    if (content->DeleteContent(0, data) == 0) {
      REXLOG_WARN("[dlc] {} was not part of this build; removed its installed copy", name);
    } else {
      REXLOG_WARN("[dlc] {} is installed but not part of this build and could not be removed", name);
    }
  }

  std::set<std::string> seen_packages;
  for (const auto& folder : DlcFolders(runtime->game_data_root())) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
      if (!entry.is_regular_file(ec)) continue;
      const auto& path = entry.path();
      PackageInfo info;
      if (!ReadPackageInfo(path, &info)) continue;  // README or other files
      const auto name = path.filename().string();
      if (info.title_id == kTitleId && info.content_type == kTitleUpdate) {
        continue;  // applied over the game data at build time
      }
      if (info.title_id != kTitleId || info.content_type != kMarketplaceContent) {
        REXLOG_WARN("[dlc] {} is not a Harmony of Despair DLC package (title {:08X}, type {:08X})",
                    name, info.title_id, info.content_type);
        continue;
      }
      auto data = ContentData(name);
      seen_packages.insert(name);
      if (!built.count(name)) {
        REXLOG_WARN("[dlc] {} was not part of the build; run the build (or the setup) "
                    "again with it in the DLC folder", name);
        continue;
      }
      if (content->ContentExists(0, data)) {
        REXLOG_INFO("[dlc] {} is installed", name);
        continue;
      }
      auto result = content->InstallContent(path);
      if (result == 0) {
        REXLOG_INFO("[dlc] installed {}", name);
        ApplyStagedModFiles(runtime->user_data_root(), name);
      } else {
        REXLOG_WARN("[dlc] could not install {} (error {:08X})", name, result);
      }
    }
  }
  {
    bool found = false;
    std::lock_guard lock(g_installed_mutex);
    g_installed.clear();
    for (const auto& [name, id] : BuiltList(&found)) {
      if (content->ContentExists(0, ContentData(name))) g_installed.insert(id);
    }
  }
  // Built packages that are neither installed nor in a DLC folder: that DLC is missing in game.
  for (const auto& name : built) {
    if (seen_packages.count(name)) continue;
    if (content->ContentExists(0, ContentData(name))) continue;
    REXLOG_WARN("[dlc] {} is part of this build but not installed, and its package file is not in "
                "the dlc folder next to assets/ or the exe; that DLC is missing",
                name);
  }
}

std::vector<std::string> BuiltDlcPackages() {
  bool found = false;
  std::set<std::string> ids;
  for (const auto& [name, id] : BuiltList(&found)) ids.insert(id);
  return {ids.begin(), ids.end()};
}

std::string DlcIdOf(const std::string& entry) {
  if (entry.rfind("package", 0) == 0) return entry;
  bool found = false;
  const auto list = BuiltList(&found);
  auto it = list.find(entry);
  return it != list.end() ? it->second : entry;
}

std::string DlcName(const std::string& id) {
  // The game's package numbers (000info/packageNN.dat of each DLC).
  static const std::map<std::string, std::string> kNames = {
      {"package01", "Pyramid stage"},        {"package02", "Legion stage"},
      {"package04", "Origins stage"},        {"package07", "Getsu Fuma stage"},
      {"package11", "Julius"},               {"package12", "Maria"},
      {"package13", "Richter"},              {"package14", "Yoko"},
      {"package15", "Simon (8-bit)"},        {"package16", "Getsu Fuma (8-bit)"},
      {"package28", "BGM pack 1"},           {"package29", "Music pack 2"},
  };
  auto it = kNames.find(id);
  if (it != kNames.end()) return it->second;
  if (id.rfind("package", 0) == 0) return "DLC " + id.substr(7);  // e.g. Lord of Flies
  return id.size() > 12 ? id.substr(0, 8) + "..." : id;  // file name of an older build
}

}  // namespace harmony
