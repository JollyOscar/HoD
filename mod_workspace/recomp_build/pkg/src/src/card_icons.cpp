// Card icons in the Monster Compendium: see card_icons.h.
//
// The compendium has two screens. Both keep their entries in the same array of pointers to
// {enemy record, u8, u8 1 = never killed (shown as ???)}; record +2 = enemy id, +78 = the number shown.
//   list   sub_823F9790(r3), every frame: text of row i at +8 + 4i (11 rows), first row shown +100,
//          entries +108
//   detail sub_823F7C40(r3), every frame: a book with an enemy per page, number text at +4 (left) and
//          +60 (right), left entry +188, right page used +192, entries +196
// The icons are placed from the live position of those texts, and vanish when the screen stops updating.
// Texts are laid out in 1280x720 units, but both screens are printed on the pages of the 3D book, which
// moves them a little: ListY / kDetailDy give the place seen on screen (measured). While pages turn the
// texts move with the paper, so the cards only show while the book lies flat.
// The list has no numbers and its hand cursor bobs right up to the names, so the names move kListShift
// to the right and the card goes between the hand and the name.

#include "generated/default/harmonyrecomp_init.h"

#include "card_icons.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_823F9790);
extern "C" REX_FUNC(__imp__sub_823F7C40);
extern "C" REX_FUNC(__imp__sub_823F9C58);
extern "C" REX_FUNC(__imp__sub_823F7640);

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kArt = 12;
// a = outline, b = frame, c = light half, d = the hole of an empty card
constexpr const char* kFull[kArt] = {
    ".....aa.....", "....abba....", "...abbbba...", ".abbcaabba..", "abbccaaaba..", "abbcccacaba.",
    ".abcacaaabba", "..abcccaabba", "..abbccabba.", "...abbbba...", "....abba....", ".....aa.....",
};
constexpr const char* kEmpty[kArt] = {
    ".....aa.....", "....abba....", "...abbbba...", ".abbdddbba..", "abbdddddba..", "abbddddddba.",
    ".abddddddbba", "..abdddddbba", "..abbdddbba.", "...abbbba...", "....abba....", ".....aa.....",
};
constexpr float kPixel = 2.0f;  // UI units per art pixel
constexpr float kHalf = kPixel * kArt * 0.5f;

constexpr float kListX = 906.67f, kListShift = 30.0f;  // left edge of the names, as the game sets it
constexpr float kGap = 6.0f;                           // between card and text
// Place on screen of the middle of a text line
float ListY(float y) { return 174.0f + (y - 189.33f) * 1.0363f; }
constexpr float kDetailDy = -14.5f;
// Half the width of "No. N" (centred on its position)
float NumberHalfWidth(uint32_t number) { return number >= 100u ? 41.0f : number >= 10u ? 35.0f : 29.0f; }

enum class Kind { kRegular, kMiniBoss, kBoss };  // blue, green, gold

constexpr uint16_t kBossIds[] = {46, 47, 48, 49, 50, 51, 52, 53, 54, 69, 79, 108, 118};
// Ch10: R. Phantom Bat, R. Queen Medusa, R. Mummy Man, R. The Creature, R. Grim Reaper;
// Ch11: Decapiclops, Oxocutioner, Chimyriad
constexpr uint16_t kMiniBossIds[] = {103, 104, 105, 106, 107, 115, 116, 117};
Kind KindOf(uint16_t enemy_id) {
  const auto in = [enemy_id](const auto& ids) { return std::find(std::begin(ids), std::end(ids), enemy_id) != std::end(ids); };
  return in(kBossIds) ? Kind::kBoss : in(kMiniBossIds) ? Kind::kMiniBoss : Kind::kRegular;
}

struct Colours {
  ImU32 outline, frame, light, empty_frame;
};
constexpr Colours kColours[] = {
    {IM_COL32(0x09, 0x0a, 0x1a, 255), IM_COL32(0x5c, 0x76, 0xb0, 255), IM_COL32(0xf0, 0xf7, 0xfc, 255),
     IM_COL32(0x4c, 0x62, 0x98, 225)},
    {IM_COL32(0x08, 0x18, 0x0e, 255), IM_COL32(0x46, 0xa8, 0x5a, 255), IM_COL32(0xef, 0xfd, 0xeb, 255),
     IM_COL32(0x36, 0x86, 0x46, 225)},
    {IM_COL32(0x1e, 0x0e, 0x0a, 255), IM_COL32(0xec, 0xb2, 0x34, 255), IM_COL32(0xff, 0xf8, 0xce, 255),
     IM_COL32(0xb4, 0x84, 0x2c, 225)},
};
constexpr ImU32 kHole = IM_COL32(0x10, 0x10, 0x18, 45);  // the paper shows through an empty card

// PLACEHOLDER until cards can drop: every other enemy that was killed before.
bool Owned(uint32_t number, bool unknown) { return !unknown && (number & 1u) != 0u; }

struct Icon {
  float x = 0.0f, y = 0.0f;  // the text's position; for Draw: middle of the card on screen
  float alpha = 1.0f;        // the text's alpha
  uint32_t number = 0;
  Kind kind = Kind::kRegular;
  bool owned = false;
};
struct Screen {
  std::vector<Icon> icons;
  Clock::time_point at{};
};
std::mutex g_mutex;
Screen g_list, g_detail;

constexpr uint32_t kListBook = 116, kDetailBook = 200;  // screen -> its book

constexpr auto kFresh = std::chrono::milliseconds(150);

uint8_t* At(uint32_t address) {
  auto* mem = REX_KERNEL_MEMORY();
  return mem && address ? mem->TranslateVirtual<uint8_t*>(address) : nullptr;
}
uint32_t U32(const uint8_t* p) { return rex::memory::load_and_swap<uint32_t>(p); }
float F32(const uint8_t* p) {
  const uint32_t bits = U32(p);
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}

// Text widget: +14 visible, +16 -> text object -> +4 attributes (+28 alpha, +48/+52 position).
bool ReadWidget(uint32_t widget, Icon* icon, uint8_t** attributes = nullptr) {
  const uint8_t* w = At(widget);
  if (!w || w[14] == 0) return false;
  const uint8_t* holder = At(U32(w + 16));
  const uint8_t* text = holder ? At(U32(holder)) : nullptr;
  uint8_t* attr = text ? At(U32(text + 4)) : nullptr;
  if (!attr) return false;
  if (attributes) *attributes = attr;
  icon->alpha = std::clamp(F32(attr + 28), 0.0f, 1.0f);
  icon->x = F32(attr + 48);
  icon->y = F32(attr + 52);
  return std::isfinite(icon->x) && std::isfinite(icon->y);
}

// Once per text: the game sets the position when it opens the list. The highlighted name is a text of its
// own, a little up and left of its row, and takes the row's position from then on.
void ShiftName(float x, uint8_t* attributes) {
  if (std::fabs(x - kListX) > 4.0f) return;
  x += kListShift;
  uint32_t bits;
  std::memcpy(&bits, &x, sizeof(bits));
  rex::memory::store_and_swap<uint32_t>(attributes + 48, bits);
}

// The book lies open and still. book: +152 screen in use, +153 leaving, +8 / +64 the page on the left /
// right -> +52 the side it lies on or turns to (0 left, 1 right), +44 how far it is (0 left .. 1 right).
bool BookIsFlat(uint32_t book) {
  const uint8_t* b = At(book);
  if (!b || b[152] == 0 || b[153] != 0) return false;
  const uint8_t* left = At(U32(b + 8));
  const uint8_t* right = At(U32(b + 64));
  return left && right && U32(left + 52) == 0u && F32(left + 44) <= 0.001f && U32(right + 52) == 1u &&
         F32(right + 44) >= 0.999f;
}

bool ReadEntry(uint32_t entries, uint32_t index, Icon* icon) {
  const uint8_t* list = At(entries);
  if (!list) return false;
  const uint32_t begin = U32(list + 16), end = U32(list + 20);
  if (begin == 0 || end < begin || index >= (end - begin) / 4u) return false;
  const uint8_t* entry = At(U32(At(begin) + 4u * index));
  const uint8_t* record = entry ? At(U32(entry)) : nullptr;
  if (!record) return false;
  const bool unknown = entry[5] != 0;
  icon->kind = unknown ? Kind::kRegular : KindOf(rex::memory::load_and_swap<uint16_t>(record + 2));
  icon->number = rex::memory::load_and_swap<uint16_t>(record + 78);
  icon->owned = Owned(icon->number, unknown);
  return true;
}

void Publish(Screen& screen, std::vector<Icon> icons, uint32_t first, const char* name) {
  std::lock_guard lock(g_mutex);
  const auto now = Clock::now();
  if (screen.icons.empty() && !icons.empty()) {
    REXLOG_INFO("[cards] {}: {} icons from entry {}, first at {:.1f},{:.1f} alpha {:.2f}", name, icons.size(),
                first, icons[0].x, icons[0].y, icons[0].alpha);
  }
  screen.icons = std::move(icons);
  screen.at = now;
}

void Hide(Screen& screen) {
  std::lock_guard lock(g_mutex);
  screen.icons.clear();
}

void DrawCard(ImDrawList* dl, float x, float y, float px, const Icon& icon) {
  const auto fade = [&](ImU32 c) {
    const auto a = static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * icon.alpha);
    return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
  };
  const Colours& colours = kColours[static_cast<int>(icon.kind)];
  const ImU32 outline = fade(colours.outline), light = fade(colours.light), hole = fade(kHole);
  const ImU32 frame = fade(icon.owned ? colours.frame : colours.empty_frame);
  const auto& art = icon.owned ? kFull : kEmpty;
  for (int row = 0; row < kArt; ++row) {
    for (int from = 0; from < kArt;) {  // runs of one colour
      const char c = art[row][from];
      int to = from + 1;
      while (to < kArt && art[row][to] == c) ++to;
      if (c != '.') {
        const ImU32 col = c == 'a' ? outline : c == 'b' ? frame : c == 'c' ? light : hole;
        dl->AddRectFilled(ImVec2(x + px * static_cast<float>(from), y + px * static_cast<float>(row)),
                          ImVec2(x + px * static_cast<float>(to), y + px * static_cast<float>(row + 1)), col);
      }
      from = to;
    }
  }
}

}  // namespace

namespace harmony::card_icons {

void Draw(ImGuiIO& io) {
  std::vector<Icon> icons;
  {
    std::lock_guard lock(g_mutex);
    const auto now = Clock::now();
    for (const auto* screen : {&g_list, &g_detail}) {
      if (now - screen->at < kFresh) icons.insert(icons.end(), screen->icons.begin(), screen->icons.end());
    }
  }
  if (icons.empty() || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) return;
  const float scale = std::min(io.DisplaySize.x / 1280.0f, io.DisplaySize.y / 720.0f);
  const float left = (io.DisplaySize.x - 1280.0f * scale) * 0.5f;
  const float top = (io.DisplaySize.y - 720.0f * scale) * 0.5f;
  const float px = std::max(1.0f, std::round(kPixel * scale));  // whole pixels keep the art crisp
  auto* dl = ImGui::GetBackgroundDrawList();                    // under the mod's own windows
  for (const auto& icon : icons) {
    DrawCard(dl, std::round(left + icon.x * scale - px * kArt * 0.5f),
             std::round(top + icon.y * scale - px * kArt * 0.5f), px, icon);
  }
}

}  // namespace harmony::card_icons

// Both read before the game's own step, which may leave the screen and free the entries.
REX_HOOK_RAW(sub_823F9790) {
  if (const uint8_t* self = At(ctx.r3.u32)) {
    const uint32_t first = U32(self + 100), entries = U32(self + 108);
    std::vector<Icon> icons;
    for (uint32_t row = 0; row < 11u; ++row) {
      Icon icon;
      uint8_t* attr = nullptr;
      if (ReadWidget(U32(self + 8 + 4u * row), &icon, &attr) && ReadEntry(entries, first + row, &icon)) {
        ShiftName(icon.x, attr);
        icon.x = kListX + kListShift + 2.0f - kGap - kHalf;
        icon.y = ListY(icon.y);
        icons.push_back(icon);
      }
    }
    Icon selected;
    uint8_t* attr = nullptr;
    if (ReadWidget(U32(self + 52), &selected, &attr)) ShiftName(selected.x, attr);
    if (!BookIsFlat(U32(self + kListBook))) icons.clear();
    Publish(g_list, std::move(icons), first, "list");
  }
  __imp__sub_823F9790(ctx, base);
}

REX_HOOK_RAW(sub_823F7C40) {
  if (const uint8_t* self = At(ctx.r3.u32)) {
    const uint32_t first = U32(self + 188), entries = U32(self + 196);
    std::vector<Icon> icons;
    for (uint32_t page = 0; page < 2u; ++page) {
      Icon icon;
      if (self[180] == 0 || (page == 1u && self[192] == 0)) continue;
      if (ReadWidget(U32(self + (page == 0u ? 4u : 60u)), &icon) && ReadEntry(entries, first + page, &icon)) {
        icon.x -= NumberHalfWidth(icon.number) + kGap + kHalf;
        icon.y += kDetailDy;
        icons.push_back(icon);
      }
    }
    if (!BookIsFlat(U32(self + kDetailBook))) icons.clear();
    Publish(g_detail, std::move(icons), first, "detail");
  }
  __imp__sub_823F7C40(ctx, base);
}

// Their draw steps: these still run while a screen leaves and its pages turn, the steps above do not.
REX_HOOK_RAW(sub_823F9C58) {
  if (const uint8_t* self = At(ctx.r3.u32); self && !BookIsFlat(U32(self + kListBook))) Hide(g_list);
  __imp__sub_823F9C58(ctx, base);
}

REX_HOOK_RAW(sub_823F7640) {
  const uint8_t* outer = At(ctx.r3.u32);
  if (const uint8_t* self = outer ? At(U32(outer + 156)) : nullptr; self && !BookIsFlat(U32(self + kDetailBook))) {
    Hide(g_detail);
  }
  __imp__sub_823F7640(ctx, base);
}
