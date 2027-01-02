// Offline test for src/rafe_movelist_core.h.  Build: g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src <this file>
#include "rafe_movelist_core.h"

#include <cstdio>
#include <set>

static int failures = 0;
#define CHECK(c) \
  do { \
    if (!(c)) std::printf("FAILED line %d: %s\n", __LINE__, #c), ++failures; \
  } while (0)

int main() {
  using namespace harmony::rafe;
  int ready = 0;
  for (const auto& row : kPairs) {
    for (const Pair& p : row) ready += p.ready ? 1 : 0;
  }
  std::set<std::string> names;
  for (const auto& m : movelist::Moves()) {
    CHECK(!m.input.empty() && !m.what.empty() && names.insert(m.name).second);
    CHECK(m.what.find(movelist::kNotYet) == std::string::npos);  // only what can be played
  }
  CHECK(static_cast<int>(names.size()) == ready + 3);
  for (int card = 0; card < kCards; ++card) {
    const auto from = movelist::SourcesOf(card, "Boss");
    CHECK(!from.empty() && (Usable(card) || from.size() == 1));
    CHECK((from[0] == "He starts with one.") == (Usable(card) && StartsWith(card)));
  }
  for (const std::string& s : movelist::Notes()) {
    for (const char c : s) CHECK(static_cast<unsigned char>(c) < 127u);
  }
  std::puts(failures ? "rafe_movelist_core: FAILED" : "rafe_movelist_core: ok");
  return failures != 0;
}
