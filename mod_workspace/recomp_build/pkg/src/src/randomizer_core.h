// Loot Randomizer core: the class table reader and the seeded shuffle, without the engine.
// randomizer.cpp uses these; tools/tests/randomizer_core_test.cpp checks them offline against
// the Python reference (mod_workspace/patchers/randomizer.py build_map / fingerprint) through a
// shared fixture, so the two copies of the shuffle cannot drift apart unnoticed.
//
// The shuffle: per class in ascending id, members sorted by (type, id), one splitmix64 stream
// seeded with seed ^ (mode << 32) ^ (class_id * golden), Fisher-Yates from the last index down
// (j = next % (i + 1)); member k maps to the shuffled list's entry k. Mode 1 = Balanced,
// 2 = Chaos, anything else = identity.

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <istream>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace harmony::rando {

inline constexpr int kFormatVersion = 1;
inline constexpr uint64_t kGolden = 0x9E3779B97F4A7C15ull;

struct Item {
  int type = 0;
  int id = 0;
  int cls[3] = {0, 0, 0};  // [1] balanced, [2] chaos
};

inline uint32_t KeyOf(int type, int id) {
  return (static_cast<uint32_t>(type) << 16) | (static_cast<uint32_t>(id) & 0xFFFFu);
}

inline uint64_t SplitMix64(uint64_t& state) {
  state += kGolden;
  uint64_t z = state;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

// patchers/randomizer.py class_stream_seed.
inline uint64_t ClassStreamSeed(uint32_t seed, int mode, int class_id) {
  return static_cast<uint64_t>(seed) ^ (static_cast<uint64_t>(mode) << 32) ^
         (static_cast<uint64_t>(class_id) * kGolden);
}

// patchers/randomizer.py build_map, bit for bit. `items` sorted by (type, id).
inline std::unordered_map<uint32_t, uint32_t> BuildMap(const std::vector<Item>& items, int mode,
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
    uint64_t state = ClassStreamSeed(seed, mode, class_id);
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
inline std::string Fingerprint(const std::vector<Item>& items,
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

// Reads hrmod/rando_classes.tsv (format: patchers/randomizer.py). On success `items` holds the
// table sorted by (type, id) and `error` is empty; otherwise `items` is left untouched and
// `error` says why. `name` is only for the error text.
inline bool ParseClassTable(std::istream& in, const std::string& name, std::vector<Item>& items_out,
                            std::string& error) {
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
      error = "bad line in " + name;
      return false;
    }
  }
  if (version != kFormatVersion || items.size() != declared || items.empty()) {
    error = "rando_classes.tsv format " + std::to_string(version) + " (" +
            std::to_string(items.size()) + "/" + std::to_string(declared) + " items)";
    return false;
  }
  std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
    return a.type != b.type ? a.type < b.type : a.id < b.id;
  });
  items_out = std::move(items);
  error.clear();
  return true;
}

}  // namespace harmony::rando
