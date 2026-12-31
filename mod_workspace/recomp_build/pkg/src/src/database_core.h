// The in-game database: reading the player's own game files, without the game (offline test:
// mod_workspace/tools/tests/database_core_test.cpp).
//
// Nothing of the game's tables is stored in this repo: names, numbers and drop chances are read from the files of the
// install the player runs, so custom gear and every other change of the mod shows up by itself. Formats: MODDING_CONTEXT.md
// and tools/hod_inspector.py; every number is big-endian. What the numbers do in a fight: docs/research/hidden_passives.md.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "rafe_core.h"
#include "sorin_gear_core.h"

namespace harmony::database {

using Bytes = std::vector<uint8_t>;

// Item kinds as the game numbers them (drop tables, global ids).
enum Type : int { kMoney = 1, kWeapon = 3, kArmour = 4, kSubweapon = 5, kSoul = 6, kDarkMagic = 7, kSpell = 8, kGlyph = 9,
                  kSpirit = 10, kBeast = 11, kMartialArt = 12, kConsumable = 13, kTypes = 14 };
constexpr std::array<uint32_t, kTypes> kFirstGid = {0, 1, 41, 51, 551, 1551, 1651, 1851, 1861, 2061, 2161, 2211, 2221, 2321};
constexpr uint32_t Gid(int type, int id) { return kFirstGid[static_cast<size_t>(type)] + static_cast<uint32_t>(id); }

constexpr int kCharacters = 13;  // ids 1..13
constexpr int kSorin = 12, kRafe = 13;  // the mod's own: only where the install has them
constexpr std::array<const char*, kCharacters + 1> kCharacterNames = {
    "", "Soma", "Alucard", "Jonathan", "Julius", "Richter", "Shanoa", "Charlotte", "Yoko", "Maria", "Simon", "Fuma", "Sorin", "Rafe"};
constexpr uint32_t Bit(int character) { return 1u << (character - 1); }

constexpr int kTiers = 4;  // Normal, Hard, Hard+, Legend
constexpr std::array<const char*, kTiers> kTierNames = {"Normal", "Hard", "Hard+", "Legend"};
constexpr std::array<const char*, kTiers> kTierFiles = {"_set.dat", "_set_hard.dat", "_set_hardplus.dat", "_set_legend.dat"};

struct Chapter {
  const char* stage;  // number in the stage file's name
  const char* boss;   // the enemy tables' own short name
};
constexpr int kChapters = 11;
constexpr std::array<Chapter, kChapters + 1> kChapterInfo = {{{"", ""}, {"00", "fafni"}, {"01", "puppet"}, {"02", "last"},
    {"05", "brau"}, {"07", "death"}, {"08", "x1dr00"}, {"04", "asyu"}, {"03", "DLL_Region"}, {"09", "DLL_PsBeel"},
    {"10", "DLL_FcDracula"}, {"11", "DLL_Ryukotsu"}}};

// Damage kinds and status effects, in the order of the armour and enemy tables.
constexpr int kElements = 8, kResists = 11;
constexpr std::array<const char*, kResists> kResistNames = {"Slash", "Strike", "Pierce", "Fire", "Ice", "Lightning", "Holy",
                                                            "Dark", "Curse", "Poison", "Petrify"};
// The status bits of an attack: 0x200 curse, 0x400 poison, 0x800 petrify.
constexpr uint32_t kStatusBit = 0x200u;

struct Item {
  int type = 0, id = 0;
  std::string name, desc;
  uint32_t mask = 0;  // who can use it, Bit(character)
  int rarity = 0, price = 0;
  int icon = -1;      // cell of its icon sheet
  int stock = 0;      // 1 = always in the shop, 2 = once Chapter 6 is beaten
  std::array<int, 5> stats{};  // STR INT CON MND LCK
  int hp = 0, mp = 0, def = 0;
  std::array<int, kResists> resists{};  // armour
  uint32_t elements = 0;                // weapons and skills: bits of kResistNames
  // weapons
  int group = 0;  // which way it swings
  int attack = 0, attack_top = 0;
  int special = -1;  // its command special: a number of Data::specials, -1 = none
  // armour
  int slot = 0, effect = 0, value = 0;
  // skills
  int power = 0, power_top = 0, cost = 0, copies = 0, soul_kind = 0;
  // consumables
  int use = 0, amount = 0, every = 0, seconds = 0, carry = 0;
  uint32_t status = 0;

  uint32_t gid() const { return Gid(type, id); }
};

struct Drop {
  int type = 0, id = 0, rate = 0;  // per 1000
};
struct Enemy {
  std::string code, name, desc;
  int id = 0;
  int hp = 0, attack = 0, def = 0, mnd = 0, score = 0;
  std::array<int, kResists> resists{};
  std::array<Drop, 3> drops{};  // the usual one, the rare one, the soul
  int boss_of = 0;              // chapter
  std::array<std::array<int, kTiers>, kChapters + 1> placed{};
};

struct Stage {
  bool known = false;
  // How much stronger than its table: enemies HP, attack, DEF, then the same for the boss.
  std::array<float, 6> mult{};
};

struct ChestDrop {
  int chapter = 0, tier = 0, kind = 0, character = 0, type = 0, id = 0;
  int low = 0, high = 0;  // hundredths of a percent per chest
  int chests = 0, with_item = 0;
};
constexpr std::array<const char*, 6> kChestKinds = {"boss", "purple", "green", "blue", "brown", "red"};

struct Character {
  int id = 0, hp = 0, mp = 0;
  std::array<int, 5> stats{};
  std::vector<uint32_t> starts;  // gids of the first gear
  std::vector<uint32_t> grows;   // skills whose levels raise weapon attack (gids)
};

struct Crush {
  std::string name, desc;
  uint32_t elements = 0;
  int power = 0, cost = 0;
  uint32_t first = 0, second = 0;  // who can start it, and with whom
};

// A weapon's command special (weaponskillset.dat).
struct Special {
  uint32_t elements = 0;
  int power = 0, cost = 0;  // % of the weapon's attack; MP
  int hits = 0, ticks = 0;  // and 1/60 s between two of them
};
// Which of them a character can do (each player module's own list, method +380). Sorin runs on Soma's module.
constexpr uint32_t SpecialUsers(int special) {
  if (special < 0) return 0u;
  uint32_t who = 0;
  if (special < 6 || special == 18) who |= Bit(1) | Bit(kSorin);
  if (special >= 6 && special <= 24) who |= Bit(2);
  if (special == 25) who |= Bit(10);
  return who;
}
constexpr int kTwinSpecial = 19;  // asks for the same weapon in both hands

struct Data {
  std::vector<Item> items;
  std::vector<Enemy> enemies;
  std::array<std::array<Stage, kTiers>, kChapters + 1> stages{};
  std::vector<ChestDrop> chests;
  std::array<Character, kCharacters + 1> characters{};
  std::vector<Crush> crushes;
  std::vector<Special> specials;
  std::map<std::pair<int, int>, size_t> item_at;

  const Item* Find(int type, int id) const {
    const auto it = item_at.find({type, id});
    return it == item_at.end() ? nullptr : &items[it->second];
  }
  const Enemy* FindEnemy(std::string_view code) const {
    for (const Enemy& e : enemies) {
      if (e.code == code) return &e;
    }
    return nullptr;
  }
};

// One folder of game files: the game itself or a DLC package. The names are without the path.
struct Package {
  std::vector<std::pair<std::string, Bytes>> files;
};

// ---- Reading ---------------------------------------------------------------------------------------------------------
// Every read is checked: a file that was cut off gives zeros and empty texts, never a crash.

inline uint32_t U8(const Bytes& b, size_t at) { return at < b.size() ? b[at] : 0u; }
inline uint32_t U16(const Bytes& b, size_t at) { return U8(b, at) << 8 | U8(b, at + 1); }
inline int S16(const Bytes& b, size_t at) { return static_cast<int16_t>(U16(b, at)); }
inline uint32_t U32(const Bytes& b, size_t at) { return U16(b, at) << 16 | U16(b, at + 2); }
inline float F32(const Bytes& b, size_t at) {
  const uint32_t bits = U32(b, at);
  float f;
  static_assert(sizeof(f) == sizeof(bits));
  std::copy_n(reinterpret_cast<const char*>(&bits), sizeof(f), reinterpret_cast<char*>(&f));
  return f == f ? f : 0.0f;
}
inline std::string Name(const Bytes& b, size_t at, size_t most) {
  std::string s;
  for (size_t i = 0; i < most && U8(b, at + i) != 0u; ++i) s += static_cast<char>(b[at + i]);
  return s;
}

// The game's text files (tools/txrc_tool.py).
class Texts {
 public:
  Texts() = default;
  explicit Texts(const Bytes& b) {
    if (b.size() < 32u || Name(b, 0, 4) != "TXRC") return;
    const uint32_t counts = U32(b, 12), table = U32(b, 16), index = U32(b, 20), pool = U32(b, 24);
    const uint32_t kinds = std::min(U16(b, counts), 64u);
    lines_.resize(kinds);
    for (uint32_t k = 0; k < kinds; ++k) {
      const uint32_t count = U16(b, table + k * 4u), first = U16(b, table + k * 4u + 2u);
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t entry = U32(b, index + (first + i) * 4u), size = entry >> 22;
        const size_t from = size_t{pool} + (entry & 0x3FFFFFu);
        std::string s;
        for (size_t at = from; at < from + size && at < b.size(); ++at) {
          s += static_cast<char>(b[at] ^ ((b[4 + at % 3u] + (at / 3u) * b[7]) & 0xFFu));
        }
        lines_[k].push_back(std::move(s));
      }
    }
  }
  std::string Get(size_t kind, uint32_t line) const {
    return kind < lines_.size() && line < lines_[kind].size() ? lines_[kind][line] : std::string();
  }

 private:
  std::vector<std::vector<std::string>> lines_;
};

// The game breaks its lines by hand for its own small boxes. The mod's font has no curly apostrophe.
inline std::string OneLine(std::string text) {
  for (size_t at; (at = text.find("\xE2\x80\x99")) != std::string::npos;) text.replace(at, 3, "'");
  std::string out;
  for (const char c : text) {
    if (c == '\n' || c == ' ') {
      if (!out.empty() && out.back() != ' ') out += ' ';
    } else {
      out += c;
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  // "straw- berry": a word the game split over two lines.
  for (size_t at = out.find("- "); at != std::string::npos; at = out.find("- ", at + 1)) {
    if (at > 0 && std::isalpha(static_cast<unsigned char>(out[at - 1])) && at + 2 < out.size() &&
        std::islower(static_cast<unsigned char>(out[at + 2]))) {
      out.erase(at, 2);
    }
  }
  return out;
}

inline bool EndsWith(std::string_view s, std::string_view end) {
  return s.size() >= end.size() && s.substr(s.size() - end.size()) == end;
}

struct Layout {
  const char* magic;
  int type;
  size_t name, desc, mask;                  // offsets in a record; mask 0 = none
  size_t name_kind;                         // category of the text file
  size_t elements, power, cost, rarity;     // skills
  size_t icon;
};
constexpr Layout kLayouts[] = {
    {"WEPN", kWeapon, 56, 60, 54, 0, 0, 0, 0, 144, 44},
    {"GURD", kArmour, 0, 4, 18, 2, 0, 0, 0, 72, 64},
    {"USEI", kConsumable, 0, 4, 0, 4, 0, 0, 0, 52, 48},
    {"SWPN", kSubweapon, 34, 38, 32, 13, 6, 10, 16, 64, 22},
    {"SOUL", kSoul, 0, 4, 0, 13, 18, 34, 42, 58, 48},
    {"DKMG", kDarkMagic, 0, 4, 44, 13, 12, 28, 36, 56, 46},
    {"LERN", kSpell, 0, 4, 44, 13, 12, 28, 36, 56, 46},
    {"GLYP", kGlyph, 0, 4, 44, 13, 12, 28, 36, 56, 46},
    {"SPRT", kSpirit, 0, 4, 44, 13, 12, 28, 36, 56, 46},
    {"BST4", kBeast, 0, 4, 44, 13, 12, 28, 36, 56, 46},
    {"MART", kMartialArt, 0, 4, 42, 13, 12, 28, 34, 54, 44},
};
constexpr uint32_t kEveryone = 0x7FFu;  // the game's eleven

inline Item ReadItem(const Layout& l, const Bytes& b, size_t at, int id, const Texts& text) {
  Item x;
  x.type = l.type;
  x.id = id;
  x.name = OneLine(text.Get(l.name_kind, U32(b, at + l.name)));
  x.desc = OneLine(text.Get(l.name_kind + 1, U32(b, at + l.desc)));
  x.mask = l.mask ? U16(b, at + l.mask) : l.type == kSoul ? Bit(1) : kEveryone;
  x.rarity = S16(b, at + l.rarity);
  x.icon = U16(b, at + l.icon);
  if (l.type == kWeapon) {
    x.group = S16(b, at + 6);
    x.elements = U16(b, at + 10) & 0xFFFu;
    for (size_t i = 0; i < 5; ++i) x.stats[i] = S16(b, at + 14 + 2 * i);
    x.hp = S16(b, at + 24);
    x.mp = S16(b, at + 26);
    x.attack = S16(b, at + 28);
    x.attack_top = S16(b, at + 30);
    x.def = S16(b, at + 32);
    x.price = static_cast<int>(U32(b, at + 48));
    x.special = S16(b, at + 42) - 1;  // sub_82451CB0
    x.stock = S16(b, at + 146);
  } else if (l.type == kArmour) {
    x.slot = S16(b, at + 12);
    x.effect = S16(b, at + 14);
    for (size_t i = 0; i < kResists; ++i) x.resists[i] = S16(b, at + 20 + 2 * i);
    x.value = S16(b, at + 44);
    for (size_t i = 0; i < 5; ++i) x.stats[i] = S16(b, at + 46 + 2 * i);
    x.hp = S16(b, at + 56);
    x.mp = S16(b, at + 58);
    x.def = S16(b, at + 60);
    x.price = static_cast<int>(U32(b, at + 66));
    x.stock = S16(b, at + 74);
  } else if (l.type == kConsumable) {
    x.carry = S16(b, at + 14);
    x.use = S16(b, at + 16);
    x.amount = S16(b, at + 18);
    x.every = S16(b, at + 20);
    x.seconds = static_cast<int>(U32(b, at + 22));
    x.status = U32(b, at + 26);
    for (size_t i = 0; i < 5; ++i) x.stats[i] = S16(b, at + 30 + 2 * i);
    x.price = static_cast<int>(U32(b, at + 44));
    x.stock = S16(b, at + 54);
  } else {
    x.elements = U16(b, at + l.elements) & 0xFFFu;
    x.power = S16(b, at + l.power);
    x.power_top = S16(b, at + l.power + (l.type == kMartialArt ? 0u : 2u));
    x.cost = S16(b, at + l.cost);
    if (l.type == kSoul) {
      x.soul_kind = S16(b, at + 12);
      x.copies = S16(b, at + 52);
    }
  }
  return x;
}

inline void ReadItems(const Bytes& b, const Texts& text, Data& out) {
  if (b.size() < 20u) return;
  const std::string magic = Name(b, 0, 4);
  const uint32_t count = U32(b, 8), first = U32(b, 12);
  if (count == 0u || count > 4096u) return;
  const size_t size = (b.size() - 20u) / count;
  if (size < 34u) return;
  if (magic == "UNON") {
    for (uint32_t i = 0; i < count; ++i) {
      const size_t at = 20u + i * size;
      Crush c{OneLine(text.Get(13, U32(b, at))), OneLine(text.Get(14, U32(b, at + 4))), U16(b, at + 12) & 0xFFu, S16(b, at + 14),
              S16(b, at + 20), U32(b, at + 28), U32(b, at + 32)};
      if (!c.name.empty()) out.crushes.push_back(std::move(c));
    }
    return;
  }
  if (magic == "WSKL") {
    for (uint32_t i = 0; i < count; ++i) {
      const size_t at = 20u + i * size;
      out.specials.push_back({U16(b, at + 12) & 0xFFFu, S16(b, at + 28), S16(b, at + 34), S16(b, at + 36), S16(b, at + 38)});
    }
    return;
  }
  for (const Layout& l : kLayouts) {
    if (magic != l.magic || size < l.rarity + 2u) continue;
    for (uint32_t i = 0; i < count; ++i) {
      Item x = ReadItem(l, b, 20u + i * size, static_cast<int>(first + i), text);
      if (x.name.empty() || x.name == "NO_DATA") continue;  // ids kept free
      if (l.type == kConsumable && x.name == "Philosopher's Stone") x.mask = Bit(8) | Bit(9);  // only these two ever get it
      const auto key = std::make_pair(x.type, x.id);
      const auto [it, fresh] = out.item_at.emplace(key, out.items.size());
      if (fresh) out.items.push_back(std::move(x));
      else out.items[it->second] = std::move(x);
    }
  }
}

inline void ReadEnemies(const Bytes& b, const Texts& own, const Texts& base, Data& out) {
  constexpr size_t kSize = 96;
  if (Name(b, 0, 4) != "ENEM") return;
  for (size_t at = 12; at + kSize <= b.size(); at += kSize) {
    Enemy e;
    e.code = Name(b, at + 80, 16);
    e.id = U16(b, at + 2);
    const uint32_t line = U16(b, at + 42);
    const auto text = [&](size_t kind) {
      std::string s = own.Get(kind, line);
      return OneLine(s.empty() ? base.Get(kind, line) : s);
    };
    e.name = text(9);
    e.desc = text(10);
    e.hp = static_cast<int>(U16(b, at + 6));
    e.attack = static_cast<int>(U16(b, at + 14));
    e.def = static_cast<int>(U16(b, at + 18));
    e.mnd = static_cast<int>(U16(b, at + 22));
    e.score = static_cast<int>(U16(b, at + 26));
    for (size_t i = 0; i < kResists; ++i) e.resists[i] = S16(b, at + 48 + 2 * i);
    const auto drop = [&](size_t item, size_t rate) {
      return Drop{S16(b, at + item), S16(b, at + item + 2), S16(b, at + rate)};
    };
    e.drops = {drop(28, 70), drop(32, 72), drop(36, 44)};
    if (e.code.empty() || e.name.empty()) continue;
    for (int ch = 1; ch <= kChapters; ++ch) {
      if (e.code == kChapterInfo[static_cast<size_t>(ch)].boss) e.boss_of = ch;
    }
    out.enemies.push_back(std::move(e));
  }
}

inline void ReadStage(const Bytes& b, size_t chapter, size_t tier, Data& out) {
  if (Name(b, 0, 4) != "SSD*") return;
  const size_t mult = U32(b, 4) + size_t{U16(b, 24)} * 4u, enemies = U32(b, 12), count = U16(b, 28);
  Stage& s = out.stages[chapter][tier];
  s.known = mult + 24u <= b.size();
  for (size_t i = 0; i < 6; ++i) s.mult[i] = F32(b, mult + 4 * i);
  std::map<std::string, int> placed;
  for (size_t i = 0; i < count && enemies + (i + 1) * 32u <= b.size(); ++i) ++placed[Name(b, enemies + i * 32u + 8u, 24)];
  for (Enemy& e : out.enemies) {
    const auto it = placed.find(e.code);
    if (it != placed.end()) e.placed[chapter][tier] = it->second;
  }
}

inline void ReadCharacters(const Bytes& b, Data& out) {
  constexpr size_t kFixed = 140;
  size_t at = 4;
  for (uint32_t n = std::min(U32(b, 0), 32u); n > 0u && at + kFixed <= b.size(); --n) {
    const uint32_t id = U32(b, at), listed = U8(b, at + 137);
    if (id >= 1u && id <= static_cast<uint32_t>(kCharacters)) {
      Character& c = out.characters[id];
      c = {static_cast<int>(id), S16(b, at + 28), S16(b, at + 30), {}, {}, {}};
      for (size_t i = 0; i < 5; ++i) c.stats[i] = static_cast<int>(U8(b, at + 34 + i));
      for (size_t i = 0; i < 8; ++i) {
        if (const uint32_t gid = U32(b, at + 44 + 4 * i); gid != 0u) c.starts.push_back(gid);
      }
      if (id != static_cast<uint32_t>(kRafe)) {  // his record has Jonathan's list, but he has none of those skills
        for (uint32_t i = 0; i < listed; ++i) c.grows.push_back(U32(b, at + kFixed + 4u * i));
      }
    }
    at += kFixed + 4u * listed;
  }
}

// The build's drop list (tools/gen_loot_catalog.py): only its C rows, what a chest really gives each character.
inline void ReadChests(std::string_view text, Data& out) {
  size_t from = 0;
  while (from < text.size()) {
    const size_t end = std::min(text.find('\n', from), text.size());
    const std::string_view line = text.substr(from, end - from);
    from = end + 1;
    if (line.substr(0, 2) != "C\t") continue;
    std::array<std::string_view, 12> part{};
    size_t n = 0;
    for (size_t at = 0; at <= line.size() && n < part.size();) {
      const size_t tab = std::min(line.find('\t', at), line.size());
      part[n++] = line.substr(at, tab - at);
      at = tab + 1;
    }
    if (n < 11u) continue;
    const auto num = [&](size_t i) { return std::atoi(std::string(part[i]).c_str()); };
    const auto kind = std::find(kChestKinds.begin(), kChestKinds.end(), part[3]);
    ChestDrop d{num(1), num(2), static_cast<int>(kind - kChestKinds.begin()), num(4), num(6), num(7), num(8), num(9), num(5), num(10)};
    if (kind == kChestKinds.end() || d.chapter < 1 || d.chapter > kChapters || d.tier < 0 || d.tier >= kTiers) continue;
    if (d.character < 1 || d.character > kCharacters || d.type < 0 || d.type >= kTypes) continue;
    out.chests.push_back(d);
  }
}

// The first package is the game itself.
inline Data Read(const std::vector<Package>& packages, std::string_view loot_catalog) {
  Data out;
  Texts base;
  std::vector<Texts> texts;
  for (const Package& p : packages) {
    Texts t;
    for (const auto& [name, bytes] : p.files) {
      if (EndsWith(name, "_en.txrc")) t = Texts(bytes);
    }
    if (texts.empty()) base = t;
    texts.push_back(std::move(t));
  }
  for (size_t i = 0; i < packages.size(); ++i) {
    for (const auto& [name, bytes] : packages[i].files) {
      if (name.substr(0, 10) == "EnemyParam") ReadEnemies(bytes, texts[i], base, out);
      else if (EndsWith(name, ".def")) ReadCharacters(bytes, out);
      else if (EndsWith(name, ".dat") && name.substr(0, 5) != "stage") ReadItems(bytes, texts[i], out);
    }
  }
  for (const Package& p : packages) {
    for (const auto& [name, bytes] : p.files) {
      for (size_t ch = 1; ch <= kChapters; ++ch) {
        for (size_t t = 0; t < kTiers; ++t) {
          if (name == std::string("stage00_") + kChapterInfo[ch].stage + kTierFiles[t]) ReadStage(bytes, ch, t, out);
        }
      }
    }
  }
  constexpr std::array<const char*, 7> kGold = {"Gold (1G)", "Gold (10G)", "Gold (50G)", "Gold (100G)", "Gold (500G)",
                                                "Gold (1000G)", "Gold (2000G)"};
  for (size_t i = 0; i < kGold.size(); ++i) {
    Item gold;
    gold.type = Type::kMoney;
    gold.id = static_cast<int>(i);
    gold.name = kGold[i];
    gold.mask = kEveryone;
    out.item_at[{gold.type, gold.id}] = out.items.size();
    out.items.push_back(std::move(gold));
  }
  // The mod shows it as its only 6-star item; the record itself stays at 5 (special_items.cpp).
  if (const auto it = out.item_at.find({static_cast<int>(kWeapon), static_cast<int>(kYamatoWeaponId)}); it != out.item_at.end()) {
    out.items[it->second].rarity = 6;
  }
  // Sorin and Rafe: their rule is code, not the table's (sorin_gear.cpp), and only where the install has them.
  const bool has_sorin = out.characters[kSorin].id != 0, has_rafe = out.characters[kRafe].id != 0;
  for (Item& x : out.items) {
    const uint32_t mask = x.mask;
    const bool can = has_sorin && (x.type == kConsumable || x.type == Type::kMoney
                                       ? (mask & kEveryone) == kEveryone
                                       : sorin::CanUse(x.gid(), [&](uint32_t id) { return (mask & Bit(static_cast<int>(id))) != 0u; }));
    x.mask = can ? mask | Bit(kSorin) : mask & ~Bit(kSorin);
    const bool rafes = has_rafe && (x.type == kConsumable || x.type == Type::kMoney
                                        ? (mask & kEveryone) == kEveryone
                                        : rafe::CanUse(x.gid(), [&](uint32_t id) { return (mask & Bit(static_cast<int>(id))) != 0u; }));
    x.mask = rafes ? x.mask | Bit(kRafe) : x.mask & ~Bit(kRafe);
  }
  ReadChests(loot_catalog, out);
  return out;
}

// ---- Rules of the game (sub_82227B70, sub_82533878, sub_824519C8, sub_82242F18) -----------------------------------------

constexpr double Scaled(double power, double stat) { return power + stat * (power / 64.0 + 0.25); }
constexpr double Damage(double attack, double def) {
  return std::max(std::max(attack - def / 2.0, 1.0) * (256.0 - std::min(def, 255.0)) / 256.0, 1.0);
}
// A skill's power at a level: a straight line from level 1 to level 9, which the mod's levels past 9 go on along.
constexpr double PowerAt(int first, int ninth, int level) { return first + (ninth - first) * (level - 1) / 8.0; }

// The game multiplies two random bytes' sum by a third and takes the rest of a division by 1000, and each part can be 0:
// a listed 1% is a little more. Exact, for a rate (luck included) in thousandths.
inline double RealChance(int rate) {
  static const std::array<double, 1001> kUpTo = [] {
    std::array<double, 1001> sum{};
    std::array<double, 1000> at{};
    for (int s = 0; s <= 510; ++s) {
      const int ways = 256 - std::abs(s - 255);
      for (int c = 0; c < 256; ++c) at[static_cast<size_t>((s * c) % 1000)] += ways;
    }
    for (size_t i = 0; i < 1000; ++i) sum[i + 1] = sum[i] + at[i] / (256.0 * 256.0 * 256.0);
    return sum;
  }();
  return kUpTo[static_cast<size_t>(std::clamp(rate, 0, 1000))];
}

}  // namespace harmony::database
