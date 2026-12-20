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

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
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
#include "testbot.h"

namespace harmony::rando {
namespace {

constexpr int kFormatVersion = 1;
constexpr uint64_t kGolden = 0x9E3779B97F4A7C15ull;

struct Item {
  int type = 0;
  int id = 0;
  int cls[3] = {0, 0, 0};  // [1] balanced, [2] chaos
};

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

uint32_t KeyOf(int type, int id) {
  return (static_cast<uint32_t>(type) << 16) | (static_cast<uint32_t>(id) & 0xFFFFu);
}

uint64_t SplitMix64(uint64_t& state) {
  state += kGolden;
  uint64_t z = state;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

// patchers/randomizer.py build_map, bit for bit.
std::unordered_map<uint32_t, uint32_t> BuildMap(const std::vector<Item>& items, int mode,
                                                uint32_t seed, int* classes_out) {
  std::unordered_map<uint32_t, uint32_t> out;
  out.reserve(items.size());
  if (mode != 1 && mode != 2) {
    for (const auto& it : items) out[KeyOf(it.type, it.id)] = KeyOf(it.type, it.id);
    if (classes_out) *classes_out = 0;
    return out;
  }
  std::map<int, std::vector<uint32_t>> members;  // ascending class id; items already sorted
  for (const auto& it : items) members[it.cls[mode]].push_back(KeyOf(it.type, it.id));
  for (const auto& [class_id, src] : members) {
    std::vector<uint32_t> dst = src;
    uint64_t state = static_cast<uint64_t>(seed) ^ (static_cast<uint64_t>(mode) << 32) ^
                     (static_cast<uint64_t>(class_id) * kGolden);
    for (size_t i = dst.size() - 1; i > 0; --i) {
      const uint64_t r = SplitMix64(state);
      const size_t j = static_cast<size_t>(r % static_cast<uint64_t>(i + 1));
      std::swap(dst[i], dst[j]);
    }
    for (size_t k = 0; k < src.size(); ++k) out[src[k]] = dst[k];
  }
  if (classes_out) *classes_out = static_cast<int>(members.size());
  return out;
}

// patchers/randomizer.py fingerprint: FNV-1a 64 over (type u8, id u16 BE, new type u8,
// new id u16 BE) in (type, id) order.
std::string Fingerprint(const std::vector<Item>& items,
                        const std::unordered_map<uint32_t, uint32_t>& map) {
  uint64_t h = 0xCBF29CE484222325ull;
  auto feed = [&](uint8_t b) {
    h ^= b;
    h *= 0x100000001B3ull;
  };
  for (const auto& it : items) {
    const uint32_t k = KeyOf(it.type, it.id);
    auto f = map.find(k);
    const uint32_t v = f == map.end() ? k : f->second;
    const uint8_t bytes[6] = {static_cast<uint8_t>(k >> 16), static_cast<uint8_t>(k >> 8),
                              static_cast<uint8_t>(k), static_cast<uint8_t>(v >> 16),
                              static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
    for (uint8_t b : bytes) feed(b);
  }
  char buf[17];
  std::snprintf(buf, sizeof(buf), "%016llX", static_cast<unsigned long long>(h));
  return buf;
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
  std::vector<Item> items;
  int version = 0;
  size_t declared = 0;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    std::vector<std::string> f;
    size_t start = 0;
    while (true) {
      const size_t tab = line.find('\t', start);
      f.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
      if (tab == std::string::npos) break;
      start = tab + 1;
    }
    try {
      if (f[0] == "V" && f.size() >= 3) {
        version = std::stoi(f[1]);
        declared = static_cast<size_t>(std::stoul(f[2]));
      } else if (f[0] == "I" && f.size() >= 5) {
        Item it;
        it.type = std::stoi(f[1]);
        it.id = std::stoi(f[2]);
        it.cls[1] = std::stoi(f[3]);
        it.cls[2] = std::stoi(f[4]);
        items.push_back(it);
      }
    } catch (...) {
      s.load_error = "bad line in " + path.filename().string();
      return false;
    }
  }
  if (version != kFormatVersion || items.size() != declared || items.empty()) {
    s.load_error = "rando_classes.tsv format " + std::to_string(version) + " (" +
                   std::to_string(items.size()) + "/" + std::to_string(declared) + " items)";
    return false;
  }
  std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
    return a.type != b.type ? a.type < b.type : a.id < b.id;
  });
  s.items = std::move(items);
  s.loaded = true;
  s.load_error.clear();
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

void DrawMenuSection() {
  if (!ImGui::CollapsingHeader("Loot Randomizer (Host)")) return;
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
  static const char* kModes[] = {"Off (Vanilla loot)", "Balanced (same rarity)",
                                 "Chaos (any rarity)"};
  auto new_seed = [] {
    std::mt19937 rng{std::random_device{}()};
    return std::uniform_int_distribution<uint32_t>(1u, 999999u)(rng);
  };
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
