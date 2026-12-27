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
#include "stage_flow.h"

extern "C" REX_FUNC(__imp__sub_8243EAD0);
extern "C" REX_FUNC(__imp__sub_8243EE30);
extern "C" REX_FUNC(__imp__sub_826564E8);  // XamShowAchievementsUI(player): shows nothing here

namespace harmony::menu_pages {
namespace {

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u;
constexpr uint32_t kRow = 96u, kState = 100u, kLeaving = 106u;
constexpr uint32_t kStorageRow = 6u, kButtonA = 13u, kConfirmSound = 4u;
constexpr uint32_t kRowTexts[] = {0x821CA7CCu, 0x821CA844u};  // per row, which of the texts are its name: it has two, plain and red

std::atomic<bool> g_open{false};
std::atomic<int> g_tab{-1};  // to switch to
std::atomic<bool> g_database{false};  // to be opened over the page that is open
bool g_over_main_menu = false;  // UI thread, as everything below
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::WindowedAppContext* g_app = nullptr;

// The mod's text is small: whole steps keep its letters sharp.
float TextScale(float height) { return std::clamp(std::round(height / 540.0f), 1.0f, 4.0f); }

const char* NameOf(Page page) {
  return page == Page::kAchievements ? "Achievements" : page == Page::kLoadouts ? "Loadouts" : page == Page::kDatabase ? "Database" : "Customization";
}

class PageDialog final : public rex::ui::ImGuiDialog {
 public:
  PageDialog(rex::ui::ImGuiDrawer* drawer, Page page) : ImGuiDialog(drawer), page_(page), under_(page) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    KeepPadFromGame();
    // An invitation was accepted; the player died at the book.
    if ((g_over_main_menu && !stage_flow::IsOnMainMenu()) || (page_ == Page::kLoadouts && !book_loadouts::BookOpen())) {
      menu_pages::Close();
      return;
    }
    if (g_database.exchange(false, std::memory_order_relaxed)) page_ = Page::kDatabase;
    if (page_ == Page::kDatabase) return DrawDatabase(io.DisplaySize);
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

  // A window of its own, so that the page under it keeps its tab and place.
  void DrawDatabase(ImVec2 screen) {
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(screen);
    if (!shown_book_) ImGui::SetNextWindowFocus();
    shown_book_ = true;
    // It moves its own pen: Dear ImGui's highlight stays out of it.
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
    bool leave = false;
    if (ImGui::Begin("##hrmod_book", nullptr, kFlags)) {
      ImGui::GetWindowDrawList()->AddRectFilled({0.0f, 0.0f}, screen, IM_COL32(0, 0, 0, 255));
      leave = database::DrawBook();
    }
    ImGui::End();
    if (!leave) return;
    if (under_ == Page::kDatabase) return menu_pages::Close();
    page_ = under_;
    shown_ = shown_book_ = false;
    was_busy_ = true;  // the button that closed the book doesn't close the page too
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
    tab(2, "Database", database::DrawPanel);
    ImGui::EndTabBar();
  }

  Page page_, under_;  // under_ = where leaving the database goes
  int tab_ = 0;
  bool was_busy_ = false, shown_ = false, shown_book_ = false;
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
  if (g_open.exchange(true)) {
    if (page == Page::kDatabase) g_database.store(true, std::memory_order_relaxed);
    return;
  }
  g_database.store(false, std::memory_order_relaxed);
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

bool OnMainMenu(PPCContext& ctx, uint8_t* base) {
  if (IsOpen()) return true;
  const uint32_t menu = ctx.r3.u32;
  if (REX_LOAD_U32(menu + kRow) != kStorageRow || REX_LOAD_U32(menu + kState) != 0u || REX_LOAD_U8(menu + kLeaving) != 0u) return false;
  if (!PressedA(ctx, base)) return false;
  ConfirmSound(ctx, base);
  Open(Page::kCustomization);
  return true;
}

void TestTab(int tab) { g_tab.store(tab, std::memory_order_relaxed); }

}  // namespace harmony::menu_pages

namespace pages = harmony::menu_pages;

REX_HOOK_RAW(sub_8243EAD0) {
  const uint32_t menu = ctx.r3.u32;
  __imp__sub_8243EAD0(ctx, base);
  for (const uint32_t table : pages::kRowTexts) {
    const uint32_t which = REX_LOAD_U32(table + 4u * pages::kStorageRow);
    harmony::menu_modes::SetText(ctx, base, REX_LOAD_U32(menu + 4u * which), "Customization");
  }
}

REX_HOOK_RAW(sub_8243EE30) {
  const uint32_t menu = ctx.r3.u32, row = ctx.r4.u32;
  __imp__sub_8243EE30(ctx, base);
  if (row != pages::kStorageRow) return;
  const uint32_t line = REX_LOAD_U32(menu);
  harmony::menu_modes::SetText(ctx, base, line, "Your aura, your colors, and the database.");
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
