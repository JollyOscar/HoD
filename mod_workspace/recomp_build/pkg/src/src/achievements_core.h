// Achievements: the list, what each one needs, which aura it unlocks and the text of the saved file.
// No game code in here (offline test: tools/tests/achievements_core_test.cpp).

#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "card_aura_core.h"
#include "skill_levels_core.h"

namespace harmony::achievements {

// The first twelve are the game's own, in the order of its ids 1 to 12.
enum class Id : uint8_t {
  kLifeguard, kSlickKick, kBoneColdJustice, kGrimSynergy, kPoeticJustice, kVampireHunter, kGrasshopper, kBoned, kPackRat,
  kDeepPockets, kSlaughtervania, kHunterLegend,
  kFirstCard, kPlusOne, kBeyondHard, kBossRusher, kEndlessNight, kClippedWings, kColdSnap, kWeedKiller, kStaringContest,
  kStormTheCastle, kDeathsDoor, kCherryBlossomRoad, kGoldCollector, kPastTheLimit, kUntouchableLegend, kHalfADeck, kSoulKeeper,
  kToughBlood, kFullCast, kFullPower, kLivingLegend, kSleepless, kJudgment, kFullDeck, kLordOfTheCastle,
  kOneDraw, kUnbroken, kNothingToDiscuss,  // Sorin's
  // Each character's own, in the order of the character ids (rules: hero_achievements_core.h)
  kPowerOfDominance, kMyOwnMan, kGoodbyeFather, kDarkRepertoire, kTwiceBuried, kFullToolbox, kPaperCut, kOutOfTheFrame,
  k1999, kUntouchedByTime, kGrandCross, kDieMonster, kHolyDownpour, kAllegro, kGlyphScholar, kLightsOut, kDominus,
  kShowOff, kBookworm, kNoTimeToHeal, kBelnadesMagic, kChainLightning, kHighPriestess, kFourFriends, kHereKitty, kChildsPlay,
  kBackTo1986, kNothingButTheWhip, kNintendoHard, kFamilyBusiness, kStarShower, kTheLastBrother,
  kFullSpread, kFinalReading, kThirteenthCard,  // Rafe's
  kCount
};
constexpr size_t kCount = static_cast<size_t>(Id::kCount), kGameCount = 12;
using Set = std::bitset<kCount>;

constexpr size_t Index(Id id) { return static_cast<size_t>(id); }
constexpr bool IsGames(Id id) { return Index(id) < kGameCount; }
constexpr int GameId(Id id) { return static_cast<int>(id) + 1; }  // as sub_82227480 and the picture files count

// The little picture of one of the mod's own.
enum class Symbol : uint8_t { kCard, kPlus, kTower, kSkull, kMoon, kWing, kClock, kSoul, kHeart, kPeople, kSword, kCrown };

struct Info {
  Id id;
  const char* key;   // in the saved file: never change one
  const char* name;  // of the game's own: used only when the player's game files don't tell
  const char* goal;
  int points;
  int aura;          // card_aura::Id it unlocks, 0 = none
  const char* unit;  // of the progress, null = done or not
  Symbol symbol = Symbol::kSword;
  int hero = 0;      // the character it belongs to: it has a heading of its own in the list. 0 = everybody's
};

using Aura = card_aura::Id;
constexpr int A(Aura aura) { return static_cast<int>(aura); }

constexpr Info kInfos[] = {
    {Id::kLifeguard, "game_1", "Lifeguard", "Revive a fallen teammate", 10, 0, nullptr},
    {Id::kSlickKick, "game_2", "Slick Kick", "Finish a boss with a slide", 10, A(Aura::kEcho), nullptr},
    {Id::kBoneColdJustice, "game_3", "Bone Cold Justice", "Kill an enemy with a Skeleton's own bone", 10, 0, nullptr},
    {Id::kGrimSynergy, "game_4", "Grim Synergy", "Finish a boss with a Dual Crush", 10, 0, nullptr},
    {Id::kPoeticJustice, "game_5", "Poetic Justice", "Defeat a teammate the enemy has charmed", 15, 0, nullptr},
    {Id::kVampireHunter, "game_6", "Vampire Hunter", "Beat Dracula on Normal", 15, A(Aura::kBats), nullptr},
    {Id::kGrasshopper, "game_7", "Grasshopper", "30 jump kicks without touching the ground", 20, 0, nullptr},
    {Id::kBoned, "game_8", "Boned", "Beat a boss while the rest of your party are skeletons", 20, A(Aura::kChains), nullptr},
    {Id::kPackRat, "game_9", "Pack Rat", "Collect 300 different item types", 20, 0, "item types"},
    {Id::kDeepPockets, "game_10", "Wicked Deep Pockets", "Hold 1,000,000 gold", 20, 0, "gold"},
    {Id::kSlaughtervania, "game_11", "Slaughtervania", "10,000 kills, all characters together", 20, A(Aura::kSkulls), "kills"},
    {Id::kHunterLegend, "game_12", "Hunter Legend", "Beat Dracula on Hard", 30, A(Aura::kMoon), nullptr},

    {Id::kFirstCard, "first_card", "First Card", "Get any enemy card", 5, 0, nullptr, Symbol::kCard},
    {Id::kPlusOne, "plus_one", "Plus One", "Get any +1 or +2 item", 5, A(Aura::kOutline), nullptr, Symbol::kPlus},
    {Id::kBeyondHard, "beyond_hard", "Beyond Hard", "Clear Chapter 6 on Hard+", 10, 0, nullptr, Symbol::kTower},
    {Id::kBossRusher, "boss_rusher", "Boss Rusher", "Finish a Boss Rush through all 11 chapters", 10, A(Aura::kClock), nullptr,
     Symbol::kSkull},
    {Id::kEndlessNight, "endless_night", "Endless Night", "Beat 10 bosses in one Endless run", 10, A(Aura::kCandles), "bosses",
     Symbol::kMoon},
    {Id::kClippedWings, "clipped_wings", "Clipped Wings", "Defeat 100 Harpies", 10, A(Aura::kRavens), "Harpies", Symbol::kWing},
    {Id::kColdSnap, "cold_snap", "Cold Snap", "Defeat 40 Frozen Shades", 10, A(Aura::kFrost), "Frozen Shades", Symbol::kSkull},
    {Id::kWeedKiller, "weed_killer", "Weed Killer", "Defeat 40 Man-eating Plants", 10, A(Aura::kRoses), "Man-eating Plants",
     Symbol::kSkull},
    {Id::kStaringContest, "staring_contest", "Staring Contest", "Defeat 50 Peeping Eyes", 10, A(Aura::kEyes), "Peeping Eyes",
     Symbol::kSkull},
    {Id::kStormTheCastle, "storm_the_castle", "Storm the Castle", "Clear a chapter in under 5 minutes, without a boss warp", 10,
     A(Aura::kStorm), nullptr, Symbol::kClock},
    {Id::kDeathsDoor, "deaths_door", "Death's Door", "Beat Death on Hard or higher", 10, A(Aura::kHands), nullptr, Symbol::kSkull},
    {Id::kCherryBlossomRoad, "cherry_blossom_road", "Cherry Blossom Road", "Clear Chapter 11", 10, A(Aura::kSakura), nullptr,
     Symbol::kTower},
    {Id::kGoldCollector, "gold_collector", "Gold Collector", "Get every gold boss card", 15, A(Aura::kSun), "gold cards",
     Symbol::kCard},
    {Id::kPastTheLimit, "past_the_limit", "Past the Limit", "Get a subweapon, spell or soul to level 15", 15, 0, "levels",
     Symbol::kPlus},
    {Id::kUntouchableLegend, "untouchable_legend", "Untouchable Legend", "Clear a chapter on Legend without dying", 15,
     A(Aura::kSparks), nullptr, Symbol::kHeart},
    {Id::kHalfADeck, "half_a_deck", "Half a Deck", "Get 46 of the 92 enemy cards", 15, A(Aura::kCards), "cards", Symbol::kCard},
    {Id::kSoulKeeper, "soul_keeper", "Soul Keeper", "Collect 25 different souls with Soma", 15, A(Aura::kWisps), "souls",
     Symbol::kSoul, 1},
    {Id::kToughBlood, "tough_blood", "Tough Blood", "Clear a chapter on Hard or higher without healing items", 15,
     A(Aura::kRibbon), nullptr, Symbol::kHeart},
    {Id::kFullCast, "full_cast", "Full Cast", "Clear chapters with 6 different characters", 15, A(Aura::kMusic), "characters",
     Symbol::kPeople},
    {Id::kFullPower, "full_power", "Full Power",
     "Get all spells or subweapons of one character to level 9 (not Soma, Yoko, Maria, Getsu Fuma or Sorin)", 15,
     A(Aura::kEnergy), "skills", Symbol::kPlus},
    {Id::kLivingLegend, "living_legend", "Living Legend", "Clear Chapter 6 on Legend", 20, A(Aura::kRunes), nullptr,
     Symbol::kTower},
    {Id::kSleepless, "sleepless", "Sleepless", "Beat 20 bosses in one Endless run", 20, A(Aura::kStars), "bosses", Symbol::kMoon},
    {Id::kJudgment, "judgment", "Judgment", "Get the Yamato", 20, 0, nullptr, Symbol::kSword},
    {Id::kFullDeck, "full_deck", "Full Deck", "Get all 92 enemy cards", 30, 0, "cards", Symbol::kCard},
    {Id::kLordOfTheCastle, "lord_of_the_castle", "Lord of the Castle", "Clear all 11 chapters on Legend", 30, A(Aura::kGlass),
     "chapters", Symbol::kCrown},

    // Sorin's own. Every count, time and point here is a proposal for Dennis (his balance, issue #141).
    {Id::kOneDraw, "one_draw", "One Draw", "As Sorin, finish a boss with a perfect draw", 10, 0, nullptr, Symbol::kSword, 12},
    {Id::kUnbroken, "unbroken", "Unbroken", "As Sorin, land 5 perfect draws in a row without being hit", 15, 0, nullptr,
     Symbol::kHeart, 12},
    {Id::kNothingToDiscuss, "nothing_to_discuss", "Nothing to Discuss",
     "As Sorin, clear a chapter on Hard+ or Legend without a single normal sword swing", 20, A(Aura::kSwords), nullptr, Symbol::kSword, 12},

    // Everybody else's own: 45 points for each character, like Sorin's (Soul Keeper is Soma's third).
    {Id::kPowerOfDominance, "power_of_dominance", "Power of Dominance",
     "As Soma, attack with 4 different souls in one chapter and clear it", 10, 0, nullptr, Symbol::kSoul, 1},
    {Id::kMyOwnMan, "my_own_man", "My Own Man", "As Soma, beat Dracula on Hard+ or Legend without attacking with a soul", 20, A(Aura::kRift),
     nullptr, Symbol::kSword, 1},
    {Id::kGoodbyeFather, "goodbye_father", "Goodbye, Father", "As Alucard, beat Dracula", 10, 0, nullptr, Symbol::kMoon, 2},
    {Id::kDarkRepertoire, "dark_repertoire", "Dark Repertoire",
     "As Alucard, use Summon Spirit, Hellfire and Tetra Spirit in one chapter and clear it", 15, A(Aura::kShade), nullptr, Symbol::kSoul, 2},
    {Id::kTwiceBuried, "twice_buried", "Twice Buried", "As Alucard, beat both Dracula and The Count on Hard+ or Legend", 20, A(Aura::kAfterimage),
     "beaten", Symbol::kSkull, 2},
    {Id::kFullToolbox, "full_toolbox", "Full Toolbox",
     "As Jonathan, use 4 different subweapons in one chapter and clear it", 10, 0, nullptr, Symbol::kPlus, 3},
    {Id::kPaperCut, "paper_cut", "Paper Cut", "As Jonathan, finish a boss with the Paper Airplane", 15, 0, nullptr, Symbol::kWing, 3},
    {Id::kOutOfTheFrame, "out_of_the_frame", "Out of the Frame", "As Jonathan, beat Brauner on Hard+ or Legend without dying", 20, 0,
     nullptr, Symbol::kHeart, 3},
    {Id::k1999, "1999", "1999", "As Julius, beat Dracula on Hard or higher", 10, 0, nullptr, Symbol::kMoon, 4},
    {Id::kUntouchedByTime, "untouched_by_time", "Untouched by Time",
     "As Julius, beat a boss on Hard or higher without losing HP in the fight", 15, 0, nullptr, Symbol::kHeart, 4},
    {Id::kGrandCross, "grand_cross", "Grand Cross", "As Julius, finish a boss on Hard+ or Legend with the Cross", 20, A(Aura::kCross), nullptr,
     Symbol::kPlus, 4},
    {Id::kDieMonster, "die_monster", "Die, Monster", "As Richter, beat Dracula", 10, 0, nullptr, Symbol::kMoon, 5},
    {Id::kHolyDownpour, "holy_downpour", "Holy Downpour", "As Richter, kill 4 enemies with one Holy Water", 15, 0, nullptr,
     Symbol::kSkull, 5},
    {Id::kAllegro, "allegro", "Allegro",
     "As Richter, clear a chapter on Hard+ or Legend in under 5 minutes, without a boss warp", 20, A(Aura::kAblaze), nullptr, Symbol::kClock, 5},
    {Id::kGlyphScholar, "glyph_scholar", "Glyph Scholar", "As Shanoa, attack with 4 different glyphs in one chapter and clear it", 10,
     0, nullptr, Symbol::kPlus, 6},
    {Id::kLightsOut, "lights_out", "Lights Out", "As Shanoa, finish a boss with Nitesco or Luminatio", 15, 0, nullptr, Symbol::kSkull,
     6},
    {Id::kDominus, "dominus", "Dominus", "As Shanoa, beat Dracula on Hard+ or Legend without dying", 20, A(Aura::kGlyph), nullptr, Symbol::kMoon, 6},
    {Id::kShowOff, "show_off", "Show-Off", "As Charlotte, attack with 5 different spells in one chapter and clear it", 10, 0, nullptr,
     Symbol::kPlus, 7},
    {Id::kBookworm, "bookworm", "Bookworm", "Learn 20 different spells with Charlotte", 15, 0, "spells", Symbol::kCard, 7},
    {Id::kNoTimeToHeal, "no_time_to_heal", "No Time to Heal",
     "As Charlotte, clear a chapter on Hard+ or Legend without healing items or the Heal spell", 20, A(Aura::kPages), nullptr, Symbol::kHeart, 7},
    {Id::kBelnadesMagic, "belnades_magic", "Belnades Magic", "As Yoko, use all three spirits in one chapter and clear it", 10, 0,
     nullptr, Symbol::kSoul, 8},
    {Id::kChainLightning, "chain_lightning", "Chain Lightning", "As Yoko, kill 4 enemies with one Holy Lightning", 15, 0, nullptr,
     Symbol::kSkull, 8},
    {Id::kHighPriestess, "high_priestess", "High Priestess", "Get all three of Yoko's spirits to level 9", 20, A(Aura::kButterflies), "spirits",
     Symbol::kCrown, 8},
    {Id::kFourFriends, "four_friends", "Four Friends", "As Maria, call all four beasts in one chapter and clear it", 10, 0, nullptr,
     Symbol::kPeople, 9},
    {Id::kHereKitty, "here_kitty", "Here, Kitty", "As Maria, finish a boss with Bai Hu", 15, 0, nullptr, Symbol::kSkull, 9},
    {Id::kChildsPlay, "childs_play", "Child's Play", "As Maria, beat Dracula on Hard+ or Legend without dying", 20, 0, nullptr,
     Symbol::kMoon, 9},
    {Id::kBackTo1986, "back_to_1986", "Back to 1986", "As Simon, clear Chapter 10", 10, 0, nullptr, Symbol::kTower, 10},
    {Id::kNothingButTheWhip, "nothing_but_the_whip", "Nothing but the Whip",
     "As Simon, clear a chapter on Hard or higher without using a subweapon", 15, 0, nullptr, Symbol::kSword, 10},
    {Id::kNintendoHard, "nintendo_hard", "Nintendo Hard",
     "As Simon, clear Chapter 10 on Hard+ or Legend without dying or healing items", 20, A(Aura::kHearts), nullptr, Symbol::kHeart, 10},
    {Id::kFamilyBusiness, "family_business", "Family Business", "As Getsu Fuma, clear Chapter 11", 10, 0, nullptr, Symbol::kTower, 11},
    {Id::kStarShower, "star_shower", "Star Shower", "As Getsu Fuma, finish a boss with the Throwing Star", 15, 0, nullptr,
     Symbol::kSkull, 11},
    {Id::kTheLastBrother, "the_last_brother", "The Last Brother",
     "As Getsu Fuma, beat Ryukotsuki on Hard+ or Legend without healing items", 20, A(Aura::kDrums), nullptr, Symbol::kSword, 11},
    // Rafe's: only with the cards he starts with, so none of them waits for luck. Proposals for Dennis.
    {Id::kFullSpread, "full_spread", "Full Spread", "As Rafe, play 4 different pairs of cards in one chapter and clear it", 10, 0,
     nullptr, Symbol::kCard, 13},
    {Id::kFinalReading, "final_reading", "Final Reading", "As Rafe, finish a boss with a pair of cards", 15, 0, nullptr, Symbol::kSkull,
     13},
    {Id::kThirteenthCard, "thirteenth_card", "The Thirteenth Card", "As Rafe, beat Death on Hard+ or Legend without dying", 20, 0,
     nullptr, Symbol::kMoon, 13},
};
static_assert(std::size(kInfos) == kCount);

constexpr const Info& Of(Id id) { return kInfos[Index(id)]; }

// The achievement that unlocks an aura, null = none does.
constexpr const Info* ForAura(int aura) {
  for (const Info& info : kInfos) {
    if (aura != 0 && info.aura == aura) return &info;
  }
  return nullptr;
}

// ---- What is known about the player ------------------------------------------------

constexpr int kChapters = 11;
constexpr uint32_t kAllChapters = (1u << kChapters) - 1u;
constexpr int kHeroes = 13;  // character ids 1..13
constexpr uint32_t Bit(int chapter) { return 1u << (chapter - 1); }

// The mod's own record. Kept apart from its older files because those also count what was done in God Mode.
struct Record {
  std::array<uint32_t, 4> cleared{};  // Normal, Hard, Hard+, Legend: a bit per chapter
  uint32_t cast = 0;                  // bit id - 1 of every character that cleared a chapter
  std::array<std::array<uint32_t, 4>, kHeroes> heroes{};  // the same as `cleared` for each character, id - 1
  int endless_bosses = 0;             // most in one run
  bool boss_rush = false;             // a run through all chapters
  bool operator==(const Record&) const = default;
  // Chapters this character has cleared on `tier` or higher.
  constexpr uint32_t ClearedBy(int hero, int tier) const {
    uint32_t out = 0;
    for (size_t t = static_cast<size_t>(tier); t < 4; ++t) out |= heroes[static_cast<size_t>(hero - 1)][t];
    return out;
  }
};

struct Facts {
  Record record;
  // From the game's save
  uint32_t kills = 0, gold = 0, item_types = 0;
  uint32_t harpies = 0, frozen_shades = 0, plants = 0, eyes = 0;
  int souls = 0, spells = 0;           // different ones collected
  int spirits = 0;                     // Yoko's at level 9
  int top_skill = 0;                   // highest level of a skill that can go past 9
  int skills_done = 0, skills_all = 0; // of the character with the largest part of their skills at level 9 ..
  uint32_t skills_of = 0;              // .. and who that is
  bool plus_item = false, yamato = false;
  int cards = 0, all_cards = 0, gold_cards = 0, all_gold_cards = 0;
};

struct Progress {
  uint32_t now = 0, goal = 1;
  constexpr bool Done() const { return goal > 0 && now >= goal; }
};

inline int CountBits(uint32_t v) { return static_cast<int>(std::bitset<32>(v).count()); }

// How far one is, by what is recorded. goal 0 = only the moment itself can tell.
inline Progress ProgressOf(Id id, const Facts& f) {
  const Record& r = f.record;
  const auto n = [](int v) { return static_cast<uint32_t>(std::max(0, v)); };
  const auto done = [](bool v) { return Progress{v ? 1u : 0u, 1u}; };
  const uint32_t hard_up = r.cleared[1] | r.cleared[2] | r.cleared[3];
  switch (id) {
    case Id::kVampireHunter: return done(r.cleared[0] & Bit(6));
    case Id::kHunterLegend: return done(hard_up & Bit(6));
    case Id::kPackRat: return {f.item_types, 300};
    case Id::kDeepPockets: return {f.gold, 1000000};
    case Id::kSlaughtervania: return {f.kills, 10000};
    case Id::kFirstCard: return {n(f.cards), 1};
    case Id::kPlusOne: return done(f.plus_item);
    case Id::kBeyondHard: return done(r.cleared[2] & Bit(6));
    case Id::kBossRusher: return done(r.boss_rush);
    case Id::kEndlessNight: return {n(r.endless_bosses), 10};
    case Id::kClippedWings: return {f.harpies, 100};
    case Id::kColdSnap: return {f.frozen_shades, 40};
    case Id::kWeedKiller: return {f.plants, 40};
    case Id::kStaringContest: return {f.eyes, 50};
    case Id::kDeathsDoor: return done(hard_up & Bit(5));
    case Id::kCherryBlossomRoad: return done((r.cleared[0] | hard_up) & Bit(11));
    case Id::kGoldCollector: return {n(f.gold_cards), n(f.all_gold_cards)};
    case Id::kPastTheLimit: return {n(f.top_skill), 15};
    case Id::kHalfADeck: return {n(f.cards), 46};
    case Id::kSoulKeeper: return {n(f.souls), 25};
    case Id::kFullCast: return {n(CountBits(r.cast)), 6};
    case Id::kFullPower: return {n(f.skills_done), n(f.skills_all)};
    case Id::kLivingLegend: return done(r.cleared[3] & Bit(6));
    case Id::kSleepless: return {n(r.endless_bosses), 20};
    case Id::kJudgment: return done(f.yamato);
    case Id::kFullDeck: return {n(f.cards), n(f.all_cards)};
    case Id::kLordOfTheCastle: return {n(CountBits(r.cleared[3] & kAllChapters)), kChapters};
    case Id::kGoodbyeFather: return done(r.ClearedBy(2, 0) & Bit(6));
    case Id::kTwiceBuried: return {n(CountBits(r.ClearedBy(2, 2) & (Bit(6) | Bit(10)))), 2};
    case Id::k1999: return done(r.ClearedBy(4, 1) & Bit(6));
    case Id::kDieMonster: return done(r.ClearedBy(5, 0) & Bit(6));
    case Id::kBookworm: return {n(f.spells), 20};
    case Id::kHighPriestess: return {n(f.spirits), 3};
    case Id::kBackTo1986: return done(r.ClearedBy(10, 0) & Bit(10));
    case Id::kFamilyBusiness: return done(r.ClearedBy(11, 0) & Bit(11));
    default: return {0, 0};
  }
}

inline Set Reached(const Facts& facts) {
  Set out;
  for (const Info& info : kInfos) out[Index(info.id)] = ProgressOf(info.id, facts).Done();
  return out;
}

// ---- A cleared chapter ----------------------------------------------------------------

struct Clear {
  int chapter = 0;    // 1..11
  int tier = 0;       // 0 Normal .. 3 Legend
  int character = 0;  // 1..13, 0 = not known
  int deaths = 0, heals = 0;
  uint32_t ms = 0;    // from the start of the stage to its end, 0 = not known
  bool warped = false, god = false;
};
constexpr uint32_t kStormMs = 5 * 60 * 1000;

// Adds a clear to the record and returns what the clear itself has earned.
inline Set OnClear(const Clear& c, Record* record) {
  Set out;
  if (c.god || c.chapter < 1 || c.chapter > kChapters || c.tier < 0 || c.tier > 3) return out;
  record->cleared[static_cast<size_t>(c.tier)] |= Bit(c.chapter);
  if (c.character >= 1 && c.character <= 31) record->cast |= 1u << (c.character - 1);
  if (c.character >= 1 && c.character <= kHeroes) {
    record->heroes[static_cast<size_t>(c.character - 1)][static_cast<size_t>(c.tier)] |= Bit(c.chapter);
  }
  out[Index(Id::kStormTheCastle)] = c.ms > 0 && c.ms < kStormMs && !c.warped;
  out[Index(Id::kUntouchableLegend)] = c.tier == 3 && c.deaths == 0;
  out[Index(Id::kToughBlood)] = c.tier >= 1 && c.heals == 0;
  return out;
}

// The Boss Rush or Endless run a stage belongs to.
struct Rush {
  bool active = false, endless = false;
  int first = 1, last = 11, wave = 0;
};

// This player's own part of a run, counted by the stages they cleared: a guest who joins late starts at zero.
class Run {
 public:
  // A stage is over. `god` = God Mode was on in it.
  void OnStageEnd(const Rush& rush, int chapter, bool cleared, bool ended_by_mod, bool god, Record* record) {
    if (!rush.active) {
      *this = {};
      return;
    }
    const bool begins = rush.endless ? rush.wave <= 1 : chapter == rush.first;
    if (rush.endless != endless_ || begins) *this = {};
    endless_ = rush.endless;
    god_ = god_ || god;
    if (!cleared) {
      if (rush.endless && !ended_by_mod) *this = {};  // that ends an Endless run
      return;
    }
    if (chapter < 1 || chapter > kChapters) return;
    ++bosses_;
    chapters_ |= Bit(chapter);
    if (god_) return;
    if (rush.endless) record->endless_bosses = std::max(record->endless_bosses, bosses_);
    else if (rush.first == 1 && rush.last == kChapters && chapters_ == kAllChapters) record->boss_rush = true;
  }

 private:
  bool endless_ = false, god_ = false;
  int bosses_ = 0;
  uint32_t chapters_ = 0;
};

// ---- Sorin's own ----------------------------------------------------------------------------
// Only the local Sorin's own moves count (sorin_moves.cpp tells), never God Mode. Nothing is saved but the unlock.

constexpr int kSorinCharacter = 12, kRafeCharacter = 13;
// Proposals for Dennis, like every number of Sorin's.
constexpr int kUnbrokenDraws = 5;           // perfect draws that landed, in a row
constexpr float kOneDrawSeconds = 2.0f;     // his last hit on the boss, at most this long before the game counts its death
constexpr int kNothingToDiscussTier = 2;    // Hard+ and Legend

// One Draw: the game has counted a boss as beaten. `last_hit_ago` = seconds since the local Sorin last hit it
// (negative = never), `perfect` = that hit was a cut of a perfect draw.
constexpr bool FinishedByPerfectDraw(float last_hit_ago, bool perfect) {
  return perfect && last_hit_ago >= 0.0f && last_hit_ago <= kOneDrawSeconds;
}

// The hit that kills a boss is told after the game has counted the death, in the same step. `down_ago` = seconds
// since that boss was counted as beaten.
constexpr float kKillingHitSeconds = 0.1f;
constexpr bool WasKillingHit(uint32_t down, float down_ago, uint32_t enemy) {
  return enemy != 0 && down == enemy && down_ago >= 0.0f && down_ago <= kKillingHitSeconds;
}

// What the local Sorin does in one stage.
class SorinStage {
 public:
  void OnStageStarted() { *this = {}; }
  // A quickdraw was let go. One that isn't perfect breaks the run of perfect ones.
  void OnDraw(bool perfect) {
    if (!perfect) streak_ = 0;
  }
  // A cut of a perfect draw went into an enemy: called once for each draw. Returns Unbroken when that is earned.
  Set OnPerfectLanded() {
    ++streak_;
    ++landed_;
    best_ = std::max(best_, streak_);
    Set out;
    out[Index(Id::kUnbroken)] = streak_ >= kUnbrokenDraws;
    return out;
  }
  void OnHurt() { streak_ = 0; }  // a hit that hurt him (the dash cut's dodge doesn't count)
  void OnSwing() { swung_ = true; }  // the game's own sword swing, not one of his moves
  // A cleared stage: Nothing to Discuss. Needs at least one perfect draw that landed, so a party can't win it for him.
  Set OnClear(const Clear& c) const {
    Set out;
    out[Index(Id::kNothingToDiscuss)] = c.character == kSorinCharacter && !c.god && c.chapter >= 1 && c.chapter <= kChapters &&
                                         c.tier >= kNothingToDiscussTier && c.tier <= 3 && !swung_ && landed_ > 0;
    return out;
  }
  int Streak() const { return streak_; }
  int Best() const { return best_; }
  bool Swung() const { return swung_; }

 private:
  int streak_ = 0, best_ = 0, landed_ = 0;
  bool swung_ = false;
};

// ---- Full Power ---------------------------------------------------------------------------

struct SkillList {
  uint32_t character = 0, category = 0;
  uint32_t ids = 0;  // a bit per id in the category
};
constexpr uint32_t kWhipSkills = 0x1F00Fu;  // Knife, Axe, Holy Water, Cross, Javelin and the four R. ones
constexpr SkillList kFullPower[] = {
    {2, skill_levels::kDarkMagic, 0x1Fu},                 // Alucard
    {3, skill_levels::kSubweapon, 0x1FFFFu},              // Jonathan
    {4, skill_levels::kSubweapon, kWhipSkills | 0x30u},   // Julius: also Ricochet Rock and Bible
    {5, skill_levels::kSubweapon, kWhipSkills | 0x30u},   // Richter: the same
    {6, skill_levels::kGlyph, 0xEFu},                     // Shanoa, without Magnes, which gains no level
    {7, skill_levels::kSpell, 0x3FFFFFFu},                // Charlotte
    {10, skill_levels::kSubweapon, kWhipSkills | 0x20u},  // Simon: also Bible
};

// Level of a skill that levels by use. The game's own steps (table 0x821D4878 + 72), then the mod's.
constexpr int LevelOfXp(uint32_t xp) {
  constexpr uint32_t kSteps[] = {16, 64, 256, 1024, 4096, 16384, 32768, skill_levels::kGameMaxXp};
  if (xp >= skill_levels::kGameMaxXp) return skill_levels::LevelOf(xp, skill_levels::kMax);
  int level = xp ? 1 : 0;  // never used, or not owned
  for (const uint32_t step : kSteps) level += xp >= step ? 1 : 0;
  return level;
}

// ---- Old progress ---------------------------------------------------------------------------

inline std::vector<std::string_view> Columns(std::string_view line) {
  std::vector<std::string_view> out;
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
  for (size_t at = 0;;) {
    const size_t tab = line.find('\t', at);
    out.push_back(line.substr(at, tab == std::string_view::npos ? tab : tab - at));
    if (tab == std::string_view::npos) return out;
    at = tab + 1;
  }
}

// Every chapter cleared in the mod's stage log (run_stats.tsv; the local player is its first player), as
// use(chapter, difficulty, character). `names[i]` = character i. A log without difficulties gives an empty one.
template <typename Use>
void ForEachClear(std::string_view log, const char* const* names, int count, Use use) {
  size_t chapter = SIZE_MAX, result = SIZE_MAX, who = SIZE_MAX, tier = SIZE_MAX;
  while (!log.empty()) {
    const size_t end = log.find('\n');
    const auto cells = Columns(log.substr(0, end));
    log.remove_prefix(end == std::string_view::npos ? log.size() : end + 1);
    if (cells[0] == "date") {
      const auto find = [&](std::string_view name) {
        const auto it = std::find(cells.begin(), cells.end(), name);
        return it == cells.end() ? SIZE_MAX : static_cast<size_t>(it - cells.begin());
      };
      chapter = find("chapter");
      result = find("result");
      who = find("p1_character");
      tier = find("tier");
      continue;
    }
    if (std::max({chapter, result, who}) >= cells.size()) continue;
    if (cells[result] != "clear" || cells[chapter] == "0" || cells[chapter].empty()) continue;
    for (int i = 1; i < count; ++i) {
      if (cells[who] == names[i]) use(cells[chapter], tier < cells.size() ? cells[tier] : std::string_view(), i);
    }
  }
}

// Every character that cleared a chapter.
inline uint32_t CastFromLog(std::string_view log, const char* const* names, int count) {
  uint32_t cast = 0;
  ForEachClear(log, names, count, [&](std::string_view, std::string_view, int who) { cast |= 1u << (who - 1); });
  return cast;
}

// Which chapters each of them cleared, and on which difficulty.
inline decltype(Record::heroes) HeroesFromLog(std::string_view log, const char* const* names, int count) {
  constexpr std::string_view kTiers[] = {"Normal", "Hard", "Hard+", "Legend"};
  decltype(Record::heroes) out{};
  ForEachClear(log, names, std::min(count, kHeroes + 1), [&](std::string_view chapter, std::string_view tier, int who) {
    int number = 0;
    for (const char c : chapter) number = c >= '0' && c <= '9' && number < 100 ? number * 10 + (c - '0') : 1000;
    if (number < 1 || number > kChapters) return;
    for (size_t t = 0; t < std::size(kTiers); ++t) {
      if (tier == kTiers[t]) out[static_cast<size_t>(who - 1)][t] |= Bit(number);
    }
  });
  return out;
}

// ---- The saved file -----------------------------------------------------------------------------

struct Saved {
  bool counted = false;  // the progress from before this version has been looked up
  bool heroes_counted = false;  // the same for who cleared what, which came later
  Record record;
  std::array<std::string, kCount> dates{};  // "2026-12-24", empty = locked
  bool Has(Id id) const { return !dates[Index(id)].empty(); }
};

inline std::string FileText(const Saved& s) {
  std::string out = "# Achievements (display only, nothing goes to Xbox Live)\n";
  out += std::string("counted_old_progress = ") + (s.counted ? "true" : "false") + "\ncounted_characters = " +
         (s.heroes_counted ? "true" : "false") + "\n\n[progress]\ncleared = [";
  for (size_t i = 0; i < s.record.cleared.size(); ++i) out += (i ? ", " : "") + std::to_string(s.record.cleared[i]);
  out += "]\ncast = " + std::to_string(s.record.cast) + "\nendless_bosses = " + std::to_string(s.record.endless_bosses) +
         "\nboss_rush = " + (s.record.boss_rush ? "true" : "false") +
         "\ncleared_by = [";  // per character, in the order of their ids: Normal, Hard, Hard+, Legend
  for (size_t i = 0; i < s.record.heroes.size(); ++i) {
    out += i ? ", [" : "[";
    for (size_t t = 0; t < 4; ++t) out += (t ? ", " : "") + std::to_string(s.record.heroes[i][t]);
    out += "]";
  }
  out += "]\n\n[unlocked]\n";
  for (const Info& info : kInfos) {
    if (s.Has(info.id)) out += std::string(info.key) + " = \"" + s.dates[Index(info.id)] + "\"\n";
  }
  return out;
}

// ---- Words -----------------------------------------------------------------------------------------

inline std::string Number(uint32_t v) {
  std::string s = std::to_string(v);
  for (int at = static_cast<int>(s.size()) - 3; at > 0; at -= 3) s.insert(static_cast<size_t>(at), ",");
  return s;
}

// "61 of 92 cards", or nothing for one that is simply done or not.
inline std::string ProgressText(const Info& info, const Progress& p) {
  if (!info.unit || p.goal == 0) return {};
  return Number(std::min(p.now, p.goal)) + " of " + Number(p.goal) + " " + info.unit;
}

// "24 Dec 2026" from "2026-12-24"; anything else stays as it is.
inline std::string DateText(const std::string& date) {
  constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (date.size() != 10 || date[4] != '-' || date[7] != '-') return date;
  const int month = (date[5] - '0') * 10 + date[6] - '0';
  if (month < 1 || month > 12) return date;
  return (date[8] == '0' ? date.substr(9) : date.substr(8)) + " " + kMonths[month - 1] + " " + date.substr(0, 4);
}

}  // namespace harmony::achievements
