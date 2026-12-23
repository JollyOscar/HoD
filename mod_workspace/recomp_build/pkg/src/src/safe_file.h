#pragma once

// Writing the mod's small settings files so that a crash or a closed game in the middle of a save
// never leaves half a file: the text goes to a temp file, which then takes the place of the old one.
// No game or SDK code in here: offline test tools/tests/safe_file_test.cpp.

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace harmony::safe_file {

// True = `path` holds `text`. If the finished temp file can't take its place (a virus scanner or
// backup tool holds the old one open), it is copied over it instead.
inline bool Write(const std::filesystem::path& path, const std::string& text) {
  std::error_code ec;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
  auto tmp = path;
  tmp += ".tmp";
  bool ok = false;
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << text;
    out.flush();
    ok = out.good();
  }
  if (ok) {
    std::filesystem::rename(tmp, path, ec);
    if (!ec) return true;
    ok = std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec) && !ec;
  }
  std::filesystem::remove(tmp, ec);
  return ok;
}

// A file that can't be read is about to be replaced at the next save: keep it as <name>.bad.
inline void KeepUnreadable(const std::filesystem::path& path) {
  auto bad = path;
  bad += ".bad";
  std::error_code ec;
  std::filesystem::copy_file(path, bad, std::filesystem::copy_options::overwrite_existing, ec);
}

}  // namespace harmony::safe_file
