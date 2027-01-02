// Prestige: ten levels of starting over for lasting bonuses. The rules, without the game (offline test:
// mod_workspace/tools/tests/prestige_core_test.cpp).
//
// Every chapter beaten on Legend is a seal. Eleven seals buy a level: gear, gold, skill levels and chapters go, everything else
// stays, and the seals start again at none.
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace harmony::prestige {

constexpr int kMaxLevel = 10, kChapters = 11, kStatPercent = 2, kLuck = 3, kSkillXpPercent = 5, kSoulPercent = 5, kAbsorbPercent = 10, kGoldPercent = 10;
constexpr uint32_t kAllSeals = (1u << kChapters) - 1u;
constexpr double kHoldSeconds = 5.0;

// ---- What a level gives (on top of the blue cards' own) ------------------------------

constexpr int Sane(int level) { return level < 0 ? 0 : level > kMaxLevel ? kMaxLevel : level; }
constexpr int StatPercent(int level) { return Sane(level) * kStatPercent; }  // STR, INT, CON and MND, with the gear
constexpr int Luck(int level) { return Sane(level) * kLuck; }
constexpr int SkillXpPercent(int level) { return Sane(level) * kSkillXpPercent; }
constexpr int SoulPercent(int level) { return Sane(level) * kSoulPercent; }
constexpr int AbsorbPercent(int level) { return Sane(level) * kAbsorbPercent; }  // spells and glyphs
constexpr int GoldPercent(int level) { return Sane(level) * kGoldPercent; }  // found and from selling

constexpr int64_t kMostGold = 99999999;
// To the nearest whole coin.
constexpr int64_t RaisedGold(int64_t gold, int level) {
  return gold <= 0 ? gold : std::min(kMostGold, (gold * (100 + GoldPercent(level)) + 50) / 100);
}
// The shop pays a quarter of an item's price: the price whose quarter is the raised pay.
constexpr int64_t RaisedPrice(int64_t price, int level) {
  return price <= 0 || GoldPercent(level) == 0 ? price : RaisedGold(price / 4, level) * 4;
}

// Up to the next whole number, so that the first level already shows on every character.
inline float RaisedStat(float stat, int level) {
  if (stat <= 0.0f || StatPercent(level) == 0) return stat;
  return static_cast<float>(std::ceil(static_cast<double>(stat) * (100 + StatPercent(level)) / 100.0 - 1e-4));
}

// ---- Seals -----------------------------------------------------------------------------

struct Saved {
  int level = 0;
  uint32_t seals = 0;    // bit n - 1 = Chapter n
  bool pending = false;  // the new save is written but not all of the rest: finish it at the next start
  bool operator==(const Saved&) const = default;
};

constexpr int Count(uint32_t seals) { return std::popcount(seals & kAllSeals); }
constexpr bool CanPrestige(int level, uint32_t seals) { return level < kMaxLevel && (seals & kAllSeals) == kAllSeals; }

struct Clear {
  int chapter = 0;
  bool legend = false, free_play = false, god_mode = false, infinite_mp = false, boss_warp = false;
};
constexpr bool OnLegend(const Clear& c) { return c.legend && c.chapter >= 1 && c.chapter <= kChapters; }
// What kept a Legend clear from counting, for the player; nullptr = nothing.
constexpr const char* WhyNot(const Clear& c) {
  return c.god_mode ? "God Mode was on" : c.infinite_mp ? "Infinite MP was on" : c.free_play ? "Free Play was on" : c.boss_warp ? "you warped to the boss" : nullptr;
}
constexpr bool Counts(const Clear& c) { return OnLegend(c) && !WhyNot(c); }

inline bool AddSeal(Saved* s, int chapter) {  // true = a new one
  if (chapter < 1 || chapter > kChapters || s->level >= kMaxLevel) return false;
  const uint32_t bit = 1u << (chapter - 1);
  if ((s->seals & bit) != 0u) return false;
  s->seals |= bit;
  return true;
}

// ---- user_data/mod_prestige.toml: three plain lines ----------------------------------------

inline std::string ToText(const Saved& s) {
  return "# Prestige: the level, the chapters beaten on Legend since then (bit 0 = Chapter 1)\nlevel = " + std::to_string(s.level) +
         "\nseals = " + std::to_string(s.seals) + "\npending = " + (s.pending ? "true" : "false") + "\n";
}
inline Saved FromText(std::string_view text) {
  Saved s;
  while (!text.empty()) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    line = line.substr(0, line.find('#'));
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    const auto trim = [](std::string_view v) {
      const size_t from = v.find_first_not_of(" \t\r"), to = v.find_last_not_of(" \t\r");
      return from == std::string_view::npos ? std::string_view() : v.substr(from, to - from + 1);
    };
    const std::string_view key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
    if (key == "pending") s.pending = value == "true";
    if (value.empty() || value.size() > 4 || value.find_first_not_of("0123456789") != std::string_view::npos) continue;
    const int n = std::stoi(std::string(value));
    if (key == "level" && n <= kMaxLevel) s.level = n;
    if (key == "seals" && n <= static_cast<int>(kAllSeals)) s.seals = static_cast<uint32_t>(n);
  }
  return s;
}

// ---- The save (savedata.dat = the game's own save in memory, big endian) ---------------------

constexpr uint32_t kSaveSize = 0x3B00;
constexpr uint32_t kCharacters = 16, kSlots = 15, kEquipped = 40, kOwned = 1000, kItems = 8331;
constexpr uint32_t kFirstSkill = 1551, kSkillEnd = 2321;  // global ids: subweapons, souls, dark magic, spells, glyphs, spirits, beasts, martial arts

constexpr bool IsSkill(uint32_t gid) { return gid >= kFirstSkill && gid < kSkillEnd; }

// `old` with everything gone that a Prestige takes. `fresh` = the save the game makes for a new player. The starter gear is still
// missing: the game hands it out for every character whose flag at 9768 is 0, and then Finish. Empty = these aren't saves.
inline std::vector<uint8_t> Cleared(const std::vector<uint8_t>& old, const std::vector<uint8_t>& fresh) {
  if (old.size() != kSaveSize || fresh.size() != kSaveSize) return {};
  std::vector<uint8_t> out = fresh;
  const auto keep = [&](uint32_t from, uint32_t to) { std::copy(old.begin() + from, old.begin() + to, out.begin() + from); };
  keep(0, kEquipped);    // settings
  keep(9336, 9768);      // per character: playtime, kills, damage dealt; then bytes the game never uses
  keep(13000, 14012);    // outfits, best scores and times, bytes the game never uses
  keep(14080, kSaveSize);  // how many of each enemy were killed
  for (uint32_t gid = 0; gid < kItems; ++gid) {  // high half: how many the player has (a skill's level); low half: seen, for the compendium
    const uint8_t was = old[kOwned + gid];
    out[kOwned + gid] = static_cast<uint8_t>((was & 0x0Fu) | (IsSkill(gid) && was >= 0x10u ? 0x10u : 0u));
  }
  return out;
}

inline void Finish(const std::vector<uint8_t>& old, std::vector<uint8_t>* out) {
  if (old.size() != kSaveSize || out->size() != kSaveSize) return;
  const auto word = [](const std::vector<uint8_t>& b, uint32_t at) {
    return static_cast<uint32_t>(b[at]) << 24 | static_cast<uint32_t>(b[at + 1]) << 16 | static_cast<uint32_t>(b[at + 2]) << 8 | b[at + 3];
  };
  for (uint32_t gid = kFirstSkill; gid < kSkillEnd; ++gid) {
    uint8_t& v = (*out)[kOwned + gid];
    if (v >= 0x20u) v = static_cast<uint8_t>((v & 0x0Fu) | 0x10u);
  }
  for (uint32_t c = 0; c < kCharacters; ++c) {
    const auto at = [&](uint32_t slot) { return kEquipped + (c * kSlots + slot) * 4u; };
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
      const uint32_t gid = word(old, at(slot));
      if (!IsSkill(gid) || (*out)[kOwned + gid] < 0x10u) continue;
      bool twice = false;  // one copy can't be worn in two places
      for (uint32_t before = 0; before < slot; ++before) twice = twice || word(old, at(before)) == gid;
      if (!twice) std::copy(old.begin() + at(slot), old.begin() + at(slot) + 4, out->begin() + at(slot));
    }
  }
}

// ---- The room ----------------------------------------------------------------------------

constexpr uint8_t kPktPrestige = 20;  // extras sideband packet type (extras_packet.h)

#pragma pack(push, 1)
struct Packet {
  uint32_t magic = 0;
  uint8_t version = 0;
  uint8_t type = 0;
  uint8_t level = 0;
  uint8_t just = 0;  // 1 = reached a moment ago: tell the player
  uint64_t session_id = 0;  // other parties' packets are dropped
  char name[32] = {};
};
#pragma pack(pop)

inline Packet MakePacket(uint64_t session_id, int level, bool just, const std::string& name) {
  Packet p;
  p.type = kPktPrestige;
  p.level = static_cast<uint8_t>(Sane(level));
  p.just = just ? 1 : 0;
  p.session_id = session_id;
  std::memcpy(p.name, name.data(), std::min(name.size(), sizeof(p.name) - 1));
  return p;
}
inline bool Parse(const uint8_t* data, size_t size, uint64_t session_id, Packet* out) {
  if (size != sizeof(Packet)) return false;
  std::memcpy(out, data, sizeof(Packet));
  out->name[sizeof(out->name) - 1] = '\0';
  return out->type == kPktPrestige && out->session_id == session_id && session_id != 0 && out->level <= kMaxLevel;
}

// The others' levels, and which of them is news. A packet comes again and again, news only once.
class News {
 public:
  bool Heard(uint32_t player, int level, bool just) {
    int& known = level_.try_emplace(player, 0).first->second;
    const bool news = just && known != level;
    known = level;
    return news;
  }
  int Level(uint32_t player) const {
    const auto it = level_.find(player);
    return it == level_.end() ? 0 : it->second;
  }
  void Clear() { level_.clear(); }

 private:
  std::map<uint32_t, int> level_;
};

}  // namespace harmony::prestige
