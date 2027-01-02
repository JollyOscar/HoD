// harmonyrecomp - save data: where it is and a one-click backup (F6 > Settings > Saves).

#include "saves.h"

#include <chrono>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <rex/logging.h>

namespace harmony::saves {
namespace {

std::mutex g_mutex;
std::filesystem::path g_root;

// The offline profile's content: <profile XUID>/<title ID>/<saved game type>.
constexpr const char* kProfile = "B13EBABEBABEBABE";
constexpr const char* kTitle = "58410A7A";
constexpr const char* kSavedGames = "00000001";

}  // namespace

void SetUserDataRoot(const std::filesystem::path& root) {
  std::lock_guard lock(g_mutex);
  g_root = root;
}

std::filesystem::path SaveFolder() {
  std::lock_guard lock(g_mutex);
  return g_root / kProfile / kTitle / kSavedGames;
}

std::filesystem::path BackupFolder() {
  std::lock_guard lock(g_mutex);
  return g_root / "save-backups";
}

std::string BackupNow() {
  std::string message;
  Backup({}, &message);
  return message;
}

bool Backup(const std::vector<std::filesystem::path>& more, std::string* message) {
  const auto source = SaveFolder();
  std::error_code ec;
  if (!std::filesystem::is_directory(source, ec)) {
    *message = "no save data yet (" + source.string() + ")";
    return false;
  }
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H%M%S", &tm);
  const auto target = BackupFolder() / stamp;
  std::filesystem::create_directories(target, ec);
  if (ec) {
    *message = "could not create " + target.string() + ": " + ec.message();
    return false;
  }
  int files = 0;
  for (auto it = std::filesystem::recursive_directory_iterator(source, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    const auto rel = std::filesystem::relative(it->path(), source, ec);
    if (ec) break;
    if (it->is_directory(ec)) {
      std::filesystem::create_directories(target / rel, ec);
    } else if (it->is_regular_file(ec)) {
      std::filesystem::copy_file(it->path(), target / rel,
                                 std::filesystem::copy_options::overwrite_existing, ec);
      if (!ec) ++files;
    }
    if (ec) break;
  }
  for (const auto& path : more) {
    if (ec || !std::filesystem::exists(path, ec)) continue;
    std::filesystem::copy_file(path, target / path.filename(), std::filesystem::copy_options::overwrite_existing, ec);
    if (!ec) ++files;
  }
  if (ec) {
    REXLOG_WARN("[saves] backup to {} failed: {}", target.string(), ec.message());
    *message = "backup failed: " + ec.message();
    return false;
  }
  REXLOG_INFO("[saves] backed up {} file(s) to {}", files, target.string());
  *message = "backed up " + std::to_string(files) + " file(s) to save-backups/" + stamp;
  return files > 0;
}

int BackupCount() {
  std::error_code ec;
  int count = 0;
  for (auto it = std::filesystem::directory_iterator(BackupFolder(), ec);
       !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
    if (it->is_directory(ec)) ++count;
  }
  return count;
}

void OpenFolder(const std::filesystem::path& folder) {
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
#ifdef _WIN32
  // Launch Explorer out-of-process via CreateProcessW so we never initialize COM/DDE
  // or pump Win32 messages synchronously on the DX12/ImGui render thread.
  wchar_t win_dir[MAX_PATH] = {};
  std::wstring explorer_exe = L"explorer.exe";
  const UINT n = GetWindowsDirectoryW(win_dir, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    explorer_exe = std::wstring(win_dir, n) + L"\\explorer.exe";
  }
  std::wstring cmd = L"\"" + explorer_exe + L"\" \"" + folder.wstring() + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(explorer_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                     CREATE_DEFAULT_ERROR_MODE, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
#else
  // Double fork: the file manager is not our child, so nothing to reap.
  pid_t child = fork();
  if (child == 0) {
    if (fork() == 0) {
      execlp("xdg-open", "xdg-open", folder.c_str(), static_cast<char*>(nullptr));
      _exit(127);
    }
    _exit(0);
  }
  if (child > 0) waitpid(child, nullptr, 0);
#endif
}

}  // namespace harmony::saves
