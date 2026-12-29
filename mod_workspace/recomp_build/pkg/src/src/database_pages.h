// The in-game database: the list of pages and what is on each, without the engine (offline test:
// mod_workspace/tools/tests/database_core_test.cpp). Tables: database_core.h. Hand-written text: database_text.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "card_rewards_core.h"
#include "custom_gear_core.h"
#include "database_core.h"
#include "database_text.h"
#include "rush_loot_core.h"
#include "skill_levels_core.h"
#include "rafe_movelist_core.h"
#include "sorin_movelist_core.h"

namespace harmony::database {

struct Cell {
  std::string text;
  std::string link;  // key of a page, or empty
  int stars = 0;     // for the colour of an item's name
};
struct Block {
  enum class Kind { kHead, kText, kBullet, kUnsure, kFact, kLink, kTable };
  Kind kind = Kind::kText;
  std::string text;   // kFact: the label
  std::string value;  // kFact only
  std::string link;
  std::vector<std::string> head;
  std::vector<std::vector<Cell>> rows;
  int stars = 0;
};
using Page = std::vector<Block>;

struct Entry {
  std::string key, name, group;
  Section section = Section::kRules;
  int stars = 0;
  uint32_t mask = ~0u;  // for whom it is
  std::string words;    // everything the search looks at, small letters
};

// What the page depends on besides the files.
struct View {
  int character = 0;  // 1..13, 0 = everybody
  std::function<int(uint32_t gid)> owned;  // empty = unknown
  std::vector<std::pair<std::string, std::string>> options;  // the mod's options as they are set
  bool counter = true;                     // Sorin's counter is on
};

inline std::string Low(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}
inline std::string Num(double v, int digits = 0) {
  char b[32];
  std::snprintf(b, sizeof(b), "%.*f", digits, v);
  std::string s = b;
  if (s.find('.') != std::string::npos) {
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
  }
  return s;
}
inline std::string Signed(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }
inline std::string Percent(double v) { return Num(v, v < 10.0 ? 2 : 1) + "%"; }

inline std::string KeyOf(const Item& x) { return "item:" + std::to_string(x.type) + ":" + std::to_string(x.id); }
inline std::string KeyOf(const Enemy& e) { return "enemy:" + e.code; }

inline const char* KindOf(const Item& x) {
  switch (x.type) {
    case kWeapon: return WeaponGroup(x.group) ? WeaponGroup(x.group)->name : "Weapons";
    case kArmour: return x.slot >= 1 && x.slot < static_cast<int>(kSlots.size()) ? kSlots[static_cast<size_t>(x.slot)] : kSlots[0];
    case kSubweapon: return "Subweapons";
    case kSoul: return "Souls (Soma)";
    case kDarkMagic: return "Dark magic (Alucard)";
    case kSpell: return "Spells (Charlotte)";
    case kGlyph: return "Glyphs (Shanoa)";
    case kSpirit: return "Spells (Yoko)";
    case kBeast: return "Holy beasts (Maria)";
    case kMartialArt: return "Martial arts";
    case kConsumable: {
      const bool harms = x.amount < 0;
      if (harms) return "Spoiled food";
      if (x.use == 3) return "Cures";
      if (x.use == 4) return "Revival";
      const bool buff = x.every != 0 || x.seconds != 0;
      return buff ? "Food with a buff" : "Food and potions";
    }
    default: return "Gold";
  }
}
inline Section SectionOf(const Item& x) {
  return x.type == kWeapon || x.type == kArmour ? Section::kGear : x.type >= kSubweapon && x.type <= kMartialArt ? Section::kSkills : Section::kFood;
}

// `all`: the characters there are, the game's eleven and the mod's own this install has.
inline std::string Who(uint32_t mask, uint32_t all = kEveryone) {
  if ((mask & all) == all) return "Everybody";
  std::string some, others;
  int out = 0;
  for (int c = 1; c <= kCharacters; ++c) {
    if ((all & Bit(c)) == 0u) continue;
    std::string& list = (mask & Bit(c)) != 0u ? some : others;
    if (&list == &others) ++out;
    list += (list.empty() ? "" : ", ") + std::string(kCharacterNames[static_cast<size_t>(c)]);
  }
  if (some.empty()) return "Nobody";
  return out <= 3 ? "Everybody but " + others : some;
}
// What of kResistNames an attack is: 0..7 its kinds, 8..10 what it can do to somebody.
inline std::string Kinds(uint32_t bits, size_t from = 0, size_t to = kElements) {
  std::string s;
  for (size_t i = from; i < to; ++i) {
    const uint32_t bit = i == 0 ? 1u : i == 1 ? 2u : i < kElements ? 1u << i : kStatusBit << (i - kElements);
    if ((bits & bit) != 0u) s += (s.empty() ? "" : ", ") + std::string(kResistNames[i]);
  }
  return s;
}
// The tables are worked out without LCK, and the mod's own extra LCK (mod_tiers' TierLuckBonus) counts for chests too:
// a point is 0.01% for each piece of gear in a chest's own list.
constexpr const char* kTierLuckNote = "The mod's extra LCK on Hard+ (15) and Legend (30) adds up to 0.15% and 0.3% for gear.";
constexpr std::array<const char*, 5> kStatNames = {"STR", "INT", "CON", "MND", "LCK"};
inline std::string Stats(const std::array<int, 5>& stats, int hp = 0, int mp = 0) {
  std::string s;
  const auto add = [&](const char* name, int v) {
    if (v != 0) s += (s.empty() ? "" : ", ") + std::string(name) + " " + Signed(v);
  };
  for (size_t i = 0; i < stats.size(); ++i) add(kStatNames[i], stats[i]);
  add("max HP", hp);
  add("max MP", mp);
  return s;
}
inline std::string Minutes(int seconds) {
  return seconds % 60 == 0 && seconds >= 120 ? std::to_string(seconds / 60) + " minutes" : std::to_string(seconds) + " seconds";
}

class Book {
 public:
  explicit Book(Data data) : data_(std::move(data)) {
    has_sorin_ = data_.characters[kSorin].id != 0;
    has_rafe_ = data_.characters[kRafe].id != 0;
    listed_ = kEveryone | (has_sorin_ ? Bit(kSorin) : 0u) | (has_rafe_ ? Bit(kRafe) : 0u);
    for (const ChestDrop& c : data_.chests) chests_of_[Gid(c.type, c.id)].push_back(&c);
    for (const Enemy& e : data_.enemies) {
      for (size_t i = 0; i < e.drops.size(); ++i) {
        const Drop& d = e.drops[i];
        if (d.type > 0 && d.type < kTypes && d.rate > 0) dropped_by_[Gid(d.type, d.id)].push_back({&e, i});
      }
    }
    for (int i = 1; i < static_cast<int>(Section::kCount); ++i) {
      Add("section:" + std::to_string(i), kSectionNames[static_cast<size_t>(i)], "", Section::kContents, 0, ~0u, "");
    }
    for (const Topic& t : kTopics) Add(std::string("topic:") + t.key, t.title, "", t.section, 0, ~0u, std::string(t.keywords) + " " + t.body);
    for (int c = 1; c <= kCharacters; ++c) {
      if (data_.characters[static_cast<size_t>(c)].id == 0) continue;
      const Guide& g = kGuides[static_cast<size_t>(c)];
      Add("char:" + std::to_string(c), kCharacterNames[static_cast<size_t>(c)], "", Section::kCharacters, 0, ~0u,
          std::string(g.title) + " " + g.play);
    }
    if (has_sorin_) {
      std::string words = "quickdraw perfect draw focus awakened form ultimate";
      for (const auto& m : sorin::movelist::Moves()) words += " " + m.name + " " + m.what;
      Add("moves:sorin", "Sorin's moves", "Sorin's moves", Section::kSkills, 0, Bit(kSorin), words);
    }
    if (has_rafe_) {
      std::string words = "cards pairs arcana suit";
      for (const auto& m : rafe::movelist::Moves()) words += " " + m.name + " " + m.what;
      Add("moves:rafe", "Rafe's moves", "Rafe's cards", Section::kSkills, 0, Bit(kRafe), words);
      for (int i = 0; i < rafe::kCards; ++i) {
        Add("card:" + std::to_string(i), rafe::kInfo[i].name, "Rafe's cards", Section::kSkills, 0, Bit(kRafe), rafe::kInfo[i].text);
      }
    }
    std::vector<const Item*> items;
    for (const Item& x : data_.items) items.push_back(&x);
    std::sort(items.begin(), items.end(), [](const Item* a, const Item* b) {
      const auto place = [](const Item& x) { return std::make_tuple(x.type, x.type == kWeapon ? x.group : x.type == kArmour ? x.slot : 0); };
      return std::make_tuple(place(*a), Low(a->name), a->id) < std::make_tuple(place(*b), Low(b->name), b->id);
    });
    for (const Item* item : items) {
      const Item& x = *item;
      if (x.type == Type::kMoney || x.mask == 0u) continue;
      std::string words = x.desc + " " + KindOf(x) + " " + Kinds(x.elements, 0, kResists) + " " + Stats(x.stats, x.hp, x.mp) + " " +
                          std::to_string(x.rarity) + " stars";
      if (x.type == kArmour) words += " " + Effect(x.effect, x.value).text;
      Add(KeyOf(x), x.name, KindOf(x), SectionOf(x), x.rarity, x.mask, words);
    }
    for (size_t i = 0; i < data_.crushes.size(); ++i) {
      Add("crush:" + std::to_string(i), data_.crushes[i].name, "Dual crushes", Section::kSkills, 0, ~0u, data_.crushes[i].desc);
    }
    std::map<std::string, int> forms;
    for (const Enemy& e : data_.enemies) {
      const bool boss = BossChapter(e) != 0;
      const int form = boss ? ++forms[e.name] : 0;
      if (!boss && e.score == 0 && e.drops[2].type == 0) continue;  // parts of a boss, things that only look like an enemy
      Add(KeyOf(e), e.name + (form > 1 ? " (form " + std::to_string(form) + ")" : ""), boss ? "Bosses" : "Enemies", Section::kEnemies, 0, ~0u, e.desc);
    }
    for (int ch = 1; ch <= kChapters; ++ch) {
      const Enemy* boss = data_.FindEnemy(kChapterInfo[static_cast<size_t>(ch)].boss);
      if (!boss) continue;
      Add("chapter:" + std::to_string(ch), "Chapter " + std::to_string(ch) + ": " + boss->name, "", Section::kChapters, 0, ~0u, "stage castle map");
    }
  }

  const Data& data() const { return data_; }
  // What could not be read, in words for the player; empty when everything is there. Without it a missing file would
  // look like "nothing drops this".
  std::string Missing() const {
    std::string s;
    const auto add = [&](bool gone, const char* what) {
      if (gone) s += (s.empty() ? "" : ", ") + std::string(what);
    };
    add(std::all_of(data_.items.begin(), data_.items.end(), [](const Item& i) { return i.type == static_cast<int>(kMoney); }), "items and their names");
    add(data_.enemies.empty(), "enemies");
    add(std::none_of(data_.stages.begin(), data_.stages.end(), [](const auto& tiers) {
          return std::any_of(tiers.begin(), tiers.end(), [](const Stage& t) { return t.known; });
        }), "chapters");
    add(data_.chests.empty(), "chest drops");
    return s;
  }
  const std::vector<Entry>& entries() const { return entries_; }
  bool Listed(int character) const { return character >= 1 && character <= kCharacters && (listed_ & Bit(character)) != 0u; }
  const Entry* Find(std::string_view key) const {
    const auto it = at_.find(std::string(key));
    return it == at_.end() ? nullptr : &entries_[it->second];
  }

  // The item of a page, or null.
  const Item* ItemOf(std::string_view key) const {
    if (key.substr(0, 5) != "item:") return nullptr;
    const size_t colon = key.find(':', 5);
    if (colon == std::string_view::npos) return nullptr;
    return data_.Find(std::atoi(std::string(key.substr(5, colon - 5)).c_str()), std::atoi(std::string(key.substr(colon + 1)).c_str()));
  }

  // The page whose picture stands for a page: an "item:", "enemy:" or "char:" key, or "button:" and its letter. Never empty.
  // Many entries have no picture of their own in the game, so they get a fitting one.
  std::string PictureOf(std::string_view key) const {
    const std::string k(key), rest = k.substr(std::min(k.find(':') + 1, k.size()));
    const auto or_button = [&](std::string other) { return other.rfind("button:", 0) == 0 || Find(other) ? other : std::string("button:A"); };
    if (const Item* x = ItemOf(key)) {
      // The game has one icon for all souls.
      const Enemy* from = x->type == kSoul ? SoulOf(*x) : nullptr;
      return from ? KeyOf(*from) : k;
    }
    if (k.rfind("enemy:", 0) == 0 || k.rfind("char:", 0) == 0) return k;
    if (k.rfind("chapter:", 0) == 0) {
      const size_t ch = static_cast<size_t>(std::atoi(rest.c_str()));
      return or_button(std::string("enemy:") + (ch <= kChapters ? kChapterInfo[ch].boss : ""));
    }
    if (k.rfind("crush:", 0) == 0) {
      const size_t i = static_cast<size_t>(std::atoi(rest.c_str()));
      const uint32_t who = i >= data_.crushes.size() ? 0u : data_.crushes[i].first != 0u ? data_.crushes[i].first : data_.crushes[i].second;
      for (int c = 1; c <= kCharacters; ++c) {
        if ((who & Bit(c)) != 0u) return or_button("char:" + std::to_string(c));
      }
    }
    if (k == "moves:sorin") return or_button("char:12");
    if (k == "moves:rafe") return or_button("char:13");
    if (k.rfind("card:", 0) == 0) {  // until the cards have pictures: the boss that gives it
      const Enemy* boss = CardBoss(std::atoi(rest.c_str()));
      return or_button(boss ? KeyOf(*boss) : std::string("char:13"));
    }
    if (k.rfind("section:", 0) == 0) return or_button(kSectionPictures[std::min(static_cast<size_t>(std::atoi(rest.c_str())), kSectionPictures.size() - 1)]);
    for (const Topic& t : kTopics) {
      if (k.rfind("topic:", 0) == 0 && rest == t.key) return or_button(t.picture);
    }
    return "button:A";
  }

  // Chests or enemies give it, so the farm planner knows it.
  bool Drops(const Item& x) const { return chests_of_.count(x.gid()) != 0u || dropped_by_.count(x.gid()) != 0u; }

  // section < 0: all of them. Every word must be found; the best matches first.
  std::vector<const Entry*> Search(std::string_view text, int section, std::string_view group, int character) const {
    std::vector<std::string> words;
    for (std::string low = Low(text); !low.empty();) {
      const size_t from = low.find_first_not_of(' ');
      if (from == std::string::npos) break;
      const size_t to = std::min(low.find(' ', from), low.size());
      words.push_back(low.substr(from, to - from));
      low.erase(0, to);
    }
    std::vector<std::pair<int, const Entry*>> found;
    for (const Entry& e : entries_) {
      if (section >= 0 ? static_cast<int>(e.section) != section : e.section == Section::kContents) continue;
      if (!group.empty() && e.group != group) continue;
      if (character > 0 && (e.mask & Bit(character)) == 0u) continue;
      int rank = 0;
      const std::string name = Low(e.name);
      for (const std::string& w : words) {
        const size_t at = name.find(w);
        if (at == 0) rank += 0;
        else if (at != std::string::npos) rank += name[at - 1] == ' ' ? 1 : 2;
        else if (e.words.find(w) != std::string::npos) rank += 10;
        else rank = -1000;
        if (rank < 0) break;
      }
      if (rank >= 0) found.emplace_back(rank, &e);
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<const Entry*> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
  }

  // The groups of a section, in the order they first come.
  std::vector<std::string> Groups(int section) const {
    std::vector<std::string> out;
    for (const Entry& e : entries_) {
      if (static_cast<int>(e.section) == section && !e.group.empty() && std::find(out.begin(), out.end(), e.group) == out.end()) out.push_back(e.group);
    }
    return out;
  }

  Page Make(std::string_view key, const View& view) const {
    Page p;
    const std::string k(key), rest = k.substr(std::min(k.find(':') + 1, k.size()));
    if (const Item* x = ItemOf(key)) ItemPage(*x, view, p);
    else if (k.rfind("topic:", 0) == 0) TopicPage(rest, view, p);
    else if (k.rfind("char:", 0) == 0) CharacterPage(std::atoi(rest.c_str()), p);
    else if (k.rfind("enemy:", 0) == 0) EnemyPage(data_.FindEnemy(rest), view, p);
    else if (k.rfind("chapter:", 0) == 0) ChapterPage(std::atoi(rest.c_str()), view, p);
    else if (k.rfind("crush:", 0) == 0) CrushPage(static_cast<size_t>(std::atoi(rest.c_str())), p);
    else if (k == "moves:sorin") SorinPage(view, p);
    else if (k == "moves:rafe" && has_rafe_) RafePage(p);
    else if (k.rfind("card:", 0) == 0 && has_rafe_) CardPage(std::atoi(rest.c_str()), p);
    else if (k.rfind("section:", 0) == 0) SectionPage(static_cast<size_t>(std::atoi(rest.c_str())), p);
    return p;
  }

 private:
  using Kind = Block::Kind;
  struct Dropper {
    const Enemy* enemy;
    size_t which;  // 0 the usual item, 1 the rare one, 2 the soul
  };

  void Add(std::string key, std::string name, std::string group, Section section, int stars, uint32_t mask, std::string_view words) {
    Entry e{std::move(key), std::move(name), std::move(group), section, stars, mask, {}};
    e.words = Low(e.name) + " " + Low(e.group) + " " + Low(words);
    at_[e.key] = entries_.size();
    entries_.push_back(std::move(e));
  }

  static void Put(Page& p, Kind kind, std::string text) { p.push_back({kind, std::move(text), {}, {}, {}, {}, 0}); }
  static void Head(Page& p, std::string text) { Put(p, Kind::kHead, std::move(text)); }
  static void Text(Page& p, std::string text) { Put(p, Kind::kText, std::move(text)); }
  static void Bullet(Page& p, std::string text) { Put(p, Kind::kBullet, std::move(text)); }
  static void Unsure(Page& p, std::string text) { Put(p, Kind::kUnsure, std::move(text)); }
  static void Fact(Page& p, std::string label, std::string value, std::string link = {}) {
    if (!value.empty()) p.push_back({Kind::kFact, std::move(label), std::move(value), std::move(link), {}, {}, 0});
  }
  static Block Table(std::vector<std::string> head) { return {Kind::kTable, {}, {}, {}, std::move(head), {}, 0}; }
  static Block TierTable(const char* first) { return Table({first, "Normal", "Hard", "Hard+", "Legend"}); }

  void Link(Page& p, const std::string& key) const {
    if (const Entry* e = Find(key)) p.push_back({Kind::kLink, e->name, {}, key, {}, {}, e->stars});
  }
  // A key, or nothing if this install has no such page.
  std::string Known(std::string key) const { return Find(key) ? key : std::string(); }
  std::string ChapterKey(int chapter) const { return Known("chapter:" + std::to_string(chapter)); }
  // A body of database_text.h.
  void Body(Page& p, std::string_view body) const {
    for (size_t from = 0; from < body.size();) {
      const size_t to = std::min(body.find('\n', from), body.size());
      const std::string_view line = body.substr(from, to - from);
      from = to + 1;
      const auto after = [&] { return std::string(line.substr(2)); };
      if (line.substr(0, 2) == "# ") Head(p, after());
      else if (line.substr(0, 2) == "- ") Bullet(p, after());
      else if (line.substr(0, 2) == "? ") Unsure(p, after());
      else if (line.substr(0, 2) == "> ") Link(p, after());
      else if (!line.empty()) Text(p, std::string(line));
    }
  }
  Cell ItemCell(int type, int id) const {
    const Item* x = data_.Find(type, id);
    if (!x) return {"?", "", 0};
    return {x->name, Known(KeyOf(*x)), x->rarity};
  }

  // Whose soul it is: the enemy that drops it, else the one with its name, else the boss whose chest has it.
  const Enemy* SoulOf(const Item& x) const {
    if (const auto it = dropped_by_.find(x.gid()); it != dropped_by_.end() && Find(KeyOf(*it->second[0].enemy))) return it->second[0].enemy;
    for (const Enemy& e : data_.enemies) {
      if (e.name == x.name && Find(KeyOf(e))) return &e;
    }
    if (const auto it = chests_of_.find(x.gid()); it != chests_of_.end()) {
      for (const ChestDrop* c : it->second) {
        if (c->kind == 0) return data_.FindEnemy(kChapterInfo[static_cast<size_t>(c->chapter)].boss);
      }
    }
    return nullptr;
  }

  static int BossChapter(const Enemy& e) {
    if (e.boss_of != 0) return e.boss_of;
    return e.code == "x1dr01" || e.code == "DRA3" ? 6 : 0;  // Dracula's other forms
  }

  // ---- Items
  void ItemPage(const Item& x, const View& view, Page& p) const {
    if (!x.desc.empty()) Text(p, x.desc);
    const int owned = view.owned ? view.owned(x.gid()) : -1;
    if (owned >= 0) Fact(p, "You own", std::to_string(owned));
    Fact(p, "Kind", KindOf(x));
    if (x.rarity > 0) Fact(p, "Rarity", std::to_string(x.rarity) + (x.rarity == 1 ? " star" : " stars"));
    Fact(p, "Who can use it", Who(x.mask, listed_));
    if (x.type == kWeapon || x.type == kArmour || x.type == kConsumable) Fact(p, "Price", x.price > 0 ? std::to_string(x.price) + " gold" : "None: it can't be sold");
    if (x.type == kWeapon) Weapon(x, p);
    else if (x.type == kArmour) Armour(x, p);
    else if (x.type == kConsumable) Food(x, p);
    else Skill(x, p);
    Relatives(x, p);
    Sources(x, view, p);
  }

  void Weapon(const Item& x, Page& p) const {
    const bool grows = x.attack_top > x.attack;
    Fact(p, "Attack", std::to_string(x.attack) + (grows ? " to " + std::to_string(x.attack_top) : ""), grows ? "topic:growth" : "topic:damage");
    Fact(p, "Damage kind", Kinds(x.elements), "topic:elements");
    Fact(p, "Can cause", Kinds(x.elements, kElements, kResists), "topic:status");
    if (x.def != 0) Fact(p, "Defense", Signed(x.def));
    Fact(p, "Bonuses", Stats(x.stats, x.hp, x.mp), "topic:stats");
    const bool rafes = x.type == kWeapon && x.mask == Bit(kRafe);
    if (rafes) Bullet(p, "Long reach. His whips don't grow: his cards do that work, and a better whip makes them stronger, too.");
    else if (const GroupText* g = WeaponGroup(x.group)) Bullet(p, g->how);
    if (!rafes && grows && (x.mask & Bit(kRafe)) != 0u) Bullet(p, "In Rafe's hands it stays at the first number.");
    if (grows) Bullet(p, "The first number is without skills, the second with all skills that count at level 9.");
    Bullets(p, kSpecialWeapons, BaseOf(x));
    if ((x.mask & Bit(kSorin)) != 0u && (x.mask & (Bit(1) | Bit(2))) != 0u && x.group != 0) {
      Bullet(p, "Sorin holds it like his own swords: its attack counts, its look doesn't.");
    }
    CommandSpecial(x, p);
  }

  void CommandSpecial(const Item& x, Page& p) const {
    if (x.special < 0) return;
    const uint32_t who = SpecialUsers(x.special) & x.mask;
    if (who == 0u) return;
    Head(p, "Special attack");
    Fact(p, "How to do it", "Roll down, down-forward, forward, then attack", "topic:controls");
    Fact(p, "Who can do it", Who(who, listed_));
    if (static_cast<size_t>(x.special) >= data_.specials.size()) {
      Unsure(p, "The game's table of specials has no numbers for this one, so its power, MP and hits are unknown.");
      return;
    }
    const Special& s = data_.specials[static_cast<size_t>(x.special)];
    // The mod's own number of hits (weapon_special.cpp).
    const bool yamato = x.id == static_cast<int>(kYamatoWeaponId);
    const int hits = yamato ? 6 : s.hits, ticks = yamato ? 6 : s.ticks;
    Fact(p, "Power", std::to_string(s.power) + "% of the weapon's attack" + (hits > 1 ? ", each hit" : ""), "topic:damage");
    Fact(p, "Hits", hits > 1 ? "Up to " + std::to_string(hits) + (ticks > 1 ? ", " + Num(ticks / 60.0, 2) + " seconds apart" : ", at once") : "1");
    Fact(p, "MP", std::to_string(s.cost), "topic:mp");
    Fact(p, "Damage kind", Kinds(s.elements), "topic:elements");
    Fact(p, "Can cause", Kinds(s.elements, kElements, kResists), "topic:status");
    if (x.special == kTwinSpecial) Bullet(p, "Only with the same weapon in both hands.");
  }

  void Armour(const Item& x, Page& p) const {
    if (x.def != 0) Fact(p, "Defense", Signed(x.def), "topic:defense");
    Fact(p, "Bonuses", Stats(x.stats, x.hp, x.mp), "topic:stats");
    std::string good, bad;
    for (size_t i = 0; i < kResists; ++i) {
      if (x.resists[i] == 0) continue;
      std::string& s = x.resists[i] > 0 ? good : bad;
      s += (s.empty() ? "" : ", ") + std::string(kResistNames[i]) + " " + std::to_string(std::abs(x.resists[i])) + "%";
    }
    Fact(p, "Protects from", good, "topic:elements");
    Fact(p, "You take more from", bad, "topic:elements");
    const EffectText effect = Effect(x.effect, x.value);
    if (effect.text.empty()) return;
    Head(p, "Hidden effect");
    Put(p, effect.unsure ? Kind::kUnsure : Kind::kText, effect.text);
    Link(p, "topic:passives");
  }

  void Food(const Item& x, Page& p) const {
    const std::string much = x.amount >= 9999 ? "all" : std::to_string(std::abs(x.amount));
    const char* what = x.use == 1 ? " MP" : x.use == 2 ? " HP and " : " HP";
    std::string gives = much + what + (x.use == 2 ? much + " MP" : "");
    if (x.use <= 2 && x.every > 0) {
      Fact(p, "Gives", gives + " every " + std::to_string(x.every) + " seconds, for " + Minutes(x.seconds));
    } else if (x.use <= 2) {
      Fact(p, x.amount < 0 ? "Takes" : "Gives", gives);
    } else if (x.use == 4) {
      Fact(p, "Revives", "A fallen player");
    }
    Fact(p, x.use == 3 ? "Cures" : "Gives you", Kinds(x.status, kElements, kResists), "topic:status");
    const std::string buff = Stats(x.stats);
    if (!buff.empty()) Fact(p, "Buff", buff + " for " + Minutes(x.seconds), "topic:food");
    if (x.amount < 0) Bullet(p, "Spoiled: this hurts you.");
    if (!buff.empty() || x.every > 0) Bullet(p, "Counts as your one buff: it replaces the one you have.");
    else if (x.use <= 3 && x.amount >= 0) Bullet(p, "Leaves the buff you have alone.");
    if (x.carry > 0 && x.use != 4) Unsure(p, "You can probably take " + std::to_string(x.carry) + " of these into a chapter. The number is in the game's files; we have not tested what it limits.");
  }

  void Skill(const Item& x, Page& p) const {
    uint32_t user = 0;
    for (uint32_t c = 1; c <= kCharacters; ++c) {
      if ((x.mask & Bit(static_cast<int>(c))) != 0u && user == 0u) user = c;
    }
    const auto category = static_cast<uint32_t>(x.type);
    const auto id = static_cast<uint32_t>(x.id);
    const bool past_nine = skill_levels::Has(user, category, id);
    const bool by_copies = skill_levels::ByCopies(category);
    const bool passive = x.type == kSoul && !skill_levels::AttackSoul(id);
    if (x.type == kMartialArt) {
      if (x.id >= 0 && static_cast<size_t>(x.id) < kMartialInputs.size()) Fact(p, "How to do it", kMartialInputs[static_cast<size_t>(x.id)], "topic:martial");
      if (x.power > 0) Fact(p, "Power", std::to_string(x.power) + "% of your weapon's attack", "topic:damage");
    } else if (passive) {
      PassiveSoul(x, p);
    } else if (x.power > 0) {
      Block t = Table({"Level", "1", "5", "9"});
      std::vector<Cell> row = {{"Power", "", 0}};
      for (const int level : {1, 5, 9}) row.push_back({Num(PowerAt(x.power, x.power_top, level)), "", 0});
      if (past_nine) {
        for (const int level : {12, 15}) {
          t.head.push_back(std::to_string(level));
          row.push_back({Num(PowerAt(x.power, x.power_top, level)), "", 0});
        }
      }
      t.rows.push_back(std::move(row));
      p.push_back(std::move(t));
    }
    if (x.cost > 0) Fact(p, "MP", std::to_string(x.cost), "topic:mp");
    Fact(p, "Damage kind", Kinds(x.elements), "topic:elements");
    Fact(p, "Can cause", Kinds(x.elements, kElements, kResists), "topic:status");
    if (x.type == kSoul) {
      Fact(p, "How to use it", passive && x.cost == 0 ? "Equip it as your enchantment soul: it works by itself"
                               : x.soul_kind == 5 || x.soul_kind == 14 || x.soul_kind == 13 || x.soul_kind == 9 || x.soul_kind == 10
                                   ? "Guardian soul: RB" : "B, up + B, forward + B or down + B");
    }
    if (x.type == kMartialArt) {
      Bullet(p, "Learned once from a scroll. It does not level up.");
    } else if (by_copies) {
      if (past_nine) Bullet(p, "Every copy you own is one level. 9 in the original game, 12 with Hard+ unlocked, 15 with Legend.");
      else if (x.type == kSoul && x.copies <= 1) Bullet(p, "One copy is enough.");
      else Bullet(p, "Every copy you own is one level, up to " + std::to_string(x.type == kSoul ? x.copies : 9) + ".");
    } else if (past_nine) {
      Bullet(p, "Levels up as you hit enemies with it. 9 in the original game, 12 with Hard+ unlocked, 15 with Legend.");
    } else {
      Bullet(p, "Has no attack, so it does not level up by use.");
    }
    for (const LevelStep& s : kLevelSteps) {
      if (s.type != x.type || s.id != x.id) continue;
      if (s.text[0] == '?') Unsure(p, s.text + 2);
      else Bullet(p, s.text);
    }
    if (x.power > 0 && !passive && x.type != kMartialArt) Bullet(p, "Power is the base; your INT raises it.");
    std::string growers;
    for (int c = 1; c <= kCharacters; ++c) {
      const auto& list = data_.characters[static_cast<size_t>(c)].grows;
      if ((x.mask & Bit(c)) != 0u && std::find(list.begin(), list.end(), x.gid()) != list.end()) {
        growers += (growers.empty() ? "" : ", ") + std::string(kCharacterNames[static_cast<size_t>(c)]);
      }
    }
    Fact(p, "Also raises weapon attack of", growers, "topic:growth");
    Link(p, x.type == kMartialArt ? "topic:martial" : "topic:skill_levels");
  }

  // What the number of a soul without an attack means; which stat or status it is, only its text says.
  static void PassiveSoul(const Item& x, Page& p) {
    if (x.power_top <= 0) return;
    const std::string low = Low(x.desc);
    const auto range = [&](const char* before, const std::string& after) {
      const auto at = [&](int v) { return before + std::to_string(v) + after; };
      return x.copies > 1 && x.power_top != x.power ? at(x.power) + " with one copy, " + at(x.power_top) + " with " + std::to_string(x.copies) : at(x.power);
    };
    std::string what;
    if (x.soul_kind == 3) {
      for (const char* stat : kStatNames) {
        if (low.find(Low(stat)) != std::string::npos) what = std::string(" ") + stat;
      }
      Fact(p, "Gives", range("+", what), "topic:stats");
    } else if (x.soul_kind == 6) {
      for (size_t i = kElements; i < kResists; ++i) {
        if (low.find(Low(kResistNames[i])) != std::string::npos) what = std::string(" resistance to ") + Low(kResistNames[i]);
      }
      Fact(p, "Gives", range("", "%" + what), "topic:status");
    } else {
      const char* label = x.soul_kind == 7 ? "HP for each hit" : x.soul_kind == 8 ? "Gold for a hit you take" : low.find("mp") != std::string::npos ? "MP recovery" : "HP recovery";
      Fact(p, label, "Step " + range("", ""));
      Unsure(p, "The game's files only have this step. How much one step is worth has not been measured.");
    }
  }

  // The item without its " +1" / " +2".
  static std::string BaseName(const std::string& name) {
    return EndsWith(name, " +1") || EndsWith(name, " +2") ? name.substr(0, name.size() - 3) : name;
  }
  void Relatives(const Item& x, Page& p) const {
    if (x.type != kWeapon && x.type != kArmour) return;
    const std::string base = BaseName(x.name);
    std::vector<const Item*> others;
    for (const Item& o : data_.items) {
      if (o.type == x.type && o.id != x.id && BaseName(o.name) == base && Find(KeyOf(o))) others.push_back(&o);
    }
    if (others.empty()) return;
    Head(p, "Other versions");
    for (const Item* o : others) Link(p, KeyOf(*o));
  }

  // For what a weapon does by its id: the vanilla weapon a +1 / +2 is made from.
  static int BaseOf(const Item& x) {
    const auto id = static_cast<uint32_t>(x.id);
    if (id >= custom_gear::kFirstWeapon && id < custom_gear::kFirstWeapon + custom_gear::kWeaponCount) {
      return static_cast<int>(custom_gear::kBaseWeapon[id - custom_gear::kFirstWeapon]);
    }
    if (id >= custom_gear::kFirstLateWeapon && id < custom_gear::kFirstLateWeapon + custom_gear::kLateWeaponCount) {
      return static_cast<int>(custom_gear::kLateBaseWeapon[id - custom_gear::kFirstLateWeapon]);
    }
    return x.id;
  }
  struct SpecialWeapon {
    int id;
    const char* text;
  };
  static constexpr SpecialWeapon kSpecialWeapons[] = {
      {19, "Its attack grows with your play time."},
      {72, "Its tip follows enemies."},
      {68, "Fires a rocket that explodes."},
      {60, "Swings also send out a slash."},
      {124, "Swings also send out a slash."},
      {120, "Swings also send out a slash."},
      {139, "Swings also send out slashes."},
      {141, "After the slash a wave flies forward."},
      {142, "After the slash a wave flies forward."},
      {static_cast<int>(kYamatoWeaponId), "After the slash a wave flies forward. Its special is the mod's own: six hits, up to four times in a row, also in the air."},
  };
  template <size_t N>
  static void Bullets(Page& p, const SpecialWeapon (&list)[N], int id) {
    for (const SpecialWeapon& s : list) {
      if (s.id == id) Bullet(p, s.text);
    }
  }

  // ---- Where to get it
  static std::string Chance(int low, int high) {
    if (low == high) return Percent(high / 100.0);
    std::string from = Percent(low / 100.0);
    from.pop_back();  // short, for the narrow columns: 1-2.5%
    return from + "-" + Percent(high / 100.0);
  }

  void Sources(const Item& x, const View& view, Page& p) const {
    Head(p, "Where to get it");
    const size_t before = p.size();
    if (x.stock == 1) Bullet(p, "Shop: always, " + std::to_string(x.price) + " gold.");
    if (x.stock == 2) Bullet(p, "Shop: once you have beaten Chapter 6, " + std::to_string(x.price) + " gold.");
    for (int c = 1; c <= kCharacters; ++c) {
      const auto& start = data_.characters[static_cast<size_t>(c)].starts;
      if (std::find(start.begin(), start.end(), x.gid()) != start.end()) Bullet(p, std::string(kCharacterNames[static_cast<size_t>(c)]) + " starts with it.");
    }
    const bool first = std::any_of(std::begin(kFirstSkills), std::end(kFirstSkills), [&](const FirstSkill& s) { return s.type == x.type && s.id == x.id; });
    if (first) Bullet(p, Who(x.mask, listed_) + " has it from the start.");
    for (const Teacher& t : kTeachers) {
      if (t.type != x.type || t.id != x.id) continue;
      Block learn = Table({"Learn it from", "Where"});
      for (const char* code : t.enemies) {
        const Enemy* e = code ? data_.FindEnemy(code) : nullptr;
        const Entry* page = e ? Find(KeyOf(*e)) : nullptr;
        if (page) learn.rows.push_back({{page->name, page->key, 0}, {Places(*e), "", 0}});
      }
      if (learn.rows.empty()) continue;
      p.push_back(std::move(learn));
      Bullet(p, x.type == kSpell ? "Charlotte: hold her book (RB) into the magic it casts." : "Shanoa: hold up near the sign it makes as it casts.");
      Text(p, "Who teaches what is from players' guides; the game's files don't say it.");
    }
    if (x.type == kConsumable && x.id == 22) Bullet(p, "Every blue chest when you play with others.");
    for (const auto& r : rush_loot::kExclusives) {
      if (r.item_type == x.type && r.item_id == x.id) {
        Bullet(p, "Boss Rush only: the chest of the Chapter " + std::to_string(r.chapter) + " boss on " + kTierNames[static_cast<size_t>(r.min_tier)] + ", " +
                      Percent(r.per_10000 / 100.0) + " per run.");
        Link(p, "topic:rush");
      }
    }
    if (const auto it = dropped_by_.find(x.gid()); it != dropped_by_.end()) {
      Block t = Table({"Enemy", "Chance per kill", "Where"});
      for (const Dropper& d : it->second) {
        t.rows.push_back({{d.enemy->name, Known(KeyOf(*d.enemy)), 0}, {Percent(d.enemy->drops[d.which].rate / 10.0), "", 0}, {Places(*d.enemy), "", 0}});
      }
      p.push_back(std::move(t));
      Text(p, "Every point of LCK adds 0.1%. The mod adds 15 LCK on Hard+ and 30 on Legend for these.");
    }
    ChestTable(x, view, p);
    if (p.size() == before) {
      if (x.type >= kSubweapon && x.type <= kMartialArt && !data_.chests.empty()) {
        Bullet(p, Who(x.mask, listed_) + (x.mask & (x.mask - 1) ? " have" : " has") + " it from the start. No chest, shop or enemy gives it.");
      } else {
        Text(p, data_.chests.empty() ? "The list of chest drops could not be read, so this page can't say which chests have it."
                                     : "No chest, shop or enemy in the game's files gives this.");
        if (x.type == kConsumable) Unsure(p, "Food can also lie around in the castle, for example behind walls you can break. Those places are not in this database.");
      }
    }
    Link(p, x.type == kSoul || dropped_by_.count(x.gid()) ? "topic:enemy_drops" : "topic:chests");
  }

  // One line per chapter and chest colour; a column per difficulty.
  void ChestTable(const Item& x, const View& view, Page& p) const {
    const auto it = chests_of_.find(x.gid());
    if (it == chests_of_.end()) return;
    const bool one = view.character > 0 && (x.mask & Bit(view.character)) != 0u;
    struct Odds {
      int low = 0, high = 0, chests = 0;
    };
    std::map<std::pair<int, int>, std::array<Odds, kTiers>> lines;
    for (const ChestDrop* c : it->second) {
      if (one && c->character != view.character) continue;
      Odds& o = lines[{c->chapter, c->kind}][static_cast<size_t>(c->tier)];
      o.low = o.chests == 0 ? c->low : std::min(o.low, c->low);
      o.high = std::max(o.high, c->high);
      o.chests = std::max(o.chests, c->with_item);
    }
    if (lines.empty()) return;
    Block t = TierTable("From");
    for (const auto& [where, odds] : lines) {
      const std::string chapter = "Ch. " + std::to_string(where.first);
      const Enemy* boss = where.second == 0 ? data_.FindEnemy(kChapterInfo[static_cast<size_t>(where.first)].boss) : nullptr;
      std::vector<Cell> row = {boss ? Cell{boss->name + " (" + chapter + ")", Known(KeyOf(*boss)), 0}
                                    : Cell{chapter + " " + kChestKinds[static_cast<size_t>(where.second)], ChapterKey(where.first), 0}};
      for (const Odds& o : odds) {
        row.push_back({o.chests == 0 ? "-" : Chance(o.low, o.high) + (o.chests > 1 ? " x" + std::to_string(o.chests) : ""), "", 0});
      }
      t.rows.push_back(std::move(row));
    }
    p.push_back(std::move(t));
    if (std::any_of(lines.begin(), lines.end(), [](const auto& l) { return std::any_of(l.second.begin(), l.second.end(), [](const Odds& o) { return o.chests > 1; }); })) {
      Bullet(p, "x3: the chapter has three such chests, each with this chance.");
    }
    if (std::any_of(lines.begin(), lines.end(), [](const auto& l) { return l.first.second == 3; })) {
      Bullet(p, "Blue chests have this only when you play alone. With others they hold Water of Life.");
    }
    Text(p, one ? std::string("Chance per chest for ") + kCharacterNames[static_cast<size_t>(view.character)] + ", without LCK."
                : "Chance per chest, without LCK. It differs by character: press Y next to the list to pick yours for the exact number.");
    if (x.type == kWeapon || x.type == kArmour) Text(p, kTierLuckNote);
  }

  // ---- Enemies
  static bool IsCalled(const Enemy& e, size_t chapter) {
    for (const Called& c : kCalled) {
      if (e.code == c.enemy) return std::find(c.chapters.begin(), c.chapters.end(), static_cast<int>(chapter)) != c.chapters.end();
    }
    return false;
  }
  std::string Places(const Enemy& e) const {
    std::string s;
    for (size_t ch = 1; ch <= kChapters; ++ch) {
      const auto& n = e.placed[ch];
      if (IsCalled(e, ch) || std::any_of(n.begin(), n.end(), [](int v) { return v > 0; })) s += (s.empty() ? "Ch. " : ", ") + std::to_string(ch);
    }
    if (s.empty() && BossChapter(e) != 0) s = "Ch. " + std::to_string(BossChapter(e));
    return s.empty() ? "Called by others" : s;
  }

  void EnemyPage(const Enemy* e, const View& view, Page& p) const {
    if (!e) return;
    const int boss = BossChapter(*e);
    if (!e->desc.empty()) Text(p, e->desc);
    Fact(p, "Points", std::to_string(e->score) + " for beating it");
    if (boss != 0) Fact(p, "Boss of", "Chapter " + std::to_string(boss), ChapterKey(boss));
    std::string weak, strong, never;
    for (size_t i = 0; i < kElements; ++i) {
      const int r = e->resists[i];
      if (r == 0) continue;
      std::string& s = r < 0 ? weak : r >= 100 ? never : strong;
      s += (s.empty() ? "" : ", ") + std::string(kResistNames[i]) + (r >= 100 ? "" : " (" + std::string(r < 0 ? "+" : "-") + std::to_string(std::abs(r)) + "%)");
    }
    Fact(p, "Weak to", weak.empty() ? "Nothing" : weak, "topic:elements");
    Fact(p, "Resists", strong, "topic:elements");
    Fact(p, "Immune to", never, "topic:elements");
    std::string status;
    for (size_t i = kElements; i < kResists; ++i) {
      const int chance = -e->resists[i];
      if (chance > 0) status += (status.empty() ? "" : ", ") + std::string(kResistNames[i]) + " " + (chance >= 100 ? "always" : std::to_string(chance) + "%");
    }
    Fact(p, "Can suffer", status.empty() ? "No status effect" : status, "topic:status");
    if (!status.empty()) Unsure(p, "Which of curse, poison and petrify is which: we took their order from the armor table and have not tested it.");

    for (const Teacher& t : kTeachers) {
      if (std::none_of(t.enemies.begin(), t.enemies.end(), [&](const char* code) { return code && e->code == code; })) continue;
      const Item* x = data_.Find(t.type, t.id);
      if (x) Fact(p, t.type == kSpell ? "Charlotte learns" : "Shanoa learns", x->name, Known(KeyOf(*x)));
    }

    Head(p, "Strength");
    Block t = TierTable("Chapter");
    const auto line = [&](size_t ch) {
      std::array<std::vector<Cell>, 3> rows;
      const std::array<const char*, 3> names = {"HP", "Attack", "Defense"};
      const std::array<int, 3> base = {e->hp, e->attack, e->def};
      for (size_t r = 0; r < 3; ++r) {
        rows[r].push_back({(r == 0 ? "Ch. " + std::to_string(ch) + " " : std::string("   ")) + names[r], r == 0 ? ChapterKey(static_cast<int>(ch)) : "", 0});
        for (size_t tier = 0; tier < kTiers; ++tier) {
          const Stage& s = data_.stages[ch][tier];
          const bool here = s.known && (boss != 0 || e->placed[ch][tier] > 0 || IsCalled(*e, ch));
          rows[r].push_back({here ? Num(std::floor(base[r] * s.mult[r + (boss != 0 ? 3 : 0)])) : "-", "", 0});
        }
        t.rows.push_back(std::move(rows[r]));
      }
    };
    bool called = false;
    for (size_t ch = 1; ch <= kChapters; ++ch) {
      const auto& n = e->placed[ch];
      called = called || IsCalled(*e, ch);
      if (static_cast<int>(ch) == boss || IsCalled(*e, ch) || std::any_of(n.begin(), n.end(), [](int v) { return v > 0; })) line(ch);
    }
    if (t.rows.empty()) {
      Text(p, "Has no fixed place in the chapters: other enemies, bosses or chests bring it in. Before the chapter's difficulty: HP " + std::to_string(e->hp) + ", attack " +
                  std::to_string(e->attack) + ", defense " + std::to_string(e->def) + ".");
    } else {
      p.push_back(std::move(t));
      if (boss != 0) Text(p, "These are for playing alone. Every extra player adds 40% HP.");
      if (called) Text(p, "Other enemies, chests or the castle itself bring it in. The chapters are from players' guides; their own lists don't have it.");
      if (e->def >= 250) Bullet(p, "Its body lets almost nothing through. Hit the weak spots: they have values of their own.");
    }
    if (e->mnd > 0) Bullet(p, "MND " + std::to_string(e->mnd) + ": fire, ice, lightning, holy and dark hits do " + Percent(std::min(e->mnd, 256) / 2.56) + " less.");
    else Bullet(p, "MND 0: nothing extra against fire, ice, lightning, holy and dark hits.");

    // A boss drops what the chest gives that appears when it is beaten.
    Head(p, boss != 0 ? "Drops" : "What it drops");
    Block d = Table({"Item", "Chance", "For"});
    constexpr std::array<const char*, 3> kWhich = {"", " (rare)", " (soul)"};
    for (size_t i = 0; i < e->drops.size(); ++i) {
      const Drop& x = e->drops[i];
      const Item* item = data_.Find(x.type, x.id);
      if (!item || x.rate <= 0) continue;
      Cell c = ItemCell(x.type, x.id);
      c.text += kWhich[i];
      d.rows.push_back({std::move(c), {Percent(x.rate / 10.0), "", 0}, {Who(item->mask, listed_), "", 0}});
    }
    if (!d.rows.empty()) p.push_back(std::move(d));
    else if (boss == 0) Text(p, "Nothing.");
    if (boss == 0) {
      Link(p, "topic:enemy_drops");
      return;
    }
    ChestList(boss, 0, view, p);
    Block rush = TierTable("Item");
    for (const auto& r : rush_loot::kExclusives) {
      if (r.chapter != boss || (view.character > 0 && !rush_loot::CanUse(r, view.character)) || !data_.Find(r.item_type, r.item_id)) continue;
      std::vector<Cell> row = {ItemCell(r.item_type, r.item_id)};
      for (int tier = 0; tier < static_cast<int>(kTiers); ++tier) row.push_back({tier < r.min_tier ? "-" : Percent(r.per_10000 / 100.0), "", 0});
      rush.rows.push_back(std::move(row));
    }
    if (has_rafe_) {
      Page cards;
      for (const rafe::BossCard& b : rafe::kBossCards) {
        if (b.boss == e->id && rafe::Usable(b.card)) Link(cards, "card:" + std::to_string(b.card));
      }
      if (!cards.empty()) {
        Head(p, "Rafe's cards");
        for (Block& b : cards) p.push_back(std::move(b));
      }
    }
    if (!rush.rows.empty()) {
      Head(p, "Also drops in Boss Rush");
      p.push_back(std::move(rush));
      Link(p, "topic:rush");
    }
    Link(p, "topic:chests");
  }

  // ---- Chapters
  // What the chests of one colour give, best chance over the characters unless one is picked.
  void ChestList(int chapter, int kind, const View& view, Page& p) const {
    std::map<uint32_t, std::array<int, kTiers>> best;
    std::map<uint32_t, std::pair<int, int>> what;
    for (const ChestDrop& c : data_.chests) {
      if (c.chapter != chapter || c.kind != kind || (view.character > 0 && c.character != view.character)) continue;
      const uint32_t gid = Gid(c.type, c.id);
      int& b = best[gid][static_cast<size_t>(c.tier)];
      b = std::max(b, c.high);
      what[gid] = {c.type, c.id};
    }
    std::vector<uint32_t> order;
    for (const auto& [gid, odds] : best) order.push_back(gid);
    const auto stars = [&](uint32_t gid) {
      const Item* x = data_.Find(what[gid].first, what[gid].second);
      return x ? x->rarity : 0;
    };
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return stars(a) > stars(b); });
    Block t = TierTable("Item");
    for (const uint32_t gid : order) {
      std::vector<Cell> row = {ItemCell(what[gid].first, what[gid].second)};
      for (const int o : best[gid]) row.push_back({o == 0 ? "-" : Percent(o / 100.0), "", 0});
      t.rows.push_back(std::move(row));
    }
    if (t.rows.empty()) {
      Text(p, "None in this chapter.");
      return;
    }
    p.push_back(std::move(t));
    Text(p, view.character > 0 ? std::string("Chance per chest for ") + kCharacterNames[static_cast<size_t>(view.character)] + ", without LCK."
                               : "The best chance any character has. Press Y next to the list to pick yours for the exact number.");
    Text(p, kTierLuckNote);
  }

  void ChapterPage(int ch, const View& view, Page& p) const {
    if (ch < 1 || ch > kChapters) return;
    const auto chapter = static_cast<size_t>(ch);
    const Enemy* boss = data_.FindEnemy(kChapterInfo[chapter].boss);
    if (boss) Fact(p, "Boss", boss->name, KeyOf(*boss));
    Head(p, "How strong it is");
    Block m = TierTable("Times the base number");
    constexpr std::array<const char*, 6> kNames = {"Enemies: HP", "Enemies: attack", "Enemies: defense", "Boss: HP", "Boss: attack", "Boss: defense"};
    for (size_t i = 0; i < kNames.size(); ++i) {
      std::vector<Cell> row = {{kNames[i], "", 0}};
      for (size_t t = 0; t < kTiers; ++t) {
        const Stage& s = data_.stages[chapter][t];
        row.push_back({s.known ? "x" + Num(s.mult[i], 2) : "-", "", 0});
      }
      m.rows.push_back(std::move(row));
    }
    p.push_back(std::move(m));

    Head(p, "Enemies here");
    Block t = TierTable("How many");
    for (const Enemy& e : data_.enemies) {
      const auto& n = e.placed[chapter];
      if (e.boss_of == ch || std::all_of(n.begin(), n.end(), [](int v) { return v == 0; })) continue;
      std::vector<Cell> row = {{e.name, Known(KeyOf(e)), 0}};
      for (const int v : n) row.push_back({v == 0 ? "-" : std::to_string(v), "", 0});
      t.rows.push_back(std::move(row));
    }
    p.push_back(std::move(t));
    Text(p, "Some places call new enemies again and again; those are not counted here.");
    constexpr std::array<const char*, 6> kTitles = {"Boss chest", "Purple chests", "Green chests", "Blue chests (alone; with others: Water of Life)", "Brown chests", "Red chests"};
    for (size_t kind = 0; kind < kTitles.size(); ++kind) {
      Head(p, kTitles[kind]);
      ChestList(ch, static_cast<int>(kind), view, p);
    }
    Link(p, "topic:chests");
    Link(p, "topic:tiers");
  }

  // ---- Characters
  void CharacterPage(int id, Page& p) const {
    if (id < 1 || id > kCharacters || data_.characters[static_cast<size_t>(id)].id == 0) return;
    const Character& c = data_.characters[static_cast<size_t>(id)];
    const Guide& g = kGuides[static_cast<size_t>(id)];
    Text(p, std::string(g.title) + ".");
    Body(p, g.play);
    Head(p, "Starting numbers");
    Fact(p, "Health and magic", std::to_string(c.hp) + " HP, " + std::to_string(c.mp) + " MP");
    std::string stats;
    for (size_t i = 0; i < c.stats.size(); ++i) stats += (stats.empty() ? "" : ", ") + std::string(kStatNames[i]) + " " + std::to_string(c.stats[i]);
    Fact(p, "Stats", stats, "topic:stats");
    Text(p, "These never grow by themselves. Gear, food and skills do the rest.");

    Head(p, "Starts with");
    for (const uint32_t gid : c.starts) LinkGid(gid, p);
    std::map<std::string, int> weapons;
    std::vector<const Item*> only, skills;
    int all = 0;
    for (const Item& x : data_.items) {
      if ((x.mask & Bit(id)) == 0u || !Find(KeyOf(x))) continue;
      const bool gear = x.type == kWeapon || x.type == kArmour;
      if (x.type == kWeapon) {
        ++weapons[KindOf(x)];
        ++all;
      }
      if (gear && x.mask == Bit(id)) only.push_back(&x);
      if (x.type >= kSubweapon && x.type <= kMartialArt) skills.push_back(&x);
    }
    Head(p, "Weapons: " + std::to_string(all));
    for (const auto& [name, n] : weapons) Bullet(p, name + ": " + std::to_string(n));
    if (id == kSorin) {
      Head(p, "Moves");
      Link(p, "moves:sorin");
    }
    if (id == kRafe) {
      Head(p, "Moves and cards");
      Link(p, "moves:rafe");
      for (int i = 0; i < rafe::kCards; ++i) Link(p, "card:" + std::to_string(i));
    }
    if (!skills.empty()) {
      Head(p, "Skills: " + std::to_string(skills.size()));
      for (const Item* x : skills) Link(p, KeyOf(*x));
    }
    if (!c.grows.empty() && id != kSorin) {
      Head(p, "What raises the weapon's attack");
      if (c.grows.size() > 12u) {
        Text(p, std::to_string(c.grows.size()) + " of this character's skills count. Each skill's page says so.");
      } else {
        for (const uint32_t gid : c.grows) LinkGid(gid, p);
        if (id == 3 || id == 4 || id == 5 || id == 6 || id == 7 || id == 9 || id == 10) Text(p, "The mod counts the character's other skills too, past the old maximum.");
      }
      Link(p, "topic:growth");
    }
    Head(p, "Dual crushes");
    for (size_t i = 0; i < data_.crushes.size() && id != kSorin; ++i) {
      if (data_.crushes[i].first == 0u || ((data_.crushes[i].first | data_.crushes[i].second) & Bit(id)) != 0u) Link(p, "crush:" + std::to_string(i));
    }
    if (id == kSorin) Text(p, "Sorin has one of his own with every partner.");
    Link(p, "topic:dual_crush");
    if (!only.empty()) {
      Head(p, "Gear nobody else can use: " + std::to_string(only.size()));
      for (const Item* x : only) Link(p, KeyOf(*x));
    }
  }
  void LinkGid(uint32_t gid, Page& p) const {
    for (const Item& x : data_.items) {
      if (x.gid() == gid && (p.empty() || p.back().link != KeyOf(x))) Link(p, KeyOf(x));  // Soma holds two of the same
    }
  }

  void CrushPage(size_t i, Page& p) const {
    if (i >= data_.crushes.size()) return;
    const Crush& c = data_.crushes[i];
    Text(p, c.desc);
    if (c.first != 0u) {
      Fact(p, "One of these", Who(c.first));
      Fact(p, "with one of these", Who(c.second));
    } else {
      Fact(p, "Who can do it", "Every pair that has no attack of its own in this list");
      Text(p, std::string(has_rafe_ ? "Pairs with Simon, Fuma or Rafe" : "Pairs with Simon or Fuma") + " do this one, too. Every pair with Sorin does his own attack instead.");
    }
    Fact(p, "MP", std::to_string(c.cost) + " from each of you", "topic:mp");
    Fact(p, "Power of each hit", std::to_string(c.power));
    Fact(p, "Damage kind", c.elements != 0u ? Kinds(c.elements) : "None: no weakness or resistance counts", "topic:elements");
    Link(p, "topic:dual_crush");
  }

  // The same words as F6 > Character > Sorin's Moves.
  void SorinPage(const View& view, Page& p) const {
    Block t = Table({"Button", "Move", "Cost", "What it does"});
    for (const auto& m : sorin::movelist::Moves(view.counter)) t.rows.push_back({{m.input, "", 0}, {m.name, "", 0}, {m.cost.empty() ? "-" : m.cost, "", 0}, {m.what, "", 0}});
    p.push_back(std::move(t));
    for (const std::string& s : sorin::movelist::InputNotes()) Bullet(p, s);
    Head(p, "Focus");
    for (const std::string& s : sorin::movelist::FocusNotes()) Bullet(p, s);
    Head(p, "What each sword changes");
    Text(p, sorin::movelist::kSwordNote);
    Block w = Table({"Sword", "Draw damage", "Time to glint", "Reach", "MP back"});
    for (const auto& s : sorin::movelist::Swords()) {
      const auto percent = [](int v) { return Cell{std::to_string(v) + "%", "", 0}; };
      w.rows.push_back({{s.names, "", 0}, percent(s.traits.power_pct), percent(s.traits.charge_pct), percent(s.traits.reach_pct), {std::to_string(s.traits.perfect_mp), "", 0}});
    }
    p.push_back(std::move(w));
    Link(p, "char:12");
  }

  // ---- Rafe's cards: the same words as F6 > Character > Rafe's Cards
  void RafePage(Page& p) const {
    Block t = Table({"Button", "Move", "Cost", "What it does"});
    for (const auto& m : rafe::movelist::Moves()) t.rows.push_back({{m.input, "", 0}, {m.name, "", 0}, {m.cost.empty() ? "-" : m.cost, "", 0}, {m.what, "", 0}});
    p.push_back(std::move(t));
    for (const std::string& s : rafe::movelist::Notes()) Bullet(p, s);
    Head(p, "The cards");
    for (int i = 0; i < rafe::kCards; ++i) Link(p, "card:" + std::to_string(i));
    Link(p, "char:13");
  }
  const Enemy* CardBoss(int card) const {
    for (const Enemy& e : data_.enemies) {
      if (e.id == rafe::BossOf(card)) return &e;
    }
    return nullptr;
  }
  void CardPage(int card, Page& p) const {
    if (card < 0 || card >= rafe::kCards) return;
    const rafe::Arcana arcana = rafe::ArcanaOfCard(card);
    const rafe::Suit suit = rafe::SuitOfCard(card);
    Text(p, OneLine(rafe::kInfo[card].text));
    Fact(p, "Kind", rafe::Is(arcana) ? "Arcana: says what the move is" : "Suit: gives the move its element");
    Fact(p, "Who can use it", kCharacterNames[kRafe]);
    Fact(p, "Button", rafe::Is(arcana) ? rafe::movelist::kInput[arcana] : "RB next, Y previous Suit");
    if (rafe::Is(suit)) Fact(p, "Damage kind", Kinds(1u << rafe::ElementBit(suit)), "topic:elements");
    Fact(p, "Levels", "One for each copy, up to " + std::to_string(rafe::kMostCopies) + ". Each past the first: " + rafe::movelist::Pct(rafe::kPowerPerCopy) + " more damage");
    Head(p, "Its pairs");
    Block t = Table({"With", "MP", "Damage", "What it does"});
    for (int i = 0; i < (rafe::Is(arcana) ? static_cast<int>(rafe::kSuits) : static_cast<int>(rafe::kArcanas)); ++i) {
      const rafe::Arcana a = rafe::Is(arcana) ? arcana : static_cast<rafe::Arcana>(i);
      const rafe::Suit s = rafe::Is(suit) ? suit : static_cast<rafe::Suit>(i);
      const int other = rafe::Is(arcana) ? rafe::CardOf(s) : rafe::CardOf(a);
      const rafe::Pair& pair = rafe::kPairs[a][s];
      const auto number = [&](std::string v) { return Cell{pair.ready ? std::move(v) : std::string("-"), "", 0}; };
      t.rows.push_back({{rafe::kInfo[other].name, "card:" + std::to_string(other), 0}, number(Num(pair.mp)), number(rafe::movelist::Times(pair.power)),
                        {rafe::movelist::PairText(a, s), "", 0}});
    }
    p.push_back(std::move(t));
    Head(p, "Where to get it");
    const Enemy* boss = CardBoss(card);
    for (const std::string& s : rafe::movelist::SourcesOf(card, boss ? boss->name : "Its boss")) Bullet(p, s);
    if (boss) Link(p, KeyOf(*boss));
    Link(p, "moves:rafe");
  }

  // ---- What a section holds
  void SectionPage(size_t section, Page& p) const {
    if (section >= kSectionNames.size()) return;
    Text(p, kSectionTexts[section]);
    const auto in = [&](const Entry& e) { return static_cast<size_t>(e.section) == section; };
    Fact(p, "Pages", std::to_string(std::count_if(entries_.begin(), entries_.end(), in)));
    const std::vector<std::string> groups = Groups(static_cast<int>(section));
    if (!groups.empty()) Head(p, "In here");
    for (const std::string& g : groups) {
      Bullet(p, g + ": " + std::to_string(std::count_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return in(e) && e.group == g; })));
    }
  }

  // ---- Topics
  void TopicPage(const std::string& key, const View& view, Page& p) const {
    for (const Topic& t : kTopics) {
      if (key != t.key) continue;
      Body(p, t.body);
      if (key == "martial") {
        for (const int who : {3, 5, 4, 9}) {
          Block moves = Table({"Move", "How to do it"});
          for (size_t i = 0; i < kMartialInputs.size(); ++i) {
            const Item* x = data_.Find(kMartialArt, static_cast<int>(i));
            if (x && (x->mask & Bit(who)) != 0u) moves.rows.push_back({ItemCell(x->type, x->id), {kMartialInputs[i], "", 0}});
          }
          if (moves.rows.empty()) continue;
          Head(p, kCharacterNames[static_cast<size_t>(who)]);
          p.push_back(std::move(moves));
        }
      }
      if (key == "cards") {
        for (const card_rewards::Step& s : card_rewards::kSteps) Bullet(p, std::to_string(s.cards) + " blue cards: " + s.text);
        Link(p, "topic:tiers");
      }
      if (key == "options" && !view.options.empty()) {
        Head(p, "Set right now");
        for (const auto& [name, value] : view.options) Fact(p, name, value);
      }
      if (key == "passives") {
        Head(p, "Every piece with a hidden effect");
        for (const Item& x : data_.items) {
          if (x.type == kArmour && !Effect(x.effect, x.value).text.empty()) Link(p, KeyOf(x));
        }
      }
      return;
    }
  }

  Data data_;
  bool has_sorin_ = false, has_rafe_ = false;
  uint32_t listed_ = kEveryone;
  std::vector<Entry> entries_;
  std::map<std::string, size_t> at_;
  std::map<uint32_t, std::vector<const ChestDrop*>> chests_of_;
  std::map<uint32_t, std::vector<Dropper>> dropped_by_;
};

}  // namespace harmony::database
