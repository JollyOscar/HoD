// See prestige_rows.h.
//
//   page 39, main menu    texts sub_8243EAD0, hand sub_8243EE30(menu, row), draw sub_8243E8F8, end sub_8243DA68; +96 row 0..8, +100 state (0 =
//                         choosing), +106 leaving. A row has a black text and a red one that shows while the hand is on it.
//   page 12, host's lobby texts sub_82408748, hand on the right page sub_82408C50(lobby, row), end sub_824070F8; +96 row 0..3, draw sub_824083E8, +100
//                         where the hand is (1 = right page), +108 shown, +110 leaving, +113 ready. One red text (+60) for the whole page, which the hand brings along.
//   page 13, guest's      texts sub_82406670, hand sub_82406B10, draw sub_82406478, end sub_82405668; the same but red +64, shown +104, leaving +106, ready +109.
// The draw is what shows and hides a page's texts, also while the book turns to another page and this one takes no step any more: ours follow there.
// The pages' ends get the page, whose +156 is the screen all others get; the screen has its page at +136, +132 (host's lobby) or +124 (guest's).
// The book turns by a page's two sheets, page +8 and +64: sheet +52 is the side it goes to (1 or 0), +44 the way there, which sub_823D9758 moves each
// step until it is 1 or 0 as well. The next page shares the sheet between them, and takes its steps meanwhile.
// A page sets its +153 in its last step, right before the turn starts.

#include "generated/default/harmonyrecomp_init.h"

#include "prestige_rows.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iterator>
#include <mutex>
#include <utility>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "database_row_core.h"
#include "game_text.h"
#include "guest_mem.h"
#include "menu_modes.h"
#include "menu_pages.h"
#include "prestige.h"
#include "prestige_core.h"
#include "prestige_page.h"
#include "testbot.h"
#include "widescreen.h"

extern "C" REX_FUNC(__imp__sub_82408748);
extern "C" REX_FUNC(__imp__sub_82406670);
extern "C" REX_FUNC(__imp__sub_8243E8F8);
extern "C" REX_FUNC(__imp__sub_824083E8);
extern "C" REX_FUNC(__imp__sub_82406478);
extern "C" REX_FUNC(__imp__sub_8243DA68);
extern "C" REX_FUNC(__imp__sub_824070F8);
extern "C" REX_FUNC(__imp__sub_82405668);

namespace harmony::prestige_rows {
namespace {

using namespace harmony::game_text;
using database_row::Hand;
using database_row::Row;
using database_row::Rows;
using Clock = std::chrono::steady_clock;

struct Menu {
  int page;
  uint32_t places;  // table: x and y of the screen's texts
  uint32_t which;   // table: row -> which text is its name
  int above, below;  // the game's rows round ours
  uint32_t leaving, ready;  // 0 = there is no such thing
  uint32_t red;     // the one red text of the page, 0 = every row has its own
  uint32_t page_at;  // where the screen has its page
  PPCFunc* hand;
};
const Menu kMenus[] = {
    {kMainMenu, 0x828FDD58u, 0x821CA7CCu, 7, 8, 106u, 0u, 0u, 136u, sub_8243EE30},
    {kHostLobby, 0x828FB168u, 0x821D13DCu, 3, 0, 110u, 113u, 60u, 132u, sub_82408C50},
    {kGuestLobby, 0x828FAFC8u, 0x821D1574u, 3, 0, 106u, 109u, 64u, 124u, sub_82406B10},
};
constexpr uint32_t kRow = 96u, kState = 100u, kRedTexts = 9u;  // of the main menu: a row's red text comes that much after its black one
constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u, kPageScreen = 156u, kPageLeaves = 153u, kButtonA = 13u, kConfirmSound = 4u;
constexpr uint32_t kFriendsPanel = 0x8291D950u;  // -> -> object: +28 there, +36 open
constexpr const char* kName = "Prestige";

const Menu* MenuOf(int page) {
  const auto* m = std::find_if(std::begin(kMenus), std::end(kMenus), [page](const Menu& menu) { return menu.page == page; });
  return m == std::end(kMenus) ? nullptr : m;
}

// As in database_row.cpp: only the game thread changes rows, the lock is for a text destroyed on another thread and is never held round a call.
std::mutex g_mutex;
Rows g_rows;
std::atomic<size_t> g_count{0};
bool g_hides = false;  // game thread

struct Orb {  // for the UI thread
  Clock::time_point at{};
  float x = 0.0f, y = 0.0f;  // of the row's text, in 1280 x 720
  int page = 0;
};
Orb g_orb;  // guarded by g_mutex

uint32_t TextOf(uint8_t* base, const Menu& menu, int row) { return REX_LOAD_U32(menu.which + 4u * static_cast<uint32_t>(row)); }
uint32_t PlaceX(uint8_t* base, const Menu& menu, int row) { return menu.places + 8u * TextOf(base, menu, row); }
uint32_t PlaceY(uint8_t* base, const Menu& menu, int row) { return PlaceX(base, menu, row) + 4u; }
float Pitch(uint8_t* base, const Menu& menu) { return LoadF32(base, PlaceY(base, menu, menu.above)) - LoadF32(base, PlaceY(base, menu, menu.above - 1)); }
float OurY(uint8_t* base, const Menu& menu) { return LoadF32(base, PlaceY(base, menu, menu.above)) + Pitch(base, menu); }

// Exit Game stands one line lower from now on.
void MakeRoom(uint8_t* base) {
  const Menu& menu = kMenus[0];
  const uint32_t black = PlaceY(base, menu, menu.below), red = black + 8u * kRedTexts;
  const float pitch = Pitch(base, menu), gap = LoadF32(base, black) - LoadF32(base, PlaceY(base, menu, menu.above));
  if (pitch < 20.0f || std::abs(gap - pitch) > 0.5f) return;  // done, or a game version with other numbers
  StoreF32(base, black, LoadF32(base, black) + pitch);
  StoreF32(base, red, LoadF32(base, red) + pitch);
}

const char* Line() {
  const int level = prestige::Level();
  return level >= prestige::kMaxLevel ? "You have reached the highest level."
         : prestige::CanPrestige(level, prestige::Seals()) ? "All 11 Legend seals are yours. Start over, stronger."
                                                            : "Collect your Legend seals.";
}

Row TakeRow(uint32_t screen) {
  std::lock_guard lock(g_mutex);
  const Row row = g_rows.Take(screen);
  g_count.store(g_rows.size(), std::memory_order_relaxed);
  return row;
}

void OnTexts(PPCContext& ctx, uint8_t* base, uint32_t screen, int page) {
  const Menu& menu = *MenuOf(page);
  if (const Row old = TakeRow(screen); old.screen) {
    std::lock_guard lock(g_mutex);
    Show(base, old.black, false);
    Show(base, old.red, false);
  }
  const float pitch = Pitch(base, menu);
  if (!screen || !Buffer() || REX_LOAD_U32(kTexts) == 0u || pitch < 20.0f || pitch > 120.0f) {
    REXLOG_WARN("[prestige] no row on page {}", page);
    return;
  }
  const uint32_t like = REX_LOAD_U32(screen + 4u * TextOf(base, menu, menu.above));
  const float x = LoadF32(base, PlaceX(base, menu, menu.above)), y = OurY(base, menu);
  Row row;
  row.menu = page;
  row.black = Make(ctx, base, like, kName, x, y, 0x000000FFu, kBigFont);
  row.red = Make(ctx, base, like, kName, x - 1.0f, y - 1.0f, 0xFF0000FFu, kBigFont);
  if (!row.black.object || !row.red.object) {
    for (const Text& text : {row.black, row.red}) {
      if (text.widget) Call(ctx, base, sub_82370798, text.widget);
    }
    REXLOG_WARN("[prestige] no row on page {}: its texts could not be made", page);
    return;
  }
  row.screen = screen;
  if (testbot::Active()) REXLOG_INFO("[test] prestige row of page {} made", page);
  std::lock_guard lock(g_mutex);
  g_rows.Add(row);
  g_count.store(g_rows.size(), std::memory_order_relaxed);
}

void OnGone(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  const Row row = TakeRow(screen);
  if (!row.screen) return;
  if (testbot::Active()) REXLOG_INFO("[test] prestige row of page {} gone", row.menu);
  for (const Text& text : {row.black, row.red}) {
    if (!text.object) continue;
    if (REX_LOAD_U32(kTexts) != 0u) Call(ctx, base, sub_82370798, text.widget);
    else Show(base, text, false);
  }
  if (row.opened && menu_pages::IsOpen()) menu_pages::Close();
}

// The game's own red text, which stands at the row above while the hand is on ours.
void ShowGamesRed(uint8_t* base, uint32_t screen, const Menu& menu, bool shows) {
  const uint32_t red = REX_LOAD_U32(screen + (menu.red != 0u ? menu.red : 4u * (TextOf(base, menu, menu.above) + kRedTexts)));
  if (red) REX_STORE_U8(red + kVisible, shows ? 1u : 0u);
}

// The book is still turning to or from the page of this screen.
bool Turning(uint32_t screen, const Menu& menu) {
  const uint32_t page = guest::U32(screen + menu.page_at);
  if (!guest::IsGuestPtr(page)) return false;
  for (const uint32_t at : {8u, 64u}) {
    const uint32_t sheet = guest::U32(page + at);
    if (!guest::IsGuestPtr(sheet)) continue;
    const float way = guest::F32(sheet + 44u);
    if (guest::U32(sheet + 52u) == 1u ? way < 1.0f : way > 0.0f) return true;
  }
  return false;
}

// Our texts show with the row above, which the game shows and hides with the page. The orb is no part of the page, so it waits until that lies flat.
void Follow(uint8_t* base, uint32_t screen, const Menu& menu) {
  std::lock_guard lock(g_mutex);
  Row* row = g_rows.Find(screen);
  if (!row) return;
  g_rows.Seen(screen);
  const uint32_t above = REX_LOAD_U32(screen + 4u * TextOf(base, menu, menu.above));
  row->black.shows = above && REX_LOAD_U8(above + kVisible) != 0u;
  row->red.shows = row->black.shows && row->on;
  Show(base, row->black, row->black.shows);
  Show(base, row->red, row->red.shows);
  if (row->on) ShowGamesRed(base, screen, menu, false);
  const uint32_t page = REX_LOAD_U32(screen + menu.page_at);
  const bool leaves = page && REX_LOAD_U8(page + kPageLeaves) != 0u;
  const bool orb = row->black.shows && !leaves && !Turning(screen, menu);
  if (!orb && g_orb.page == menu.page) g_orb = {};  // at once, not when it is too old
  if (orb) g_orb = {Clock::now(), LoadF32(base, PlaceX(base, menu, menu.above)) * kUnits, OurY(base, menu) * kUnits, menu.page};
}

// The game's hand goes to the row above, which stands in our place meanwhile.
void HandToRow(PPCContext& ctx, uint8_t* base, uint32_t screen, const Menu& menu) {
  const uint32_t above = PlaceY(base, menu, menu.above), y = REX_LOAD_U32(above);
  StoreF32(base, above, OurY(base, menu));
  Call(ctx, base, menu.hand, screen, menu.above);
  REX_STORE_U32(above, y);
  const uint32_t line = REX_LOAD_U32(screen);
  menu_modes::SetText(ctx, base, line, Line());
  Call(ctx, base, sub_823DC8B8, line);  // puts it in the middle, by its number of lines
}

// Test bed, UI thread: the orb was just drawn, for the first time since it was away or again.
void LogOrb(int page, bool first) {
  if (first) REXLOG_INFO("[test] prestige orb of page {} comes", page);
  std::lock_guard lock(g_mutex);
  for (const Row& row : g_rows.All())
    if (row.menu == page && Turning(row.screen, *MenuOf(page))) REXLOG_INFO("[test] prestige orb of page {} shows while the book turns", page);
}

// Test bed: a text of ours that shows while the game's row above it doesn't is on somebody else's page.
void LogLeftBehind(uint8_t* base) {
  for (const Row& row : g_rows.All()) {
    const Menu& menu = *MenuOf(row.menu);
    const uint32_t above = REX_LOAD_U32(row.screen + 4u * TextOf(base, menu, menu.above));
    const bool ours = row.black.object && REX_LOAD_U8(row.black.widget + kVisible) != 0u, games = above && REX_LOAD_U8(above + kVisible) != 0u;
    if (ours && !games) REXLOG_INFO("[test] prestige row of page {} shows without its page", row.menu);
  }
}

bool FriendsPanelOpen(uint8_t* base) {
  const uint32_t holder = REX_LOAD_U32(kFriendsPanel);
  const uint32_t panel = holder ? REX_LOAD_U32(holder) : 0u;
  return panel && REX_LOAD_U32(panel + 28u) != 0u && REX_LOAD_U32(panel + 36u) != 0u;
}

// The hand is among these rows.
bool Choosing(uint8_t* base, uint32_t screen, const Menu& menu) {
  return REX_LOAD_U32(screen + kState) == (menu.page == kMainMenu ? 0u : 1u) && REX_LOAD_U8(screen + menu.leaving) == 0u &&
         (menu.ready == 0u || REX_LOAD_U8(screen + menu.ready) == 0u);
}

}  // namespace

Step::Step(PPCContext& ctx, uint8_t* base, uint32_t screen, int page) : ctx_(ctx), base_(base), screen_(screen), page_(page) {
  Row* row = g_rows.Find(screen);
  const Menu& menu = *MenuOf(page);
  if (!row) return;
  if (menu_pages::IsOpen()) {
    if (!row->opened) return;
    g_hides = true;
    if (menu.ready != 0u && REX_LOAD_U8(screen + menu.ready) != 0u) menu_pages::Close();  // the next stage is about to start
    return;
  }
  row->opened = false;
  if (!Choosing(base, screen, menu)) {
    row->on = false;  // the game puts the hand to its own row when it comes back
    return;
  }
  row->before = static_cast<int>(REX_LOAD_U32(screen + kRow));
  if (!row->on || FriendsPanelOpen(base) || (Call(ctx, base, sub_82445228, kButtonA, REX_LOAD_U32(kSave + kSavePad)) & 0xFFu) == 0u) return;
  Call(ctx, base, sub_823DC270, kConfirmSound);
  prestige_page::Reset();
  menu_pages::Open(menu_pages::Page::kPrestige);
  row->opened = true;
  skip = true;
}

Step::~Step() {
  uint8_t* base = base_;  // for REX_LOAD
  g_hides = false;
  Row* row = g_rows.Find(screen_);  // again: the page may have been taken down in its step
  if (!row) return;
  const Menu& menu = *MenuOf(page_);
  if (!skip && Choosing(base_, screen_, menu) && !row->opened) {
    const Hand hand = database_row::Step(row->on, row->before, static_cast<int>(REX_LOAD_U32(screen_ + kRow)), menu.above, menu.below);
    row->on = hand.ours;
    if (hand.moved) {
      REX_STORE_U32(screen_ + kRow, static_cast<uint32_t>(hand.row));
      if (hand.ours) HandToRow(ctx_, base_, screen_, menu);
      else {
        Call(ctx_, base_, menu.hand, screen_, hand.row);
        if (menu.red != 0u) ShowGamesRed(base_, screen_, menu, true);  // one for all rows, so nobody else shows it again
      }
    }
  }
  Follow(base_, screen_, menu);
}

bool HandOnRow() {
  std::lock_guard lock(g_mutex);
  return g_rows.HandOnRow();
}
bool HidesButtons() { return g_hides; }

void OnFrame(uint8_t* base) {
  if (g_count.load(std::memory_order_relaxed) == 0u) return;
  std::lock_guard lock(g_mutex);
  if (testbot::Active()) LogLeftBehind(base);
  g_rows.Frame([base](const Row& row) {
    Show(base, row.black, false);
    Show(base, row.red, false);
  });
}

void OnTextDestroyed(uint32_t object) {
  if (g_count.load(std::memory_order_relaxed) == 0u) return;
  std::lock_guard lock(g_mutex);
  g_rows.Destroyed(object);
}

void Draw(ImGuiIO& io) {
  Orb orb;
  {
    std::lock_guard lock(g_mutex);
    orb = g_orb;
  }
  static float alpha = 0.0f;
  const bool there = orb.page != 0 && Clock::now() - orb.at < std::chrono::milliseconds(120) && !menu_pages::IsOpen();
  alpha = there ? std::min(1.0f, alpha + io.DeltaTime / 0.2f) : 0.0f;
  const int level = prestige::Level();
  static bool drawn = false;  // for the test bed
  const bool first = !std::exchange(drawn, false);
  if (!there || level == 0) return;
  const widescreen::core::Frame frame = widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y);
  if (!frame.ui.Valid()) return;
  constexpr float kBeside = 142.0f, kUp = 7.0f, kHigh = 64.0f;  // right of the word, two pixels each at 1440p
  const ImVec2 unit(frame.ui.w / 1280.0f, frame.ui.h / 720.0f);
  prestige_page::DrawOrb(ImGui::GetBackgroundDrawList(), level, {frame.ui.x + (orb.x + kBeside) * unit.x, frame.ui.y + (orb.y - kUp) * unit.y}, kHigh * unit.y, alpha);
  drawn = true;
  if (testbot::Active()) LogOrb(orb.page, first);
}

}  // namespace harmony::prestige_rows

namespace rows = harmony::prestige_rows;

REX_HOOK_RAW(sub_82408748) {
  const uint32_t lobby = ctx.r3.u32;
  __imp__sub_82408748(ctx, base);
  rows::OnTexts(ctx, base, lobby, rows::kHostLobby);
}
REX_HOOK_RAW(sub_82406670) {
  const uint32_t lobby = ctx.r3.u32;
  __imp__sub_82406670(ctx, base);
  rows::OnTexts(ctx, base, lobby, rows::kGuestLobby);
}
// The main menu's texts are menu_pages.cpp's hook
void harmony::prestige_rows::BeforeMainMenuTexts(uint8_t* base) { MakeRoom(base); }
void harmony::prestige_rows::OnMainMenuTexts(PPCContext& ctx, uint8_t* base, uint32_t menu) { OnTexts(ctx, base, menu, kMainMenu); }

REX_HOOK_RAW(sub_8243E8F8) {
  const uint32_t menu = ctx.r3.u32;
  __imp__sub_8243E8F8(ctx, base);
  rows::Follow(base, menu, rows::kMenus[0]);
}
REX_HOOK_RAW(sub_824083E8) {
  const uint32_t lobby = ctx.r3.u32;
  __imp__sub_824083E8(ctx, base);
  rows::Follow(base, lobby, rows::kMenus[1]);
}
REX_HOOK_RAW(sub_82406478) {
  const uint32_t lobby = ctx.r3.u32;
  __imp__sub_82406478(ctx, base);
  rows::Follow(base, lobby, rows::kMenus[2]);
}

REX_HOOK_RAW(sub_8243DA68) {
  rows::OnGone(ctx, base, REX_LOAD_U32(ctx.r3.u32 + rows::kPageScreen));
  __imp__sub_8243DA68(ctx, base);
}
REX_HOOK_RAW(sub_824070F8) {
  rows::OnGone(ctx, base, REX_LOAD_U32(ctx.r3.u32 + rows::kPageScreen));
  __imp__sub_824070F8(ctx, base);
}
REX_HOOK_RAW(sub_82405668) {
  rows::OnGone(ctx, base, REX_LOAD_U32(ctx.r3.u32 + rows::kPageScreen));
  __imp__sub_82405668(ctx, base);
}
