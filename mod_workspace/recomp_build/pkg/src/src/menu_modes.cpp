// Boss Rush and Endless on chapter select: see menu_modes.h.
//
// Chapter select (page 32) keeps two lists, Normal and Hard, of {chapter number, stage index}, built once when
// it opens (sub_82415AF8). The two rows are entries of that list with chapter numbers of their own and the stage
// index of a real chapter: the one the run starts in. The game works with the index alone from there on (it
// derives the chapter it saves and sends from it), so it never stores one of our numbers, and the row can be
// picked, shown and started by the game itself. Our numbers are only used to write other words into the row.
//
// Picking a row makes its mode pending. The preparation screens show it, and the run begins at the moment
// the player starts the game there. The daily challenge is an ordinary stage of its chapter with rules of its own
// (mod_tiers::SetDailyRules); practice, only alone, is one that keeps nothing (practice.h). Both stay picked after it, for the next try. Picking a chapter, the main menu or leaving the room forgets it.
// Only for who decides (solo or host), never in Survival; a guest is told what the host picked.

#include "generated/default/harmonyrecomp_init.h"

#include "menu_modes.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <mutex>
#include <random>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "achievements.h"
#include "boss_hud.h"
#include "daily.h"
#include "menu_tiers.h"
#include "menu_tiers_core.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/sessions.h"
#include "practice.h"
#include "stage_flow.h"
#include "testbot.h"
#include "tier_records.h"

extern "C" REX_FUNC(__imp__sub_82415AF8);  // BuildChapterLists(page)
extern "C" REX_FUNC(__imp__sub_82415780);  // FillRows(page, first visible row)
extern "C" REX_FUNC(__imp__sub_824159E0);  // ShowChapterName(page)
extern "C" REX_FUNC(__imp__sub_82415010);  // Draw(page)
extern "C" REX_FUNC(__imp__sub_82476250);  // TextureOf(picture) -> 0 = not there: isn't drawn
extern "C" REX_FUNC(__imp__sub_82592710);  // ChapterOfStage(stage index) -> chapter, 0 = none
extern "C" REX_FUNC(__imp__sub_825926B0);  // StageOfChapter(chapter) -> stage index, -1 = not installed

namespace harmony::menu_modes {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSave = 0x82933588u, kSaveStage = 4035u, kSaveIsSolo = 4038u;
constexpr uint32_t kSaveLastChapter = 18196u, kSaveLobby = 19228u, kLobbyStage = 200u;
constexpr uint32_t kPageName = 68u, kPageRow = 92u, kPageHardTab = 96u, kPageFirstRow = 104u;
constexpr uint32_t kPageLists = 892u, kListStride = 16u, kListEnd = 4u, kListCapacity = 8u, kEntry = 8u;
// Which of the page's texts are a visible row's name, score and time
constexpr uint32_t kRowTable = 0x821D079Cu, kRowStride = 20u, kRowScore = 8u, kRowTime = 16u;
constexpr int kVisibleRows = 2;
constexpr uint32_t kSetTextMethod = 8u, kLineCountMethod = 36u;
constexpr uint32_t kBuffer = 256u;
constexpr uint32_t kButtonA = 13u;
// The end of a stage (sub_82479998): how it ended (1 = cleared), and where its best time comes from
constexpr uint32_t kSceneEnd = 148u, kStagePtr = 0x8291D9C8u, kStageTime = 80u, kStageLimit = 100u, kTimeUnits = 0x821C4464u;

// Where the game puts a chapter's name: x, y at `place`, `two_lines` further when it takes two lines,
// all in units of kPlaceScale.
struct NamePlace {
  uint32_t place, two_lines;
};
constexpr uint32_t kPlaceScale = 0x821DB770u;
constexpr NamePlace kSelectName{0x828FBBE0u, 0x821BFA84u}, kSoloName{0x828FDC18u, 0x820F8CDCu},
    kHostName{0x828FB190u, 0x820F8CDCu}, kGuestName{0x828FAFF8u, 0x820F8CDCu};

struct Pick {
  Mode mode = Mode::kNone;
  Route route;
  int day = 0;  // daily challenge
};
struct Pending : Pick {
  bool solo = false;
  int first = 0;  // the chapter the run starts in
};

#pragma pack(push, 1)
struct MenuModePacket {
  uint32_t magic;
  uint8_t version, type;
  uint8_t mode, start, end;
  uint32_t day;
};
#pragma pack(pop)

std::mutex g_mutex;  // the menus, the main loop and the network thread
Pending g_pending;
Pick g_host;  // a guest's: what its host picked
Clock::time_point g_host_at{}, g_sent_at{}, g_hosting_at{};
bool g_send = false;

// Chapter select, on the menus' thread
Route g_route;
int g_endless_chapter = 0;
uint8_t g_real_last_chapter = 0;
bool g_last_chapter_swapped = false;
thread_local bool g_hide_map = false;  // Endless: the next picture page 32 draws is its map
int g_day = 0;               // of the daily row
uint32_t g_offered[2] = {};   // the chapters on the Normal / Hard list
bool g_day_open[2] = {};     // whether its chapter is there on the Normal / Hard list
thread_local bool g_hide_press = false;
int g_test_row = 0;
Clock::time_point g_test_row_at{};

uint32_t U32(uint8_t* base, uint32_t address) { return REX_LOAD_U32(address); }
uint8_t U8(uint8_t* base, uint32_t address) { return REX_LOAD_U8(address); }
double F32(uint8_t* base, uint32_t address) { return std::bit_cast<float>(U32(base, address)); }
void PutU32(uint8_t* base, uint32_t address, uint32_t value) { REX_STORE_U32(address, value); }

int Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, uint32_t argument) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = argument;
  function(ctx, base);
  const int result = ctx.r3.s32;
  ctx = saved;
  return result;
}

}  // namespace

uint32_t SetText(PPCContext& ctx, uint8_t* base, uint32_t widget, const std::string& words) {
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
  const uint32_t holder = widget ? U32(base, widget + 16u) : 0u;
  const uint32_t text = holder ? U32(base, holder) : 0u;
  const uint32_t methods = text ? U32(base, text) : 0u;
  if (!buffer || !methods || words.size() >= kBuffer) return 0;
  std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<char*>(buffer), words.c_str(), words.size() + 1u);
  const PPCContext saved = ctx;
  ctx.r3.u64 = text;
  ctx.r4.u64 = buffer;
  ctx.r5.u64 = 1;
  REX_CALL_INDIRECT_FUNC(U32(base, methods + kSetTextMethod));
  ctx = saved;
  ctx.r3.u64 = text;
  REX_CALL_INDIRECT_FUNC(U32(base, methods + kLineCountMethod));
  const uint32_t lines = ctx.r3.u32;
  ctx = saved;
  return lines;
}

namespace {

// A text in the place of a chapter's name: the game sets it lower or higher by its number of lines.
void SetName(PPCContext& ctx, uint8_t* base, uint32_t widget, const std::string& words, const NamePlace& at) {
  const uint32_t lines = SetText(ctx, base, widget, words);
  if (lines == 0u) return;
  const double scale = F32(base, kPlaceScale);
  const PPCContext saved = ctx;
  ctx.r3.u64 = widget;
  ctx.f1.f64 = F32(base, at.place) * scale;
  ctx.f2.f64 = (F32(base, at.place + 4u) + (lines > 1u ? F32(base, at.two_lines) : 0.0)) * scale;
  REX_CALL_INDIRECT_FUNC(U32(base, U32(base, widget)));
  ctx = saved;
}

struct List {
  uint32_t begin = 0, end = 0, address = 0;
  int size() const { return static_cast<int>((end - begin) / kEntry); }
};
List ListOf(uint8_t* base, uint32_t page, uint32_t hard_tab) {
  const uint32_t address = page + kPageLists + kListStride * hard_tab;
  return {U32(base, address), U32(base, address + kListEnd), address};
}
// The row's chapter number in the list on screen, 0 = no such row
uint32_t ChapterOfRow(uint8_t* base, uint32_t page, int row) {
  const List list = ListOf(base, page, U32(base, page + kPageHardTab) != 0u);
  return row >= 0 && row < list.size() ? U32(base, list.begin + kEntry * static_cast<uint32_t>(row)) : 0u;
}

bool DailyOpen(uint8_t* base, uint32_t page) { return g_day_open[U32(base, page + kPageHardTab) != 0u ? 1 : 0]; }

// The boss of the practice row, on the list on screen
int PracticeChapter(uint8_t* base, uint32_t page) {
  return practice::ChapterFor(g_offered[U32(base, page + kPageHardTab) != 0u ? 1 : 0], practice::Get().chapter);
}
Route RouteOfRow(uint8_t* base, uint32_t page, Mode mode) {
  if (mode != Mode::kPractice) return g_route;
  const int chapter = PracticeChapter(base, page);
  return {chapter, chapter};
}

// What stands in the place of the chapter's name
std::string NameLines(Mode mode, Route route, int day) {
  if (mode == Mode::kPractice) return boss_hud::BossName(route.start);
  return mode == Mode::kDaily ? daily::Lines(daily::Of(day).curses) : RouteText(route);
}
std::string TitleOf(Mode mode, int day) { return mode == Mode::kDaily ? daily::Title(daily::Of(day).chapter) : NameOf(mode); }

// A chapter's score and time on Hard+ and Legend. The game has written its Hard record into the row; on_hard: it
// hasn't, as LB / RB went from one of ours back to Hard.
void FillRecord(PPCContext& ctx, uint8_t* base, uint32_t page, int i, uint32_t chapter, bool on_hard) {
  if (chapter < 1u || chapter > 11u || !menu_tiers::Decides(base) || menu_tiers::Survival(base)) return;
  const int step = menu_tiers::ShownStep(base, page);
  if (step < (on_hard ? menu_tiers::kHard : menu_tiers::kHardPlus)) return;
  const tier_records::Record best = tier_records::Best(base, static_cast<int>(chapter), step);
  const std::string score = tier_records::ScoreText(best.score), time = tier_records::TimeText(best.time);
  const uint32_t row = kRowTable + kRowStride * static_cast<uint32_t>(i);
  SetText(ctx, base, U32(base, page + 4u * U32(base, row + kRowScore)), score);
  SetText(ctx, base, U32(base, page + 4u * U32(base, row + kRowTime)), time);
  if (testbot::Active()) REXLOG_INFO("[test] record row: chapter {} step {} score {} time {}", chapter, step, score, time);
}

void FillOwnRows(PPCContext& ctx, uint8_t* base, uint32_t page, int first, bool on_hard) {
  for (int i = 0; i < kVisibleRows; ++i) {
    const uint32_t chapter = ChapterOfRow(base, page, first + i);
    const Mode mode = ModeOfRow(chapter);
    if (mode == Mode::kNone) {
      FillRecord(ctx, base, page, i, chapter, on_hard);
      continue;
    }
    if (mode == Mode::kDaily) {
      const int step = menu_tiers::ShownStep(base, page);
      const tier_records::Record best = daily::BestOf(g_day, step, U8(base, kSave + kSaveIsSolo) == 0);
      const uint32_t row = kRowTable + kRowStride * static_cast<uint32_t>(i);
      const auto widget = [&](uint32_t column) { return U32(base, page + 4u * U32(base, row + column)); };
      const std::string score = tier_records::ScoreText(best.score), time = tier_records::TimeText(best.time);
      SetText(ctx, base, widget(0u), TitleOf(mode, g_day));
      SetText(ctx, base, widget(kRowScore), score);
      SetText(ctx, base, widget(kRowTime), time);
      if (testbot::Active()) {
        REXLOG_INFO("[test] daily row: day {} '{}' step {} open {} score {} time {}", g_day, TitleOf(mode, g_day), step, DailyOpen(base, page), score, time);
      }
      continue;
    }
    if (mode == Mode::kPractice) {  // has no results
      const uint32_t row = kRowTable + kRowStride * static_cast<uint32_t>(i);
      const auto widget = [&](uint32_t column) { return U32(base, page + 4u * U32(base, row + column)); };
      SetText(ctx, base, widget(0u), NameOf(mode));
      SetText(ctx, base, widget(kRowScore), BossesText(0));
      SetText(ctx, base, widget(kRowTime), TimeText(0u));
      continue;
    }
    const extras::RushBest best = extras::BestRun(g_route.start, g_route.end, menu_tiers::ShownStep(base, page));
    const uint32_t row = kRowTable + kRowStride * static_cast<uint32_t>(i);
    const auto widget = [&](uint32_t column) { return U32(base, page + 4u * U32(base, row + column)); };
    const bool endless = mode == Mode::kEndless;
    SetText(ctx, base, widget(0u), NameOf(mode));
    SetText(ctx, base, widget(kRowScore), BossesText(endless ? best.endless_bosses : 0));
    SetText(ctx, base, widget(kRowTime), TimeText(endless ? 0u : best.boss_rush_ms));
    if (testbot::Active()) {
      REXLOG_INFO("[test] menu mode: row '{}' bosses {} time {}", NameOf(mode),
                  BossesText(endless ? best.endless_bosses : 0), TimeText(endless ? 0u : best.boss_rush_ms));
    }
  }
}

void AddRow(uint8_t* base, List& list, uint32_t row, int stage) {
  if (stage < 0 || list.end + kEntry > U32(base, list.address + kListCapacity)) return;
  PutU32(base, list.end, row);
  PutU32(base, list.end + 4u, static_cast<uint32_t>(stage));
  list.end += kEntry;
  PutU32(base, list.address + kListEnd, list.end);
}

void AddRows(PPCContext& ctx, uint8_t* base, uint32_t page) {
  static std::mt19937 random{std::random_device{}()};
  uint32_t installed = 0;
  for (int c = 1; c <= 11; ++c) {
    if (Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(c)) >= 0) installed |= 1u << c;
  }
  const auto [start, end] = extras::RushRoute();
  g_route = InstalledRoute(installed, start, end);
  {
    std::lock_guard lock(g_mutex);
    g_endless_chapter = g_pending.mode == Mode::kEndless ? g_pending.first : 0;
  }
  g_day = daily::Today();
  const int day_chapter = daily::Of(g_day).chapter;
  for (uint32_t tab = 0; tab < 2; ++tab) {
    List list = ListOf(base, page, tab);
    uint32_t offered = 0;
    for (uint32_t at = list.begin; at < list.end; at += kEntry) {
      if (const uint32_t chapter = U32(base, at); chapter >= 1u && chapter <= 11u) offered |= 1u << chapter;
    }
    g_offered[tab] = offered;
    g_day_open[tab] = Has(offered, day_chapter) && !daily::TestLocked();
    if (offered == 0u) continue;
    // A chapter that isn't there still gets its row (with any stage's number, and A does nothing), so the player learns why.
    const int day_stage = static_cast<int>(g_day_open[tab] ? Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(day_chapter)) : U32(base, list.begin + 4u));
    if (g_route.start != 0 && Has(offered, g_route.start)) {
      AddRow(base, list, kBossRushRow, Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(g_route.start)));
    }
    if (const int chapter = EndlessChapter(random(), g_route, offered, g_endless_chapter); chapter != 0) {
      g_endless_chapter = chapter;
      AddRow(base, list, kEndlessRow, Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(chapter)));
    }
    AddRow(base, list, kDailyRow, day_stage);
    if (U8(base, kSave + kSaveIsSolo) != 0) {
      const int chapter = practice::ChapterFor(offered, practice::Get().chapter);
      AddRow(base, list, kPracticeRow, Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(chapter)));
    }
  }
}

void ForgetLocked(const char* why) {
  if (g_pending.mode == Mode::kNone) return;
  REXLOG_INFO("[mod] {} no longer picked: {}", NameOf(g_pending.mode), why);
  if (g_pending.mode == Mode::kDaily) mod_tiers::SetDailyRules(std::nullopt);
  if (g_pending.mode == Mode::kPractice) practice::SetPicked(0);
  g_pending = {};
  g_send = true;
}

}  // namespace

// The hand starts on the last chapter played: on our row instead while its mode is picked.
void OnSelectOpening(uint8_t* base) {
  std::lock_guard lock(g_mutex);
  g_last_chapter_swapped = menu_tiers::Decides(base) && !menu_tiers::Survival(base) && g_pending.mode != Mode::kNone;
  if (!g_last_chapter_swapped) return;
  g_real_last_chapter = U8(base, kSave + kSaveLastChapter);
  REX_STORE_U8(kSave + kSaveLastChapter, static_cast<uint8_t>(RowOf(g_pending.mode)));
}

void OnSelectOpened(uint8_t* base) {
  if (g_last_chapter_swapped) REX_STORE_U8(kSave + kSaveLastChapter, g_real_last_chapter);
  g_last_chapter_swapped = false;
}

void OnSelectPicked(uint8_t* base, uint32_t page) {
  const int row = static_cast<int>(U32(base, page + kPageRow));
  const Mode mode = ModeOfRow(ChapterOfRow(base, page, row));
  std::lock_guard lock(g_mutex);
  if (mode == Mode::kNone) {
    ForgetLocked("a chapter was picked");
    return;
  }
  practice::SetPicked(0);
  if (mode == Mode::kPractice) {
    const int chapter = PracticeChapter(base, page);
    mod_tiers::SetDailyRules(std::nullopt);
    g_pending = {{mode, {chapter, chapter}, 0}, true, chapter};
    practice::SetPicked(chapter);
    REXLOG_INFO("[mod] Practice picked: Chapter {}", chapter);
    return;
  }
  if (mode == Mode::kDaily) {
    const daily::Challenge today = daily::Of(g_day);
    g_pending = {{mode, {today.chapter, today.chapter}, g_day}, U8(base, kSave + kSaveIsSolo) != 0, today.chapter};
    g_send = true;
    mod_tiers::SetDailyRules(today.curses);
    REXLOG_INFO("[mod] Daily challenge picked: day {}, Chapter {}, {}", g_day, today.chapter, curses::Names(today.curses));
    return;
  }
  mod_tiers::SetDailyRules(std::nullopt);
  g_pending.mode = mode;
  g_pending.route = g_route;
  g_pending.day = 0;
  g_pending.solo = U8(base, kSave + kSaveIsSolo) != 0;
  g_pending.first = mode == Mode::kEndless ? g_endless_chapter : g_route.start;
  g_send = true;
  REXLOG_INFO("[mod] {} picked on chapter select: {}, starting in Chapter {}", NameOf(mode), RouteText(g_route),
              g_pending.first);
}

void OnSelectStepChanged(PPCContext& ctx, uint8_t* base, uint32_t page) {
  FillOwnRows(ctx, base, page, static_cast<int>(U32(base, page + kPageFirstRow)), true);
}

void OnPrepText(PPCContext& ctx, uint8_t* base, uint32_t screen, int page) {
  Pick pick;
  {
    std::lock_guard lock(g_mutex);
    if (page == 13) {
      pick = g_host;
    } else if (g_pending.solo == (page == 40)) {
      pick = g_pending;
    }
  }
  static Mode logged = Mode::kNone;
  if (pick.mode != Mode::kNone && !menu_tiers::Survival(base)) {
    const uint32_t chapter = page == 40 ? 12u : page == 12 ? 16u : 20u;
    SetText(ctx, base, U32(base, screen + chapter), TitleOf(pick.mode, pick.day));
    SetName(ctx, base, U32(base, screen + chapter + 4u), NameLines(pick.mode, pick.route, pick.day),
            page == 40 ? kSoloName : page == 12 ? kHostName : kGuestName);
  }
  if (testbot::Active() && (page != 13 || logged != pick.mode)) {
    REXLOG_INFO("[test] menu mode: page {} shows '{}'", page,
                pick.mode == Mode::kNone ? "a chapter" : NameOf(pick.mode));
  }
  if (page == 13) logged = pick.mode;
}

void OnStart(PPCContext& ctx, uint8_t* base, int page, bool by_player) {
  const uint32_t lobby = U32(base, kSave + kSaveLobby);
  const uint32_t stage = page == 12 && lobby ? U32(base, lobby + kLobbyStage) : U8(base, kSave + kSaveStage);
  const int chapter = Call(ctx, base, __imp__sub_82592710, stage);
  const bool rush = extras::BossRushRunning();
  Pending pick;
  {
    std::lock_guard lock(g_mutex);
    pick = g_pending;
    if (StaysPicked(pick.mode, pick.first, chapter, rush)) return;
    ForgetLocked(by_player ? "the game starts" : "the mod starts a chapter");
  }
  if (!by_player || (pick.mode != Mode::kBossRush && pick.mode != Mode::kEndless) || pick.solo != (page == 40) || menu_tiers::Survival(base)) return;
  extras::BeginRushFromMenu(pick.mode == Mode::kEndless, pick.first, pick.route.start, pick.route.end,
                            menu_tiers::CurrentStep(base));
}

void OnMainMenu() {
  std::lock_guard lock(g_mutex);
  ForgetLocked("back in the main menu");
}

void OnMainLoopTick() {
  constexpr auto kRepeat = std::chrono::seconds(2), kSilence = std::chrono::seconds(7);
  const auto now = Clock::now();
  const bool hosting = netplay::sessions::IsHosting(), in_stage = stage_flow::IsInStage();
  const bool rush = in_stage && extras::RushNow().active;
  MenuModePacket packet{};
  {
    std::lock_guard lock(g_mutex);
    if (hosting) g_hosting_at = now;
    if (in_stage) {
      const int chapter = stage_flow::CurrentStageChapter();  // 0 = not known yet
      if (!StaysPicked(g_pending.mode, g_pending.first, chapter, rush)) ForgetLocked("a stage is on");
    } else if (!g_pending.solo && now - g_hosting_at > kRepeat) {
      ForgetLocked("the room is gone");
    }
    if (g_host.mode != Mode::kNone && now - g_host_at > kSilence) g_host = {};
    if (!hosting) g_send = false;
    const bool repeat = g_pending.mode != Mode::kNone && now - g_sent_at > kRepeat;
    if (!hosting || !(g_send || repeat)) return;
    g_send = false;
    g_sent_at = now;
    packet.magic = extras::ExtrasNetMagic();
    packet.version = extras::ExtrasNetWireVersion();
    packet.type = kPktMenuMode;
    packet.mode = static_cast<uint8_t>(g_pending.mode);
    packet.start = static_cast<uint8_t>(g_pending.route.start);
    packet.end = static_cast<uint8_t>(g_pending.route.end);
    packet.day = static_cast<uint32_t>(g_pending.day);
  }
  extras::BroadcastExtrasPacket(&packet, sizeof(packet));
}

void OnNetPacket(const uint8_t* data, size_t len) {
  MenuModePacket packet{};
  if (len < sizeof(packet)) return;
  std::memcpy(&packet, data, sizeof(packet));
  Pick pick;
  if (packet.mode >= 1u && packet.mode <= 3u) {
    if (packet.start < 1u || packet.end > 11u || packet.start > packet.end) return;
    pick = {static_cast<Mode>(packet.mode), {packet.start, packet.end}, static_cast<int>(packet.day & 0xFFFFFFu)};
  }
  std::lock_guard lock(g_mutex);
  g_host = pick;
  g_host_at = Clock::now();
}

int DailyDay() {
  std::lock_guard lock(g_mutex);
  return g_pending.mode == Mode::kDaily ? g_pending.day : g_host.mode == Mode::kDaily ? g_host.day : 0;
}

void OnStageRecords(uint8_t* base, uint32_t scene, int32_t score) {
  const int day = DailyDay(), chapter = stage_flow::CurrentStageChapter();
  const uint32_t stage = U32(base, kStagePtr);
  if (day == 0 || !scene || !stage || menu_tiers::Survival(base)) return;
  if (U32(base, scene + kSceneEnd) != 1u || chapter != daily::Of(day).chapter) {
    if (testbot::Active()) REXLOG_INFO("[test] daily: not counted, end {} chapter {}", static_cast<int32_t>(U32(base, scene + kSceneEnd)), chapter);
    return;
  }
  double seconds = F32(base, stage + kStageTime);  // as the game works out its own best time
  if (const double limit = F32(base, stage + kStageLimit); limit > 0.0) seconds = std::min(seconds, limit);
  const auto time = static_cast<int64_t>(seconds * F32(base, kTimeUnits));
  daily::Save(day, menu_tiers::CurrentStep(base), U8(base, kSave + kSaveIsSolo) == 0,
              {tier_records::SaneScore(score), tier_records::SaneTime(time)});
}

int TestRow() {
  std::lock_guard lock(g_mutex);
  return Clock::now() - g_test_row_at < std::chrono::milliseconds(500) ? g_test_row : 0;
}

int ChapterOnRow(uint8_t* base, uint32_t page) { return static_cast<int>(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow)))); }
bool OnDailyRow(uint8_t* base, uint32_t page) {
  return ModeOfRow(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow)))) == Mode::kDaily;
}

bool OnPracticeRow(uint8_t* base, uint32_t page) {
  return ModeOfRow(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow)))) == Mode::kPractice;
}

uint32_t ChaptersOffered(uint8_t* base, uint32_t page) { return g_offered[U32(base, page + kPageHardTab) != 0u ? 1 : 0]; }

void OnPracticeChanged(PPCContext& ctx, uint8_t* base, uint32_t page) {
  for (uint32_t tab = 0; tab < 2; ++tab) {
    const List list = ListOf(base, page, tab);
    const int stage = Call(ctx, base, __imp__sub_825926B0, static_cast<uint32_t>(practice::ChapterFor(g_offered[tab], practice::Get().chapter)));
    for (uint32_t at = list.begin; at < list.end; at += kEntry) {
      if (U32(base, at) == kPracticeRow && stage >= 0) PutU32(base, at + 4u, static_cast<uint32_t>(stage));
    }
  }
  Call(ctx, base, sub_824159E0, page);  // the name and the map
}

bool HidesPress(uint32_t button) { return g_hide_press && button == kButtonA; }

void OnSelectTicked() { g_hide_press = false; }

void OnSelectTick(uint8_t* base, uint32_t page) {
  g_hide_press = OnDailyRow(base, page) && !DailyOpen(base, page);
  if (!testbot::Active()) return;
  std::lock_guard lock(g_mutex);
  g_test_row = static_cast<int>(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow))));
  g_test_row_at = Clock::now();
}

}  // namespace harmony::menu_modes

using namespace harmony::menu_modes;

REX_HOOK_RAW(sub_82415AF8) {
  const uint32_t page = ctx.r3.u32;
  __imp__sub_82415AF8(ctx, base);
  if (page && harmony::menu_tiers::Decides(base) && !harmony::menu_tiers::Survival(base)) AddRows(ctx, base, page);
}

REX_HOOK_RAW(sub_82415780) {
  const uint32_t page = ctx.r3.u32;
  const int first = ctx.r4.s32;
  __imp__sub_82415780(ctx, base);
  FillOwnRows(ctx, base, page, first, false);
}

REX_HOOK_RAW(sub_824159E0) {
  const uint32_t page = ctx.r3.u32;
  __imp__sub_824159E0(ctx, base);
  const Mode mode = ModeOfRow(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow))));
  if (mode == Mode::kNone) return;
  const bool locked = mode == Mode::kDaily && !DailyOpen(base, page);
  SetName(ctx, base, U32(base, page + kPageName), locked ? harmony::daily::kLocked : NameLines(mode, RouteOfRow(base, page, mode), g_day), kSelectName);
}

// The map would give away the chapter Endless starts in. It is the first picture the page asks for.
REX_HOOK_RAW(sub_82415010) {
  const uint32_t page = ctx.r3.u32;
  const Mode mode = page ? ModeOfRow(ChapterOfRow(base, page, static_cast<int>(U32(base, page + kPageRow)))) : Mode::kNone;
  g_hide_map = mode == Mode::kEndless || (mode == Mode::kDaily && !DailyOpen(base, page));  // a locked one has no map of its own
  __imp__sub_82415010(ctx, base);
  g_hide_map = false;
}

REX_HOOK_RAW(sub_82476250) {
  if (g_hide_map) {
    g_hide_map = false;
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_82476250(ctx, base);
}
