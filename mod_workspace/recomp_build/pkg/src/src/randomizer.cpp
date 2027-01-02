// Loot Randomizer (v3.1).
//
// Every item the game hands out goes through one seeded permutation:
//   * chests:  sub_823AA6D8 (RollChestDrop) returns the rolled global item id; the existing hook
//              in mod_tiers.cpp passes it through RemapGid. Bonus (dupe) rolls go through the same
//              function, so they are remapped too.
//   * enemies: sub_82242F18 rolls an enemy's item drop (drop 2, then drop 1, each only if the
//              killer's character can use it) and stores the global item id at enemy+62360.
//   * souls:   sub_82243248 rolls Soma's soul drop and builds the soul pickup right there with
//              sub_82239560(..., r6 = global item id); only that call site exists.
// An item is only swapped with an item of its class (same category and character mask, plus the
// same rarity band in Balanced), so the opener can always use what they get, and every item that
// can drop still can. Gold, consumables (Water of Life...), and the mod's +1/+2 gear are never in
// the table and pass through unchanged.
//
// The shuffle is the specification in mod_workspace/patchers/randomizer.py (build_map): per class
// in ascending id, members sorted by (type, id), a splitmix64 stream seeded with
// seed ^ (mode << 32) ^ (class_id * golden), Fisher-Yates from the last index down. The log line
// "[rando] self-test" prints the fingerprint of Balanced seed 1, which the data build writes to
// its report (rando.fingerprint_seed1_balanced), so a smoke test can check the two agree.

#include "generated/default/harmonyrecomp_init.h"

#include <cstdio>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <imgui.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "mod_extras.h"
#include "mod_tiers.h"
#include "randomizer.h"
#include "randomizer_core.h"
#include "testbot.h"

namespace harmony::rando {
namespace {

struct State {
  std::mutex mutex;
  bool loaded = false;
  std::string load_error;
  std::vector<Item> items;  // sorted by (type, id)
  // Cached map of the last (mode, seed): key = type << 16 | id.
  int map_mode = -1;
  uint32_t map_seed = 0;
  std::unordered_map<uint32_t, uint32_t> map;
  std::string map_fp;
  int map_classes = 0;
  int map_moved = 0;
  // Self-test result of Init, logged by LogStatus (Init runs before the log file is open).
  std::string self_fp;
  int self_classes = 0;
};

State& S() {
  static State s;
  return s;
}

const char* ModeName(int mode) {
  switch (mode) {
    case 1: return "Balanced";
    case 2: return "Chaos";
    default: return "Off";
  }
}

// Caller holds the mutex.
void LogMapLocked(const State& s) {
  REXLOG_INFO("[rando] {} seed {}: {} items in {} classes, {} moved, fingerprint {}",
              ModeName(s.map_mode), s.map_seed, s.items.size(), s.map_classes, s.map_moved,
              s.map_fp);
}

// Rebuilds the cached map when the effective mode / seed changed. Caller holds the mutex.
void EnsureMapLocked(State& s, int mode, uint32_t seed) {
  if (s.map_mode == mode && (mode == 0 || s.map_seed == seed)) return;
  s.map_mode = mode;
  s.map_seed = seed;
  s.map.clear();
  s.map_fp.clear();
  s.map_classes = 0;
  s.map_moved = 0;
  if (mode == 0 || !s.loaded) return;
  s.map = BuildMap(s.items, mode, seed, &s.map_classes);
  s.map_fp = Fingerprint(s.items, s.map);
  for (const auto& [k, v] : s.map) s.map_moved += (k != v) ? 1 : 0;
  LogMapLocked(s);
}

bool LoadTable(State& s, const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  if (!ParseClassTable(in, path.filename().string(), s.items, s.load_error)) return false;
  s.loaded = true;
  return true;
}

}  // namespace

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  std::vector<std::filesystem::path> candidates;
  if (!game_data_root.empty()) candidates.push_back(game_data_root / "data" / "hrmod" / "rando_classes.tsv");
  if (!user_data_root.empty()) {
    candidates.push_back(user_data_root.parent_path() / "game" / "assets" / "data" / "hrmod" /
                         "rando_classes.tsv");
  }
  int mode = 0;
  uint32_t seed = 0;
  harmony::mod_tiers::EffectiveRando(&mode, &seed);  // mod_tiers' lock first, as in RemapGid
  std::lock_guard lock(S().mutex);
  std::error_code ec;
  for (const auto& p : candidates) {
    if (std::filesystem::exists(p, ec) && LoadTable(S(), p)) break;
  }
  if (!S().loaded) {
    if (S().load_error.empty()) S().load_error = "hrmod/rando_classes.tsv not found";
    return;
  }
  const auto self = BuildMap(S().items, 1, 1u, &S().self_classes);
  S().self_fp = Fingerprint(S().items, self);
  EnsureMapLocked(S(), mode, seed);
}

void LogStatus() {
  std::lock_guard lock(S().mutex);
  if (!S().loaded) {
    REXLOG_WARN("[rando] Loot Randomizer unavailable: {}", S().load_error);
    return;
  }
  REXLOG_INFO("[rando] self-test Balanced seed 1: {} items in {} classes, fingerprint {}",
              S().items.size(), S().self_classes, S().self_fp);
  if (S().map_mode > 0) LogMapLocked(S());
}

uint32_t RemapGid(uint32_t gid, const char* source) {
  if (gid == 0u) return gid;
  int mode = 0;
  uint32_t seed = 0;
  harmony::mod_tiers::EffectiveRando(&mode, &seed);
  if (mode == 0) return gid;
  const auto [type, id] = harmony::extras::ItemFromGlobalId(gid);
  uint32_t out_key = 0;
  {
    std::lock_guard lock(S().mutex);
    if (!S().loaded) return gid;
    EnsureMapLocked(S(), mode, seed);
    auto f = S().map.find(KeyOf(type, id));
    if (f == S().map.end()) return gid;
    out_key = f->second;
  }
  const uint32_t out = harmony::extras::ItemGlobalId(static_cast<int>(out_key >> 16),
                                                     static_cast<int>(out_key & 0xFFFFu));
  if (out == 0u) return gid;
  if (out != gid) {
    REXLOG_INFO("[rando] {} {} -> {}", source, harmony::extras::TestDescribeItem(gid),
                harmony::extras::TestDescribeItem(out));
  }
  return out;
}

std::string EffectiveMapCode() {
  int mode = 0;
  uint32_t seed = 0;
  harmony::mod_tiers::EffectiveRando(&mode, &seed);
  std::lock_guard lock(S().mutex);
  EnsureMapLocked(S(), mode, seed);
  return S().map_fp.size() >= 8 ? S().map_fp.substr(0, 8) : std::string{};
}

void DrawMenuSection(bool is_guest) {
  if (!ImGui::CollapsingHeader("Loot Randomizer")) return;
  ImGui::Indent(6.0f);
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
  bool loaded = false;
  std::string error;
  size_t n_items = 0;
  {
    std::lock_guard lock(S().mutex);
    loaded = S().loaded;
    error = S().load_error;
    n_items = S().items.size();
  }
  if (!loaded) {
    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Unavailable: %s", error.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Unindent(6.0f);
    return;
  }
  ImGui::TextDisabled(
      "Shuffles every weapon, armour, subweapon, soul, spell, glyph, dark magic, spirit, beast "
      "and martial art the game hands out, from chests and enemies. Each item is swapped with "
      "one the same characters can use, so nothing is wasted and everything stays obtainable. "
      "Gold, potions, Water of Life and the +1/+2 tier gear stay as they are. "
      "Same seed = same game: co-op guests use yours, racers type the same seed.");
  int mode = harmony::mod_tiers::RandoMode();
  uint32_t seed = harmony::mod_tiers::RandoSeed();
  if (is_guest) harmony::mod_tiers::EffectiveRando(&mode, &seed);
  static const char* kModes[] = {"Off (Vanilla loot)", "Balanced (same rarity)",
                                 "Chaos (any rarity)"};
  auto new_seed = [] {
    std::mt19937 rng{std::random_device{}()};
    return std::uniform_int_distribution<uint32_t>(1u, 999999u)(rng);
  };
  ImGui::BeginDisabled(is_guest);
  if (ImGui::Combo("Randomizer", &mode, kModes, IM_ARRAYSIZE(kModes))) {
    if (mode != 0 && seed == 0u) seed = new_seed();
    harmony::mod_tiers::SetRando(mode, seed);
  }
  if (mode != 0) {
    uint32_t edit = seed;
    if (ImGui::InputScalar("Seed", ImGuiDataType_U32, &edit, nullptr, nullptr, "%u",
                           ImGuiInputTextFlags_EnterReturnsTrue)) {
      harmony::mod_tiers::SetRando(mode, edit);
    }
    ImGui::SameLine();
    if (ImGui::Button("New Seed")) harmony::mod_tiers::SetRando(mode, new_seed());
    const std::string code = EffectiveMapCode();
    ImGui::Text("Map code %s  (%zu items)", code.c_str(), n_items);
    ImGui::TextDisabled(
        "Same map code on two PCs = the same shuffle. The Loot viewer still lists the "
        "unshuffled tables.");
  }
  ImGui::EndDisabled();
  ImGui::PopTextWrapPos();
  ImGui::Unindent(6.0f);
  ImGui::Spacing();
}

}  // namespace harmony::rando

// ---- Guest PPC hooks ---------------------------------------------------------------------
extern "C" REX_FUNC(__imp__sub_82242F18);
extern "C" REX_FUNC(__imp__sub_82239560);

namespace {
constexpr uint32_t kEnemyDropGidOff = 62360u;  // sub_82242F18: stwx gid, enemy, 62360
}

// sub_82242F18(enemy) -> RollEnemyItemDrop: stores the dropped global item id at enemy+62360.
// Only a value this call wrote is remapped (an enemy object never holds one from before).
REX_HOOK_RAW(sub_82242F18) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t enemy = ctx.r3.u32;
  uint8_t* slot = (mem && enemy) ? mem->TranslateVirtual<uint8_t*>(enemy + kEnemyDropGidOff) : nullptr;
  const uint32_t before = slot ? rex::memory::load_and_swap<uint32_t>(slot) : 0u;
  __imp__sub_82242F18(ctx, base);
  if (!slot) return;
  const uint32_t gid = rex::memory::load_and_swap<uint32_t>(slot);
  if (gid == 0u || gid == before) return;
  const uint32_t out = harmony::rando::RemapGid(gid, "enemy drop");
  if (out != gid) rex::memory::store_and_swap<uint32_t>(slot, out);
}

// sub_82239560(..., r6 = global item id, ...) -> CreateSoulPickup, called only from
// sub_82243248 (Soma's soul drop roll).
REX_HOOK_RAW(sub_82239560) {
  ctx.r6.u64 = harmony::rando::RemapGid(ctx.r6.u32, "soul drop");
  __imp__sub_82239560(ctx, base);
}
