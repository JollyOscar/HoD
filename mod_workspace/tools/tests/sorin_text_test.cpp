// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_text_test.cpp
#include "sorin_text.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace harmony::sorin;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void Put(std::vector<uint8_t>& v, size_t at, uint32_t x) {
  for (int i = 0; i < 4; ++i) v[at + i] = static_cast<uint8_t>(x >> (24 - 8 * i));
}

int main() {
  CHECK(std::string(TextOf(16, 6, 1)) == "Sorin Valcrest" && std::string(TextOf(16, 8, 1)) == "Sorin" && TextOf(16, 7, 1) == kBio);
  CHECK(!TextOf(16, 6, 0) && !TextOf(16, 5, 1) && !TextOf(16, 9, 1) && !TextOf(7, 6, 1) && !TextOf(0, 6, 1));

  for (uint32_t cat : {6u, 7u, 8u}) {  // split the way the game does it
    const uint32_t id = 16u << 26 | cat << 16 | 1u;
    CHECK(TextOfParts(id >> 22, id >> 16 & 63u, id & 0xFFFFu) == TextOf(16, cat, 1));
  }
  CHECK(!TextOfParts(16, 6, 1) && !TextOfParts(16 * 16 + 1, 6, 1));

  std::vector<uint8_t> def(4 + 140 + 8 + 140);  // record 1 with two mastery entries, then his
  Put(def, 0, 2);
  Put(def, 4, 1);
  Put(def, 4 + 44, kStartSwordGid);  // not his: stays
  def[4 + 137] = 2;
  Put(def, 152, 12);
  Put(def, 152 + 44, kStartSwordGid);
  const auto before = def;
  for (uint32_t cut : {0u, 3u, 4u, 100u, 151u, 200u, 291u}) {
    auto d = before;
    CHECK(!GiveSpareSword(d.data(), cut) && d == before);
  }
  CHECK(GiveSpareSword(def.data(), static_cast<uint32_t>(def.size())));
  auto want = before;
  Put(want, 152 + 44, 63);
  CHECK(def == want);
  CHECK(!GiveSpareSword(def.data(), static_cast<uint32_t>(def.size())));  // nothing left to replace
  std::printf(failures ? "%d FAILED\n" : "sorin_text_test: all passed\n", failures);
  return failures != 0;
}
