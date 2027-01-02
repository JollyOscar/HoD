// The game's and the mod's achievements: see achievements.h. The list and its rules are in achievements_core.h.

#include "generated/default/harmonyrecomp_init.h"

#include "achievements.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/util/xdbf_utils.h>
#include <rex/system/xmemory.h>
#include <rex/ui/immediate_drawer.h>

#include "card_sound.h"
#include "cards.h"
#include "cards_core.h"
#include "guest_mem.h"
#include "hero_achievements_core.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "png_core.h"
#include "practice.h"
#include "run_stats.h"
#include "safe_file.h"
#include "skill_levels.h"
#include "rafe_cards.h"
#include "sorin_moves.h"
#include "stage_flow.h"
#include "testbot.h"
#include "tier_records.h"
#include "ui_layout.h"
#include "yamato_id.h"

extern "C" REX_FUNC(__imp__sub_82227480);  // UnlockAward(id 1..12): the game's one way to unlock an achievement

namespace harmony::achievements {
namespace {

using Clock = std::chrono::steady_clock;

// ---- The game's save (SaveManager + 4120) -------------------------------------------------------
constexpr uint32_t kSave = 0x82933588u, kData = kSave + 4120u;
constexpr uint32_t kItems = kData + 1000u;  // a byte per item: copies in the upper half, 2 = has been owned
constexpr uint32_t kItemCount = 8331u;
constexpr uint32_t kXp = kData + (2446u - 50u) * 4u, kXpPerCharacter = 50u;
constexpr uint32_t kGold = kData + 9332u, kKills = kData + 9400u, kKillGroups = 16u;
constexpr uint32_t kEnemyKills = kData + 3520u * 4u, kEnemies = 256u;
constexpr uint32_t kSoulCount = 90u;

struct Enemy {
  const char* codename;
  uint32_t Facts::*kills;
};
constexpr Enemy kEnemyNames[] = {{"harpy", &Facts::harpies}, {"oferia", &Facts::frozen_shades}, {"syoku", &Facts::plants},
                                 {"eye", &Facts::eyes}};

// ---- State ---------------------------------------------------------------------------------------
struct Popup {
  Id id = Id::kFirstCard;
  int count = 0;  // more than one at once: only how many and their points
  int points = 0;
  Clock::time_point since{};
};
struct Words {
  std::string name, goal;
};

std::mutex g_mutex;  // guards everything up to the atomics
Saved g_saved;
Facts g_facts;
std::filesystem::path g_path, g_log_path, g_game_root;
std::array<Words, kGameCount> g_words;  // from the player's game files
bool g_words_read = false;
std::deque<Popup> g_popups;
Run g_run;
SorinStage g_sorin;  // the local Sorin in this stage
HeroStage g_hero;    // the local player, whoever it is
uint32_t g_boss_down = 0;  // the last boss counted as beaten without One Draw: his killing hit is told right after
Clock::time_point g_boss_down_at{};
Rush g_stage_rush;  // the run the stage belongs to
bool g_stage_god = false, g_stage_warped = false;
bool g_ready = false;  // the save has been read
std::atomic<bool> g_has_sorin{false}, g_has_rafe{false};  // this install lists him (game thread writes, the lists read)
Clock::time_point g_menu_at{}, g_next{};

std::array<std::atomic<bool>, kCount> g_has{};
std::atomic<bool> g_popup_on{true}, g_sound_on{true};

// UI thread only
rex::ui::ImmediateDrawer* g_drawer = nullptr;
std::array<std::unique_ptr<rex::ui::ImmediateTexture>, kGameCount> g_pictures;
bool g_pictures_read = false;

constexpr uint32_t kPlayerIsLocal = 2352u;  // of a player object

double Seconds() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

std::string Today() {
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &now);
#else
  localtime_r(&now, &tm);
#endif
  char text[16];
  return std::strftime(text, sizeof(text), "%Y-%m-%d", &tm) ? text : "2026-01-01";
}

void SaveLocked() {
  if (!safe_file::Write(g_path, FileText(g_saved))) REXLOG_ERROR("[achievements] could not save {}", g_path.string());
}

void LoadLocked() {
  std::ifstream in(g_path, std::ios::binary);
  if (!in) return;
  try {
    const auto file = toml::parse(in, std::string_view("mod_achievements.toml"));
    g_saved.counted = file["counted_old_progress"].value_or(false);
    Record& r = g_saved.record;
    if (const auto* list = file["progress"]["cleared"].as_array()) {
      for (size_t i = 0; i < list->size() && i < r.cleared.size(); ++i) {
        r.cleared[i] = static_cast<uint32_t>((*list)[i].value_or(int64_t{0})) & kAllChapters;
      }
    }
    r.cast = static_cast<uint32_t>(file["progress"]["cast"].value_or(int64_t{0}));
    r.endless_bosses = static_cast<int>(file["progress"]["endless_bosses"].value_or(int64_t{0}));
    r.boss_rush = file["progress"]["boss_rush"].value_or(false);
    g_saved.heroes_counted = file["counted_characters"].value_or(false);
    if (const auto* heroes = file["progress"]["cleared_by"].as_array()) {
      for (size_t i = 0; i < heroes->size() && i < r.heroes.size(); ++i) {
        const auto* tiers = (*heroes)[i].as_array();
        for (size_t t = 0; tiers && t < tiers->size() && t < 4; ++t) {
          r.heroes[i][t] = static_cast<uint32_t>((*tiers)[t].value_or(int64_t{0})) & kAllChapters;
        }
      }
    }
    for (const Info& info : kInfos) g_saved.dates[Index(info.id)] = file["unlocked"][info.key].value_or(std::string());
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[achievements] mod_achievements.toml can't be read, starting again: {}", err.what());
    in.close();
    safe_file::KeepUnreadable(g_path);
    g_saved = {};
  }
}

const char* NameLocked(Id id) {
  return IsGames(id) && !g_words[Index(id)].name.empty() ? g_words[Index(id)].name.c_str() : Of(id).name;
}
const char* GoalLocked(Id id) {
  // The game's own text for Boned asks for five skeletons.
  return IsGames(id) && id != Id::kBoned && !g_words[Index(id)].goal.empty() ? g_words[Index(id)].goal.c_str() : Of(id).goal;
}

// Unlocks what is still locked of these. One pop-up each, or a single one for old progress and for many at once.
void UnlockLocked(const Set& earned, bool old_progress) {
  if (practice::Active()) return;  // nothing counts there
  constexpr int kOneByOne = 3;
  std::vector<Id> fresh;
  int points = 0;
  for (const Info& info : kInfos) {
    if (!earned[Index(info.id)] || g_saved.Has(info.id)) continue;
    fresh.push_back(info.id);
    points += info.points;
    g_saved.dates[Index(info.id)] = Today();
    g_has[Index(info.id)].store(true, std::memory_order_relaxed);
    REXLOG_INFO("[achievements] unlocked {}: {}{}", info.key, NameLocked(info.id), old_progress ? " (from before)" : "");
  }
  if (fresh.empty()) return;
  SaveLocked();
  const int count = static_cast<int>(fresh.size());
  if (count > kOneByOne || (old_progress && count > 1)) {
    g_popups.push_back({fresh.back(), count, points, {}});
    return;
  }
  for (const Id id : fresh) g_popups.push_back({id, 1, Of(id).points, {}});
}

// ---- Facts from the save ------------------------------------------------------------------------

// How often the game has counted this enemy as beaten. Its place in the list is only known once the game has read its
// enemy tables.
uint32_t EnemyKills(PPCContext& ctx, uint8_t* base, size_t which) {
  static std::array<uint32_t, std::size(kEnemyNames)> places{};  // + 1; game thread only
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(32);
  if (places[which] == 0u && buffer) {
    std::strncpy(REX_KERNEL_MEMORY()->TranslateVirtual<char*>(buffer), kEnemyNames[which].codename, 31);
    const PPCContext saved = ctx;
    ctx.r3.u64 = buffer;
    sub_8224B910(ctx, base);
    const uint32_t place = ctx.r3.u32;
    ctx = saved;
    if (place < kEnemies) {
      places[which] = place + 1u;
      REXLOG_INFO("[achievements] {} is enemy {}", kEnemyNames[which].codename, place);
    }
  }
  return places[which] ? REX_LOAD_U32(kEnemyKills + 4u * (places[which] - 1u)) : 0u;
}

Facts ReadFacts(PPCContext& ctx, uint8_t* base) {
  namespace sl = harmony::skill_levels;
  Facts f;
  const auto item = [&](uint32_t gid) { return gid > 0u && gid < kItemCount ? REX_LOAD_U8(kItems + gid) : uint8_t{0}; };
  const auto had = [&](uint32_t gid) { return (item(gid) >> 4) != 0 || (item(gid) & 2u) != 0u; };
  const auto level = [&](uint32_t character, uint32_t category, uint32_t id) {
    return sl::ByCopies(category) ? item(sl::GidOf({category, id})) >> 4
                                  : LevelOfXp(REX_LOAD_U32(kXp + 4u * (character * kXpPerCharacter + id)));
  };
  for (uint32_t i = 0; i < kKillGroups; ++i) f.kills += REX_LOAD_U32(kKills + 4u * i);
  f.gold = REX_LOAD_U32(kGold);
  for (uint32_t gid = 1; gid < kItemCount; ++gid) f.item_types += (item(gid) & 2u) ? 1u : 0u;
  for (size_t i = 0; i < std::size(kEnemyNames); ++i) f.*kEnemyNames[i].kills = EnemyKills(ctx, base, i);
  for (uint32_t id = 0; id < kSoulCount; ++id) f.souls += had(sl::GidOf({sl::kSoul, id})) ? 1 : 0;
  for (uint32_t id = 0; id < 26; ++id) f.spells += had(sl::GidOf({sl::kSpell, id})) ? 1 : 0;
  for (uint32_t id = 0; id < 3; ++id) f.spirits += level(8, sl::kSpirit, id) >= sl::kGameMax ? 1 : 0;
  for (uint32_t character = 1; character <= 11; ++character) {
    for (uint32_t category = sl::kSubweapon; category <= sl::kBeast; ++category) {
      for (uint32_t id = 0; id < (sl::ByCopies(category) ? kSoulCount : kXpPerCharacter); ++id) {
        if (sl::Has(character, category, id)) f.top_skill = std::max(f.top_skill, level(character, category, id));
      }
    }
  }
  for (const SkillList& list : kFullPower) {
    int done = 0, all = 0;
    for (uint32_t id = 0; id < 32; ++id) {
      if (!(list.ids >> id & 1u)) continue;
      ++all;
      done += level(list.character, list.category, id) >= sl::kGameMax ? 1 : 0;
    }
    if (f.skills_all == 0 || done * f.skills_all > f.skills_done * all) {
      f.skills_done = done;
      f.skills_all = all;
      f.skills_of = list.character;
    }
  }
  static std::vector<uint32_t> plus_items;
  if (plus_items.empty()) plus_items = extras::PlusItems();
  f.plus_item = std::any_of(plus_items.begin(), plus_items.end(), had);
  f.yamato = had(extras::ItemGlobalId(3, static_cast<int>(kYamatoWeaponId)));
  f.cards = cards::OwnedCount();
  for (const auto& card : cards::kCards) {
    ++f.all_cards;
    if (card.kind != cards::Kind::kBoss) continue;
    ++f.all_gold_cards;
    f.gold_cards += cards::Owns(card.enemy_id) ? 1 : 0;
  }
  return f;
}

// Once: chapters, runs and characters from before the mod kept a record of its own. These can't tell God Mode.
Record OldRecord(uint8_t* base, const std::filesystem::path& log_path) {
  Record r;
  r.cleared[2] = mod_tiers::HardPlusClearedMask() & kAllChapters;
  r.cleared[3] = mod_tiers::LegendClearedMask() & kAllChapters;
  for (int tier = 0; tier < 4; ++tier) {
    for (int chapter = 1; chapter <= kChapters; ++chapter) {
      const auto best = tier_records::Best(base, chapter, tier);
      if (best.time > 0 && best.time < tier_records::kNoTime) r.cleared[static_cast<size_t>(tier)] |= Bit(chapter);
    }
    const auto run = extras::BestRun(1, kChapters, tier);
    r.endless_bosses = std::max(r.endless_bosses, run.endless_bosses);
    r.boss_rush = r.boss_rush || run.boss_rush_ms > 0u;
  }
  std::array<const char*, 13> names{};
  for (size_t i = 0; i < names.size(); ++i) names[i] = run_stats::CharacterName(static_cast<int>(i));
  std::ifstream in(log_path, std::ios::binary);
  std::ostringstream text;
  if (in) text << in.rdbuf();
  r.cast = CastFromLog(text.str(), names.data(), static_cast<int>(names.size()));
  r.heroes = HeroesFromLog(text.str(), names.data(), static_cast<int>(names.size()));
  return r;
}

void Refresh(PPCContext& ctx, uint8_t* base) {
  Facts facts = ReadFacts(ctx, base);
  std::filesystem::path log_path;
  {
    std::lock_guard lock(g_mutex);
    if (!g_saved.counted || !g_saved.heroes_counted) log_path = g_log_path;
  }
  // A save without anything in it is a new one, or hasn't been read yet: look again.
  const bool count = !log_path.empty() && (facts.kills > 0u || facts.gold > 0u || facts.item_types > 0u);
  const Record old = count ? OldRecord(base, log_path) : Record{};
  std::lock_guard lock(g_mutex);
  if (count) {
    Record& r = g_saved.record;
    for (size_t i = 0; i < r.heroes.size(); ++i) {
      for (size_t t = 0; t < 4; ++t) r.heroes[i][t] |= old.heroes[i][t];
    }
    g_saved.heroes_counted = true;
    REXLOG_INFO("[achievements] chapters each character has cleared before: read from the stage log");
  }
  if (count && !g_saved.counted) {
    Record& r = g_saved.record;
    for (size_t i = 0; i < r.cleared.size(); ++i) r.cleared[i] |= old.cleared[i];
    r.cast |= old.cast;
    r.endless_bosses = std::max(r.endless_bosses, old.endless_bosses);
    r.boss_rush = r.boss_rush || old.boss_rush;
    g_saved.counted = true;
    REXLOG_INFO("[achievements] old progress: cleared {:#x} {:#x} {:#x} {:#x}, characters {:#x}, Endless {}, Boss Rush {}",
                r.cleared[0], r.cleared[1], r.cleared[2], r.cleared[3], r.cast, r.endless_bosses, r.boss_rush);
  }
  if (count) SaveLocked();
  facts.record = g_saved.record;
  g_facts = facts;
  UnlockLocked(Reached(facts), count);
}

// ---- The game's own words -------------------------------------------------------------------------

// Its picture letters or anything the mod's font can't show: ours are used then.
bool Showable(const std::string& s) {
  for (size_t i = 0; i < s.size(); ++i) {
    const auto c = static_cast<uint8_t>(s[i]);
    if (c >= 0x80 && c != 0xC2 && c != 0xC3 && (c & 0xC0) != 0x80) return false;
    if (c < 0x20) return false;
  }
  return !s.empty();
}

void ReadWords() {
  std::array<Words, kGameCount> words;
  int found = 0;
  const auto db = REX_KERNEL_STATE()->title_xdbf();
  if (db.is_valid()) {
    uint32_t language = 1;
    try {
      language = static_cast<uint32_t>(std::stoul(rex::cvar::GetFlagByName("user_language")));
    } catch (...) {  // not a number: English
    }
    const auto shown = db.GetExistingLanguage(static_cast<rex::system::XLanguage>(language));
    for (const auto& entry : db.GetAchievements()) {
      const uint32_t id = static_cast<uint16_t>(entry.id);
      if (id < 1u || id > kGameCount) continue;
      Words w{db.GetStringTableEntry(shown, entry.label_id), db.GetStringTableEntry(shown, entry.unachieved_id)};
      if (testbot::Active()) {
        REXLOG_INFO("[test] game achievement {}: {} points, {} | {}", id, static_cast<uint16_t>(entry.gamerscore), w.name, w.goal);
      }
      if (!Showable(w.name) || !Showable(w.goal)) continue;
      words[id - 1u] = std::move(w);
      ++found;
    }
  }
  REXLOG_INFO("[achievements] {} of the game's {} names read from its files", found, kGameCount);
  std::lock_guard lock(g_mutex);
  g_words = std::move(words);
}

void ReadPictures() {
  g_pictures_read = true;
  if (!g_drawer) return;
  std::filesystem::path root;
  {
    std::lock_guard lock(g_mutex);
    root = g_game_root;
  }
  int found = 0;
  for (size_t i = 0; i < kGameCount; ++i) {
    char name[24];
    std::snprintf(name, sizeof(name), "x_rslt%02d.png", static_cast<int>(i) + 1);
    std::ifstream in(root / name, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto picture = png::Read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    if (picture.w == 0) continue;
    g_pictures[i] = g_drawer->CreateTexture(picture.w, picture.h, rex::ui::ImmediateTextureFilter::kLinear, false,
                                            picture.rgba.data());
    found += g_pictures[i] ? 1 : 0;
  }
  REXLOG_INFO("[achievements] {} of the game's {} pictures read from its files", found, kGameCount);
}

// ---- Pictures of the mod's own ------------------------------------------------------------------------

constexpr int kSymbolSize = 11;
constexpr const char* kSymbols[][kSymbolSize] = {
    {"...........", "..#######..", "..#.....#..", "..#..#..#..", "..#.###.#..", "..#######..", "..#.###.#..", "..#..#..#..",
     "..#.....#..", "..#######..", "..........."},  // card
    {"...........", "....###....", "....###....", "....###....", ".#########.", ".#########.", ".#########.", "....###....",
     "....###....", "....###....", "..........."},  // plus
    {"#.#.#.#.#.#", "###########", ".#########.", "..###.###..", "..##...##..", "..##...##..", "..#######..", "..###.###..",
     "..##...##..", ".###...###.", "###########"},  // tower
    {"..#######..", ".#########.", "###########", "##..###..##", "##...#...##", "##..###..##", ".####.####.", "..#######..",
     "..#.#.#.#..", "..#.#.#.#..", "..........."},  // skull
    {"....####...", "..#####....", ".####......", ".###.......", "####.......", "####.......", "####.......", ".###......#",
     ".#####..##.", "..#######..", "....####..."},  // moon
    {"...........", "#..........", "###........", "#####...##.", "#########..", ".########..", ".#######...", "..#.####...",
     "....#.##...", "......#....", "..........."},  // wing
    {"...#####...", ".##.....##.", ".#...#...#.", "#....#....#", "#....#....#", "#....###..#", "#.........#", "#.........#",
     ".#.......#.", ".##.....##.", "...#####..."},  // clock
    {".....#.....", ".....##....", "....###....", "...####.#..", "..#####.##.", "..#########", ".##########", ".####..####",
     ".###....###", "..##....##.", "...######.."},  // soul
    {"...........", ".###...###.", "#####.#####", "###########", "###########", "###########", ".#########.", "..#######..",
     "...#####...", "....###....", ".....#....."},  // heart
    {"...........", "..##...##..", ".####.####.", ".####.####.", "..##...##..", ".####.####.", "###########", "###########",
     "###########", "###########", "..........."},  // people
    {".........##", "........###", ".......###.", "......###..", ".....###...", ".#..###....", ".#####.....", "..###......",
     ".####......", "###.##.....", "##........."},  // sword
    {"...........", "#....#....#", "##..###..##", "##..###..##", "###.###.###", "###########", "###########", "###########",
     "...........", "###########", "###########"},  // crown
};
static_assert(std::size(kSymbols) == static_cast<size_t>(Symbol::kCrown) + 1u);

void DrawMedal(ImDrawList* draw, const Info& info, ImVec2 at, float size, bool locked) {
  struct Metal {
    ImU32 rim, face, mark;
  };
  constexpr Metal kBronze{IM_COL32(116, 66, 34, 255), IM_COL32(196, 126, 76, 255), IM_COL32(74, 36, 16, 255)};
  constexpr Metal kSilver{IM_COL32(92, 98, 112, 255), IM_COL32(186, 194, 208, 255), IM_COL32(48, 52, 64, 255)};
  constexpr Metal kGold{IM_COL32(142, 96, 22, 255), IM_COL32(240, 196, 84, 255), IM_COL32(98, 56, 8, 255)};
  constexpr Metal kGrey{IM_COL32(44, 44, 52, 255), IM_COL32(72, 72, 82, 255), IM_COL32(40, 40, 48, 255)};
  const Metal& m = locked ? kGrey : info.points >= 20 ? kGold : info.points >= 15 ? kSilver : kBronze;
  const ImVec2 c(at.x + size * 0.5f, at.y + size * 0.5f);
  draw->AddCircleFilled(c, size * 0.5f, m.rim, 40);
  draw->AddCircleFilled(c, size * 0.44f, m.face, 40);
  const float px = size * 0.56f / static_cast<float>(kSymbolSize), left = at.x + size * 0.22f, top = at.y + size * 0.22f;
  for (int y = 0; y < kSymbolSize; ++y) {
    const char* line = kSymbols[static_cast<size_t>(info.symbol)][y];
    for (int x = 0; x < kSymbolSize;) {
      int end = x + 1;
      while (end < kSymbolSize && line[end] == line[x]) ++end;
      if (line[x] == '#') {
        const auto edge = [&](float from, int n) { return std::round(from + px * static_cast<float>(n)); };
        draw->AddRectFilled({edge(left, x), edge(top, y)}, {edge(left, end), edge(top, y + 1)}, m.mark);
      }
      x = end;
    }
  }
}

const char* AuraName(const Info& info) {
  const auto* look = card_aura::FindLook(info.aura);
  return look ? look->name : nullptr;
}

constexpr ImVec4 kGoldText(1.0f, 0.86f, 0.35f, 1.0f), kGreenText(0.55f, 0.95f, 0.65f, 1.0f), kDim(0.62f, 0.62f, 0.68f, 1.0f);

void DrawRow(Id id, float width) {
  const Row row = RowOf(id);
  const bool locked = row.date.empty();
  const float line = ImGui::GetTextLineHeightWithSpacing(), pad = line * 0.35f, icon = line * 3.0f;
  const float text_x = icon + pad * 3.0f, wrap = width - text_x - pad;
  const float goal_h = ImGui::CalcTextSize(row.goal.c_str(), nullptr, false, wrap).y;
  const char* aura = AuraName(*row.info);
  const float height = std::max(icon, line * 2.2f + goal_h) + pad * 2.0f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::PushID(static_cast<int>(id));
  // An item of its own, so that a controller can go down the list
  ImGui::Selectable("##row", false, ImGuiSelectableFlags_None, ImVec2(width, height));
  ImGui::PopID();
  auto* draw = ImGui::GetWindowDrawList();
  DrawIcon(draw, id, {p.x + pad, p.y + pad}, icon, locked);
  const ImU32 bright = ImGui::GetColorU32(locked ? ImVec4(0.78f, 0.78f, 0.82f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
  auto* font = ImGui::GetFont();
  const float size = ImGui::GetFontSize();
  float y = p.y + pad;
  const std::string head = row.name + "  " + std::to_string(row.info->points);
  draw->AddText({p.x + text_x, y}, locked ? bright : ImGui::GetColorU32(kGoldText), head.c_str());
  y += line;
  draw->AddText(font, size, {p.x + text_x, y}, bright, row.goal.c_str(), nullptr, wrap);
  y += goal_h + line * 0.1f;
  std::string foot = locked ? row.progress : "Unlocked " + row.date;
  if (aura) foot += (foot.empty() ? "" : "   ") + std::string("Aura: ") + aura;
  draw->AddText({p.x + text_x, y}, ImGui::GetColorU32(locked ? kDim : kGreenText), foot.c_str());
  if (locked && !row.progress.empty()) {  // a thin line under the row
    const float left = p.x + text_x, bottom = p.y + height - pad * 0.4f, long_w = std::min(wrap, line * 16.0f);
    draw->AddRectFilled({left, bottom - 3.0f}, {left + long_w, bottom}, IM_COL32(60, 60, 72, 255));
    draw->AddRectFilled({left, bottom - 3.0f}, {left + long_w * row.part, bottom}, IM_COL32(240, 196, 84, 255));
  }
}

// Rafe's cards (rafe_cards.h tells, on the game thread and for this PC's player only).
void OnPair(rafe::Arcana arcana, rafe::Suit suit) {
  std::lock_guard lock(g_mutex);
  g_hero.OnCast(PairSkill(arcana, suit));
}
void OnPairHit(rafe::Arcana arcana, rafe::Suit suit, uint32_t) {
  const bool god = mod_tiers::GodModeSetting();
  std::lock_guard lock(g_mutex);
  const Set earned = g_hero.OnSkillHit(kRafeCharacter, PairSkill(arcana, suit), Seconds());
  if (!god) UnlockLocked(earned, false);
}

}  // namespace

// ---- Interface -----------------------------------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_achievements.toml";
  g_log_path = user_data_root / "hrmod" / "run_stats.tsv";
  g_game_root = !game_data_root.empty() ? game_data_root : user_data_root.parent_path() / "game" / "assets";
  LoadLocked();
  for (const Info& info : kInfos) g_has[Index(info.id)].store(g_saved.Has(info.id), std::memory_order_relaxed);
  rafe_cards::g_on_pair = &OnPair;
  rafe_cards::g_on_pair_hit = &OnPairHit;
}

void InitUi(rex::ui::ImmediateDrawer* drawer) { g_drawer = drawer; }

void Shutdown() {
  for (auto& picture : g_pictures) picture.reset();
  g_drawer = nullptr;
}

bool Has(Id id) { return g_has[Index(id)].load(std::memory_order_relaxed); }
bool UnlocksAura(int aura) {
  const Info* info = ForAura(aura);
  return info && Has(info->id);
}

void OnMainLoopTick(PPCContext& ctx, uint8_t* base) {
  const auto now = Clock::now();
  const bool in_stage = stage_flow::IsInStage(), god = in_stage && mod_tiers::GodModeSetting();
  const Rush rush = in_stage ? extras::RushNow() : Rush{};
  g_has_sorin.store(extras::HasSorin(), std::memory_order_relaxed);
  g_has_rafe.store(extras::HasRafe(), std::memory_order_relaxed);
  bool read_words = false;
  {
    std::lock_guard lock(g_mutex);
    g_stage_god = g_stage_god || god;
    if (rush.active) g_stage_rush = rush;  // the host's end of the run can reach a guest before the stage ends here
    if (!g_ready) {
      // The game reads the save on its way to the main menu.
      if (g_menu_at == Clock::time_point{} && stage_flow::IsOnMainMenu()) g_menu_at = now;
      g_ready = in_stage || (g_menu_at != Clock::time_point{} && now - g_menu_at > std::chrono::seconds(2));
    }
    if (!g_ready || now < g_next) return;
    g_next = now + std::chrono::seconds(1);
    read_words = !std::exchange(g_words_read, true);
  }
  if (read_words) ReadWords();
  Refresh(ctx, base);
}

void OnStageStarted(int tier) {
  std::lock_guard lock(g_mutex);
  g_stage_god = g_stage_warped = false;
  g_stage_rush = {};
  g_sorin.OnStageStarted();
  g_hero.OnStageStarted(tier);
  g_boss_down = 0;
}

void OnStageEnded(const StageEnd& end) {
  const bool god = mod_tiers::GodModeSetting();
  const Rush rush = extras::RushNow();
  std::lock_guard lock(g_mutex);
  g_stage_god = g_stage_god || god;
  const Rush& run = rush.active ? rush : g_stage_rush;
  const Record before = g_saved.record;
  g_run.OnStageEnd(run, end.chapter, end.cleared, end.ended_by_mod, g_stage_god, &g_saved.record);
  Set earned;
  if (end.cleared) {
    const Clear clear{end.chapter, end.tier, end.character, end.deaths, end.heals, end.ms, g_stage_warped, g_stage_god};
    earned = OnClear(clear, &g_saved.record) | g_sorin.OnClear(clear) | g_hero.OnClear(clear);
  }
  REXLOG_INFO("[achievements] stage over: chapter {} tier {} character {} cleared {} deaths {} heals {} {} ms{}{}{}", end.chapter,
              end.tier, end.character, end.cleared, end.deaths, end.heals, end.ms, g_stage_warped ? ", warped" : "",
              g_stage_god ? ", God Mode" : "", run.active ? (run.endless ? ", Endless" : ", Boss Rush") : "");
  if (end.character == kSorinCharacter) {
    REXLOG_INFO("[achievements] Sorin's stage: best run of perfect draws {}, normal swings {}", g_sorin.Best(),
                g_sorin.Swung() ? "yes" : "none");
  }
  if (g_saved.record != before) SaveLocked();
  UnlockLocked(earned, false);
}

void OnBossWarp() {
  std::lock_guard lock(g_mutex);
  g_stage_warped = true;
}

void OnBossDownAmongSkeletons() {
  Set earned;
  earned.set(Index(Id::kBoned));
  std::lock_guard lock(g_mutex);
  UnlockLocked(earned, false);
}

void OnBossDown(uint32_t enemy) {
  const auto last = sorin_moves::LastLocalHitOn(enemy);  // before our lock: never call another module under it
  if (mod_tiers::GodModeSetting()) return;
  if (testbot::Active()) {
    REXLOG_INFO("[test] sorin boss down {:#x}: his last hit {:.2f} s before, perfect {}", enemy, last.ago, last.perfect);
  }
  std::lock_guard lock(g_mutex);
  if (!FinishedByPerfectDraw(last.ago, last.perfect)) {
    g_boss_down = enemy;
    g_boss_down_at = Clock::now();
    return;
  }
  Set earned;
  earned.set(Index(Id::kOneDraw));
  UnlockLocked(earned, false);
}

void OnCast(uint32_t request_kind, uint32_t id) {
  const skill_levels::Item skill{skill_levels::CategoryOfRequest(request_kind), id};
  if (skill.category == 0u) return;
  if (testbot::Active()) REXLOG_INFO("[test] hero cast category={} id={}", skill.category, skill.id);
  std::lock_guard lock(g_mutex);
  g_hero.OnCast(skill);
}

void OnSkillHit(uint32_t attacker, uint32_t kind, uint32_t id) {
  const uint32_t player = guest::PlayerOfHandle(attacker);
  if (player == 0u || guest::U32(player + kPlayerIsLocal) != 1u) return;
  const int hero = extras::ActiveCharId();
  // Skills that level by copies are left out: their shots can carry another skill's name.
  if (skill_levels::CategoryOfHit(static_cast<uint32_t>(hero), kind, id) == 0u) return;
  const auto skill = skill_levels::SkillOf(static_cast<uint32_t>(hero), kind, id);
  const bool god = mod_tiers::GodModeSetting();
  std::lock_guard lock(g_mutex);
  const Set earned = g_hero.OnSkillHit(hero, skill, Seconds());
  if (testbot::Active()) REXLOG_INFO("[test] hero skill hit category={} id={} earned={}", skill.category, skill.id, earned.count());
  if (!god) UnlockLocked(earned, false);
}

void OnAttack(uint32_t enemy, bool mine) {
  const bool boss = cards::IsBoss(enemy);
  std::lock_guard lock(g_mutex);
  g_hero.OnAttack(enemy, mine, boss, Seconds());
}

void OnHurt() {
  std::lock_guard lock(g_mutex);
  g_hero.OnHurt(Seconds());
}

void OnKill(uint32_t enemy, bool boss) {
  const int hero = extras::ActiveCharId();
  const bool god = mod_tiers::GodModeSetting();
  std::lock_guard lock(g_mutex);
  const Set earned = g_hero.OnKill(hero, enemy, boss, Seconds());
  if (testbot::Active()) REXLOG_INFO("[test] hero kill {:#x} boss={} earned={}", enemy, boss, earned.count());
  if (!god) UnlockLocked(earned, false);
}

void OnSorinPerfectHit(uint32_t enemy) {
  if (mod_tiers::GodModeSetting()) return;
  std::lock_guard lock(g_mutex);
  if (!WasKillingHit(g_boss_down, std::chrono::duration<float>(Clock::now() - g_boss_down_at).count(), enemy)) return;
  g_boss_down = 0;
  if (testbot::Active()) REXLOG_INFO("[test] sorin boss down {:#x}: by this perfect cut", enemy);
  Set earned;
  earned.set(Index(Id::kOneDraw));
  UnlockLocked(earned, false);
}

void OnSorinDraw(bool perfect) {
  std::lock_guard lock(g_mutex);
  g_sorin.OnDraw(perfect);
}

void OnSorinPerfectLanded() {
  const bool god = mod_tiers::GodModeSetting();
  std::lock_guard lock(g_mutex);
  const Set earned = g_sorin.OnPerfectLanded();
  if (testbot::Active()) REXLOG_INFO("[test] sorin perfect landed: {} in a row", g_sorin.Streak());
  if (!god) UnlockLocked(earned, false);
}

void OnSorinHurt() {
  std::lock_guard lock(g_mutex);
  g_sorin.OnHurt();
}

void OnSorinSwing() {
  std::lock_guard lock(g_mutex);
  if (testbot::Active() && !g_sorin.Swung()) REXLOG_INFO("[test] sorin normal swing: Nothing to Discuss is off for this stage");
  g_sorin.OnSwing();
}

bool Listed(Id id) {
  const int hero = Of(id).hero;
  if (hero != kSorinCharacter && hero != kRafeCharacter) return true;
  return (hero == kSorinCharacter ? g_has_sorin : g_has_rafe).load(std::memory_order_relaxed) || Has(id);
}

Row RowOf(Id id) {
  std::lock_guard lock(g_mutex);
  const Info& info = Of(id);
  Row row{&info, NameLocked(id), GoalLocked(id), DateText(g_saved.dates[Index(id)]), {}, 0.0f};
  if (!row.goal.empty() && row.goal.back() != '.') row.goal += '.';  // as the game's own texts
  const Progress p = ProgressOf(id, g_facts);
  row.progress = ProgressText(info, p);
  if (id == Id::kFullPower && g_facts.skills_done > 0) row.progress += std::string(" (") + run_stats::CharacterName(static_cast<int>(g_facts.skills_of)) + ")";
  if (p.goal > 0) row.part = std::min(1.0f, static_cast<float>(p.now) / static_cast<float>(p.goal));
  return row;
}

void DrawIcon(ImDrawList* draw, Id id, ImVec2 at, float size, bool locked) {
  if (!g_pictures_read) ReadPictures();
  if (IsGames(id) && g_pictures[Index(id)]) {
    draw->AddImage(reinterpret_cast<ImTextureID>(g_pictures[Index(id)].get()), at, {at.x + size, at.y + size}, {0, 0}, {1, 1},
                   locked ? IM_COL32(90, 90, 100, 255) : IM_COL32_WHITE);
    return;
  }
  DrawMedal(draw, Of(id), at, size, locked);
}

void DrawPanel() {
  int have = 0, points = 0, all_points = 0;
  int listed = 0;
  for (const Info& info : kInfos) {
    if (!Listed(info.id)) continue;
    ++listed;
    all_points += info.points;
    if (!Has(info.id)) continue;
    ++have;
    points += info.points;
  }
  ImGui::TextColored(kGoldText, "%d of %d unlocked, %d of %d points", have, listed, points, all_points);
  ImGui::Separator();
  const float scale = ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase;  // a child starts at the normal size
  if (ImGui::BeginChild("##achievement_list", ImVec2(0.0f, 0.0f), ImGuiChildFlags_NavFlattened)) {
    ImGui::SetWindowFontScale(scale);
    const float width = ImGui::GetContentRegionAvail().x;
    const auto section = [&](std::string title, const auto& belongs) {
      std::transform(title.begin(), title.end(), title.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
      bool any = false;
      for (const Info& info : kInfos) {
        if (!belongs(info) || !Listed(info.id)) continue;
        if (!std::exchange(any, true)) ImGui::TextDisabled("%s", title.c_str());
        DrawRow(info.id, width);
      }
      if (any) ImGui::Spacing();
    };
    section("The game's own", [](const Info& i) { return IsGames(i.id); });
    section("Expansion Mod", [](const Info& i) { return !IsGames(i.id) && i.hero == 0; });
    for (int hero = 1; hero <= kHeroes; ++hero) {
      section(run_stats::CharacterName(hero), [hero](const Info& i) { return i.hero == hero; });
    }
  }
  ImGui::EndChild();
}

void Draw() {
  constexpr float kShow = 5.0f, kFade = 0.5f;
  Popup popup;
  std::string name;
  {
    std::lock_guard lock(g_mutex);
    const auto now = Clock::now();
    if (!g_popups.empty() && g_popups.front().since != Clock::time_point{} &&
        now - g_popups.front().since > std::chrono::duration<float>(kShow)) {
      g_popups.pop_front();
    }
    if (g_popups.empty()) return;
    Popup& front = g_popups.front();
    if (front.since == Clock::time_point{}) {
      front.since = now;
      if (SoundEnabled()) card_sound::PlayAchievement();
    }
    popup = front;
    name = NameLocked(popup.id);
  }
  if (!PopupEnabled()) return;
  const float age = std::chrono::duration<float>(Clock::now() - popup.since).count();
  const float alpha = std::clamp(std::min(age / 0.2f, (kShow - age) / kFade), 0.0f, 1.0f);
  constexpr const char* kOverlay = "##hrmod_achievement";
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowBgAlpha(0.82f * alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_AlwaysAutoResize;
  if (ui_layout::Begin(kOverlay, {screen.x * 0.5f, screen.y * 0.74f}, {0.5f, 1.0f}, kFlags)) {
    // The mod's text is small on a big screen: twice as large from 1080p on, times the player's own size for it.
    const float scale = ui_layout::Scale(kOverlay) * std::clamp(std::round(screen.y / 540.0f), 1.0f, 4.0f);
    ImGui::SetWindowFontScale(scale);
    const float icon = 48.0f * scale;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    // The window's own fade doesn't reach a texture's or a medal's colours, so the picture goes with the box.
    if (alpha > 0.5f) DrawIcon(ImGui::GetWindowDrawList(), popup.id, at, icon, false);
    ImGui::Dummy({icon, icon});
    ImGui::SameLine(0.0f, 12.0f * scale);
    ImGui::BeginGroup();
    if (popup.count > 1) {
      ImGui::TextColored(kGoldText, "%d achievements unlocked", popup.count);
      ImGui::Text("%d points for what you have already done", popup.points);
      ImGui::TextColored(kDim, "See Achievements in the main menu");
    } else {
      ImGui::TextColored(kGoldText, "Achievement unlocked");
      ImGui::Text("%s  %d", name.c_str(), popup.points);
      if (const char* aura = AuraName(Of(popup.id))) ImGui::TextColored(kGreenText, "New aura: %s", aura);
    }
    ImGui::EndGroup();
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

bool PopupEnabled() { return g_popup_on.load(std::memory_order_relaxed); }
void SetPopupEnabled(bool on) { g_popup_on.store(on, std::memory_order_relaxed); }
bool SoundEnabled() { return g_sound_on.load(std::memory_order_relaxed); }
void SetSoundEnabled(bool on) { g_sound_on.store(on, std::memory_order_relaxed); }

void ShowTestPopup() {
  std::lock_guard lock(g_mutex);
  if (g_popups.empty()) g_popups.push_back({Id::kHalfADeck, 1, Of(Id::kHalfADeck).points, {}});
}

void TestUnlock(const std::string& key) {
  if (!testbot::Active()) return;
  Set earned;
  for (const Info& info : kInfos) earned[Index(info.id)] = key == info.key;
  std::lock_guard lock(g_mutex);
  UnlockLocked(earned, false);
}

std::string TestDescribe() {
  std::lock_guard lock(g_mutex);
  std::string have;
  std::string used;
  for (const auto& [category, id] : g_hero.UsedSkills()) used += (used.empty() ? "" : ",") + std::to_string(category) + ":" + std::to_string(id);
  for (const Info& info : kInfos) {
    if (g_saved.Has(info.id)) have += std::string(have.empty() ? "" : ",") + info.key;
  }
  const Facts& f = g_facts;
  return "unlocked=[" + have + "] counted=" + (g_saved.counted ? "1" : "0") + " kills=" + std::to_string(f.kills) +
         " gold=" + std::to_string(f.gold) + " types=" + std::to_string(f.item_types) + " harpy=" + std::to_string(f.harpies) +
         " shade=" + std::to_string(f.frozen_shades) + " plant=" + std::to_string(f.plants) + " eye=" + std::to_string(f.eyes) +
         " souls=" + std::to_string(f.souls) + " top=" + std::to_string(f.top_skill) + " power=" + std::to_string(f.skills_done) + "/" +
         std::to_string(f.skills_all) + " cards=" + std::to_string(f.cards) + " endless=" + std::to_string(f.record.endless_bosses) +
         " sorin_streak=" + std::to_string(g_sorin.Streak()) + " sorin_swung=" + (g_sorin.Swung() ? "1" : "0") +
         " spells=" + std::to_string(f.spells) + " spirits=" + std::to_string(f.spirits) + " used=" + (used.empty() ? "-" : used) +
         " has_sorin=" + (g_has_sorin.load(std::memory_order_relaxed) ? "1" : "0");
}

}  // namespace harmony::achievements

// The game does nothing here in some states (sub_82227480 itself checks them), so neither do we.
REX_HOOK_RAW(sub_82227480) {
  using namespace harmony::achievements;
  const uint32_t id = ctx.r3.u32;
  const bool counts = REX_LOAD_U8(kSave + 19280u) == 0u && REX_LOAD_U8(kSave + 4040u) == 0u &&
                      static_cast<int32_t>(REX_LOAD_U32(kSave + 4u)) >= 0;
  __imp__sub_82227480(ctx, base);
  if (!counts || id < 1u || id > kGameCount || Has(static_cast<Id>(id - 1u))) return;
  Set earned;
  earned.set(id - 1u);
  std::lock_guard lock(g_mutex);
  UnlockLocked(earned, false);
}
