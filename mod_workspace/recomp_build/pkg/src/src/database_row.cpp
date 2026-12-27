// The Database row in the menu with the compendiums: see database_row.h.
//
// Page 17: sub_823ED5A8 makes it (its texts in sub_823EE488), sub_823EDAA8 is its step, sub_823EE0E0 gets it ready to draw (which texts show),
// sub_823ED708 takes it down. Its screen (page +156): +0.. 65 texts, +268 hand, +280 row, +284 shown, +286 on its way to another page, +296 busy,
// +308 its page (+153 leaving). Every row has two texts, a black one (12..21) and a red one (22..31) that shows while the hand is on it.
// Where all texts stand is one table, which sub_823EF1A0 also reads to put the hand to a row; only this page uses it.
// The object has no room for more texts: ours are kept here, and shown and freed together with the game's.

#include "generated/default/harmonyrecomp_init.h"

#include "database_row.h"

#include <bit>
#include <cmath>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "database_row_core.h"
#include "menu_modes.h"
#include "menu_pages.h"

extern "C" REX_FUNC(__imp__sub_823EE0E0);
extern "C" REX_FUNC(__imp__sub_823ED708);

namespace harmony::database_row {
namespace {

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kPlaces = 0x828F9488u;   // x and y of the 65 texts
constexpr uint32_t kTexts = 0x8291D8F8u;    // the game's list of texts; 0 = there is none
constexpr uint32_t kFriendsPanel = 0x8291D950u;  // -> -> object: +28 there, +36 open
constexpr uint32_t kPageLeaving = 153u, kPageScreen = 156u;
constexpr uint32_t kScreenRow = 280u, kScreenShown = 284u, kScreenLeaving = 286u, kScreenBusy = 296u, kScreenPage = 308u;
constexpr uint32_t kBlack = 12u, kRed = 22u;  // the first row's texts
constexpr uint32_t kTextVisible = 14u, kTextHolder = 16u;
constexpr uint32_t kSetPosition = 0u, kSetColour = 12u;  // methods of a text
constexpr uint32_t kButtonA = 13u, kConfirmSound = 4u, kRowFont = 1u, kBuffer = 64u;
constexpr float kUnits = 2.0f / 3.0f;  // the table's units to the screen's
constexpr const char* kName = "Database";
constexpr const char* kLine = "Look up every character, item, skill, enemy and chapter.";

struct Row {
  uint32_t screen = 0, black = 0, red = 0;
  bool on = false;      // the hand is on it
  bool opened = false;  // the database was opened from here
  int before = 0;       // the game's row before its step
};
Row g_row;  // game thread; there is one such page at a time

float LoadF32(uint8_t* base, uint32_t address) { return std::bit_cast<float>(REX_LOAD_U32(address)); }
void StoreF32(uint8_t* base, uint32_t address, float value) { REX_STORE_U32(address, std::bit_cast<uint32_t>(value)); }
constexpr uint32_t PlaceX(uint32_t text) { return kPlaces + 8u * text; }
constexpr uint32_t PlaceY(uint32_t text) { return PlaceX(text) + 4u; }

template <class... Args>
uint32_t Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  const PPCContext saved = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)..., 0u};
  constexpr size_t kCount = sizeof...(args);
  if constexpr (kCount > 0) ctx.r3.u64 = values[0];
  if constexpr (kCount > 1) ctx.r4.u64 = values[1];
  if constexpr (kCount > 2) ctx.r5.u64 = values[2];
  function(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  return result;
}

uint32_t Buffer() {
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
  return buffer;
}

// What a text looks like: +60/+64 scale, +68 spacing, +120 alignment
uint32_t LookOf(uint8_t* base, uint32_t text) {
  const uint32_t holder = text ? REX_LOAD_U32(text + kTextHolder) : 0u;
  const uint32_t object = holder ? REX_LOAD_U32(holder) : 0u;
  return object ? REX_LOAD_U32(object + 4u) : 0u;
}

// A text like the game's own `like`, on our row
uint32_t MakeText(PPCContext& ctx, uint8_t* base, uint32_t like, float x, float y, uint32_t rgba) {
  std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<char*>(Buffer()), kName, std::strlen(kName) + 1u);
  const uint32_t text = Call(ctx, base, sub_82370628, Buffer(), kRowFont, 0u);
  if (!text) return 0u;
  const uint32_t from = LookOf(base, like), to = LookOf(base, text);
  if (from && to) {
    for (const uint32_t part : {60u, 64u, 68u, 120u}) REX_STORE_U32(to + part, REX_LOAD_U32(from + part));
  }
  const PPCContext saved = ctx;
  ctx.r3.u64 = text;
  ctx.f1.f64 = x * kUnits;
  ctx.f2.f64 = y * kUnits;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(text) + kSetPosition));
  REX_STORE_U32(Buffer(), rgba);
  ctx = saved;
  ctx.r3.u64 = text;
  ctx.r4.u64 = Buffer();
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(text) + kSetColour));
  ctx = saved;
  REX_STORE_U8(text + kTextVisible, 0u);
  return text;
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
  g_row = {};
  if (!screen || !Buffer() || REX_LOAD_U32(kTexts) == 0u || !RowsMoved(base)) {
    REXLOG_WARN("[mod] no Database row in this menu");
    return;
  }
  const uint32_t like = REX_LOAD_U32(screen + 4u * (kBlack + kRowAbove));
  const float x = LoadF32(base, PlaceX(kBlack + kRowAbove)), y = RowY(kOurPlace);
  g_row.black = MakeText(ctx, base, like, x, y, 0x000000FFu);
  g_row.red = MakeText(ctx, base, like, x - 1.0f, y - 1.0f, 0xFF0000FFu);
  if (g_row.black && g_row.red) g_row.screen = screen;
}

bool BeforeStep(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  if (screen != g_row.screen) return false;
  if (menu_pages::IsOpen()) return true;
  g_row.opened = false;
  g_row.before = static_cast<int>(REX_LOAD_U32(screen + kScreenRow));
  if (!g_row.on || !TakesButtons(base, screen) || (Call(ctx, base, sub_82445228, kButtonA, REX_LOAD_U32(kSave + kSavePad)) & 0xFFu) == 0u) return false;
  Call(ctx, base, sub_823DC270, kConfirmSound);
  menu_pages::Open(menu_pages::Page::kDatabase);
  g_row.opened = true;
  return true;
}

void AfterStep(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  if (screen != g_row.screen) return;
  const Hand hand = Step(g_row.on, g_row.before, static_cast<int>(REX_LOAD_U32(screen + kScreenRow)));
  g_row.on = hand.ours;
  if (!hand.moved) return;
  REX_STORE_U32(screen + kScreenRow, static_cast<uint32_t>(hand.row));
  if (hand.ours) HandToRow(ctx, base, screen);
  else Call(ctx, base, sub_823EF1A0, screen, hand.row);
}

bool HandOnRow() { return g_row.screen != 0u && g_row.on; }

namespace {

void OnShown(uint8_t* base, uint32_t screen) {
  if (screen != g_row.screen) return;
  const bool shown = REX_LOAD_U8(screen + kScreenShown) != 0u;
  REX_STORE_U8(g_row.black + kTextVisible, shown ? 1u : 0u);
  REX_STORE_U8(g_row.red + kTextVisible, shown && g_row.on ? 1u : 0u);
  if (g_row.on) REX_STORE_U8(REX_LOAD_U32(screen + 4u * (kRed + kRowAbove)) + kTextVisible, 0u);
}

void OnGone(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  if (!screen || screen != g_row.screen) return;
  if (REX_LOAD_U32(kTexts) != 0u) {
    Call(ctx, base, sub_82370798, g_row.black);
    Call(ctx, base, sub_82370798, g_row.red);
  }
  // The stage starts, or the player died at the grimoire: the book doesn't stay over the game.
  if (g_row.opened && menu_pages::IsOpen()) menu_pages::Close();
  g_row = {};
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
