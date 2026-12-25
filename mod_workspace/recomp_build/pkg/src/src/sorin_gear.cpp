// Sorin Valcrest (character 12): which items he can use.
//
// sub_823C98B0(r3 gid, r4 char id) -> 1 / 0 is the game's only "can this character use it" test.
// Chest rolls, enemy drops, the equipment menus and equipping all call it. It tests bit (id - 1)
// of the item's character mask, and vanilla items have no bit for a 12th character, so without
// this hook he could wear nothing but his own gear. The item tables stay as they are: the rule
// lives in sorin_gear_core.h (same rule as sorin_can_use() in patchers/sorin_gear.py, which the
// data build and verify_mod use to work out his drops). Every other character id goes straight
// to the game's code.
//
// Existing swords (IsBorrowedSword) have no picture in his slot of the weapon record, and the
// one-handed swords swing with Soma's sword attack, which Sorin has no picture for. So:
//  * sub_8246E108 (r3 held weapon) loads the pictures its record lists for the holder: before it
//    runs, his unused slot of the record in memory gets one of his own swords' files. Nobody else
//    reads that slot;
//  * sub_8246C3E8 (r3 held weapon) reports the weapon's class: in his hands a sword or a mace is a
//    katana, so he uses the same swing, timing and attack boxes with all of them.
//
// Valcrest Techniques, first test (sorin_technique.h): the same check lets only him hold the technique items, and
// only while the test is on; the rest of that test (its settings, experience and power) is at the end of this file.

#include "generated/default/harmonyrecomp_init.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <string>

#include <rex/hook.h>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <toml++/toml.hpp>

#include "level_up.h"
#include "mod_tiers.h"
#include "sorin_gear_core.h"
#include "sorin_slot.h"
#include "sorin_technique.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_823C98B0);
extern "C" REX_FUNC(__imp__sub_8246C3E8);
extern "C" REX_FUNC(__imp__sub_8246E108);
extern "C" REX_FUNC(sub_8246D8E8);

namespace {
using namespace harmony::sorin;

constexpr uint32_t kObjectTablePtr = 0x8291D9F0u;  // -> +172: 16-byte entries {handle, object}
constexpr uint32_t kWeaponTablePtr = 0x8291D970u;  // -> +4 record data, +12 table list
constexpr uint32_t kWeaponRecordSize = 150u;
constexpr uint32_t kRecordElements = 8u;
constexpr uint32_t kRecordGraphics = 80u + 4u * (kCharId - 1u);
constexpr uint32_t kOwnPictures = 0xFFFFFFB0u;  // p_wpb0..bf.opd
constexpr uint32_t kPlayerDllOff = 2340u;
constexpr uint32_t kGetCharIdSlot = 576u;

bool Ok(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }
uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }

// The player's own answer (the call the game makes for the same question): it is there before the
// id field of the player is filled in.
bool HeldBySorin(PPCContext& ctx, uint8_t* base, uint32_t handle) {
  const uint32_t table = U32(kObjectTablePtr);
  const uint32_t list = Ok(table) ? U32(table + 172u) : 0u;
  if (!Ok(list)) return false;
  const uint32_t entry = list + ((handle & 0xFFFFu) << 4);
  if (U32(entry) != handle) return false;
  const uint32_t player = U32(entry + 4u);
  const uint32_t dll = Ok(player) ? U32(player + kPlayerDllOff) : 0u;
  const uint32_t vt = Ok(dll) ? U32(dll) : 0u;
  const uint32_t fn = Ok(vt) ? U32(vt + kGetCharIdSlot) : 0u;
  if (!Ok(fn)) return false;
  const PPCContext saved = ctx;
  ctx.r3.u64 = dll;
  REX_CALL_INDIRECT_FUNC(fn);
  const uint32_t id = ctx.r3.u32;
  ctx = saved;
  return id == kCharId;
}
}  // namespace

bool harmony::sorin_slot::IsSorinHandle(PPCContext& ctx, uint8_t* base, uint32_t handle) {
  return HeldBySorin(ctx, base, handle);
}

REX_HOOK_RAW(sub_8246C3E8) {
  const uint32_t weapon = ctx.r3.u32;
  __imp__sub_8246C3E8(ctx, base);
  if ((ctx.r3.u32 != kClassSword && ctx.r3.u32 != kClassMace) || !IsBorrowedSword(U32(weapon + 136u))) return;
  if (HeldBySorin(ctx, base, U32(weapon + 44u))) ctx.r3.u64 = kClassKatana;
}

REX_HOOK_RAW(sub_8246E108) {
  const uint32_t id = U32(ctx.r3.u32 + 388u);
  if (IsBorrowedSword(id) && HeldBySorin(ctx, base, U32(ctx.r3.u32 + 392u))) {
    const uint32_t table = U32(kWeaponTablePtr);
    const uint32_t data = Ok(table) ? U32(table + 4u) : 0u;
    if (Ok(data)) {
      const PPCContext saved = ctx;
      ctx.r3.u64 = data;
      ctx.r4.u64 = table + 12u;
      ctx.r5.u64 = id;
      ctx.r6.u64 = kWeaponRecordSize;
      sub_8246D8E8(ctx, base);
      const uint32_t rec = ctx.r3.u32;
      ctx = saved;
      const uint32_t look = Ok(rec) ? BorrowedLook(id, U32(rec + kRecordElements)) : 0u;
      // vanilla records hold 0 here (= the plain sword wp00, four times), not "none"
      if (Ok(rec) && U32(rec + kRecordGraphics) != kOwnPictures + look) {
        rex::memory::store_and_swap<uint32_t>(At(rec + kRecordGraphics), kOwnPictures + look);
        REXLOG_INFO("[mod] Sorin holds weapon {}: drawn as his sword {}", id, look);
      }
    }
  }
  __imp__sub_8246E108(ctx, base);
}

REX_HOOK_RAW(sub_823C98B0) {
  if (harmony::sorin_technique::IsTechnique(ctx.r3.u32)) {  // souls by their table, so the game would give them to Soma
    ctx.r3.u64 = harmony::sorin_technique::CanHold(ctx.r4.u32, harmony::sorin_technique::On()) ? 1u : 0u;
    return;
  }
  if (ctx.r4.u32 != harmony::sorin::kCharId) {
    __imp__sub_823C98B0(ctx, base);
    return;
  }
  const uint32_t gid = ctx.r3.u32;
  const bool ok = harmony::sorin::CanUse(gid, [&](uint32_t char_id) {
    ctx.r3.u64 = gid;
    ctx.r4.u64 = char_id;
    __imp__sub_823C98B0(ctx, base);
    return ctx.r3.u32 != 0u;
  });
  ctx.r3.u64 = ok ? 1u : 0u;
}

// ---- Valcrest Techniques, first test (sorin_technique.h) ----------------------------------------

namespace {
namespace st = harmony::sorin_technique;

constexpr uint32_t kSaveData = 0x82933588u + 4120u;  // savedata.dat in the SaveManager (mod_tiers.cpp)
constexpr uint32_t kCopiesAt = 1000u;                  // + gid: the copies owned, upper half of the byte

std::atomic<bool> g_tech_on{false};
std::atomic<int> g_tech_growth{static_cast<int>(st::Growth::kUse)};
std::atomic<uint32_t> g_tech_xp_per_use{st::kTune.xp_per_use};
std::atomic<int> g_tech_step_pct{0};

uint8_t* Save(uint32_t at) {
  auto* mem = REX_KERNEL_MEMORY();
  return mem ? mem->TranslateVirtual<uint8_t*>(kSaveData + at) : nullptr;
}

int UnlockedCap() {
  return harmony::skill_levels::Cap(harmony::mod_tiers::IsHardPlusUnlocked(), harmony::mod_tiers::IsLegendUnlocked());
}
}  // namespace

void harmony::sorin_technique::Init(const std::filesystem::path& user_data_root) {
  const auto path = user_data_root / "mod_sorin_tech.toml";
  std::ifstream in(path, std::ios::binary);
  if (!in) return;  // no file: off
  try {
    const auto tbl = toml::parse(in, std::string_view("mod_sorin_tech.toml"));
    g_tech_on = tbl["enabled"].value_or(false);
    g_tech_growth = static_cast<int>(tbl["growth"].value_or(std::string("use")) == "copies" ? Growth::kCopies : Growth::kUse);
    g_tech_xp_per_use = static_cast<uint32_t>(std::clamp<int64_t>(tbl["test_xp_per_use"].value_or(int64_t{kTune.xp_per_use}), 0, 250000));
    g_tech_step_pct = static_cast<int>(std::clamp<int64_t>(tbl["test_power_step_pct"].value_or(int64_t{0}), 0, 100));
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[sorin] mod_sorin_tech.toml can't be read, the technique test stays off: {}", err.what());
    g_tech_on = false;
    return;
  }
  if (g_tech_on) {
    REXLOG_INFO("[sorin] technique test on: growth {}, {} xp per use, power step {}%",
                g_tech_growth == static_cast<int>(Growth::kCopies) ? "copies" : "use", g_tech_xp_per_use.load(),
                g_tech_step_pct.load());
  }
}

bool harmony::sorin_technique::On() { return g_tech_on.load(std::memory_order_relaxed); }

float harmony::sorin_technique::OnUse(Move move) {
  if (!On()) return 1.0f;
  const uint32_t gid = GidOf(move);
  uint8_t* copies = Save(kCopiesAt + gid);
  uint8_t* xp_at = Save(XpAt(move));
  if (!copies || !xp_at) return 1.0f;
  if ((*copies >> 4) == 0u) {  // he starts with it: the first use with the test on puts one in his bag
    *copies = static_cast<uint8_t>(0x10u | (*copies & 0x0Fu));
    REXLOG_INFO("[sorin] technique {} (gid {}) given: equip it in a B slot", static_cast<uint32_t>(move), gid);
  }
  const bool worn = Equipped(
      [&](uint32_t slot) {
        const uint8_t* g = Save(GearAt(slot));
        return g ? rex::memory::load_and_swap<uint32_t>(g) : 0u;
      },
      gid);
  const Growth growth = static_cast<Growth>(g_tech_growth.load(std::memory_order_relaxed));
  const int cap = UnlockedCap();
  const uint32_t xp = rex::memory::load_and_swap<uint32_t>(xp_at);
  const int n = *copies >> 4;
  const int before = Level(growth, xp, n, cap);
  uint32_t now = xp;
  if (worn && growth == Growth::kUse) {  // practice only counts with the item in a B slot
    now = AddXp(xp, g_tech_xp_per_use.load(std::memory_order_relaxed), cap);
    if (now != xp) rex::memory::store_and_swap<uint32_t>(xp_at, now);
  }
  const int level = Level(growth, now, n, cap);
  if (level > before) harmony::level_up::OnMasteryLevelUp(gid, level);
  const float scale = worn ? PowerScale(level, g_tech_step_pct.load(std::memory_order_relaxed)) : 1.0f;
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin technique move={} worn={} copies={} xp {} -> {} level={} cap={} power x{:.2f}",
                static_cast<uint32_t>(move), worn ? 1 : 0, n, xp, now, level, cap, scale);
  }
  return scale;
}
