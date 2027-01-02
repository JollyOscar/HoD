// Pages of the mod's own over the game's main menu: see menu_pages.h.
//
// The main menu (page 39) as the game runs it: sub_8243EAD0 writes its texts, sub_8243EE30 moves the hand to a row and
// writes the line that explains it, sub_8243DEE8 is its step (called through stage_flow.cpp). Menu object: +0 its texts
// (the explaining line first), +96 row, +100 state (0 = choosing), +106 on its way to another page.

#include "generated/default/harmonyrecomp_init.h"

#include "menu_pages.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/windowed_app_context.h>

#include "achievements.h"
#include "book_loadouts.h"
#include "card_aura.h"
#include "database.h"
#include "game_dialog_nav.h"
#include "menu_modes.h"
#include "mod_extras.h"
#include "player_cards.h"
#include "prestige_page.h"
#include "prestige_rows.h"
#include "stage_flow.h"

extern "C" REX_FUNC(__imp__sub_8243EAD0);
extern "C" REX_FUNC(__imp__sub_8243EE30);
extern "C" REX_FUNC(__imp__sub_826564E8);  // XamShowAchievementsUI(player): shows nothing here

namespace harmony::menu_pages {
namespace {

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kRow = 96u, kState = 100u, kLeaving = 106u;
constexpr uint32_t kStorageRow = 6u, kDownloadsRow = 7u, kButtonA = 13u, kConfirmSound = 4u;
constexpr uint32_t kRowTexts[] = {0x821CA7CCu, 0x821CA844u};  // per row, which of the texts are its name: it has two, plain and red

std::atomic<bool> g_open{false};
std::atomic<int> g_tab{-1};  // to switch to
bool g_over_main_menu = false;  // UI thread, as everything below
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::WindowedAppContext* g_app = nullptr;

// The mod's text is small: whole steps keep its letters sharp.
float TextScale(float height) { return std::clamp(std::round(height / 540.0f), 1.0f, 4.0f); }

const char* NameOf(Page page) {
  return page == Page::kPrestige ? "Prestige" : page == Page::kAchievements ? "Achievements" : page == Page::kLoadouts ? "Loadouts" : page == Page::kDatabase ? "Database" : "Customization";
}

// The game's rows that do nothing useful on PC, and what they are now
struct RowOfOurs {
  uint32_t row;
  Page page;
  const char* line;  // explains it
};
constexpr RowOfOurs kOurs[] = {{kStorageRow, Page::kCustomization, "Your aura, your colors and your player card."},
                               {kDownloadsRow, Page::kDatabase, "Look up every character, item, skill, enemy and chapter."}};

const RowOfOurs* OursAt(uint32_t row) {
  const auto* found = std::find_if(std::begin(kOurs), std::end(kOurs), [row](const RowOfOurs& r) { return r.row == row; });
  return found == std::end(kOurs) ? nullptr : found;
}

class PageDialog final : public rex::ui::ImGuiDialog {
 public:
  PageDialog(rex::ui::ImGuiDrawer* drawer, Page page) : ImGuiDialog(drawer), page_(page) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    KeepPadFromGame();
    // An invitation was accepted; the player died at the book.
    if ((g_over_main_menu && !stage_flow::IsOnMainMenu()) || (page_ == Page::kLoadouts && !book_loadouts::BookOpen())) {
      menu_pages::Close();
      return;
    }
    if (page_ == Page::kDatabase) return DrawBook(io.DisplaySize, database::DrawBook);
    if (page_ == Page::kPrestige) return DrawBook(io.DisplaySize, prestige_page::DrawBook);
    const ImVec2 screen = io.DisplaySize;
    const float scale = TextScale(screen.y);
    const ImVec2 size(std::min(screen.x * 0.94f, screen.y * 1.35f), screen.y * 0.86f);
    ImGui::SetNextWindowPos({screen.x * 0.5f, screen.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize(size);
    // Only as it opens: later its own lists and colour pickers need the focus.
    if (!shown_) ImGui::SetNextWindowFocus();
    shown_ = true;
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBackground;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    // A list, a colour picker or a text box takes Back for itself first.
    const bool busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) || ImGui::IsAnyItemActive();
    bool back = false;
    if (ImGui::Begin("##hrmod_page", nullptr, kFlags)) {
      DrawBackdrop(screen);
      ImGui::SetWindowFontScale(scale);
      ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.35f, 1.0f), "%s", NameOf(page_));
      const char* hint = page_ == Page::kCustomization ? "LB / RB: Tab   B / Esc: Back" : "B / Esc: Back";
      const float button = ImGui::CalcTextSize(hint).x + 16.0f;
      ImGui::SameLine(std::max(0.0f, ImGui::GetWindowWidth() - button - 16.0f));
      back = ImGui::Button(hint, ImVec2(button, 0.0f));
      ImGui::Separator();
      if (page_ == Page::kAchievements) achievements::DrawPanel();
      else if (page_ == Page::kLoadouts) DrawChild(book_loadouts::DrawPanel);
      else DrawCustomization(busy);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (!busy && !was_busy_) {
      back = back || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    }
    was_busy_ = busy;
    if (back) menu_pages::Close();
  }

 private:
  // From this window, so that it also covers the mod's own boxes behind it (music player, difficulty).
  static void DrawBackdrop(ImVec2 screen) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 from = ImGui::GetWindowPos(), size = ImGui::GetWindowSize(), to(from.x + size.x, from.y + size.y);
    draw->PushClipRectFullScreen();
    draw->AddRectFilled({0.0f, 0.0f}, screen, IM_COL32(0, 0, 0, 225));
    draw->AddRectFilled(from, to, ImGui::GetColorU32(ImGuiCol_WindowBg));
    draw->AddRect(from, to, ImGui::GetColorU32(ImGuiCol_Border));
    draw->PopClipRect();
  }

  static void DrawChild(void (*draw)()) {
    const float scale = ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase;  // a child starts at the normal size
    if (ImGui::BeginChild("##page", ImVec2(0.0f, 0.0f), ImGuiChildFlags_NavFlattened)) {
      ImGui::SetWindowFontScale(scale);
      draw();
    }
    ImGui::EndChild();
  }

  void DrawBook(ImVec2 screen, bool (*draw)()) {
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(screen);
    if (!shown_) ImGui::SetNextWindowFocus();
    shown_ = true;
    // It moves its own pen: Dear ImGui's highlight stays out of it.
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
    bool leave = false;
    if (ImGui::Begin("##hrmod_book", nullptr, kFlags)) {
      ImGui::GetWindowDrawList()->AddRectFilled({0.0f, 0.0f}, screen, IM_COL32(0, 0, 0, 255));
      leave = draw();
    }
    ImGui::End();
    if (leave) menu_pages::Close();
  }

  void DrawCustomization(bool busy) {
    constexpr int kTabs = 3;
    int go = g_tab.exchange(-1, std::memory_order_relaxed);
    if (!busy && ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) go = (tab_ + kTabs - 1) % kTabs;
    if (!busy && ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) go = (tab_ + 1) % kTabs;
    if (!ImGui::BeginTabBar("##customization")) return;
    const auto tab = [&](int index, const char* name, void (*draw)()) {
      if (!ImGui::BeginTabItem(name, nullptr, go == index ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) return;
      tab_ = index;
      DrawChild(draw);
      ImGui::EndTabItem();
    };
    tab(0, "Auras", card_aura::DrawPanel);
    tab(1, "Color Palettes", extras::DrawPaletteEditor);
    tab(2, "Player Cards", player_cards::DrawPanel);
    ImGui::EndTabBar();
  }

  Page page_;
  int tab_ = 0;
  bool was_busy_ = false, shown_ = false;
};

PageDialog* g_page = nullptr;

void Remove() {
  delete g_page;
  g_page = nullptr;
}

bool PressedA(PPCContext& ctx, uint8_t* base) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = kButtonA;
  ctx.r4.u64 = REX_LOAD_U32(kSave + kSavePad);
  sub_82445228(ctx, base);
  const bool pressed = (ctx.r3.u32 & 0xFFu) != 0u;
  ctx = saved;
  return pressed;
}

void ConfirmSound(PPCContext& ctx, uint8_t* base) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = kConfirmSound;
  sub_823DC270(ctx, base);
  ctx = saved;
}

}  // namespace

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context) {
  g_drawer = drawer;
  g_app = app_context;
}

void Shutdown() {
  Remove();
  g_drawer = nullptr;
  g_app = nullptr;
  g_open.store(false, std::memory_order_relaxed);
}

void Open(Page page) {
  if (!g_app) return;
  if (g_open.exchange(true)) return;
  REXLOG_INFO("[mod] page opened: {}", NameOf(page));
  g_app->CallInUIThreadDeferred([page] {
    if (!g_drawer) {
      g_open.store(false, std::memory_order_relaxed);  // no page was made, so nothing would ever close it
      return;
    }
    Remove();
    g_over_main_menu = stage_flow::IsOnMainMenu();
    g_page = new PageDialog(g_drawer, page);
  });
}

void Close() {
  if (!g_app) return;
  g_app->CallInUIThreadDeferred([] {
    if (!g_page) return;
    Remove();
    g_open.store(false, std::memory_order_relaxed);
    REXLOG_INFO("[mod] page closed");
  });
}

bool IsOpen() { return g_open.load(std::memory_order_relaxed); }

void OnStageLoading() {
  if (IsOpen()) Close();
}

bool OnMainMenu(PPCContext& ctx, uint8_t* base) {
  if (IsOpen()) return true;
  const uint32_t menu = ctx.r3.u32;
  const RowOfOurs* row = OursAt(REX_LOAD_U32(menu + kRow));
  if (!row || REX_LOAD_U32(menu + kState) != 0u || REX_LOAD_U8(menu + kLeaving) != 0u) return false;
  if (!PressedA(ctx, base)) return false;
  ConfirmSound(ctx, base);
  Open(row->page);
  return true;
}

void TestTab(int tab) { g_tab.store(tab, std::memory_order_relaxed); }

}  // namespace harmony::menu_pages

namespace pages = harmony::menu_pages;

REX_HOOK_RAW(sub_8243EAD0) {
  const uint32_t menu = ctx.r3.u32;
  harmony::prestige_rows::BeforeMainMenuTexts(base);
  __imp__sub_8243EAD0(ctx, base);
  for (const auto& row : pages::kOurs) {
    for (const uint32_t table : pages::kRowTexts) {
      const uint32_t which = REX_LOAD_U32(table + 4u * row.row);
      harmony::menu_modes::SetText(ctx, base, REX_LOAD_U32(menu + 4u * which), pages::NameOf(row.page));
    }
  }
  harmony::prestige_rows::OnMainMenuTexts(ctx, base, menu);
}

REX_HOOK_RAW(sub_8243EE30) {
  const uint32_t menu = ctx.r3.u32;
  const auto* row = pages::OursAt(ctx.r4.u32);
  __imp__sub_8243EE30(ctx, base);
  if (!row) return;
  const uint32_t line = REX_LOAD_U32(menu);
  harmony::menu_modes::SetText(ctx, base, line, row->line);
  const PPCContext saved = ctx;
  ctx.r3.u64 = line;
  sub_823DC8B8(ctx, base);  // puts it in the middle, by its number of lines
  ctx = saved;
}

REX_HOOK_RAW(sub_826564E8) {
  __imp__sub_826564E8(ctx, base);
  pages::ConfirmSound(ctx, base);
  pages::Open(pages::Page::kAchievements);
}
