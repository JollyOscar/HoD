// Offline test of src/safe_file.h:
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/safe_file_test.cpp -o safe_file_test && ./safe_file_test
#include "safe_file.h"

#include <cstdio>
#include <sstream>

namespace fs = std::filesystem;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failed;
}

static std::string Read(const fs::path& p) {
  std::ifstream in(p);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

int main() {
  const fs::path dir = fs::temp_directory_path() / "hod_safe_file_test";
  fs::remove_all(dir);
  const fs::path file = dir / "sub" / "settings.toml";
  const fs::path tmp = dir / "sub" / "settings.toml.tmp";

  Check(harmony::safe_file::Write(file, "a = 1\n") && Read(file) == "a = 1\n", "a new file, its folder made");
  Check(harmony::safe_file::Write(file, "b = 2\n") && Read(file) == "b = 2\n", "an old file is replaced");
  Check(!fs::exists(tmp), "no temp file stays");

  fs::create_directories(tmp);  // the temp file can't be opened
  Check(!harmony::safe_file::Write(file, "c = 3\n") && Read(file) == "b = 2\n", "a failed save keeps the old file");
  fs::remove_all(tmp);

  harmony::safe_file::KeepUnreadable(file);
  Check(Read(dir / "sub" / "settings.toml.bad") == "b = 2\n" && Read(file) == "b = 2\n", "a copy of an unreadable file");
  harmony::safe_file::KeepUnreadable(dir / "none.toml");
  Check(!fs::exists(dir / "none.toml.bad"), "nothing to copy, nothing happens");

  fs::remove_all(dir);
  return g_failed ? 1 : 0;
}
