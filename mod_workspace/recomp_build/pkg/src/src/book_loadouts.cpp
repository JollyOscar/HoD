// Saved loadouts at the grimoires in a stage: see book_loadouts.h.
//
// The grimoire opens the same menu page (17) as the preparation screens: ten rows, Offensive Gear to Camera Settings. sub_823ED5A8 makes the page,
// its screen is at page +156. Screen: +0.. its 65 texts (64 = Back), +280 row, +286 on its way to another page, +288 the equipment session (+0
// handle of the player who opened the book, 0 outside a stage), +296 busy (0 = waits for a button), +308 its page (+153 leaving).
// sub_823EDAA8 is its step and reads the buttons; it leaves X alone. The numbers on the page are written anew every frame (sub_823EE6E0).
// Changing a slot in the book is sub_8245A400 (equip) or sub_8245A7D0 (empty) on the player's gear (+0.. 15 item ids); they keep the save up to date.

#include "generated/default/harmonyrecomp_init.h"

#include "book_loadouts.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "book_loadouts_core.h"
#include "database_row.h"
#include "menu_modes.h"
#include "menu_pages.h"
#include "mod_extras.h"
#include "notice.h"

extern "C" REX_FUNC(__imp__sub_823ED5A8);
extern "C" REX_FUNC(__imp__sub_823EDAA8);

namespace harmony::book_loadouts {
namespace {

constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u, kSaveCharacter = 4033u, kSaveConsumableCount = 17104u;
constexpr uint32_t kPageLeaving = 153u, kPageScreen = 156u;
constexpr uint32_t kScreenBackText = 4u * 64u, kScreenLeaving = 286u, kScreenSession = 288u, kScreenBusy = 296u, kScreenPage = 308u;
constexpr uint32_t kFriendsPanel = 0x8291D950u;  // -> -> object: +28 there, +36 open
constexpr uint32_t kPlayerCharacter = 2340u, kPlayerGear = 2504u;
constexpr uint32_t kSetHp = 72u, kSetMp = 76u, kGetHp = 660u, kGetMp = 664u, kGetMaxHp = 696u, kGetMaxMp = 700u;  // methods of the character
constexpr uint32_t kButtonX = 15u, kConfirmSound = 4u, kBackText = 0x100126u, kBuffer = 256u;
constexpr uint32_t kTwoHanded = 0x2000u;
constexpr size_t kConsumable = 14, kButtonGap = 24;

using Clock = std::chrono::steady_clock;
std::atomic<int64_t> g_seen_ms{0};

std::mutex g_mutex;
std::vector<extras::SavedLoadout> g_list;  // of the player's character, read as the list opens
std::string g_character;
int g_picked = -1;

int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

template <class... Args>
uint32_t Call(PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  const PPCContext saved = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)...};
  constexpr size_t kCount = sizeof...(args);
  if constexpr (kCount > 0) ctx.r3.u64 = values[0];
  if constexpr (kCount > 1) ctx.r4.u64 = values[1];
  if constexpr (kCount > 2) ctx.r5.u64 = values[2];
  function(ctx, base);
  const uint32_t result = ctx.r3.u32;
  ctx = saved;
  return result;
}

float GetStat(PPCContext& ctx, uint8_t* base, uint32_t character, uint32_t method) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = character;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(character) + method));
  const float value = static_cast<float>(ctx.f1.f64);
  ctx = saved;
  return value;
}

void SetStat(PPCContext& ctx, uint8_t* base, uint32_t character, uint32_t method, float value) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = character;
  ctx.f1.f64 = value;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(character) + method));
  ctx = saved;
}

// HP or MP over a change of many slots. The game caps it after every single one, so taking off one +HP piece on the way would cost HP
// for good, or count as "full" and then be filled up.
struct Bar {
  uint32_t get, set, get_max;
  float now = 0.0f, max = 0.0f;
  void Before(PPCContext& ctx, uint8_t* base, uint32_t character) {
    now = GetStat(ctx, base, character, get);
    max = GetStat(ctx, base, character, get_max);
  }
  void After(PPCContext& ctx, uint8_t* base, uint32_t character) {
    const float new_max = GetStat(ctx, base, character, get_max);
    const float want = now >= max ? new_max : std::min(now, new_max);  // full stays full, as in the book
    if (GetStat(ctx, base, character, get) != want) SetStat(ctx, base, character, set, want);
    REXLOG_INFO("[loadouts] {} {:.0f}/{:.0f} -> {:.0f}/{:.0f}", get == kGetHp ? "HP" : "MP", now, max, GetStat(ctx, base, character, get), new_max);
  }
};

void PutOn(PPCContext& ctx, uint8_t* base, uint32_t player, const extras::SavedLoadout& loadout) {
  const uint32_t gear = REX_LOAD_U32(player + kPlayerGear), character = REX_LOAD_U32(player + kPlayerCharacter);
  const uint32_t who = REX_LOAD_U8(kSave + kSaveCharacter);
  if (!gear || !character) return;
  const auto worn = [&](size_t slot) { return REX_LOAD_U32(gear + 4u * static_cast<uint32_t>(slot)); };
  Gear now;
  for (size_t slot = 0; slot < kSlots; ++slot) now[slot] = worn(slot);
  const Plan plan = MakePlan(
      now, loadout.slots,
      [&](uint32_t gid, size_t slot) {
        return (Call(ctx, base, sub_823C98B0, gid, who) & 0xFFu) != 0u && (Call(ctx, base, sub_8245A328, gid, slot) & 0xFFu) != 0u;
      },
      [](uint32_t gid) { return extras::OwnedCount(gid); },
      [&](uint32_t gid) { return (Call(ctx, base, sub_8246C768, Call(ctx, base, sub_823C8BE8, gid)) & kTwoHanded) != 0u; });

  Bar hp{kGetHp, kSetHp, kGetMaxHp}, mp{kGetMp, kSetMp, kGetMaxMp};
  hp.Before(ctx, base, character);
  mp.Before(ctx, base, character);
  int changed = 0, refused = 0;
  for (size_t slot = 0; slot < kSlots; ++slot) {
    const uint32_t want = plan.gear[slot];
    bool same = worn(slot) == want || (slot < 2 && want == 0u && worn(slot) == kBareHands);
    if (slot == kConsumable && want == loadout.slots[slot]) {  // the game reads how many as it puts them on
      const uint32_t address = kSave + kSaveConsumableCount + who - 1u;
      const int count = want ? std::clamp(loadout.slot14_qty, 1, std::max(1, extras::OwnedCount(want))) : 0;
      same = same && REX_LOAD_U8(address) == static_cast<uint8_t>(count);
      REX_STORE_U8(address, static_cast<uint8_t>(count));
    }
    if (same) continue;
    ++changed;
    if (want == 0u) Call(ctx, base, sub_8245A7D0, gear, slot);
    else if (Call(ctx, base, sub_8245A400, gear, want, slot) == 0u) ++refused;
  }
  if (changed > 0) {
    hp.After(ctx, base, character);
    mp.After(ctx, base, character);
  }
  Call(ctx, base, sub_823DC270, kConfirmSound);

  std::string words = "Loadout equipped: " + loadout.name;
  if (!plan.missing.empty()) {
    words += "\nYou don't have: ";
    for (size_t i = 0; i < plan.missing.size(); ++i) words += (i ? ", " : "") + extras::ItemName(plan.missing[i]);
  }
  notice::Post(words, plan.missing.empty() ? 3.0 : 6.0);
  REXLOG_INFO("[loadouts] '{}' put on at a grimoire: {} slots changed, {} missing, {} refused", loadout.name, changed, plan.missing.size(), refused);
}

bool FriendsPanelOpen(uint8_t* base) {
  const uint32_t holder = REX_LOAD_U32(kFriendsPanel);
  const uint32_t panel = holder ? REX_LOAD_U32(holder) : 0u;
  return panel && REX_LOAD_U32(panel + 28u) != 0u && REX_LOAD_U32(panel + 36u) != 0u;
}

void OpenList(PPCContext& ctx, uint8_t* base) {
  {
    std::lock_guard lock(g_mutex);
    const int who = REX_LOAD_U8(kSave + kSaveCharacter);
    g_list = extras::SavedLoadouts(who);
    g_character = extras::CharacterName(who);
    g_picked = -1;
  }
  Call(ctx, base, sub_823DC270, kConfirmSound);
  menu_pages::Open(menu_pages::Page::kLoadouts);
}

// The player who opened the book; 0 in the preparation screens
uint32_t PlayerAtBook(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  const uint32_t session = REX_LOAD_U32(screen + kScreenSession);
  const uint32_t handle = session ? REX_LOAD_U32(session) : 0u;
  return handle ? Call(ctx, base, sub_8245CD58, handle) : 0u;
}

// True: the list has the player's attention, so the book must not take this step.
bool OnStep(PPCContext& ctx, uint8_t* base) {
  const uint32_t screen = ctx.r3.u32;
  const uint32_t page = REX_LOAD_U32(screen + kScreenPage);
  if (REX_LOAD_U8(screen + kScreenLeaving) != 0u || REX_LOAD_U8(page + kPageLeaving) != 0u || REX_LOAD_U32(screen + kScreenBusy) != 0u) return false;
  const uint32_t player = PlayerAtBook(ctx, base, screen);
  if (!player) return false;
  g_seen_ms.store(NowMs(), std::memory_order_relaxed);

  extras::SavedLoadout picked;
  bool put_on = false;
  {
    std::lock_guard lock(g_mutex);
    if (g_picked >= 0 && g_picked < static_cast<int>(g_list.size())) {
      picked = g_list[static_cast<size_t>(g_picked)];
      put_on = true;
    }
    g_picked = -1;
  }
  if (put_on) PutOn(ctx, base, player, picked);
  if (menu_pages::IsOpen()) return true;
  if (FriendsPanelOpen(base) || (Call(ctx, base, sub_82445228, kButtonX, REX_LOAD_U32(kSave + kSavePad)) & 0xFFu) == 0u) return put_on;
  OpenList(ctx, base);
  return true;
}

// "Back" in the game's language, and our button after it, far enough to stand on the right-hand page: the fold of the book bends words.
void ShowButton(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  if (!screen || !PlayerAtBook(ctx, base, screen)) return;
  static const uint32_t buffer = REX_KERNEL_MEMORY()->SystemHeapAlloc(kBuffer);
  if (!buffer) return;
  REX_STORE_U8(buffer, 0u);
  Call(ctx, base, sub_823DC188, buffer, kBuffer, kBackText);
  const std::string back = REX_KERNEL_MEMORY()->TranslateVirtual<const char*>(buffer);
  menu_modes::SetText(ctx, base, REX_LOAD_U32(screen + kScreenBackText), back + std::string(kButtonGap, ' ') + "X: Loadouts");
}

void Line(const char* what, const extras::SavedLoadout& loadout, std::initializer_list<size_t> slots) {
  std::string words;
  for (const size_t slot : slots) {
    const uint32_t gid = loadout.slots[slot];
    if (gid == 0u || (slot < 2 && gid == kBareHands) || (slot == 1 && gid == loadout.slots[0])) continue;
    words += (words.empty() ? "" : ", ") + loadout.items[slot];
  }
  if (!words.empty()) ImGui::TextDisabled("    %s: %s", what, words.c_str());
}

// With g_mutex held
void Pick(int row) {
  g_picked = row;
  menu_pages::Close();
}

}  // namespace

bool BookOpen() {
  const int64_t seen = g_seen_ms.load(std::memory_order_relaxed);
  return seen != 0 && NowMs() - seen < 1000;
}

void DrawPanel() {
  std::lock_guard lock(g_mutex);
  if (g_list.empty()) {
    ImGui::TextWrapped("No loadouts saved for %s yet. Put on the gear you like, then save it in F6 > Character > Loadout Presets.", g_character.c_str());
    return;
  }
  ImGui::TextDisabled("%s: pick a loadout to put it on.", g_character.c_str());
  ImGui::Spacing();
  for (size_t i = 0; i < g_list.size(); ++i) {
    const auto& loadout = g_list[i];
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::Selectable(loadout.name.c_str())) Pick(static_cast<int>(i));
    if (i == 0) ImGui::SetItemDefaultFocus();
    Line("Weapons", loadout, {0, 1});
    Line("Armor", loadout, {2, 3, 4, 5, 6, 7});
    Line("Skills", loadout, {8, 9, 10, 11, 12, 13});
    Line("Item", loadout, {14});
    ImGui::Spacing();
    ImGui::PopID();
  }
}

void TestPick(int row) {
  std::lock_guard lock(g_mutex);
  Pick(row);
}

}  // namespace harmony::book_loadouts

REX_HOOK_RAW(sub_823ED5A8) {
  harmony::database_row::BeforePage(base);
  __imp__sub_823ED5A8(ctx, base);
  const uint32_t screen = REX_LOAD_U32(ctx.r3.u32 + harmony::book_loadouts::kPageScreen);
  harmony::book_loadouts::ShowButton(ctx, base, screen);
  harmony::database_row::OnPage(ctx, base, screen);
}

REX_HOOK_RAW(sub_823EDAA8) {
  const uint32_t screen = ctx.r3.u32;
  harmony::database_row::OnThere(base, screen);
  if (harmony::book_loadouts::OnStep(ctx, base) || harmony::database_row::BeforeStep(ctx, base, screen)) return;
  __imp__sub_823EDAA8(ctx, base);
  harmony::database_row::AfterStep(ctx, base, screen);
}
