// Special items: their name is drawn with a pulsing blue outline, in the game's own menus and in the
// mod's lists. The list of items is kSpecial below. Descriptions and every other name stay as they are.
//
// Game text: a menu asks sub_823C8D50 for the text id of an item's name (descriptions come from
// sub_823C90C0), sub_823DC188 copies that text into a buffer, and the menu hands the buffer to a text
// object (kt_bmpfont string, SetText = sub_82636BA8). Following the text id through those calls marks
// the text objects that show a special name. The font has an outline of its own (sub_82634C90: the
// glyph drawn once more in each chosen diagonal direction); it is switched on only while a marked
// object draws (sub_82636618) and put back right after.
// The pickup bubble over a player has no text object: sub_825A1388 draws its three lines with
// sub_82370BF0. A line with a special name is first drawn a few times in blue, slightly offset.

#include "generated/default/harmonyrecomp_init.h"

#include "special_items.h"
#include "yamato_id.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "database_row.h"
#include "prestige_rows.h"
#include "dead_loot.h"
#include "mod_extras.h"
#include "rafe_menu_core.h"
#include "sorin_skills_core.h"

extern "C" REX_FUNC(__imp__sub_823C8D50);
extern "C" REX_FUNC(__imp__sub_823DC188);
extern "C" REX_FUNC(__imp__sub_82636BA8);
extern "C" REX_FUNC(__imp__sub_82636618);
extern "C" REX_FUNC(__imp__sub_826365A0);
extern "C" REX_FUNC(__imp__sub_825A1388);
extern "C" REX_FUNC(__imp__sub_82370BF0);

namespace {

using Clock = std::chrono::steady_clock;

constexpr harmony::special_items::Item kSpecial[] = {
    {3, harmony::kYamatoWeaponId, 6, 0x803u},  // Yamato: 6 stars, Soma, Alucard and Sorin (patchers/gear.py LATE_WEAPONS)
};
constexpr size_t kSpecialCount = sizeof(kSpecial) / sizeof(kSpecial[0]);

constexpr float kPulseSeconds = 1.5f;
struct Rgba {
  float r, g, b, a;
};
constexpr Rgba kDeep{0.16f, 0.44f, 1.00f, 0.75f};
constexpr Rgba kLight{0.47f, 0.82f, 1.00f, 1.00f};

// Real time, so the pulse is the same at any frame rate.
Rgba PulseColour() {
  static const auto start = Clock::now();
  const double t = std::chrono::duration<double>(Clock::now() - start).count() / kPulseSeconds;
  const float k = 0.5f - 0.5f * std::cos(static_cast<float>(t - std::floor(t)) * 6.2831853f);
  const auto mix = [k](float a, float b) { return a + (b - a) * k; };
  return {mix(kDeep.r, kLight.r), mix(kDeep.g, kLight.g), mix(kDeep.b, kLight.b),
          mix(kDeep.a, kLight.a)};
}

constexpr uint32_t kNoText = 0xFFFFFFFFu;

struct Names {
  std::mutex mutex;
  struct {
    uint32_t text_id = kNoText;   // from sub_823C8D50
    uint32_t buffer = 0;          // where sub_823DC188 last put it
    Clock::time_point read_at{};  // when
    char text[64] = {};
  } item[kSpecialCount];
  std::array<uint32_t, 64> marked{};  // text objects showing a special name; 0 = free
};
Names g_names;
std::atomic<uint32_t> g_text_ids{0};  // how many text ids are known: 0 = nothing to do
std::atomic<uint32_t> g_marked{0};    // how many objects are marked

// A menu may copy the name once more before it sets the text, so the text alone also counts this
// long after the name was looked up.
constexpr auto kRecent = std::chrono::seconds(10);

void Mark(uint32_t object, bool special) {  // g_names.mutex held
  uint32_t* free_slot = nullptr;
  for (auto& m : g_names.marked) {
    if (m == object) {
      if (!special) {
        m = 0;
        --g_marked;
      }
      return;
    }
    if (!m && !free_slot) free_slot = &m;
  }
  if (special && free_slot) {
    *free_slot = object;
    ++g_marked;
  }
}

bool IsMarked(uint32_t object) {
  if (g_marked.load(std::memory_order_relaxed) == 0) return false;
  std::lock_guard lock(g_names.mutex);
  return std::find(g_names.marked.begin(), g_names.marked.end(), object) != g_names.marked.end();
}

// Attributes of a text object (at object +4).
constexpr uint32_t kColour = 16;        // 4 floats r g b a
constexpr uint32_t kOutlineDirs = 84;   // bit per diagonal
constexpr uint32_t kOutlineWidth = 88;  // int
constexpr uint32_t kOutlineColour = 96; // 4 floats
constexpr uint32_t kAllDirs = 0xFu;
constexpr uint32_t kWidth = 2u;

void StoreFloat(uint8_t* p, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  rex::memory::store_and_swap<uint32_t>(p, bits);
}

float LoadFloat(const uint8_t* p) {
  const uint32_t bits = rex::memory::load_and_swap<uint32_t>(p);
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}

// The pickup bubble: three lines, one every 28 / 8 / 4 bytes.
constexpr uint32_t kLines = 3;
constexpr uint32_t kLineText = 44;    // std::string data: 16 bytes in place or a pointer,
constexpr uint32_t kLineLength = 60;  // length,
constexpr uint32_t kLineRoom = 64;    // capacity
constexpr uint32_t kLinePos = 136;    // 2 floats
constexpr uint32_t kLineIcon = 164;
constexpr uint32_t kBubbleSize = kLineIcon + 4u * kLines;

thread_local uint32_t t_text_colour = 0;  // RGBA for sub_82370BF0, 0 = the game's own

}  // namespace

namespace harmony::special_items {

std::span<const Item> All() { return kSpecial; }

int Stars(int item_type, int local_id, int stars) {
  for (const auto& s : kSpecial) {
    if (s.item_type == item_type && s.local_id == local_id) return s.stars;
  }
  return stars;
}

bool IsSpecial(int item_type, int local_id) {
  for (const auto& s : kSpecial) {
    if (s.item_type == item_type && s.local_id == local_id) return true;
  }
  return false;
}

bool IsSpecialGid(uint32_t global_item_id) {
  if (global_item_id == 0u) return false;
  for (const auto& s : kSpecial) {
    if (harmony::extras::ItemGlobalId(s.item_type, s.local_id) == global_item_id) return true;
  }
  return false;
}

void Name(const std::string& name, const ImVec4& colour, bool special) {
  if (!special) {
    ImGui::TextColored(colour, "%s", name.c_str());
    return;
  }
  // Light letters in a small font: a thin outline that stays darker than they are, and never grey
  // letters (the loadout list), so the name stays easy to read.
  const Rgba c = PulseColour();
  // Crimson (6*) letters are dark themselves: a dimmer blue keeps them readable.
  const float dim = colour.y < 0.3f ? 0.5f : 1.0f;
  const ImU32 col =
      ImGui::GetColorU32(ImVec4(c.r * 0.35f * dim, c.g * 0.60f * dim, c.b * dim, c.a * colour.w));
  const ImVec2 p = ImGui::GetCursorScreenPos();
  auto* list = ImGui::GetWindowDrawList();
  const float w = std::max(1.0f, ImGui::GetFontSize() / 14.0f);
  constexpr float kSides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
  for (const auto& s : kSides) {
    list->AddText(ImVec2(p.x + s[0] * w, p.y + s[1] * w), col, name.c_str());
  }
  const float up = std::max({colour.x, colour.y, colour.z}) < 0.8f ? 0.85f : 0.0f;
  ImGui::TextColored(ImVec4(std::max(colour.x, up), std::max(colour.y, up), std::max(colour.z, up), colour.w),
                     "%s", name.c_str());
}

}  // namespace harmony::special_items

// sub_823C8D50(r3 global item id) -> text id of the item's name
REX_HOOK_RAW(sub_823C8D50) {
  harmony::dead_loot::OnPastDeadCheck();
  const uint32_t gid = ctx.r3.u32;
  if (const auto skill = harmony::sorin_skills::SkillOfGid(gid); skill != harmony::sorin_skills::kNone) {
    ctx.r3.u64 = harmony::sorin_skills::TextId(skill, true);
    return;
  }
  if (const int card = harmony::rafe_menu::CardOfGid(gid); card >= 0) {
    ctx.r3.u64 = harmony::rafe_menu::NameId(card);
    return;
  }
  __imp__sub_823C8D50(ctx, base);
  const uint32_t text_id = ctx.r3.u32;
  if (gid == 0u || text_id == kNoText) return;
  for (size_t i = 0; i < kSpecialCount; ++i) {
    if (harmony::extras::ItemGlobalId(kSpecial[i].item_type, kSpecial[i].local_id) != gid) continue;
    std::lock_guard lock(g_names.mutex);
    auto& item = g_names.item[i];
    if (item.text_id == kNoText) ++g_text_ids;
    item.text_id = text_id;
  }
}

// sub_823DC188(r3 buffer, r4 size, r5 text id): copies a text into the buffer
REX_HOOK_RAW(sub_823DC188) {
  const uint32_t buffer = ctx.r3.u32;
  const uint32_t text_id = ctx.r5.u32;
  __imp__sub_823DC188(ctx, base);
  if (g_text_ids.load(std::memory_order_relaxed) == 0) return;
  auto* mem = REX_KERNEL_MEMORY();
  const auto* text = mem && buffer ? mem->TranslateVirtual<const char*>(buffer) : nullptr;
  if (!text) return;
  std::lock_guard lock(g_names.mutex);
  for (auto& item : g_names.item) {
    if (text_id != kNoText && item.text_id == text_id) {
      item.buffer = buffer;
      item.read_at = Clock::now();
      std::strncpy(item.text, text, sizeof(item.text) - 1);
    } else if (item.buffer == buffer) {
      item.buffer = 0;  // another text is there now
    }
  }
}

// sub_82636BA8(r3 text object, r4 text, r5 encoding): SetText
REX_HOOK_RAW(sub_82636BA8) {
  if (g_text_ids.load(std::memory_order_relaxed) != 0 && ctx.r4.u32 != 0) {
    auto* mem = REX_KERNEL_MEMORY();
    const auto* text = mem ? mem->TranslateVirtual<const char*>(ctx.r4.u32) : nullptr;
    if (text) {
      std::lock_guard lock(g_names.mutex);
      bool special = false;
      for (const auto& item : g_names.item) {
        if (!item.text[0] || std::strncmp(text, item.text, sizeof(item.text)) != 0) continue;
        special = item.buffer == ctx.r4.u32 || Clock::now() - item.read_at < kRecent;
      }
      Mark(ctx.r3.u32, special);
    }
  }
  __imp__sub_82636BA8(ctx, base);
}

// sub_826365A0(r3 text object): destructor
REX_HOOK_RAW(sub_826365A0) {
  if (g_marked.load(std::memory_order_relaxed) != 0) {
    std::lock_guard lock(g_names.mutex);
    Mark(ctx.r3.u32, false);
  }
  harmony::database_row::OnTextDestroyed(ctx.r3.u32);
  harmony::prestige_rows::OnTextDestroyed(ctx.r3.u32);
  __imp__sub_826365A0(ctx, base);
}

// sub_82636618(r3 text object, ...): draws it
REX_HOOK_RAW(sub_82636618) {
  auto* mem = REX_KERNEL_MEMORY();
  uint8_t* attr = nullptr;
  if (mem && IsMarked(ctx.r3.u32)) {
    if (const auto* p = mem->TranslateVirtual<const uint8_t*>(ctx.r3.u32 + 4u)) {
      if (const uint32_t a = rex::memory::load_and_swap<uint32_t>(p)) {
        attr = mem->TranslateVirtual<uint8_t*>(a);
      }
    }
  }
  if (!attr) {
    __imp__sub_82636618(ctx, base);
    return;
  }
  constexpr uint32_t kFirst = kOutlineDirs, kSize = kOutlineColour + 16u - kOutlineDirs;
  uint8_t saved[kSize];
  std::memcpy(saved, attr + kFirst, kSize);
  const Rgba c = PulseColour();
  rex::memory::store_and_swap<uint32_t>(attr + kOutlineDirs, kAllDirs);
  rex::memory::store_and_swap<uint32_t>(attr + kOutlineWidth, kWidth);
  StoreFloat(attr + kOutlineColour, c.r);
  StoreFloat(attr + kOutlineColour + 4, c.g);
  StoreFloat(attr + kOutlineColour + 8, c.b);
  StoreFloat(attr + kOutlineColour + 12, c.a * LoadFloat(attr + kColour + 12));  // fades with the text
  __imp__sub_82636618(ctx, base);
  std::memcpy(attr + kFirst, saved, kSize);
}

// sub_82370BF0(r3 size out, r4 text, f1 depth, f2 scale, f3, r5 font, r6, r7 RGBA) -> draw packet
REX_HOOK_RAW(sub_82370BF0) {
  if (t_text_colour != 0) {
    ctx.r7.u64 = t_text_colour;
    ctx.f1.f64 -= 1.0 / 64.0;  // behind the letters: at the same depth the draw order is random
  }
  __imp__sub_82370BF0(ctx, base);
}

// sub_825A1388(r3 pickup bubble, r4 show): draws its lines
REX_HOOK_RAW(sub_825A1388) {
  const uint64_t self = ctx.r3.u64, show = ctx.r4.u64;
  auto* mem = REX_KERNEL_MEMORY();
  uint8_t* p = nullptr;
  if (mem && (show & 0xFFu) && g_text_ids.load(std::memory_order_relaxed) != 0) {
    p = mem->TranslateVirtual<uint8_t*>(ctx.r3.u32);
  }
  bool special[kLines] = {};
  bool any = false;
  for (uint32_t i = 0; p && i < kLines; ++i) {
    const uint32_t length = rex::memory::load_and_swap<uint32_t>(p + kLineLength + 28u * i);
    const uint32_t room = rex::memory::load_and_swap<uint32_t>(p + kLineRoom + 28u * i);
    const uint8_t* text = p + kLineText + 28u * i;
    if (room >= 16u) text = mem->TranslateVirtual<const uint8_t*>(rex::memory::load_and_swap<uint32_t>(text));
    if (!text || length == 0u) continue;
    std::lock_guard lock(g_names.mutex);
    for (const auto& item : g_names.item) {
      if (std::strlen(item.text) == length && std::memcmp(text, item.text, length) == 0) special[i] = any = true;
    }
  }
  if (any) {
    uint8_t saved[kBubbleSize];
    std::memcpy(saved, p, kBubbleSize);
    for (uint32_t i = 0; i < kLines; ++i) {  // only the special names, no icons
      if (!special[i]) rex::memory::store_and_swap<uint32_t>(p + kLineLength + 28u * i, 0u);
      rex::memory::store_and_swap<uint32_t>(p + kLineIcon + 4u * i, 0u);
    }
    const Rgba c = PulseColour();
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f); };
    t_text_colour = byte(c.r) << 24 | byte(c.g) << 16 | byte(c.b) << 8 | byte(c.a);
    constexpr float kAround[8][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-2, 0}, {2, 0}, {0, -2}, {0, 2}};
    for (const auto& o : kAround) {
      for (uint32_t i = 0; i < kLines; ++i) {
        const uint32_t at = kLinePos + 8u * i;
        StoreFloat(p + at, LoadFloat(saved + at) + o[0]);
        StoreFloat(p + at + 4u, LoadFloat(saved + at + 4u) + o[1]);
      }
      ctx.r3.u64 = self;
      ctx.r4.u64 = show;
      __imp__sub_825A1388(ctx, base);
    }
    t_text_colour = 0;
    std::memcpy(p, saved, kBubbleSize);
    ctx.r3.u64 = self;
    ctx.r4.u64 = show;
  }
  __imp__sub_825A1388(ctx, base);
}
