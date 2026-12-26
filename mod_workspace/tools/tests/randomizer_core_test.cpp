// Offline test: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/randomizer_core_test.cpp
// Run from the repo root (CI and test_plan.py do).
//
// The engine's copy of the Loot Randomizer shuffle (randomizer_core.h) against the Python
// reference (patchers/randomizer.py): both read tools/tests/data/rando_classes_sample.tsv and must
// give the fingerprints in tools/tests/data/rando_expected.tsv, which randomizer_test.py checks
// from the Python side. A mismatch means two PCs on the same seed get different loot.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "randomizer_core.h"

using namespace harmony::rando;
namespace fs = std::filesystem;

static int g_fail = 0;
static void Check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
  if (!ok) ++g_fail;
}

static fs::path DataDir() {
  const fs::path here = fs::path(__FILE__).parent_path() / "data";
  if (fs::exists(here / "rando_classes_sample.tsv")) return here;
  return fs::path("mod_workspace") / "tools" / "tests" / "data";
}

static bool Parse(const std::string& text, std::vector<Item>& items, std::string& error) {
  std::istringstream in(text);
  return ParseClassTable(in, "test", items, error);
}

int main() {
  // splitmix64 reference outputs (also in patchers/randomizer.py selftest).
  uint64_t st = 0;
  Check(SplitMix64(st) == 0xE220A8397B1DCDAFull, "splitmix64 first output for seed 0");
  Check(SplitMix64(st) == 0x6E789E6AA1B965F4ull, "splitmix64 second output");
  Check(KeyOf(3, 0x1234) == 0x00031234u && KeyOf(6, 0x10001) == 0x00060001u, "item key = type << 16 | id (16 bits)");

  const fs::path dir = DataDir();
  std::ifstream table_file(dir / "rando_classes_sample.tsv", std::ios::binary);
  std::ifstream expected_file(dir / "rando_expected.tsv", std::ios::binary);
  Check(table_file.good() && expected_file.good(), "fixture found in " + dir.string());
  if (!table_file || !expected_file) return 1;

  std::vector<Item> items;
  std::string error;
  Check(ParseClassTable(table_file, "rando_classes_sample.tsv", items, error) && error.empty(),
        "the sample class table loads");
  Check(items.size() > 100, "...with " + std::to_string(items.size()) + " items");
  bool sorted = true;
  for (size_t i = 1; i < items.size(); ++i) {
    sorted = sorted && KeyOf(items[i - 1].type, items[i - 1].id) < KeyOf(items[i].type, items[i].id);
  }
  Check(sorted, "items sorted by (type, id)");

  // Every (mode, seed) fingerprint the Python reference wrote.
  std::string line;
  int compared = 0, matched = 0;
  while (std::getline(expected_file, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::istringstream f(line);
    int mode = 0;
    unsigned long long seed = 0;
    std::string want;
    f >> mode >> seed >> want;
    const auto map = BuildMap(items, mode, static_cast<uint32_t>(seed), nullptr);
    const std::string got = Fingerprint(items, map);
    ++compared;
    if (got == want) {
      ++matched;
    } else {
      Check(false, "mode " + std::to_string(mode) + " seed " + std::to_string(seed) + ": engine " + got +
                       ", Python " + want);
    }
  }
  Check(compared >= 20 && matched == compared,
        "engine and Python reference agree on " + std::to_string(matched) + "/" + std::to_string(compared) +
            " fingerprints");

  // The shuffle itself: a permutation that never leaves a class.
  for (int mode : {1, 2}) {
    for (uint32_t seed : {1u, 42u, 0xFFFFFFFFu}) {
      int classes = 0;
      const auto map = BuildMap(items, mode, seed, &classes);
      std::set<uint32_t> keys, values;
      bool same_class = true;
      for (const auto& it : items) keys.insert(KeyOf(it.type, it.id));
      for (const auto& [k, v] : map) {
        values.insert(v);
        const Item* a = nullptr;
        const Item* b = nullptr;
        for (const auto& it : items) {
          if (KeyOf(it.type, it.id) == k) a = &it;
          if (KeyOf(it.type, it.id) == v) b = &it;
        }
        same_class = same_class && a && b && a->cls[mode] == b->cls[mode] && a->type == b->type;
      }
      std::set<int> ids;
      for (const auto& it : items) ids.insert(it.cls[mode]);
      Check(map.size() == items.size() && values == keys && same_class && classes == static_cast<int>(ids.size()),
            "mode " + std::to_string(mode) + " seed " + std::to_string(seed) + ": a permutation inside each class");
    }
  }
  int classes = -1;
  const auto off = BuildMap(items, 0, 77u, &classes);
  bool identity = classes == 0 && off.size() == items.size();
  for (const auto& [k, v] : off) identity = identity && k == v;
  Check(identity, "Off is the identity");
  Check(BuildMap(items, 3, 1u, nullptr) == off, "an unknown mode is Off too");

  // Reading the table: what the engine refuses (the randomizer then stays unavailable).
  std::vector<Item> keep = {Item{3, 1, {0, 0, 0}}};
  Check(!Parse("V\t2\t1\nI\t3\t1\t0\t0\t0x001\t1\n", keep, error) && error.find("format 2") != std::string::npos &&
            keep.size() == 1,
        "another format version is refused, the old table kept");
  Check(!Parse("V\t1\t2\nI\t3\t1\t0\t0\t0x001\t1\n", keep, error), "fewer items than declared is refused");
  Check(!Parse("V\t1\t0\n", keep, error), "an empty table is refused");
  Check(!Parse("V\t1\t1\nI\t3\tx\t0\t0\t0x001\t1\n", keep, error) && error == "bad line in test",
        "a bad number is refused");
  Check(!Parse("", keep, error), "an empty file is refused");
  std::vector<Item> got;
  Check(Parse("V\t1\t2\r\n\r\nI\t4\t9\t3\t1\t0x7ff\t2\r\nI\t3\t5\t2\t0\t0x001\t5\r\n", got, error) && got.size() == 2 &&
            got[0].type == 3 && got[0].id == 5 && got[0].cls[1] == 2 && got[1].cls[2] == 1 && error.empty(),
        "Windows line ends and blank lines are fine, items come out sorted");

  std::printf("\n%s\n", g_fail ? "FAILED" : "all randomizer core checks passed");
  return g_fail ? 1 : 0;
}
