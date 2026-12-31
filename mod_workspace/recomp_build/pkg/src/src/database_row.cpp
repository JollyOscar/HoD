// The Database row in the menu with the compendiums: see database_row.h.
//
// Page 17: sub_823ED5A8 makes it (its texts in sub_823EE488), sub_823EDAA8 is its step, sub_823EE0E0 gets it ready to draw (which texts show),
// sub_823ED708 takes it down. Its screen (page +156): +0.. 65 texts, +268 hand, +280 row, +284 shown, +286 on its way to another page, +296 busy,
// +308 its page (+153 leaving). Every row has two texts, a black one (12..21) and a red one (22..31) that shows while the hand is on it.
// Where all texts stand is one table, which sub_823EF1A0 also reads to put the hand to a row; only this page uses it.
// The object has no room for more texts: ours are kept here, and shown and freed together with the game's.
// The draw list belongs to no page: a text of ours that outlives its page stays on every menu after it. So each page has its own row here (Rows), and
// OnFrame hides the texts of a page that neither steps nor draws any more, however it went away.

#include "generated/default/harmonyrecomp_init.h"

#include "database_row.h"

#include <atomic>
#include <cmath>
#include <mutex>

#include <rex/hook.h>
#include <rex/logging.h>

#include "database_row_core.h"
#include "game_text.h"
#include "menu_modes.h"
#include "menu_pages.h"

extern "C" REX_FUNC(__imp__sub_823EE0E0);
extern "C" REX_FUNC(__imp__sub_823ED708);

namespace harmony::database_row {
namespace {

using namespace harmony::game_text;

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kPlaces = 0x828F9488u;   // x and y of the 65 texts
constexpr uint32_t kFriendsPanel = 0x8291D950u;  // -> -> object: +28 there, +36 open
constexpr uint32_t kPageLeaving = 153u, kPageScreen = 156u;
constexpr uint32_t kScreenRow = 280u, kScreenShown = 284u, kScreenLeaving = 286u, kScreenBusy = 296u, kScreenPage = 308u;
constexpr uint32_t kBlack = 12u, kRed = 22u;  // the first row's texts
constexpr uint32_t kButtonA = 13u, kConfirmSound = 4u;
constexpr const char* kName = "Database";
constexpr const char* kLine = "Look up every character, item, skill, enemy and chapter.";

// Only the game thread adds, takes and changes rows. The lock is for a text destroyed on another thread; never hold it round a call into the game,
// which may destroy one of ours.
std::mutex g_mutex;
Rows g_rows;
std::atomic<size_t> g_count{0};  // rows, for the hook that every text of the game passes

constexpr uint32_t PlaceX(uint32_t text) { return kPlaces + 8u * text; }
constexpr uint32_t PlaceY(uint32_t text) { return PlaceX(text) + 4u; }

Row TakeRow(uint32_t screen) {
  std::lock_guard lock(g_mutex);
  const Row row = g_rows.Take(screen);
  g_count.store(g_rows.size(), std::memory_order_relaxed);
  return row;
}

// The hand to our row, and the line at the top that explains it. The game does it for the row above, which stands in our place meanwhile.
void HandToRow(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  const uint32_t above = PlaceY(kBlack + kRowAbove), y = REX_LOAD_U32(above);
  StoreF32(base, above, RowY(kOurPlace));
  Call(ctx, base, sub_823EF1A0, screen, kRowAbove);
  REX_STORE_U32(above, y);
  const uint32_t line = REX_LOAD_U32(screen);
  menu_modes::SetText(ctx, base, line, kLine);
  Call(ctx, base, sub_823DC8B8, line);  // puts it in the middle, by its number of lines
}

bool FriendsPanelOpen(uint8_t* base) {
  const uint32_t holder = REX_LOAD_U32(kFriendsPanel);
  const uint32_t panel = holder ? REX_LOAD_U32(holder) : 0u;
  return panel && REX_LOAD_U32(panel + 28u) != 0u && REX_LOAD_U32(panel + 36u) != 0u;
}

bool TakesButtons(uint8_t* base, uint32_t screen) {
  return REX_LOAD_U8(screen + kScreenLeaving) == 0u && REX_LOAD_U8(REX_LOAD_U32(screen + kScreenPage) + kPageLeaving) == 0u &&
         REX_LOAD_U32(screen + kScreenBusy) == 0u && !FriendsPanelOpen(base);
}

bool RowsMoved(uint8_t* base) { return LoadF32(base, PlaceY(kBlack)) == RowY(0); }

}  // namespace

void BeforePage(uint8_t* base) {
  if (RowsMoved(base)) return;
  for (int row = 0; row < kGameRows; ++row) {  // a game version with other numbers keeps its page as it is
    if (std::abs(LoadF32(base, PlaceY(kBlack + row)) - (kGameFirstY + kGamePitch * row)) > 0.5f) return;
  }
  for (int row = 0; row < kGameRows; ++row) {
    StoreF32(base, PlaceY(kBlack + row), RowY(PlaceOf(row)));
    StoreF32(base, PlaceY(kRed + row), RowY(PlaceOf(row)) - 1.0f);  // the black one behind it is its shadow
  }
}

void OnPage(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  if (const Row old = TakeRow(screen); old.screen) {  // its page is gone, or this one could not be in its place
    std::lock_guard lock(g_mutex);
    Show(base, old.black, false);
    Show(base, old.red, false);
    REXLOG_WARN("[mod] Database row: a menu was gone without being taken down");
  }
  if (!screen || !Buffer() || REX_LOAD_U32(kTexts) == 0u || !RowsMoved(base)) {
    REXLOG_WARN("[mod] no Database row in this menu");
    return;
  }
  const uint32_t like = REX_LOAD_U32(screen + 4u * (kBlack + kRowAbove));
  const float x = LoadF32(base, PlaceX(kBlack + kRowAbove)), y = RowY(kOurPlace);
  Row row;
  row.black = Make(ctx, base, like, kName, x, y, 0x000000FFu);
  row.red = Make(ctx, base, like, kName, x - 1.0f, y - 1.0f, 0xFF0000FFu);
  if (!row.black.object || !row.red.object) {
    for (const Text& text : {row.black, row.red}) {
      if (text.widget) Call(ctx, base, sub_82370798, text.widget);
    }
    REXLOG_WARN("[mod] no Database row in this menu: its texts could not be made");
    return;
  }
  row.screen = screen;
  std::lock_guard lock(g_mutex);
  if (g_rows.size() != 0u) REXLOG_INFO("[mod] Database row: a menu opened before the last one was taken down ({} there)", g_rows.size());
  g_rows.Add(row);
  g_count.store(g_rows.size(), std::memory_order_relaxed);
}

void OnThere(uint8_t* base, uint32_t screen) {
  if (g_count.load(std::memory_order_relaxed) == 0u) return;
  std::lock_guard lock(g_mutex);
  if (!g_rows.Seen(screen)) return;
  const Row& row = *g_rows.Find(screen);
  Show(base, row.black, row.black.shows);
  Show(base, row.red, row.red.shows);
}

void OnFrame(uint8_t* base) {
  if (g_count.load(std::memory_order_relaxed) == 0u) return;
  std::lock_guard lock(g_mutex);
  g_rows.Frame([base](const Row& row) {
    if (row.black.shows || row.red.shows) REXLOG_WARN("[mod] Database row: its menu is not there any more and was not taken down; hidden");
    Show(base, row.black, false);
    Show(base, row.red, false);
  });
}

void OnTextDestroyed(uint32_t object) {
  if (g_count.load(std::memory_order_relaxed) == 0u) return;
  std::lock_guard lock(g_mutex);
  g_rows.Destroyed(object);
}

bool BeforeStep(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  Row* row = g_rows.Find(screen);
  if (!row) return false;
  if (menu_pages::IsOpen()) return true;
  row->opened = false;
  row->before = static_cast<int>(REX_LOAD_U32(screen + kScreenRow));
  if (!row->on || !TakesButtons(base, screen) || (Call(ctx, base, sub_82445228, kButtonA, REX_LOAD_U32(kSave + kSavePad)) & 0xFFu) == 0u) return false;
  Call(ctx, base, sub_823DC270, kConfirmSound);
  menu_pages::Open(menu_pages::Page::kDatabase);
  row->opened = true;
  return true;
}

void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  Row* row = g_rows.Find(screen);  // again: the page may have been taken down in its step
  if (!row) return;
  const Hand hand = Step(row->on, row->before, static_cast<int>(REX_LOAD_U32(screen + kScreenRow)));
  row->on = hand.ours;
  if (!hand.moved) return;
  REX_STORE_U32(screen + kScreenRow, static_cast<uint32_t>(hand.row));
  if (hand.ours) HandToRow(ctx, base, screen);
  else Call(ctx, base, sub_823EF1A0, screen, hand.row);
}

bool HandOnRow() {
  std::lock_guard lock(g_mutex);
  return g_rows.HandOnRow();
}

namespace {

void OnShown(uint8_t* base, uint32_t screen) {
  std::lock_guard lock(g_mutex);
  Row* row = g_rows.Find(screen);
  if (!row) return;
  g_rows.Seen(screen);
  row->black.shows = REX_LOAD_U8(screen + kScreenShown) != 0u;
  row->red.shows = row->black.shows && row->on;
  Show(base, row->black, row->black.shows);
  Show(base, row->red, row->red.shows);
  if (row->on) REX_STORE_U8(REX_LOAD_U32(screen + 4u * (kRed + kRowAbove)) + kVisible, 0u);
}

void OnGone(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  const Row row = TakeRow(screen);
  if (!row.screen) return;
  for (const Text& text : {row.black, row.red}) {
    if (!text.object) continue;  // the game has destroyed it itself
    if (REX_LOAD_U32(kTexts) != 0u) Call(ctx, base, sub_82370798, text.widget);
    else Show(base, text, false);
  }
  // The player died at the grimoire, or the room is gone: the book doesn't stay over the game.
  if (row.opened && menu_pages::IsOpen()) menu_pages::Close();
}

}  // namespace
}  // namespace harmony::database_row

REX_HOOK_RAW(sub_823EE0E0) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_823EE0E0(ctx, base);
  harmony::database_row::OnShown(base, screen);
}

REX_HOOK_RAW(sub_823ED708) {
  harmony::database_row::OnGone(ctx, base, REX_LOAD_U32(ctx.r3.u32 + harmony::database_row::kPageScreen));
  __imp__sub_823ED708(ctx, base);
}
