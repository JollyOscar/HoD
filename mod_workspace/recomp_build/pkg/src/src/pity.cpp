// Rare-drop pity protection: see pity.h and pity_core.h.

#include "pity.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <toml++/toml.hpp>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "mod_extras.h"
#include "mod_tiers.h"
#include "notice.h"
#include "pity_core.h"
#include "practice.h"
#include "safe_file.h"
#include "testbot.h"

namespace harmony::pity {
namespace {

constexpr int kChars = 14;  // index 0 = unknown character, 1..13 (12 and 13 = the mod's own; an older file is shorter: they start at 0)

struct State {
  std::mutex mutex;
  std::filesystem::path path;
  std::array<int, kChars> dry{};
  int conversions = 0;
  std::mt19937_64 rng{std::random_device{}()};
};

State& St() {
  static State s;
  return s;
}

int CharIndex() { return std::clamp(harmony::extras::ActiveCharId(), 0, kChars - 1); }

void SaveLocked(const State& s) {
  if (s.path.empty()) return;
  std::ostringstream out;
  out << "# Rare-drop pity protection: chest rolls in a row without a 5-star item, per character\n";
  out << "dry = [";
  for (int i = 0; i < kChars; ++i) out << (i ? ", " : "") << s.dry[i];
  out << "]\n";
  out << "conversions = " << s.conversions << "\n";
  harmony::safe_file::Write(s.path, out.str());
}

uint32_t Rd32(rex::memory::Memory* mem, uint32_t addr) {
  const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

}  // namespace

void Init(const std::filesystem::path& user_data_root) {
  auto& s = St();
  std::lock_guard lock(s.mutex);
  s.path = user_data_root / "mod_pity.toml";
  try {
    const auto tbl = toml::parse_file(s.path.string());
    if (const auto* arr = tbl["dry"].as_array()) {
      for (size_t i = 0; i < arr->size() && i < static_cast<size_t>(kChars); ++i) {
        s.dry[i] = std::clamp<int>(static_cast<int>((*arr)[i].value_or(int64_t{0})), 0, 100000);
      }
      // Up to v3.2.4 Sorin (12) counted on character 11's streak: both go on from it.
      if (arr->size() == 12) s.dry[12] = s.dry[11];
    }
    s.conversions = static_cast<int>(tbl["conversions"].value_or(int64_t{0}));
  } catch (...) {
    // No file yet (or unreadable): start every streak at 0.
  }
}

uint32_t OnChestRoll(rex::memory::Memory* mem, uint32_t chest, uint32_t rolled_gid) {
  if (!mem || !chest || !rolled_gid || harmony::practice::Active()) return rolled_gid;
  const int mode = harmony::mod_tiers::EffectivePityMode();

  // The runtime list: `listed` entries from the stage file (+260 count), then the pool the game
  // added for the opener's character, all in the array at +268..+272 ({gid, weight} each).
  const uint32_t listed = std::min<uint32_t>(Rd32(mem, chest + 260u), 256u);
  const uint32_t b = Rd32(mem, chest + 268u), e = Rd32(mem, chest + 272u);
  if (!b || e <= b) return rolled_gid;
  const uint32_t n = std::min<uint32_t>((e - b) / 4u, 512u);
  std::vector<uint32_t> gids, weights;
  gids.reserve(n);
  weights.reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t entry = Rd32(mem, b + i * 4u);
    gids.push_back(entry ? Rd32(mem, entry) : 0u);
    weights.push_back(entry && i < listed ? Rd32(mem, entry + 4u) : 0u);
  }
  // A listed entry with no gid or weight never wins (the game skips it).
  for (uint32_t i = 0; i < std::min(listed, n); ++i) {
    if (!gids[i]) weights[i] = 0;
  }
  const auto shares = RollShares(weights, std::min<size_t>(listed, n));
  std::vector<Entry> entries;
  entries.reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    if (!gids[i]) continue;
    entries.push_back(Entry{gids[i], shares[i], harmony::extras::ItemCategory(gids[i]),
                            harmony::extras::ItemStars(gids[i]),
                            harmony::extras::OwnedCount(gids[i])});
  }

  auto& s = St();
  Outcome o;
  int cidx = 0;
  {
    std::lock_guard lock(s.mutex);
    cidx = CharIndex();
    std::uniform_real_distribution<double> u(0.0, 1.0);
    const double u1 = u(s.rng), u2 = u(s.rng);
    o = Decide(entries, rolled_gid, s.dry[cidx], ParamsForMode(mode), u1, u2);
    if (!o.eligible) return rolled_gid;
    // Off still keeps the streak, so turning pity on later counts the rolls already made.
    s.dry[cidx] = o.dry_after;
    if (o.converted) ++s.conversions;
    SaveLocked(s);
  }

  int rare_n = 0;
  for (const auto& en : entries) rare_n += IsRareCandidate(en) ? 1 : 0;
  REXLOG_INFO("[pity] roll {} ({}): {} rare candidate(s), dry {} -> {}, mode {}, chance {:.3f}{}",
              rolled_gid, harmony::extras::ItemName(rolled_gid), rare_n, o.dry_before, o.dry_after,
              mode, o.chance,
              o.converted ? " -> converted to " + std::to_string(o.gid) + " (" +
                                harmony::extras::ItemName(o.gid) + ")"
                          : std::string(o.rolled_rare ? " (rare)" : ""));
  if (o.converted) {
    harmony::notice::Post("Pity protection: " + harmony::extras::ItemName(o.gid) + " after " +
                              std::to_string(o.dry_before) + " chests without a 5-star item",
                          6.0);
  }
  return o.gid;
}

int CurrentDryStreak() {
  auto& s = St();
  std::lock_guard lock(s.mutex);
  return s.dry[CharIndex()];
}

int CurrentCap() { return ParamsForMode(harmony::mod_tiers::EffectivePityMode()).hard_cap; }

int TotalConversions() {
  auto& s = St();
  std::lock_guard lock(s.mutex);
  return s.conversions;
}

void TestSetDryStreak(int dry) {
  auto& s = St();
  std::lock_guard lock(s.mutex);
  s.dry[CharIndex()] = std::max(0, dry);
  REXLOG_INFO("[pity] test: dry streak of character {} set to {}", CharIndex(), s.dry[CharIndex()]);
}

}  // namespace harmony::pity
