// harmonyrecomp - Expansion Extras (v3 and later)
//
// Subsystems implemented here:
//   #1  In-Game Drop Table Viewer + Live Co-op Loot Feed (P2P port 47662)
//   #3  Per-Character Loadout Presets (SaveManager 15-slot + slot 14 count, TOML persisted)
//   #5  Custom Character Color Palettes (NtReadFile .COL live patching + P2P port 47662)
//   #9  Skeleton Self-Revive / Death Rework (sub_82223E70 kill hook + timer)
//   #13 11-Boss Rush Gauntlet & Boss Practice Warp (verified 11-boss coords + stage_flow chaining)

#include "mod_extras.h"
#include "extras_packet.h"
#include "ui_layout.h"
#include "pity.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <limits>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <imgui.h>
#include <toml++/toml.hpp>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/cvar.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/windowed_app_context.h>

#include "achievements.h"
#include "mod_tiers.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "enemy_speed.h"
#include "boss_hud.h"
#include "crush_scale.h"
#include "endless.h"
#include "endless_core.h"
#include "damage_meter.h"
#include "balance_probe.h"
#include "jukebox.h"
#include "level_up.h"
#include "map_ping.h"
#include "menu_modes.h"
#include "teammates.h"
#include "voice_language.h"
#include "sorin_crush.h"
#include "sorin_gear_core.h"
#include "sorin_moves.h"
#include "sorin_slot.h"
#include "card_aura.h"
#include "sorin_movelist.h"
#include "card_icons.h"
#include "card_rewards.h"
#include "cards.h"
#include "party_scale.h"
#include "run_stats.h"
#include "safe_file.h"
#include "rush_loot_core.h"
#include "stage_flow.h"
#include "retired_skills_core.h"
#include "tier_records.h"
#include "testbot.h"
#include "skill_levels.h"
#include "skill_levels_core.h"
#include "skin_fx.h"
#include "special_items.h"
#include "sprite_preview_core.h"
#include "card_sound.h"
#include "yamato_id.h"
#include "wishlist_core.h"

// Native TU2 2.04 guest functions used by Loadouts (#3), Loot Feed (#1), and Skeleton Revive (#9).
extern "C" REX_FUNC(__imp__sub_82223E70);  // AddEnemyKillCount(delta)
extern "C" REX_FUNC(__imp__sub_82224DD0);  // ValidateCharacterLoadout(save_buf, char_id)
extern "C" REX_FUNC(__imp__sub_8244ECE0);  // SetSkeletonState(game_player, is_skeleton)
extern "C" REX_FUNC(__imp__sub_8244E608);  // ReviveFromSkeletonEffect(game_player)
extern "C" REX_FUNC(__imp__sub_8244E268);  // ModifyHP(game_player, f1=delta_hp)
extern "C" REX_FUNC(__imp__sub_82224B48);  // SaveAddItemCount(save_buf, gid, delta) (clamps 0..max)
extern "C" REX_FUNC(__imp__sub_823C9C98);  // GetItemPrice(gid): buy price, gold bag value for gold
REX_EXTERN(sub_82227480);  // UnlockAward(id): the shop calls it with 10 at >= 1,000,000 G
extern "C" REX_FUNC(sub_8244E268);  // ModifyHP through the mod's hook (God Mode, run stats)
extern "C" REX_FUNC(sub_8244DCA0);  // SetStatus(game_player, r4=id, r5=on, f1=duration)
extern "C" REX_FUNC(__imp__sub_825FC4B0);  // Alloc(allocator, size, align)
extern "C" REX_FUNC(__imp__sub_826163F0);  // TextureFill(handle, levels, faces, {pitch, size, src}[])
extern "C" REX_FUNC(__imp__sub_823CBD10);  // PaletteObject::BuildTexture(palobj)
extern "C" REX_FUNC(__imp__sub_82615BE8);  // CreateTexture(...) -> handle

namespace harmony::extras {
namespace {

using Clock = std::chrono::steady_clock;

// Last local player position (dev test driver only; written while HRMOD_TEST_SCRIPT is set).
std::atomic<float> g_test_pos_x{0.0f};
std::atomic<float> g_test_pos_y{0.0f};
std::atomic<int64_t> g_test_pos_at{0};
std::atomic<uint32_t> g_test_local_player{0};

// ---- TU2 2.04 Verified Guest Addresses & Constants -----------------------------
constexpr uint32_t kSaveManagerAddr = 0x82933588u;
constexpr uint32_t kSaveBufOff = 4120u;
constexpr uint32_t kSaveInvCountOff = 5120u;        // SaveManager + 5120 + gid -> high nibble = count (0..9)
constexpr uint32_t kSaveEquipBaseOff = 4160u;       // SaveManager + 4160 + (cid-1)*60 + slot*4 (u32 BE)
constexpr uint32_t kSaveSlot14QtyOff = 17104u;      // SaveManager + 17104 + (cid-1) (u8)
constexpr uint32_t kSaveCharIdOff = 4033u;          // SaveManager + 4033 (u8, 1..11)
constexpr uint32_t kSaveColorSlotOff = 4034u;       // SaveManager + 4034 (u8, 0..7)
constexpr uint32_t kSaveCharColorBaseOff = 17120u;  // SaveManager + 17120 + char_id (u8, 0..7)
constexpr uint32_t kItemBoundsTableAddr = 0x821D4878u;
constexpr uint32_t kSaveGoldOff = 13452u;           // SaveManager + 13452 (u32 BE gold, max 99,999,999)
constexpr uint32_t kGoldMax = 99999999u;

// ---- Sell Extras ------------------------------------------------------------------
// Only these item categories are ever sold (FromGlobalItemId types): 3 Weapon, 4 Armor /
// Accessory. Never touched: 13 Consumable (potions, food...), 5 Subweapon, 6 Soul, 7 Dark Magic,
// 8 Spell, 9 Glyph, 10 Spirit, 11 Beast, 12 Martial Art, gold and the unknown categories 14/15.
constexpr int kSellKeepMin = 2;
inline bool IsSellableCategory(int item_type) {
  return item_type == 3 || item_type == 4;
}
struct SellLine {
  uint32_t gid = 0;
  int owned = 0;
  int keep = 0;
  int sell = 0;
  uint32_t unit_gold = 0;  // vanilla shop sell price: buy price / 4 (sub_82438A78)
};

// Verified TU2 item category lower bounds (fallback before guest memory is active).
constexpr std::array<uint32_t, 17> kFallbackBounds = {
    0u,    1u,    41u,   51u,   551u,  1551u, 1651u, 1851u, 1861u,
    2061u, 2161u, 2211u, 2221u, 2321u, 7321u, 8321u, 8331u,
};
constexpr uint32_t kItemIdEnd = 8331u;  // one past the last global item id
static_assert(kFallbackBounds.back() == kItemIdEnd);

constexpr int kCharCount = 12;  // 12 = the mod's own character (sorin_slot.cpp)
// Everything per character, by char id (0 = none). folder: under data/opd/player/, in the base game or a DLC
// package (dlc). col: the character's palette file there. preview: a standing-pose sprite sheet next to it.
struct CharInfo {
  const char* name;
  const char* folder;
  const char* col;
  const char* preview;
  bool dlc;
};
constexpr CharInfo kChars[kCharCount + 1] = {
    {"Unknown", "", nullptr, "", false},
    {"Soma Cruz", "soma", "c_soma.col", "f_soma00.csr", false},              // 1
    {"Alucard", "aru", "C_X2BASE.COL", "T_ARU_02.CSR", false},               // 2
    {"Jonathan Morris", "tpm", "c_tpm.col", "f_tpm00.csr", false},           // 3
    {"Julius Belmont", "julius", "c_juli.col", "f_juli00.csr", true},        // 4
    {"Richter Belmont", "ric", "c_0s_ric.col", "s0_ri_00.csr", true},        // 5
    {"Shanoa", "syanoa", "c_rplay.col", "f_rplay00.csr", false},             // 6
    {"Charlotte Aulin", "tpf", "C_TPF.COL", "f_tpf00.csr", false},           // 7
    {"Yoko Belnades", "yoko", "c_yoko.col", "f_yoko00.csr", true},           // 8
    {"Maria Renard", "maria", "C_2PLAY.COL", "F_2P_1.CSR", true},            // 9
    {"Simon Belmont", "simon", "c_simon.col", "f_simon00.csr", true},        // 10
    {"Getsu Fuma", "fuma", "c_fuma.col", "f_fuma00.csr", true},              // 11
    {"Sorin Valcrest", "sorin", "c_sorin.col", "f_sorin00.csr", false},      // 12
};
static_assert(std::size(kChars) == kCharCount + 1);
constexpr auto kCharNames = [] {
  std::array<const char*, kCharCount + 1> names{};
  for (int i = 0; i <= kCharCount; ++i) names[i] = kChars[i].name;
  return names;
}();

// The roster the game built at boot: a vector of 808-byte records, sorted by ID.
constexpr uint32_t kRosterPtrAddr = 0x8291D968u;
constexpr uint32_t kRosterStride = 808u;

constexpr const char* kSlotLabels[15] = {
    "Weapon 1 (R)", "Weapon 2 (L)", "Head",       "Body",        "Legs",
    "Back",         "Accessory 1",  "Accessory 2","Skill 1 (B)", "Skill 2 (Up+B)",
    "Skill 3 (RB)", "Skill 4",      "Personal 1", "Personal 2",  "Consumable",
};

constexpr const char* kChapterNames[12] = {
    "Unknown",
    "Ch. 1 - Gergoth",
    "Ch. 2 - Puppet Master",
    "Ch. 3 - Menace",
    "Ch. 4 - Brauner",
    "Ch. 5 - Death",
    "Ch. 6 - Dracula",
    "Ch. 7 - Astarte",
    "Ch. 8 - Legion",
    "Ch. 9 - Beelzebub",
    "Ch. 10 - R. The Count",
    "Ch. 11 - Ryukotsuki",
};

constexpr const char* kTierModeNames[4] = {"Normal", "Hard", "Hard+", "Legend"};

// Boss Rush warp spots from tools/stage_map.py: each chapter's room/collision map
// (stageXX_hit.hit2, 16x16 px cells) and the boss's spawn point (stageXX_set.dat; enemy x is
// stored in half-pixel units). (x, y) is a standable spot INSIDE the boss room near its
// entrance, (alt_x, alt_y) a standable spot just outside it. y sits 16 px above the floor.
// Regenerated 2026-12-18: the previous table had every x doubled, which put every warp inside
// rock (the game pushed the player back out).
struct BossWarpTarget {
  const char* boss_name;
  float x;      // inside the boss arena
  float y;
  float alt_x;  // outside the boss door
  float alt_y;
  const char* note;
};

constexpr BossWarpTarget kBossWarps[12] = {
    {"Unknown", 0.0f, 0.0f, 0.0f, 0.0f, ""},
    {"Gergoth", 3064.0f, 176.0f, 3048.0f, 176.0f, "Left entrance of Gergoth's tower"},
    {"Puppet Master", 2488.0f, 1184.0f, 2600.0f, 1152.0f, "Right side of the Puppet Master arena"},
    // On the hammer (stage object at 1856, 416). bot_test.py's RUSH_SPOTS holds the same spot.
    {"Menace", 1848.0f, 400.0f, 3304.0f, 1952.0f, "On the hammer"},
    // Brauner's studio is entered through a painting: one spot, far side from Brauner.
    {"Brauner", 3224.0f, 608.0f, 3224.0f, 608.0f, "Left side of Brauner's studio"},
    {"Death", 1912.0f, 608.0f, 1800.0f, 608.0f, "Left entrance of Death's chamber"},
    {"Dracula", 520.0f, 480.0f, 632.0f, 480.0f, "Right entrance of Dracula's throne room"},
    {"Astarte", 3016.0f, 608.0f, 3128.0f, 608.0f, "Right entrance of Astarte's chamber"},
    {"Legion", 632.0f, 2368.0f, 520.0f, 2384.0f, "Lower-left entrance of Legion's chamber"},
    {"Beelzebub", 3016.0f, 816.0f, 2856.0f, 752.0f, "Left ledge of Beelzebub's chamber"},
    {"R. The Count", 616.0f, 544.0f, 728.0f, 544.0f, "Right entrance of the Count's hall"},
    {"Ryukotsuki", 3720.0f, 752.0f, 3608.0f, 752.0f, "Left entrance of Ryukotsuki's arena"},
};

// ---- Virtual UDP Sideband Protocol (Port 47662) --------------------------------
// Port, magic, wire version and every packet type: extras_packet.h.
using namespace harmony::extras_packet;
constexpr uint16_t kExtrasNetPort = kPort;
constexpr uint32_t kExtrasMagic = kMagic;
constexpr uint8_t kExtrasWireVer = kWireVer;
static_assert(harmony::sorin_moves::kPktSorin == kPktSorin && harmony::card_aura::kPktAura == kPktAura &&
                  harmony::menu_modes::kPktMenuMode == kPktMenuMode && harmony::voice_language::kPktVoice == kPktVoice,
              "a module's own packet type differs from extras_packet.h");

#pragma pack(push, 1)
struct LootPullPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t rarity;
  uint8_t flags;  // bit 0 = is_absorb
  uint32_t global_item_id;
  uint8_t new_count;
  uint8_t chapter;
  uint16_t reserved;
  char player_name[28];
};

struct PaletteSyncPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t char_id;
  uint8_t color_slot;
  uint8_t theme_id;
  uint8_t preserve_skin;
  int16_t hue_deg;         // -180..+180
  uint16_t sat_pct;        // 0..200
  uint16_t bri_pct;        // 30..180
  uint8_t tint_r;          // 0..255
  uint8_t tint_g;          // 0..255
  uint8_t tint_b;          // 0..255
  uint8_t tint_pct;        // 0..100
  char player_name[28];
  uint16_t override_mask;  // bit i: palette entry i uses override_rgb exactly
  uint16_t lock_mask;      // bit i: palette entry i keeps its original color
  uint8_t override_rgb[16][3];  // 5-bit (0..31) channels
};

struct BossWarpPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t reserved;
  uint32_t seq_id;
  float x;
  float y;
  char host_name[28];
};

struct BossRushStatePacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t active;
  uint8_t current_ch;
  uint8_t start_ch;
  uint8_t end_ch;
  uint8_t tier_mode;  // 0=Normal, 1=Hard, 2=Hard+, 3=Legend
  uint8_t finished;
  uint16_t deaths;
  uint16_t endless_wave;  // 0 = a normal Boss Rush; else Endless, on this wave (was reserved = 0)
  uint32_t total_elapsed_ms;
  uint32_t split_elapsed_ms;
  uint32_t completed_splits_ms[11];
  uint8_t endless_start_tier;  // Endless: the Difficulty the run started on (0 Normal .. 3 Legend)
  uint8_t endless_pad[3];
};

struct SkeletonReviveToastPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t reason;  // 1=kills, 2=timer, 3=boss down
  uint8_t value;
  char player_name[28];
};

// A player pressed open on a chest (for the chest-sync toast's names).
struct ChestPressPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chest_type;
  uint8_t reserved;
  int32_t x;
  int32_t y;
  char player_name[28];
};
#pragma pack(pop)
static_assert(sizeof(LootPullPacket) == 44 && sizeof(PaletteSyncPacket) == 100 && sizeof(BossWarpPacket) == 48 &&
                  sizeof(BossRushStatePacket) == 72 && sizeof(SkeletonReviveToastPacket) == 36 &&
                  sizeof(ChestPressPacket) == 44,
              "extras packets are on the wire: their size must not change");

// ---- Helpers -------------------------------------------------------------------

std::string PathToUtf8Safe(const std::filesystem::path& p) {
  try {
    auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
  } catch (...) {
    return {};
  }
}

std::string ToLowerStr(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

float LoadGuestFloat(const uint8_t* ptr) {
  const uint32_t bits = rex::memory::load_and_swap<uint32_t>(ptr);
  float val = 0.0f;
  std::memcpy(&val, &bits, sizeof(float));
  return val;
}

void StoreGuestFloat(uint8_t* ptr, float val) {
  uint32_t bits = 0u;
  std::memcpy(&bits, &val, sizeof(float));
  rex::memory::store_and_swap<uint32_t>(ptr, bits);
}

std::array<uint32_t, 17> ReadCategoryBounds() {
  if (auto* mem = REX_KERNEL_MEMORY()) {
    if (const auto* p = mem->TranslateVirtual<const uint8_t*>(kItemBoundsTableAddr)) {
      std::array<uint32_t, 17> out{};
      for (size_t i = 0; i < 17; ++i) {
        out[i] = rex::memory::load_and_swap<uint32_t>(p + i * 4u);
      }
      if (out[1] == 1u && out[3] == 51u && out[16] >= 8000u) {
        return out;
      }
    }
  }
  return kFallbackBounds;
}

uint32_t ToGlobalItemId(int item_type, int local_id) {
  if (item_type < 0 || item_type >= 16 || local_id < 0) return 0u;
  const auto b = ReadCategoryBounds();
  const uint32_t gid = b[static_cast<size_t>(item_type)] + static_cast<uint32_t>(local_id);
  return (gid < b[static_cast<size_t>(item_type + 1)]) ? gid : 0u;
}

std::pair<int, int> FromGlobalItemId(uint32_t gid) {
  if (gid == 0u) return {0, 0};
  const auto b = ReadCategoryBounds();
  for (int c = 0; c < 16; ++c) {
    if (gid < b[static_cast<size_t>(c + 1)]) {
      return {c, static_cast<int>(gid - b[static_cast<size_t>(c)])};
    }
  }
  return {0, 0};
}

// All copies of an item there can be: 9, or 15 for the skills that level by copies.
int FullStack(int item_type, int local_id) {
  return item_type > 0 && local_id >= 0 ? harmony::skill_levels::FullStack(static_cast<uint32_t>(item_type), static_cast<uint32_t>(local_id)) : 9;
}

int ReadOwnedCountByGid(uint32_t gid) {
  if (gid == 0u || gid >= kItemIdEnd) return 0;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return -1;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveInvCountOff + gid);
  if (!p) return -1;
  return static_cast<int>((*p) >> 4);
}

int ReadActiveCharId() {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return 0;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveCharIdOff);
  if (!p) return 0;
  const int cid = static_cast<int>(*p);
  return (cid >= 1 && cid <= kCharCount) ? cid : 0;
}

// Characters to list in the F6 menus: the last one (Sorin) only when this install has him.
int ListedCharCount() {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return kCharCount - 1;
  auto rd = [&](uint32_t addr) {
    return rex::memory::load_and_swap<uint32_t>(mem->TranslateVirtual<const uint8_t*>(addr));
  };
  const uint32_t mgr = rd(kRosterPtrAddr);
  if (!mgr) return kCharCount - 1;
  const uint32_t begin = rd(mgr + 4u), end = rd(mgr + 8u);
  if (!begin || end <= begin || (end - begin) / kRosterStride > 32u) return kCharCount - 1;
  for (uint32_t rec = begin; rec + kRosterStride <= end; rec += kRosterStride) {
    if (rd(rec) == static_cast<uint32_t>(kCharCount)) return kCharCount;
  }
  return kCharCount - 1;
}

int ReadCharColorSlot(int char_id) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || char_id < 1 || char_id > kCharCount) return 0;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveCharColorBaseOff +
                                                        static_cast<uint32_t>(char_id));
  if (p && *p < 8u) return static_cast<int>(*p);
  const auto* cur_c = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveColorSlotOff);
  if (cur_c && *cur_c < 8u) return static_cast<int>(*cur_c);
  return 0;
}

std::string FormatTimerMs(uint32_t ms) {
  const uint32_t total_sec = ms / 1000u;
  const uint32_t mins = total_sec / 60u;
  const uint32_t secs = total_sec % 60u;
  const uint32_t tenths = (ms % 1000u) / 100u;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%02u:%02u.%u", mins, secs, tenths);
  return std::string(buf);
}

void BroadcastNetBytes(const void* data, size_t len) {
  if (!harmony::netplay::online::Connected() || !data || len == 0) return;
  const uint32_t self_vip = harmony::netplay::online::VirtualIp();
  const auto peers = harmony::netplay::online::Peers();
  for (const auto& peer : peers) {
    if (peer.vip != 0u && peer.vip != self_vip && peer.reachable) {
      harmony::netplay::online::Send(peer.vip, kExtrasNetPort, kExtrasNetPort, data, len);
    }
  }
}

}  // namespace

uint32_t ExtrasNetMagic() { return kExtrasMagic; }
uint8_t ExtrasNetWireVersion() { return kExtrasWireVer; }
void BroadcastExtrasPacket(const void* data, size_t len) { BroadcastNetBytes(data, len); }

// Sell Extras (defined further down). SellMenuOpenLocked: E().mutex must be held.
bool SellMenuOpenLocked();
std::string SellHotkeyName();

namespace {

// ---- Data Structures -----------------------------------------------------------

// #1 Loot Catalog
struct ItemInfo {
  int rarity = 2;
  std::string name;
};

struct DropEntry {
  int chapter = 0;
  int mode = 0;          // 0=Normal, 1=Hard, 2=Hard+, 3=Legend
  int chest_class = 0;   // 0=boss, 1=purple, 2=green, 3=blue, 4=brown, 5=red
  int chest_count = 0;
  int item_type = 0;
  int item_id = 0;
  int w_min = 0;
  int w_max = 0;
  int chests_with_item = 0;
};

// Catalog v3 "C" row: what a chest class really gives one character (its list plus the random
// pool the game adds for that character), chance per chest in hundredths of a percent.
struct CharDropEntry {
  int chapter = 0;
  int mode = 0;
  int chest_class = 0;
  int char_id = 0;  // 1..11
  int chest_count = 0;
  int item_type = 0;
  int item_id = 0;
  int c_min = 0;  // 1/100 %
  int c_max = 0;
  int chests_with_item = 0;
  bool from_pool = false;    // some or all of the chance comes from the random pool
  bool from_listed = false;  // the chest's own list names it
};

struct LootToast {
  std::string player;
  std::string item_name;
  int rarity = 2;
  int new_count = 0;
  int full = 9;  // all copies there can be
  bool is_absorb = false;
  bool is_remote = false;
  bool special = false;  // special_items.h
  bool wished = false;  // on the player's wishlist: always shown, marked WISHLIST
  Clock::time_point created{};
};

// Loot History: every non-gold pull by anyone in the party, this session (newest last).
struct LootHistoryEntry {
  std::string clock;  // HH:MM:SS local time
  std::string player;
  std::string item_name;
  int rarity = 1;
  int new_count = 0;
  int chapter = 0;
  bool is_absorb = false;
  bool is_remote = false;
  bool special = false;  // special_items.h
};
constexpr size_t kLootHistoryMax = 500;

// #3 Loadout Presets
struct LoadoutPreset {
  std::string name;
  std::array<uint32_t, 15> slots{};
  uint8_t slot14_qty = 0;
};

// #5 Custom Color Palettes
constexpr int kThemeCount = 13;
constexpr const char* kThemeNames[kThemeCount] = {
    "Vanilla (Default)",
    "Dark Alucard",
    "SotN Richter",
    "Classic Simon",
    "Crimson Soma",
    "Midnight Charlotte",
    "Gilded Shanoa",
    "Frost Yoko",
    "Shadow Julius",
    "Emerald Maria",
    "Neon Cyber",
    "Golden Holy",
    "Custom (pick any colors)",
};

struct PaletteSpec {
  int theme_id = 0;        // 0 = Vanilla (off), 1..11 = curated, 12 = custom sliders
  int target_slot = -1;    // -1 = character's active color slot, or explicit 0..7
  int hue_deg = 0;         // -180..+180
  int sat_pct = 100;       // 0..200
  int bri_pct = 100;       // 30..180
  float tint_rgb[3] = {1.0f, 1.0f, 1.0f};
  int tint_pct = 0;        // 0..100
  bool preserve_skin = true;
  uint16_t override_mask = 0;   // bit i (1..15): entry i is exactly override_rgb[i]
  uint16_t lock_mask = 0;       // bit i (1..15): entry i keeps the original color
  uint8_t override_rgb[16][3] = {};  // 5-bit (0..31) channels
};

// Skins: hand-made palettes for one character, every entry 1..15 set exactly (5-bit R,G,B).
// Picking one is the Custom theme with all 15 entries picked, so it works on any outfit slot and
// reaches co-op peers through the normal palette packet (no wire change).
// A skin can also retouch the character's sprite sheets as the game reads them (`sheet_fx`),
// computed from the player's own game files, so there is nothing extra to install or ship.
// Every client applies it while the skin is in use, by you or by a co-op peer whose synced
// palette matches it, so the whole party sees it.
struct SkinPreset {
  int char_id;
  const char* name;
  const char* note;
  uint8_t rgb[16][3];      // [0] unused (transparent)
  int sheet_fx;            // 0 = palette only, else a SheetFx
};
enum SheetFx : int {
  kSheetFxNone = skin_fx::kNone,
  kSheetFxSomaGreenHair = skin_fx::kSomaGreenHair,
  kSheetFxJonathanHair = skin_fx::kJonathanHair,
  kSheetFxRichterHair = skin_fx::kRichterHair,
  kSheetFxShanoaHair = skin_fx::kShanoaHair,
};

// "Separate hair" in the palette editor: characters whose hair shares its shades with another
// part get a sheet fx that moves the hair onto entries of its own (see skin_fx.h). `entry[k]`
// starts as (and, for outfits without the split, shows) the color of original entry `from[k]`;
// entry[0] is the lightest hair shade. Julius and Alucard are left out: their hair is drawn in
// exactly their coat/cape shades and couldn't be told apart reliably (2026-12-20).
struct HairSplitUi {
  int char_id;
  int fx;
  int n;
  uint8_t entry[3];
  uint8_t from[3];
  const char* label;
  const char* merged;  // what gives up its own color to make room
};
constexpr HairSplitUi kHairSplitUi[] = {
    {1, kSheetFxSomaGreenHair, 2, {12, 11, 0}, {2, 5, 0}, "Separate hair from coat",
     "color 11 (a skin tone) merges into 9 and color 12 (small white highlights) into 2"},
    {3, kSheetFxJonathanHair, 3, {10, 14, 7}, {10, 9, 8}, "Separate hair from skin",
     "color 7 (lightest grey) merges into 6 and color 14 (coat highlight) into 13"},
    {5, kSheetFxRichterHair, 2, {4, 15, 0}, {14, 7, 0}, "Separate hair from tunic",
     "color 4 (a trouser grey) merges into 3 and color 15 (a rare red) into 13"},
    {6, kSheetFxShanoaHair, 2, {8, 10, 0}, {12, 11, 0}, "Separate hair from legs",
     "color 8 (dress highlight) merges into 7 and color 10 (lining orange) into 9"},
};
const HairSplitUi* HairSplitForChar(int char_id) {
  for (const auto& h : kHairSplitUi) {
    if (h.char_id == char_id) return &h;
  }
  return nullptr;
}
const HairSplitUi* HairSplitForFx(int fx) {
  for (const auto& h : kHairSplitUi) {
    if (h.fx == fx) return &h;
  }
  return nullptr;
}
uint16_t HairSplitMask(const HairSplitUi& h) {
  uint16_t m = 0;
  for (int k = 0; k < h.n; ++k) m = static_cast<uint16_t>(m | (1u << h.entry[k]));
  return m;
}
// True when a and b are the same palette apart from the hair entries (and the outfit slot).
bool SameOutsideHair(const PaletteSpec& a, const PaletteSpec& b, uint16_t hair_mask) {
  if (a.theme_id != b.theme_id || a.hue_deg != b.hue_deg || a.sat_pct != b.sat_pct ||
      a.bri_pct != b.bri_pct || a.tint_pct != b.tint_pct || a.preserve_skin != b.preserve_skin ||
      a.tint_rgb[0] != b.tint_rgb[0] || a.tint_rgb[1] != b.tint_rgb[1] || a.tint_rgb[2] != b.tint_rgb[2]) {
    return false;
  }
  const uint16_t keep = static_cast<uint16_t>(~hair_mask);
  if ((a.override_mask & keep) != (b.override_mask & keep) || (a.lock_mask & keep) != (b.lock_mask & keep)) {
    return false;
  }
  for (int i = 0; i < 16; ++i) {
    if ((hair_mask >> i) & 1u) continue;
    if (std::memcmp(a.override_rgb[i], b.override_rgb[i], 3) != 0) return false;
  }
  return true;
}
// Soma entries (from c_soma.col Color 1): 1 outline, 2..8 coat + hair ramp (light -> dark, shared,
// so hair can't differ from the coat), 9/11/13 skin, 10 coat lining, 12 small highlights,
// 14 lining + face shadow, 15 shirt.
// kSheetFxSomaGreenHair moves Soma's hair onto entries 11 and 12 (their old pixels become 9 and
// 2), so those two can be the green hair. Reference: tools/skin_sheet_fx.py.
constexpr SkinPreset kSkinPresets[] = {
    // Reference: Terumi's Color 1 art (orange hooded coat, dark brown lining, charcoal suit,
    // teal accents). Soma's light coat shades (2..4) become the orange coat and hood (his hair
    // shares them, so it reads as the hood); the dark shades (5..8) become the charcoal suit.
    {1, "Dio",
     "Yuki Terumi's Color 1 (BlazBlue): orange hooded coat, dark brown lining, charcoal suit,\n"
     "teal accents, pale skin. Soma's hair shares the coat colors, so it reads as the hood.",
     {{0, 0, 0}, {3, 3, 3}, {31, 25, 8}, {29, 19, 4}, {23, 13, 2}, {11, 10, 10}, {8, 7, 8},
      {5, 5, 6}, {3, 3, 4}, {30, 27, 24}, {9, 6, 3}, {27, 22, 18}, {20, 29, 28}, {22, 17, 15},
      {6, 4, 2}, {7, 7, 8}},
     kSheetFxNone},
    {1, "Yuki Terumi",
     "Dio's colors with Terumi's green hair. Soma's hair is recolored as his sprites load, so\n"
     "it shows once you start a stage from the menu (an F5 restart keeps the old sprites);\n"
     "teammates on this build see it too.",
     {{0, 0, 0}, {3, 3, 3}, {31, 25, 8}, {29, 19, 4}, {23, 13, 2}, {11, 10, 10}, {8, 7, 8},
      {5, 5, 6}, {3, 3, 4}, {30, 27, 24}, {9, 6, 3}, {7, 16, 5}, {14, 25, 9}, {22, 17, 15},
      {6, 4, 2}, {7, 7, 8}},
     kSheetFxSomaGreenHair},
};


// One sprite sheet (.CSR: 4bpp 128x128 indices after a 560-byte header) for the live preview
struct SpritePreview {
  bool ok = false;
  std::vector<uint8_t> idx;                // 128*128 palette indices, 0 = transparent
  std::vector<std::array<int, 4>> frames;  // x0, y0, x1, y1 (exclusive) of similar standing poses
  int frame_w = 0;
  int frame_h = 0;
};

// A palette the player saved under a name (F6 > Color Palettes > Skins), per character.
struct SavedPalette {
  int char_id = 0;
  std::string name;
  PaletteSpec spec;
};
constexpr size_t kSavedPaletteNameMax = 32;
constexpr size_t kSavedPalettesPerChar = 50;

// Every player .COL is 16,416 bytes: a 32-byte header and 256 palettes of 16 entries (B,G,R,A).
// Palettes 0..7 are the 8 outfit colours every player is drawn with (bot test 2026-12-20);
// palettes 240..247 repeat them, so both blocks get the same patch.
constexpr uint32_t kColFileSize = 16416;
constexpr uint32_t kColPalOffset = 32;                    // palettes 0..7
constexpr uint32_t kColPalBytes = 512;
constexpr uint32_t kColTeamPalOffset = 32 + 240 * 64;    // palettes 240..247 (same 8 again)
constexpr uint32_t kColPalSetBytes = 2 * kColPalBytes;  // both blocks

// Where the game keeps a character's .COL after reading it, and what the mod wrote there.
struct LiveColFile {
  uint8_t* ptr = nullptr;                         // the read buffer (guest memory), null = unknown
  uint64_t hash = 0;                              // hash of all 16,416 bytes after our last write
  std::array<uint8_t, kColPalSetBytes> pristine{};  // the file's own palettes 0..7 + 240..247
  std::array<uint8_t, kColPalSetBytes> applied{};   // what they hold now
  int sheet_fx = 0;                               // sprite retouch picked when the sheets loaded
  bool gone = false;                              // the memory changed under us: stop writing
  // The game turns the whole .COL into a 4096-texel A8R8G8B8 texture once (sub_823CBD10) and
  // draws from that, so a rewrite only shows once the texture is filled again.
  uint32_t tex_handle = 0;                        // from sub_82615BE8 while building it
  uint32_t tex_mode = 2;                          // palobj+0: channel depth (2 = 5-bit)
  uint32_t upload_buf = 0;                        // guest buffer: 16 KB texels + 12-byte desc
  bool upload_pending = false;
};

// A player sprite sheet (.CSR) as the game keeps it after reading it. The game reads every sheet
// once, at boot (before any lobby), into a buffer of its own and keeps it all session; it composes
// each sprite frame's texture from that buffer when it draws the frame (sub_823D42B0 and its two
// siblings; sub_823CBF98 reads a sheet pixel) and caches the frame for a while. So a hair split
// that a co-op peer's palette asks for later (always in the lobby) is written into these buffers
// (RefreshLiveCsrSheetsLocked) and shows in every frame composed afterwards: the stage's.
struct LiveCsrSheet {
  uint8_t* px = nullptr;        // the sheet's 8192 pixel bytes in the read buffer (guest memory)
  uint64_t hash = 0;            // hash of those bytes after our last write
  std::vector<uint8_t> pristine;  // the file's own pixels
  int fx = 0;                   // the sheet fx they hold now
  bool gone = false;            // the memory changed under us: stop writing
};

struct RemotePeerPalette {
  uint32_t vip = 0;
  std::string player_name;
  int char_id = 0;
  int color_slot = 0;
  PaletteSpec spec;
  Clock::time_point last_seen{};
};

// The "ENDLESS OVER" Boss Rush HUD goes away this long after the run ends (Frank, 2026-12-21).
constexpr auto kEndlessOverHudTime = std::chrono::seconds(10);

// #13 Boss Rush State
struct BossRushState {
  bool active = false;
  bool finished = false;
  bool is_remote_mirror = false;
  uint32_t exclusives_rolled = 0;  // bit per rush_loot::kExclusives entry: this run's roll is used up
  Clock::time_point ended_at{};    // the run just finished: a chest opened late still counts
  int start_ch = 1;
  int end_ch = 11;
  int current_ch = 1;
  int tier_mode = 2;  // 0=Normal, 1=Hard, 2=Hard+, 3=Legend
  bool auto_warp = true;
  bool auto_advance = true;
  // Auto-advance goes from Results straight to the next stage, the party too (stage_flow lobby skip). Saved; read
  // only by the host / solo player. Off by default while the skip is new.
  bool skip_lobby = false;
  bool warp_into_arena = true;  // false = stop outside the boss door
  int deaths = 0;
  Clock::time_point run_start{};
  Clock::time_point split_start{};
  uint32_t frozen_total_ms = 0;
  uint32_t frozen_split_ms = 0;
  std::array<uint32_t, 11> splits_ms{};
  // Auto-warp pending after entering gameplay
  bool pending_auto_warp = false;
  Clock::time_point auto_warp_at{};
  // Auto-advance pending after clearing boss on Results
  bool pending_auto_advance = false;
  Clock::time_point auto_advance_at{};
  // Personal bests (ms, 0 = none)
  std::array<uint32_t, 4> pb_full_ms{};  // Ch 1..11 per tier
  std::array<uint32_t, 4> pb_base_ms{};  // Ch 1..6 per tier
  std::array<uint32_t, 4> pb_dlc_ms{};   // Ch 7..11 per tier
  // Endless (v3.1): the route loops, every boss beaten is a wave (endless_core.h).
  bool endless = false;       // this run (or the next one, while setting up) is Endless
  // When this machine saw the Endless run end: the "ENDLESS OVER" HUD hides kEndlessOverHudTime later.
  Clock::time_point endless_over_at{};
  // Host/solo: the Expansion tier (mod_tiers selected tier, 0 Hard .. 2 Legend) from before the run,
  // put back when it ends so the loot steps don't leave it on Legend (-1 = not taken yet). Read and
  // set outside our lock (mod_tiers lock): RememberPreRunTier / OnMainLoopTick.
  int pre_run_hard_tier = -1;
  bool pending_restore_tier = false;
  int wave = 0;               // 1-based while an Endless run is on
  // The Difficulty the run started on (tier_mode at the start; wave 1 is that tier's regular game).
  // tier_mode is the current loot tier during the run and goes back to this when it ends.
  int endless_start_tier = 0;
  // Highest loot tier this run can reach: lowered when a launch falls back because the host
  // hasn't unlocked Hard+ / Legend, so the wave toast never announces a loot step that can't apply.
  int endless_tier_cap = 3;
  // The Difficulty pick as last set in F6 (saved). tier_mode is the live value: the loot tier
  // during an Endless run and the host's tier on a guest, so it is never written to the file.
  int tier_pick = 2;
  std::array<int, 4> endless_best{};  // most bosses beaten in one Endless run, per start tier
};

// ---- Central Module State ------------------------------------------------------
struct ExtrasState {
  std::mutex mutex;
  std::filesystem::path user_data_root;
  std::filesystem::path game_data_root;
  std::filesystem::path extras_toml_path;
  std::filesystem::path loadouts_toml_path;
  bool initialized = false;
  bool net_listening = false;

  // #1 Drop Table Viewer & Loot Feed
  bool catalog_loaded = false;
  std::string catalog_version;
  std::unordered_map<uint64_t, ItemInfo> item_meta;  // key = (type << 32) | local_id
  std::vector<DropEntry> drops;
  std::vector<CharDropEntry> char_drops;  // catalog v3; empty with an older catalog

  bool loot_feed_enabled = true;
  int loot_feed_min_rarity = 3;  // 1=All, 3=3*+, 4=4*+, 5=5*+, 6=6* only
  bool loot_feed_broadcast = true;
  bool loot_viewer_follow_stage = true;
  int loot_viewer_chapter = 1;
  int loot_viewer_mode = 1;
  int loot_viewer_class_filter = -1;  // -1=All, 0..5=boss/purple/green/blue/brown/red
  int loot_viewer_char = 0;           // 0 = the character I'm playing, 1..kCharCount = that character
  bool loot_viewer_missing_only = false;
  char loot_viewer_search[64] = {};
  std::deque<LootToast> loot_toasts;
  std::deque<LootHistoryEntry> loot_history;
  std::map<std::string, int> loot_stage_counts;  // pulls per player in the current stage
  std::string loot_hist_player;                  // "" = all players
  std::string loot_feed_player;                  // HUD feed + lobby panel filter, "" = all
  bool loot_lobby_panel = true;                  // Party Loot panel in the lobby
  bool rush_timer_hud = true;                    // Boss Rush timer (top left)
  bool skeleton_revive_hud = true;               // Skeleton self-revive progress (bottom centre)
  int loot_hist_min_rarity = 1;
  // Wishlist & farm planner (v3.2, local only): items ticked in the Loot viewer, as ItemKey.
  std::set<uint64_t> wishlist;
  bool wishlist_online = true;         // plan for online co-op (blue chests give Water of Life)
  bool wishlist_locked_tiers = false;  // also rank tiers this profile hasn't unlocked

  // #3 Per-Character Loadout Presets (index 1..kCharCount)
  std::array<std::vector<LoadoutPreset>, kCharCount + 1> loadouts;
  int loadout_ui_char = 1;
  char loadout_new_name[48] = {};
  std::string loadout_status;
  // Queued game-thread validation for Loadout Apply
  int pending_validate_char_id = 0;

  // Sell Extras: sells weapons and armor down to `sell_keep` copies each, from a panel that
  // shows on the Make preparations screen (Single Player / co-op lobby). The plan is built and the sale run on
  // the game thread inside the prep screens' own update (OnSellMenuTick); the panel and the hotkey
  // only show it and ask for it.
  int sell_keep = 2;                    // never below kSellKeepMin
  bool shop_panel = true;               // show the panel on the prep screens (F6 > HUD; saved as shop_sell_panel)
  Clock::time_point menu_tick{};        // last prep-screen update; the screen is up while this is fresh
  int menu_page = 0;                    // 40 Single Player prep, 12 co-op host lobby, 13 co-op guest lobby
  bool sell_armed = false;              // hotkey pressed once, waiting for the confirm press
  Clock::time_point sell_armed_at{};
  Clock::time_point sell_status_at{};
  bool sell_scan_requested = false;     // a fresh plan is wanted
  bool sell_requested = false;          // the sale was confirmed
  std::vector<SellLine> sell_plan;      // latest plan (game thread)
  bool sell_plan_valid = false;
  bool sell_plan_capped = false;        // the gold cap stopped the plan early
  Clock::time_point sell_plan_at{};     // when the preview was last rebuilt
  std::string sell_status;
  // Bot test bed only: seed the inventory first, and count finished sales.
  bool sell_test_seed = false;
  int64_t sell_test_gold = -1;          // >= 0: set gold to this before the test sale
  uint32_t sell_done_seq = 0;
  std::vector<std::pair<uint32_t, int>> test_give;  // bot test "give": {global item id, count}

  // #5 Custom Character Color Palettes (index 1..kCharCount)
  std::array<PaletteSpec, kCharCount + 1> palettes;
  int palette_ui_char = 1;
  bool palettes_sync_enabled = true;
  std::array<bool, kCharCount + 1> orig_col_loaded{};
  std::array<std::array<uint8_t, 512>, kCharCount + 1> orig_col_pal0_7{};  // 8 slots * 64 bytes
  std::unordered_map<uint32_t, RemotePeerPalette> remote_palettes;         // keyed by peer vip
  std::array<LiveColFile, kCharCount + 1> live_col{};  // the game's .COL copies (OnPlayerColRead)
  std::array<std::vector<LiveCsrSheet>, kCharCount + 1> live_csr{};  // its .CSR copies (OnPlayerCsrRead)
  Clock::time_point last_col_refresh{};
  Clock::time_point last_palette_bcast{};
  std::array<SpritePreview, kCharCount + 1> sprites;
  std::vector<SavedPalette> saved_palettes;      // user_data/mod_saved_palettes.toml
  std::filesystem::path saved_palettes_path;
  char saved_palette_name[kSavedPaletteNameMax + 1] = {};
  std::string saved_palette_status;
  Clock::time_point saved_palette_status_at{};
  int saved_palette_delete_armed = -1;            // index armed by the first Delete click
  Clock::time_point saved_palette_delete_armed_at{};
  std::array<SpritePreview, kCharCount + 1> sprites_fx;  // `sprites` with a skin's sheet fx
  std::array<int, kCharCount + 1> sprites_fx_id{};      // fx in sprites_fx (0 = not built)
  bool palette_save_pending = false;  // saved + broadcast once no widget is being dragged
  uint16_t palette_hover_mask = 0;    // palette entries hovered in the editor (preview highlight)
  // Per-character outfit colors as stored in savedata.dat on disk (re-read when the file changes),
  // so the editor knows your outfit at the title screen, before the game has loaded the save.
  std::array<int, kCharCount + 1> disk_color_slot{};  // -1 unknown
  harmony::party_scale::Worn worn{};  // your player in the stage, as the game draws them (outfit -1 = not in one)
  std::filesystem::file_time_type disk_save_mtime{};
  Clock::time_point disk_save_checked{};
  uint16_t part_sel_mask = 0;          // shades ticked in the editor's "Part" row
  float part_rgb[3] = {0.8f, 0.2f, 0.2f};  // color last picked for the ticked part
  // The palette as it was before "Separate hair" was ticked, so unticking gives it back exactly.
  std::array<std::optional<PaletteSpec>, kCharCount + 1> hair_split_undo;
  // The palette right after the tick: unticking only goes back to hair_split_undo while nothing
  // but the hair changed since, so later edits to other colors (or a loaded palette) are kept.
  std::array<std::optional<PaletteSpec>, kCharCount + 1> hair_split_after;

  // #9 Skeleton Self-Revive runtime
  bool in_skeleton = false;
  bool was_skeleton_prev = false;
  int skeleton_kills = 0;
  float skeleton_elapsed_sec = 0.0f;
  Clock::time_point last_revive_trigger{};
  Clock::time_point boss_down_at{};
  float test_hp_delta = 0.0f;  // test bed only: HP change to apply on the game thread  // boss went down: revive a skeleton local player
  int test_status = -1;        // test bed only: status effect to give, and for how long
  float test_status_secs = 0.0f;

  // #13 Boss Practice Warp & 11-Boss Rush
  bool pending_warp = false;
  float pending_warp_x = 0.0f;
  float pending_warp_y = 0.0f;
  std::string pending_warp_label;
  // Ch2: Puppet Master's door only opens from a lever. A boss warp while it is still up goes to
  // the lever first; once someone pulls it, the party is warped on to the boss.
  bool lever_watch = false;
  bool lever_watch_alt = false;
  bool lever_watch_bcast = false;
  Clock::time_point lever_pulled_at{};
  Clock::time_point lever_watch_started{};
  bool pending_warp_is_retry = false;
  // Post-warp check: the stage-start animation can put the player back; re-apply up to twice.
  bool warp_check_pending = false;
  Clock::time_point warp_check_at{};
  float warp_check_x = 0.0f;
  float warp_check_y = 0.0f;
  std::string warp_check_label;
  int warp_check_tries = 0;
  // Settle: characters stand at different heights over their position (Alucard's feet reach
  // ~25 px lower than Julius'), so a spot that is clear for one can put another's feet inside the
  // floor, and the game then shoves him sideways out of the room. For a few frames after a mod
  // warp, any sideways shove puts the player back kSettleStepPx higher, so they end up at the
  // lowest height that is clear for their character and drop onto the floor from there.
  bool pending_warp_settle = true;
  bool settle_active = false;
  float settle_x = 0.0f;
  float settle_y = 0.0f;
  float settle_lift = 0.0f;
  int settle_quiet_frames = 0;
  int settle_frames = 0;
  std::string settle_label;
  // Bot tests only (warp_boss sink_px): the local boss warp lands this many px lower, to stand
  // in for a character whose feet reach further below its position than the bots' Julius.
  float test_warp_sink = 0.0f;
  uint32_t warp_seq_id = 0;
  uint32_t last_recv_warp_seq = 0, last_recv_warp_vip = 0;  // every host counts from 1
  int practice_warp_ch = 1;
  BossRushState rush;
  Clock::time_point last_rush_bcast{};
};

ExtrasState& E() {
  static ExtrasState s;
  return s;
}

// Milliseconds from t to now, as the rush timers keep them.
uint32_t MsSince(Clock::time_point t, Clock::time_point now) {
  return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - t).count());
}

// The personal best on a tier for a route: Ch 1..11, 1..6 or 7..11; nullptr for any other route.
template <typename Rush>  // BossRushState or const BossRushState
auto* PbFor(Rush& r, int start_ch, int end_ch, int tier) {
  tier = std::clamp(tier, 0, 3);
  decltype(&r.pb_full_ms[0]) pb = nullptr;
  if (start_ch == 1 && end_ch == 11) pb = &r.pb_full_ms[tier];
  if (start_ch == 1 && end_ch == 6) pb = &r.pb_base_ms[tier];
  if (start_ch == 7 && end_ch == 11) pb = &r.pb_dlc_ms[tier];
  return pb;
}

// The scoreboard summary of our own Endless run as it stands (total_ms = the frozen total).
harmony::endless::RunSummary MakeRunSummary(const BossRushState& r, const std::string& reason) {
  harmony::endless::RunSummary sum;
  sum.wave = std::max(1, r.wave);
  sum.waves_cleared = sum.wave - 1;
  sum.loop = harmony::endless::core::LoopOf(sum.wave, r.start_ch, r.end_ch);
  sum.tier_mode = std::clamp(r.tier_mode, 0, 3);
  sum.start_tier = std::clamp(r.endless_start_tier, 0, 3);
  sum.total_ms = r.frozen_total_ms;
  sum.last_chapter = r.current_ch;
  sum.reason = reason;
  return sum;
}

constexpr size_t kMaxLootToasts = 32;      // the loot feed keeps the newest ones
constexpr double kPeerTimeoutSec = 120.0;  // a quiet teammate's palette is dropped after this long

// The name a teammate's packet carries, or "Teammate" when it has none.
std::string PeerName(const char* packet_name) { return packet_name[0] ? std::string(packet_name) : "Teammate"; }

// Our own gamertag, or "You" when there is none (offline).
std::string OwnName(const std::string& tag) { return tag.empty() ? "You" : tag; }

void RecordLootLocked(ExtrasState& s, const std::string& player, const std::string& item_name,
                      int rarity, int new_count, int chapter, bool is_absorb, bool is_remote,
                      bool special);

// savedata.dat keeps each character's outfit color at offset 13000 + char_id (the SaveManager
// copy of the save starts at +4120, so this is SaveManager + 17120 + char_id in memory).
constexpr size_t kSaveFileCharColorOff = 13000u;

void RefreshDiskColorSlotsLocked() {
  auto& s = E();
  const auto now = Clock::now();
  if (std::chrono::duration<double>(now - s.disk_save_checked).count() < 1.0) return;
  s.disk_save_checked = now;
  if (s.user_data_root.empty()) return;
  const auto path = s.user_data_root / "B13EBABEBABEBABE" / "58410A7A" / "00000001" /
                    "dchd_savedata" / "savedata.dat";
  std::error_code ec;
  const auto mtime = std::filesystem::last_write_time(path, ec);
  if (ec) {
    s.disk_color_slot.fill(-1);
    return;
  }
  if (mtime == s.disk_save_mtime) return;
  s.disk_save_mtime = mtime;
  s.disk_color_slot.fill(-1);
  std::ifstream in(path, std::ios::binary);
  if (!in) return;
  in.seekg(static_cast<std::streamoff>(kSaveFileCharColorOff));
  uint8_t buf[kCharCount + 1] = {};
  in.read(reinterpret_cast<char*>(buf), sizeof(buf));
  if (in.gcount() != static_cast<std::streamsize>(sizeof(buf))) return;
  for (int cid = 1; cid <= kCharCount; ++cid) {
    if (buf[cid] < 8u) s.disk_color_slot[cid] = buf[cid];
  }
}

// The outfit your save picked, or the one the game gave you instead because a teammate on the same
// character already wears it. Colours meant for your outfit follow you there; without that they
// landed on the teammate. Caller holds E().mutex.
int FollowWornOutfitLocked(int cid, int slot) {
  const auto& w = E().worn;
  return w.outfit >= 0 && w.char_id == cid && slot == ReadCharColorSlot(cid) ? w.outfit : slot;
}

// The outfit color (0..7) a palette applies to. A pinned slot wins; in a stage the game's live
// value; otherwise the value in your savedata.dat (at the title screen the game's memory still
// holds defaults). *how: 0 pinned, 1 live in stage, 2 from the save file, 3 unknown (Color 1).
// Caller holds E().mutex.
int ResolvePaletteSlotLocked(const PaletteSpec& spec, int cid, int* how = nullptr) {
  int h = 3, slot = 0;
  if (spec.target_slot >= 0 && spec.target_slot < 8) {
    h = 0;
    slot = spec.target_slot;
  } else if (harmony::stage_flow::IsInStage() && ReadActiveCharId() != 0) {
    h = 1;
    slot = std::clamp(ReadCharColorSlot(cid), 0, 7);
  } else if (cid >= 1 && cid <= kCharCount) {
    RefreshDiskColorSlotsLocked();
    if (E().disk_color_slot[cid] >= 0) {
      h = 2;
      slot = E().disk_color_slot[cid];
    }
  }
  if (how) *how = h;
  return FollowWornOutfitLocked(cid, slot);
}

uint64_t ItemKey(int itype, int iid) {
  return (static_cast<uint64_t>(static_cast<uint32_t>(itype)) << 32) |
         static_cast<uint32_t>(iid);
}

int ChestClassFromName(std::string_view sv) {
  if (sv == "boss") return 0;
  if (sv == "purple") return 1;
  if (sv == "green") return 2;
  if (sv == "blue") return 3;
  if (sv == "red") return 5;
  return 4;
}

const char* ChestClassName(int cls) {
  static constexpr const char* kNames[6] = {"Boss", "Purple", "Green", "Blue", "Brown", "Red"};
  return (cls >= 0 && cls < 6) ? kNames[cls] : "Chest";
}

ImVec4 ChestClassColor(int cls) {
  switch (cls) {
    case 0: return ImVec4(1.00f, 0.84f, 0.25f, 1.0f);  // Boss Gold
    case 1: return ImVec4(0.82f, 0.48f, 1.00f, 1.0f);  // Purple
    case 2: return ImVec4(0.38f, 0.92f, 0.48f, 1.0f);  // Green
    case 3: return ImVec4(0.42f, 0.78f, 1.00f, 1.0f);  // Blue
    case 5: return ImVec4(1.00f, 0.38f, 0.32f, 1.0f);  // Red
    default: return ImVec4(0.80f, 0.62f, 0.42f, 1.0f); // Brown
  }
}

ImVec4 RarityColor(int stars) {
  if (stars >= 5) return ImVec4(1.00f, 0.82f, 0.22f, 1.0f);  // 5* Gold
  if (stars == 4) return ImVec4(0.86f, 0.56f, 1.00f, 1.0f);  // 4* Purple
  if (stars == 3) return ImVec4(0.45f, 0.85f, 1.00f, 1.0f);  // 3* Cyan
  return ImVec4(0.88f, 0.88f, 0.88f, 1.0f);
}

// F6 > Loot only: 6* names are crimson there. The feed and the other panels keep RarityColor.
ImVec4 LootTabColor(int stars) {
  return stars >= 6 ? ImVec4(0.86f, 0.08f, 0.24f, 1.0f) : RarityColor(stars);
}

std::string LookupItemNameLocked(const ExtrasState& s, int itype, int iid, int* out_rarity = nullptr) {
  auto it = s.item_meta.find(ItemKey(itype, iid));
  if (it != s.item_meta.end()) {
    if (out_rarity) *out_rarity = it->second.rarity;
    return it->second.name;
  }
  if (out_rarity) *out_rarity = 2;
  if (itype == 1) return "Gold Bag #" + std::to_string(iid);
  return "Item (" + std::to_string(itype) + ":" + std::to_string(iid) + ")";
}

std::string LookupItemNameByGidLocked(const ExtrasState& s, uint32_t gid, int* out_rarity = nullptr) {
  if (gid == 0u) {
    if (out_rarity) *out_rarity = 0;
    return "(Empty)";
  }
  const auto [itype, iid] = FromGlobalItemId(gid);
  return LookupItemNameLocked(s, itype, iid, out_rarity);
}

// ---- #1 Loot Catalog Loader ----------------------------------------------------

void LoadLootCatalogLocked(ExtrasState& s) {
  s.item_meta.clear();
  s.drops.clear();
  s.char_drops.clear();
  s.catalog_loaded = false;

  std::vector<std::filesystem::path> candidates;
  if (!s.game_data_root.empty()) {
    candidates.push_back(s.game_data_root / "data" / "hrmod" / "loot_catalog.tsv");
  }
  if (!s.user_data_root.empty()) {
    candidates.push_back(s.user_data_root.parent_path() / "game" / "assets" / "data" / "hrmod" /
                         "loot_catalog.tsv");
  }

  std::filesystem::path chosen;
  std::error_code ec;
  for (const auto& c : candidates) {
    if (std::filesystem::exists(c, ec)) {
      chosen = c;
      break;
    }
  }
  if (chosen.empty()) {
    REXLOG_WARN("[extras] loot_catalog.tsv not found; Drop Table Viewer will be empty");
    return;
  }

  std::ifstream in(chosen, std::ios::binary);
  if (!in) return;

  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    std::vector<std::string> cols;
    size_t start = 0;
    while (start <= line.size()) {
      const size_t tab = line.find('\t', start);
      if (tab == std::string::npos) {
        cols.push_back(line.substr(start));
        break;
      }
      cols.push_back(line.substr(start, tab - start));
      start = tab + 1;
    }
    if (cols.empty()) continue;
    try {
      if (cols[0] == "V" && cols.size() >= 3) {
        s.catalog_version = cols[2];
      } else if (cols[0] == "N" && cols.size() >= 4) {
        const int itype = std::stoi(cols[1]);
        const int iid = std::stoi(cols[2]);
        int rarity = 2;
        std::string name;
        if (cols.size() >= 5) {
          rarity = std::stoi(cols[3]);
          name = cols[4];
        } else {
          name = cols[3];
        }
        rarity = harmony::special_items::Stars(itype, iid, rarity);
        s.item_meta[ItemKey(itype, iid)] = ItemInfo{rarity, std::move(name)};
      } else if (cols[0] == "D" && cols.size() >= 10) {
        DropEntry d;
        d.chapter = std::stoi(cols[1]);
        d.mode = std::stoi(cols[2]);
        d.chest_class = ChestClassFromName(cols[3]);
        d.chest_count = std::stoi(cols[4]);
        d.item_type = std::stoi(cols[5]);
        d.item_id = std::stoi(cols[6]);
        d.w_min = std::stoi(cols[7]);
        d.w_max = std::stoi(cols[8]);
        d.chests_with_item = std::stoi(cols[9]);
        s.drops.push_back(d);
      } else if (cols[0] == "C" && cols.size() >= 12) {
        CharDropEntry d;
        d.chapter = std::stoi(cols[1]);
        d.mode = std::stoi(cols[2]);
        d.chest_class = ChestClassFromName(cols[3]);
        d.char_id = std::stoi(cols[4]);
        d.chest_count = std::stoi(cols[5]);
        d.item_type = std::stoi(cols[6]);
        d.item_id = std::stoi(cols[7]);
        d.c_min = std::stoi(cols[8]);
        d.c_max = std::stoi(cols[9]);
        d.chests_with_item = std::stoi(cols[10]);
        d.from_pool = cols[11].find('P') != std::string::npos;
        d.from_listed = cols[11].find('L') != std::string::npos;
        s.char_drops.push_back(d);
      }
    } catch (...) {
      continue;
    }
  }
  s.catalog_loaded = !s.drops.empty();
  REXLOG_INFO("[extras] Loaded loot_catalog.tsv ({} items, {} drop rows, {} per-character rows, ver={})",
              s.item_meta.size(), s.drops.size(), s.char_drops.size(), s.catalog_version);
}

// ---- #5 Palette Color Math & .COL File Preview Loader --------------------------

void RgbToHsv(float r, float g, float b, float* h, float* s, float* v) {
  const float mx = std::max({r, g, b});
  const float mn = std::min({r, g, b});
  const float d = mx - mn;
  *v = mx;
  *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
  if (d <= 1e-5f) {
    *h = 0.0f;
  } else if (mx == r) {
    *h = 60.0f * std::fmod(((g - b) / d), 6.0f);
  } else if (mx == g) {
    *h = 60.0f * (((b - r) / d) + 2.0f);
  } else {
    *h = 60.0f * (((r - g) / d) + 4.0f);
  }
  if (*h < 0.0f) *h += 360.0f;
}

void HsvToRgb(float h, float s, float v, float* r, float* g, float* b) {
  h = std::fmod(h, 360.0f);
  if (h < 0.0f) h += 360.0f;
  const float c = v * s;
  const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  const float m = v - c;
  float rr = 0.0f, gg = 0.0f, bb = 0.0f;
  if (h < 60.0f) { rr = c; gg = x; bb = 0.0f; }
  else if (h < 120.0f) { rr = x; gg = c; bb = 0.0f; }
  else if (h < 180.0f) { rr = 0.0f; gg = c; bb = x; }
  else if (h < 240.0f) { rr = 0.0f; gg = x; bb = c; }
  else if (h < 300.0f) { rr = x; gg = 0.0f; bb = c; }
  else { rr = c; gg = 0.0f; bb = x; }
  *r = std::clamp(rr + m, 0.0f, 1.0f);
  *g = std::clamp(gg + m, 0.0f, 1.0f);
  *b = std::clamp(bb + m, 0.0f, 1.0f);
}

// Effective transform parameters for built-in curated themes vs custom sliders.
constexpr int kCustomThemeId = kThemeCount - 1;  // "Custom (pick any colors)"
static_assert(kCustomThemeId == 12, "theme 12 is Custom in saved palettes and on the wire");

// A 0..1 color channel as the game's 5-bit channel (0..31).
uint8_t To5Bit(float v) { return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v * 31.0f)), 0, 31)); }

// Every field of a palette into its valid range: what a saved palette or a teammate's packet may hold.
void ClampPaletteRanges(PaletteSpec& p) {
  p.theme_id = std::clamp(p.theme_id, 0, kThemeCount - 1);
  p.target_slot = std::clamp(p.target_slot, -1, 7);
  p.hue_deg = std::clamp(p.hue_deg, -180, 180);
  p.sat_pct = std::clamp(p.sat_pct, 0, 200);
  p.bri_pct = std::clamp(p.bri_pct, 30, 180);
  for (float& c : p.tint_rgb) c = std::clamp(c, 0.0f, 1.0f);
  p.tint_pct = std::clamp(p.tint_pct, 0, 100);
  p.override_mask &= 0xFFFEu;  // entry 0 is never a color
  p.lock_mask &= 0xFFFEu;
  for (auto& rgb : p.override_rgb) {
    for (uint8_t& c : rgb) c = std::min<uint8_t>(c, 31);
  }
}

// A palette's sprite sheet fx rides in the unused entry 0 (override_rgb[0][0], 0 = none), so it
// goes over the existing palette packet, is kept in saved palettes and survives single-color
// tweaks. Builds without skins ignore entry 0 (it is the transparent color). Only the Custom
// theme carries one, and only on the character the fx was made for.
int FxCharId(int fx) {
  const HairSplitUi* h = HairSplitForFx(fx);
  return h ? h->char_id : 0;
}

int SpecSheetFx(int char_id, const PaletteSpec& spec) {
  if (spec.theme_id != kCustomThemeId) return kSheetFxNone;
  const int fx = spec.override_rgb[0][0];
  if (fx == kSheetFxNone || FxCharId(fx) != char_id) return kSheetFxNone;
  // The retouch gives the hair entries of its own: only use it while all of them are picked.
  const uint16_t hair = HairSplitMask(*HairSplitForFx(fx));
  return ((spec.override_mask & hair) == hair) ? fx : kSheetFxNone;
}

bool SkinPresetActive(const PaletteSpec& spec, const SkinPreset& sk) {
  if (spec.theme_id != kCustomThemeId || spec.override_mask != 0xFFFEu || spec.lock_mask != 0u) {
    return false;
  }
  if (SpecSheetFx(sk.char_id, spec) != sk.sheet_fx) return false;
  for (int i = 1; i < 16; ++i) {
    for (int c = 0; c < 3; ++c) {
      if (spec.override_rgb[i][c] != sk.rgb[i][c]) return false;
    }
  }
  return true;
}

// The skin preset this palette is (all 15 picked colors equal), or nullptr.
const SkinPreset* MatchSkinPreset(int char_id, const PaletteSpec& spec) {
  if (spec.theme_id != kCustomThemeId) return nullptr;
  for (const auto& sk : kSkinPresets) {
    if (sk.char_id == char_id && SkinPresetActive(spec, sk)) return &sk;
  }
  return nullptr;
}

// Keeps the outfit slot the player chose; everything else becomes the skin's exact colors.
void ApplySkinPreset(PaletteSpec& spec, const SkinPreset& sk) {
  const int slot = spec.target_slot;
  spec = PaletteSpec{};
  spec.target_slot = slot;
  spec.theme_id = kCustomThemeId;
  spec.override_mask = 0xFFFEu;
  for (int i = 1; i < 16; ++i) {
    for (int c = 0; c < 3; ++c) spec.override_rgb[i][c] = std::min<uint8_t>(sk.rgb[i][c], 31);
  }
  spec.override_rgb[0][0] = static_cast<uint8_t>(sk.sheet_fx);
}

PaletteSpec ResolveThemeParams(const PaletteSpec& raw) {
  if (raw.theme_id <= 0 || raw.theme_id == kCustomThemeId) return raw;
  PaletteSpec p = raw;
  p.hue_deg = 0;
  p.sat_pct = 100;
  p.bri_pct = 100;
  p.tint_pct = 0;
  switch (raw.theme_id) {
    case 1:  // Dark Alucard (obsidian black cloak, crisp silver & crimson accent)
      p.sat_pct = 45; p.bri_pct = 62; p.tint_rgb[0] = 0.25f; p.tint_rgb[1] = 0.14f; p.tint_rgb[2] = 0.28f; p.tint_pct = 42;
      break;
    case 2:  // SotN Richter (royal cobalt blue coat & bright highlights)
      p.hue_deg = 15; p.sat_pct = 135; p.bri_pct = 108; p.tint_rgb[0] = 0.12f; p.tint_rgb[1] = 0.36f; p.tint_rgb[2] = 0.96f; p.tint_pct = 48;
      break;
    case 3:  // Classic Simon (warm NES bronze leather & crimson accents)
      p.hue_deg = -20; p.sat_pct = 130; p.bri_pct = 100; p.tint_rgb[0] = 0.85f; p.tint_rgb[1] = 0.42f; p.tint_rgb[2] = 0.16f; p.tint_pct = 48;
      break;
    case 4:  // Crimson Soma (deep blood-red coat)
      p.sat_pct = 145; p.bri_pct = 92; p.tint_rgb[0] = 0.92f; p.tint_rgb[1] = 0.14f; p.tint_rgb[2] = 0.18f; p.tint_pct = 55;
      break;
    case 5:  // Midnight Charlotte (deep royal indigo & violet)
      p.hue_deg = -45; p.sat_pct = 125; p.bri_pct = 86; p.tint_rgb[0] = 0.36f; p.tint_rgb[1] = 0.18f; p.tint_rgb[2] = 0.86f; p.tint_pct = 52;
      break;
    case 6:  // Gilded Shanoa (jet charcoal & antique gold)
      p.sat_pct = 115; p.bri_pct = 104; p.tint_rgb[0] = 0.94f; p.tint_rgb[1] = 0.72f; p.tint_rgb[2] = 0.20f; p.tint_pct = 46;
      break;
    case 7:  // Frost Yoko (glacial ice cyan & silver)
      p.sat_pct = 110; p.bri_pct = 112; p.tint_rgb[0] = 0.35f; p.tint_rgb[1] = 0.82f; p.tint_rgb[2] = 1.00f; p.tint_pct = 54;
      break;
    case 8:  // Shadow Julius (smoky dark slate & crimson)
      p.sat_pct = 55; p.bri_pct = 72; p.tint_rgb[0] = 0.48f; p.tint_rgb[1] = 0.18f; p.tint_rgb[2] = 0.22f; p.tint_pct = 44;
      break;
    case 9:  // Emerald Maria (rich forest emerald & gold)
      p.sat_pct = 135; p.bri_pct = 98; p.tint_rgb[0] = 0.14f; p.tint_rgb[1] = 0.78f; p.tint_rgb[2] = 0.36f; p.tint_pct = 54;
      break;
    case 10: // Neon Cyber (electric magenta/cyan pop)
      p.hue_deg = 125; p.sat_pct = 175; p.bri_pct = 112; p.tint_rgb[0] = 0.25f; p.tint_rgb[1] = 0.92f; p.tint_rgb[2] = 0.98f; p.tint_pct = 38;
      break;
    case 11: // Golden Holy (radiant ivory & holy gold)
      p.sat_pct = 95; p.bri_pct = 122; p.tint_rgb[0] = 1.00f; p.tint_rgb[1] = 0.88f; p.tint_rgb[2] = 0.46f; p.tint_pct = 50;
      break;
    default:
      break;
  }
  return p;
}

bool LooksLikeSkin5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b) {
  float h = 0.0f, s = 0.0f, v = 0.0f;
  RgbToHsv(in_r / 31.0f, in_g / 31.0f, in_b / 31.0f, &h, &s, &v);
  return h >= 8.0f && h <= 42.0f && s >= 0.16f && s <= 0.62f && v >= 0.40f;
}

void TransformPaletteColor5Bit(uint8_t in_r, uint8_t in_g, uint8_t in_b, const PaletteSpec& raw,
                               uint8_t* out_r, uint8_t* out_g, uint8_t* out_b) {
  if (raw.theme_id == 0) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }
  // Keep transparent / deep black sprite outlines crisp!
  if (in_r <= 2 && in_g <= 2 && in_b <= 2) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }

  float r = std::clamp(in_r / 31.0f, 0.0f, 1.0f);
  float g = std::clamp(in_g / 31.0f, 0.0f, 1.0f);
  float b = std::clamp(in_b / 31.0f, 0.0f, 1.0f);

  float h = 0.0f, s = 0.0f, v = 0.0f;
  RgbToHsv(r, g, b, &h, &s, &v);

  // Preserve warm natural skin tones when enabled (warm orange/peach hue 8..42, medium sat, bright)
  if (raw.preserve_skin && LooksLikeSkin5Bit(in_r, in_g, in_b)) {
    *out_r = in_r; *out_g = in_g; *out_b = in_b;
    return;
  }

  const PaletteSpec p = ResolveThemeParams(raw);
  h += static_cast<float>(p.hue_deg);
  s = std::clamp(s * (static_cast<float>(p.sat_pct) / 100.0f), 0.0f, 1.0f);
  v = std::clamp(v * (static_cast<float>(p.bri_pct) / 100.0f), 0.0f, 1.0f);
  HsvToRgb(h, s, v, &r, &g, &b);

  if (p.tint_pct > 0) {
    const float t = std::clamp(static_cast<float>(p.tint_pct) / 100.0f, 0.0f, 1.0f);
    // Luminance-preserving color blend so shading depth stays crisp!
    const float lum = std::clamp(0.299f * r + 0.587f * g + 0.114f * b, 0.08f, 1.0f);
    const float tr = std::clamp(p.tint_rgb[0] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    const float tg = std::clamp(p.tint_rgb[1] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    const float tb = std::clamp(p.tint_rgb[2] * (0.35f + 0.85f * lum), 0.0f, 1.0f);
    r = r * (1.0f - t) + tr * t;
    g = g * (1.0f - t) + tg * t;
    b = b * (1.0f - t) + tb * t;
  }

  *out_r = To5Bit(r);
  *out_g = To5Bit(g);
  *out_b = To5Bit(b);
}

// One palette entry: a locked entry keeps the original, a picked entry is exactly the picked
// color, everything else goes through the theme / sliders.
void TransformPaletteEntry(int entry, uint8_t in_r, uint8_t in_g, uint8_t in_b,
                           const PaletteSpec& spec, uint8_t* out_r, uint8_t* out_g,
                           uint8_t* out_b) {
  if (spec.theme_id != 0 && entry >= 1 && entry < 16) {
    if ((spec.lock_mask >> entry) & 1u) {
      *out_r = in_r; *out_g = in_g; *out_b = in_b;
      return;
    }
    if ((spec.override_mask >> entry) & 1u) {
      *out_r = std::min<uint8_t>(spec.override_rgb[entry][0], 31);
      *out_g = std::min<uint8_t>(spec.override_rgb[entry][1], 31);
      *out_b = std::min<uint8_t>(spec.override_rgb[entry][2], 31);
      return;
    }
  }
  TransformPaletteColor5Bit(in_r, in_g, in_b, spec, out_r, out_g, out_b);
}

// .COL entries are stored B,G,R,A (5-bit channels), checked against the outfit colors the game
// shows (Soma Color 5 is red: bytes 12,15,31). Everything in this file works in R,G,B, so convert
// when palettes come in from a file and when they go back into the game's buffer.
void SwapColRedBlue(uint8_t* entries, size_t count) {
  for (size_t i = 0; i < count; ++i) std::swap(entries[i * 4 + 0], entries[i * 4 + 2]);
}

void TransformPaletteSlot64(const uint8_t* src64, uint8_t* dst64, const PaletteSpec& spec) {
  // Entry 0 is transparent/key color in Konami .COL files; transform entries 1..15!
  std::memcpy(dst64, src64, 4);
  for (int i = 1; i < 16; ++i) {
    uint8_t rr = 0, gg = 0, bb = 0;
    TransformPaletteEntry(i, src64[i * 4 + 0], src64[i * 4 + 1], src64[i * 4 + 2], spec,
                          &rr, &gg, &bb);
    dst64[i * 4 + 0] = rr;
    dst64[i * 4 + 1] = gg;
    dst64[i * 4 + 2] = bb;
    dst64[i * 4 + 3] = src64[i * 4 + 3];
  }
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

// Characters whose first sheet doesn't show them standing, or not centred on their feet: their animation file
// and the animation in it. Sorin's standing picture has the sheath on one side, so centred by its box he
// stood off the middle of the aura preview; his file is made by tools/build_sorin_art.py (anim 0 = idle).
struct StandingSource {
  int char_id;
  const char* opd;
  int anim;
};
constexpr StandingSource kStandingSources[] = {
    {2, "P_ARU_00.OPD", 0}, {6, "p_rplay.opd", 0}, {9, "P_2P_0.OPD", 0}, {10, "p_simon.opd", 0}, {11, "p_fuma.opd", 1},
    {12, "p_sorin.opd", 0}};

// False when a file is missing or not what it should be: then the first sheet is searched, as for the others.
bool LoadStandingPreview(SpritePreview& sp, const std::filesystem::path& dir, const StandingSource& source) {
  std::error_code ec;
  const auto read = [&](std::string_view name) {
    std::vector<uint8_t> data;
    try {
      for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!EqualsNoCase(entry.path().filename().string(), name)) continue;
        std::ifstream in(entry.path(), std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        break;
      }
    } catch (const std::exception&) {
    }
    return data;
  };
  const std::vector<uint8_t> opd = read(source.opd);
  const sprite_preview::Standing standing = sprite_preview::ReadStanding(opd.data(), opd.size(), source.anim);
  std::map<int, std::vector<uint8_t>> sheets;
  const auto sheet = [&](int i) -> const uint8_t* {
    if (i < 0 || i >= static_cast<int>(standing.sheets.size())) return nullptr;
    const auto [it, first] = sheets.try_emplace(i);
    if (first) it->second = sprite_preview::SheetPixels(read(standing.sheets[static_cast<size_t>(i)]));
    return it->second.empty() ? nullptr : it->second.data();
  };
  sprite_preview::Figures figs = sprite_preview::BuildStanding(standing, sheet, &sp.idx);
  sp.frames = std::move(figs.frames);
  sp.frame_w = figs.frame_w;
  sp.frame_h = figs.frame_h;
  sp.ok = !sp.frames.empty();
  if (!sp.ok) REXLOG_WARN("[extras] no standing picture in {}: the preview takes a figure from the first sheet", source.opd);
  return sp.ok;
}

void LoadSpritePreview(SpritePreview& sp, const std::filesystem::path& dir, const char* sheet_name,
                       bool corner_figure) {
  sp = SpritePreview{};
  std::error_code ec;
  std::filesystem::path sheet;
  try {
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
      if (EqualsNoCase(entry.path().filename().string(), sheet_name)) {
        sheet = entry.path();
        break;
      }
    }
  } catch (const std::exception&) {
    return;
  }
  if (sheet.empty()) return;
  constexpr size_t kCsrHeader = 560;  // pixels start at 560 (at 544 every row wraps by 32 px)
  std::vector<uint8_t> raw(kCsrHeader + 8192);
  {
    std::ifstream in(sheet, std::ios::binary);
    if (!in || !in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
      return;
    }
  }
  constexpr int kDim = 128;
  sp.idx.assign(kDim * kDim, 0);
  for (int i = 0; i < kDim * kDim; ++i) {
    const uint8_t b = raw[kCsrHeader + i / 2];
    sp.idx[i] = (i & 1) ? static_cast<uint8_t>(b & 15u) : static_cast<uint8_t>(b >> 4);
  }
  // Sorin's sheets are packed by tools/build_sorin_art.py: his standing picture is the figure at the
  // top left. Everyone else's: the standing-sized figures (sprite_preview_core.h).
  sprite_preview::Figures figs = corner_figure ? sprite_preview::FindCornerFigure(sp.idx.data())
                                               : sprite_preview::FindFigures(sp.idx.data());
  sp.frames = std::move(figs.frames);
  sp.frame_w = figs.frame_w;
  sp.frame_h = figs.frame_h;
  sp.ok = !sp.frames.empty();
}

// Draws one sprite frame with a 5-bit palette, bottom-centred in a frame_w x frame_h box.
// Pixels of the palette entries in `highlight` (bit mask) flash green (to show where they are used).
void DrawSpriteFrame(ImDrawList* dl, ImVec2 origin, float scale, const SpritePreview& sp,
                     size_t frame, const uint8_t* pal64, uint16_t highlight) {
  if (!sp.ok || sp.frames.empty()) return;
  const auto& f = sp.frames[frame % sp.frames.size()];
  const float ox = origin.x + (sp.frame_w - (f[2] - f[0])) * 0.5f * scale;
  const float oy = origin.y + (sp.frame_h - (f[3] - f[1])) * scale;
  for (int y = f[1]; y < f[3]; ++y) {
    int x = f[0];
    while (x < f[2]) {
      const uint8_t v = sp.idx[y * 128 + x];
      int x2 = x + 1;
      while (x2 < f[2] && sp.idx[y * 128 + x2] == v) ++x2;
      if (v != 0) {
        const ImU32 c = ((highlight >> v) & 1u)
                            ? IM_COL32(40, 255, 90, 255)
                            : IM_COL32(pal64[v * 4 + 0] * 255 / 31, pal64[v * 4 + 1] * 255 / 31,
                                       pal64[v * 4 + 2] * 255 / 31, 255);
        dl->AddRectFilled(ImVec2(ox + (x - f[0]) * scale, oy + (y - f[1]) * scale),
                          ImVec2(ox + (x2 - f[0]) * scale, oy + (y + 1 - f[1]) * scale), c);
      }
      x = x2;
    }
  }
}

void EnsureOrigColLoadedLocked(ExtrasState& s, int char_id) {
  if (char_id < 1 || char_id > kCharCount || s.orig_col_loaded[char_id]) return;
  s.orig_col_loaded[char_id] = true;  // Try once

  std::filesystem::path p;
  std::error_code ec;
  const auto base_opd = s.game_data_root / "data" / "opd" / "player";
  const auto dlc_root = s.user_data_root / "0000000000000000" / "58410A7A" / "00000002";

  auto find_dlc_col = [&](const char* rel) -> std::filesystem::path {
    if (s.user_data_root.empty() || !std::filesystem::exists(dlc_root, ec)) return {};
    for (const auto& entry : std::filesystem::directory_iterator(dlc_root, ec)) {
      if (!entry.is_directory()) continue;
      auto cand = entry.path() / "data" / "opd" / "player" / rel;
      if (std::filesystem::exists(cand, ec)) return cand;
    }
    return {};
  };

  const CharInfo& info = kChars[char_id];
  const std::string rel = std::string(info.folder) + "/" + info.col;
  p = info.dlc ? find_dlc_col(rel.c_str()) : base_opd / info.folder / info.col;
  if (p.empty() || !std::filesystem::exists(p, ec)) return;
  {
    std::ifstream in(p, std::ios::binary);
    if (!in) return;
    in.seekg(32, std::ios::beg);
    in.read(reinterpret_cast<char*>(s.orig_col_pal0_7[char_id].data()), 512);
  }
  SwapColRedBlue(s.orig_col_pal0_7[char_id].data(), 128);  // keep RGB in memory
  // A standing-pose sprite sheet from the same folder, for the live preview
  for (const StandingSource& source : kStandingSources) {
    if (source.char_id == char_id && LoadStandingPreview(s.sprites[char_id], p.parent_path(), source)) return;
  }
  LoadSpritePreview(s.sprites[char_id], p.parent_path(), info.preview,
                    char_id == kCharCount);  // the last one is Sorin
}

// The character's standing sprite as a palette shows it: a skin or hair split also retouches the sheet.
const SpritePreview& PreviewSpriteLocked(int cid, const PaletteSpec& spec) {
  const int sfx = SpecSheetFx(cid, spec);
  if (sfx == kSheetFxNone || !E().sprites[cid].ok) return E().sprites[cid];
  if (E().sprites_fx_id[cid] != sfx) {
    SpritePreview fxp = E().sprites[cid];
    std::array<uint8_t, skin_fx::kDim * skin_fx::kDim> tmp{};
    std::copy(fxp.idx.begin(), fxp.idx.end(), tmp.begin());
    if (sfx == kSheetFxSomaGreenHair) {
      skin_fx::detail::SomaGreenHair(tmp);
    } else if (const skin_fx::HairSplit* hsp = skin_fx::FindHairSplit(sfx)) {
      skin_fx::detail::ApplyHairSplit(*hsp, tmp);
    }
    std::copy(tmp.begin(), tmp.end(), fxp.idx.begin());
    E().sprites_fx[cid] = std::move(fxp);
    E().sprites_fx_id[cid] = sfx;
  }
  return E().sprites_fx[cid];
}

// ---- TOML Persistence (mod_extras.toml & mod_loadouts.toml) --------------------

std::string EscapeTomlStr(std::string_view sv) {
  std::string out;
  out.reserve(sv.size() + 4);
  for (char c : sv) {
    if (c == '\\' || c == '"') {
      out.push_back('\\');
      out.push_back(c);
    } else if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) {  // keeps UTF-8 bytes
      out.push_back(c);
    }
  }
  return out;
}

void WritePaletteSpecToml(std::ostream& out, const PaletteSpec& p) {
  out << "theme_id = " << p.theme_id << "\n";
  out << "target_slot = " << p.target_slot << "\n";
  out << "hue_deg = " << p.hue_deg << "\n";
  out << "sat_pct = " << p.sat_pct << "\n";
  out << "bri_pct = " << p.bri_pct << "\n";
  out << "tint_r = " << static_cast<int>(std::lround(p.tint_rgb[0] * 255.0f)) << "\n";
  out << "tint_g = " << static_cast<int>(std::lround(p.tint_rgb[1] * 255.0f)) << "\n";
  out << "tint_b = " << static_cast<int>(std::lround(p.tint_rgb[2] * 255.0f)) << "\n";
  out << "tint_pct = " << p.tint_pct << "\n";
  out << "preserve_skin = " << (p.preserve_skin ? "true" : "false") << "\n";
  out << "override_mask = " << p.override_mask << "\n";
  out << "lock_mask = " << p.lock_mask << "\n";
  out << "override_colors = [";
  for (int i = 0; i < 16; ++i) {
    for (int k = 0; k < 3; ++k) {
      out << ((i == 0 && k == 0) ? "" : ", ") << static_cast<int>(p.override_rgb[i][k]);
    }
  }
  out << "]\n";
}

void ReadPaletteSpecToml(const toml::table& pt, PaletteSpec& p) {
  const auto read_int = [&](const char* key, int& out) {
    if (auto v = pt[key].value<int64_t>()) {
      out = static_cast<int>(std::clamp<int64_t>(*v, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
    }
  };
  read_int("theme_id", p.theme_id);
  read_int("target_slot", p.target_slot);
  read_int("hue_deg", p.hue_deg);
  read_int("sat_pct", p.sat_pct);
  read_int("bri_pct", p.bri_pct);
  const char* const tint_keys[3] = {"tint_r", "tint_g", "tint_b"};
  for (int c = 0; c < 3; ++c) {
    if (auto v = pt[tint_keys[c]].value<int64_t>()) p.tint_rgb[c] = static_cast<float>(*v) / 255.0f;
  }
  read_int("tint_pct", p.tint_pct);
  if (auto v = pt["preserve_skin"].value<bool>()) {
    p.preserve_skin = *v;
  }
  if (auto v = pt["override_mask"].value<int64_t>()) {
    p.override_mask = static_cast<uint16_t>(*v);
  }
  if (auto v = pt["lock_mask"].value<int64_t>()) {
    p.lock_mask = static_cast<uint16_t>(*v);
  }
  if (auto* arr = pt["override_colors"].as_array()) {
    for (size_t k = 0; k < arr->size() && k < 48; ++k) {
      if (auto v = (*arr)[k].value<int64_t>()) {
        p.override_rgb[k / 3][k % 3] = static_cast<uint8_t>(std::clamp<int64_t>(*v, 0, 31));
      }
    }
  }
  ClampPaletteRanges(p);
}

// Same colors on screen: everything but the outfit slot (a saved palette keeps your slot).
bool SamePaletteLook(const PaletteSpec& a, const PaletteSpec& b) {
  if (a.theme_id != b.theme_id) return false;
  if (a.theme_id == 0) return true;
  if (a.override_rgb[0][0] != b.override_rgb[0][0]) return false;  // sheet fx
  if (a.hue_deg != b.hue_deg || a.sat_pct != b.sat_pct || a.bri_pct != b.bri_pct ||
      a.tint_pct != b.tint_pct || a.preserve_skin != b.preserve_skin ||
      a.override_mask != b.override_mask || a.lock_mask != b.lock_mask) {
    return false;
  }
  for (int c = 0; c < 3; ++c) {
    if (std::lround(a.tint_rgb[c] * 255.0f) != std::lround(b.tint_rgb[c] * 255.0f)) return false;
  }
  for (int i = 1; i < 16; ++i) {
    if (!((a.override_mask >> i) & 1u)) continue;
    for (int c = 0; c < 3; ++c) {
      if (a.override_rgb[i][c] != b.override_rgb[i][c]) return false;
    }
  }
  return true;
}

void SaveSavedPalettesLocked(const ExtrasState& s) {
  if (s.saved_palettes_path.empty()) return;
  std::ostringstream out;
  out << "# Castlevania: Harmony of Despair - palettes saved in F6 > Color Palettes\n";
  for (const auto& sp : s.saved_palettes) {
    out << "\n[[palette]]\n";
    out << "char = " << sp.char_id << "\n";
    out << "name = \"" << EscapeTomlStr(sp.name) << "\"\n";
    WritePaletteSpecToml(out, sp.spec);
  }
  if (!harmony::safe_file::Write(s.saved_palettes_path, out.str())) {
    REXLOG_WARN("[extras] couldn't save {}", PathToUtf8Safe(s.saved_palettes_path));
  }
}

void LoadSavedPalettesLocked(ExtrasState& s) {
  s.saved_palettes.clear();
  std::error_code ec;
  if (s.saved_palettes_path.empty() || !std::filesystem::exists(s.saved_palettes_path, ec)) return;
  try {
    std::ifstream in(s.saved_palettes_path, std::ios::binary);
    auto tbl = toml::parse(in, PathToUtf8Safe(s.saved_palettes_path));
    if (auto* arr = tbl["palette"].as_array()) {
      for (const auto& node : *arr) {
        const auto* t = node.as_table();
        if (!t) continue;
        SavedPalette sp;
        sp.char_id = static_cast<int>((*t)["char"].value_or<int64_t>(0));
        sp.name = (*t)["name"].value_or<std::string>("");
        if (sp.char_id < 1 || sp.char_id > kCharCount || sp.name.empty()) continue;
        if (sp.name.size() > kSavedPaletteNameMax) sp.name.resize(kSavedPaletteNameMax);
        ReadPaletteSpecToml(*t, sp.spec);
        s.saved_palettes.push_back(std::move(sp));
      }
    }
  } catch (const std::exception& err) {
    REXLOG_WARN("[extras] failed to parse mod_saved_palettes.toml: {}", err.what());
    harmony::safe_file::KeepUnreadable(s.saved_palettes_path);
  }
}

// The plain settings of mod_extras.toml, in the order they are written. A new setting is one row here.
// A key never changes once released; its default is the field's or the module's own (a missing key is
// left alone). The wishlist, the Boss Rush bests and the palettes are written and read by hand below.
struct Setting {
  enum Kind { kBool, kInt, kVoice };
  const char* key;
  Kind kind;
  int64_t (*get)(const ExtrasState&);
  void (*set)(ExtrasState&, int64_t);  // clamps like the reader always did
};
constexpr Setting kSettings[] = {
    {"loot_feed_enabled", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.loot_feed_enabled; },
     [](ExtrasState& s, int64_t v) { s.loot_feed_enabled = v != 0; }},
    {"loot_feed_min_rarity", Setting::kInt, [](const ExtrasState& s) -> int64_t { return s.loot_feed_min_rarity; },
     [](ExtrasState& s, int64_t v) { s.loot_feed_min_rarity = static_cast<int>(std::clamp<int64_t>(v, 1, 6)); }},
    {"loot_feed_broadcast", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.loot_feed_broadcast; },
     [](ExtrasState& s, int64_t v) { s.loot_feed_broadcast = v != 0; }},
    {"loot_lobby_panel", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.loot_lobby_panel; },
     [](ExtrasState& s, int64_t v) { s.loot_lobby_panel = v != 0; }},
    {"shop_sell_panel", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.shop_panel; },
     [](ExtrasState& s, int64_t v) { s.shop_panel = v != 0; }},
    {"sell_keep", Setting::kInt, [](const ExtrasState& s) -> int64_t { return s.sell_keep; },
     [](ExtrasState& s, int64_t v) { s.sell_keep = static_cast<int>(std::clamp<int64_t>(v, kSellKeepMin, 9)); }},
    {"rush_timer_hud", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush_timer_hud; },
     [](ExtrasState& s, int64_t v) { s.rush_timer_hud = v != 0; }},
    {"skeleton_revive_hud", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.skeleton_revive_hud; },
     [](ExtrasState& s, int64_t v) { s.skeleton_revive_hud = v != 0; }},
    {"palettes_sync_enabled", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.palettes_sync_enabled; },
     [](ExtrasState& s, int64_t v) { s.palettes_sync_enabled = v != 0; }},
    {"rush_auto_warp", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush.auto_warp; },
     [](ExtrasState& s, int64_t v) { s.rush.auto_warp = v != 0; }},
    {"rush_auto_advance", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush.auto_advance; },
     [](ExtrasState& s, int64_t v) { s.rush.auto_advance = v != 0; }},
    {"rush_skip_lobby", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush.skip_lobby; },
     [](ExtrasState& s, int64_t v) { s.rush.skip_lobby = v != 0; }},
    {"boss_hp_bar", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::boss_hud::Enabled(); },
     [](ExtrasState& s, int64_t v) { harmony::boss_hud::SetEnabled(v != 0); }},
    {"boss_hp_numbers", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::boss_hud::ShowNumbers(); },
     [](ExtrasState& s, int64_t v) { harmony::boss_hud::SetShowNumbers(v != 0); }},
    {"mvp_card", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::damage_meter::CardEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::damage_meter::SetCardEnabled(v != 0); }},
    {"damage_share", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::damage_meter::ShareEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::damage_meter::SetShareEnabled(v != 0); }},
    {"map_pings", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::map_ping::Enabled(); },
     [](ExtrasState& s, int64_t v) { harmony::map_ping::SetEnabled(v != 0); }},
    {"teammate_arrows", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::teammates::Enabled(); },
     [](ExtrasState& s, int64_t v) { harmony::teammates::SetEnabled(v != 0); }},
    {"voice_language", Setting::kVoice, [](const ExtrasState&) -> int64_t { return static_cast<int64_t>(harmony::voice_language::Choice()); },
     [](ExtrasState&, int64_t v) { harmony::voice_language::SetChoice(static_cast<harmony::voice_language::Voice>(v)); }},
    {"map_ping_pad", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::map_ping::PadCombo(); },
     [](ExtrasState& s, int64_t v) { harmony::map_ping::SetPadCombo(v != 0); }},
    {"rush_warp_into_arena", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush.warp_into_arena; },
     [](ExtrasState& s, int64_t v) { s.rush.warp_into_arena = v != 0; }},
    {"rush_endless", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.rush.endless; },
     [](ExtrasState& s, int64_t v) { s.rush.endless = v != 0; }},
    {"rush_tier_mode", Setting::kInt, [](const ExtrasState& s) -> int64_t { return std::clamp(s.rush.tier_pick, 0, 3); },
     [](ExtrasState& s, int64_t v) { s.rush.tier_pick = static_cast<int>(std::clamp<int64_t>(v, 0, 3)); }},
    {"endless_card", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::endless::CardEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::endless::SetCardEnabled(v != 0); }},
    {"level_up_popup", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::level_up::Enabled(); },
     [](ExtrasState& s, int64_t v) { harmony::level_up::SetEnabled(v != 0); }},
    {"level_up_sound", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::level_up::SoundEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::level_up::SetSoundEnabled(v != 0); }},
    {"level_up_what", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::level_up::WhatEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::level_up::SetWhatEnabled(v != 0); }},
    {"achievement_popup", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::achievements::PopupEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::achievements::SetPopupEnabled(v != 0); }},
    {"achievement_sound", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::achievements::SoundEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::achievements::SetSoundEnabled(v != 0); }},
    {"six_star_chime", Setting::kBool, [](const ExtrasState& s) -> int64_t { return harmony::card_sound::SixStarEnabled(); },
     [](ExtrasState& s, int64_t v) { harmony::card_sound::SetSixStarEnabled(v != 0); }},
    {"sorin_crush_effect", Setting::kInt, [](const ExtrasState& s) -> int64_t { return harmony::sorin_crush::ScreenEffect(); },
     [](ExtrasState& s, int64_t v) { harmony::sorin_crush::SetScreenEffect(static_cast<int>(std::clamp<int64_t>(v, 0, 2))); }},
    {"level_up_volume", Setting::kInt, [](const ExtrasState& s) -> int64_t { return harmony::level_up::SoundVolume(); },
     [](ExtrasState& s, int64_t v) { harmony::level_up::SetSoundVolume(static_cast<int>(v)); }},
    {"wishlist_online", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.wishlist_online; },
     [](ExtrasState& s, int64_t v) { s.wishlist_online = v != 0; }},
    {"wishlist_locked_tiers", Setting::kBool, [](const ExtrasState& s) -> int64_t { return s.wishlist_locked_tiers; },
     [](ExtrasState& s, int64_t v) { s.wishlist_locked_tiers = v != 0; }},
};

// voice_language is saved as a word.
const char* VoiceWord(harmony::voice_language::Voice v) {
  return v == harmony::voice_language::Voice::kGame       ? "game"
         : v == harmony::voice_language::Voice::kJapanese ? "japanese"
                                                          : "english";
}
harmony::voice_language::Voice VoiceFromWord(const std::string& w) {
  return w == "japanese"  ? harmony::voice_language::Voice::kJapanese
         : w == "english" ? harmony::voice_language::Voice::kEnglish
                          : harmony::voice_language::Voice::kGame;
}

void SaveExtrasConfigLocked(const ExtrasState& s) {
  if (s.extras_toml_path.empty()) return;
  std::ostringstream out;

  out << "# Castlevania: Harmony of Despair - Expansion Extras Settings\n";
  for (const Setting& set : kSettings) {
    const int64_t v = set.get(s);
    out << set.key << " = ";
    if (set.kind == Setting::kBool) {
      out << (v != 0 ? "true" : "false");
    } else if (set.kind == Setting::kVoice) {
      out << "\"" << VoiceWord(static_cast<harmony::voice_language::Voice>(v)) << "\"";
    } else {
      out << v;
    }
    out << "\n";
  }
  // [item type, id] pairs (catalog numbering), so the list survives item id table changes.
  out << "wishlist = [";
  {
    bool first = true;
    for (const uint64_t k : s.wishlist) {
      out << (first ? "" : ", ") << "[" << (k >> 32) << ", " << (k & 0xFFFFFFFFull) << "]";
      first = false;
    }
  }
  out << "]\n";

  out << "\n[boss_rush_pbs]\n";
  for (int t = 0; t < 4; ++t) {
    out << "full_" << t << " = " << s.rush.pb_full_ms[t] << "\n";
    out << "base_" << t << " = " << s.rush.pb_base_ms[t] << "\n";
    out << "dlc_" << t << " = " << s.rush.pb_dlc_ms[t] << "\n";
    out << "endless_start_" << t << " = " << s.rush.endless_best[t] << "\n";
  }

  for (int cid = 1; cid <= kCharCount; ++cid) {
    const auto& p = s.palettes[cid];
    if (p.theme_id == 0 && p.target_slot == -1 && p.hue_deg == 0 && p.sat_pct == 100 &&
        p.bri_pct == 100 && p.tint_pct == 0 && p.override_mask == 0 && p.lock_mask == 0) {
      continue;
    }
    out << "\n[palette.c" << cid << "]\n";
    WritePaletteSpecToml(out, p);
  }
  if (!harmony::safe_file::Write(s.extras_toml_path, out.str())) {
    REXLOG_WARN("[extras] couldn't save {}", PathToUtf8Safe(s.extras_toml_path));
  }
}

void LoadExtrasConfigLocked(ExtrasState& s) {
  std::error_code ec;
  if (s.extras_toml_path.empty() || !std::filesystem::exists(s.extras_toml_path, ec)) return;
  try {
    std::ifstream in(s.extras_toml_path, std::ios::binary);
    if (!in) return;
    auto tbl = toml::parse(in, PathToUtf8Safe(s.extras_toml_path));
    for (const Setting& set : kSettings) {
      if (set.kind == Setting::kBool) {
        if (auto v = tbl[set.key].value<bool>()) set.set(s, *v ? 1 : 0);
      } else if (set.kind == Setting::kVoice) {
        if (auto v = tbl[set.key].value<std::string>()) set.set(s, static_cast<int64_t>(VoiceFromWord(*v)));
      } else if (auto v = tbl[set.key].value<int64_t>()) {
        set.set(s, *v);
      }
    }
    if (!tbl["rush_tier_mode"].value<int64_t>() && s.rush.endless) {
      // Saved before the pick was kept: an Endless player had every run start on Normal (v3.1.0),
      // so their first run after the update still does instead of the Hard+ default.
      s.rush.tier_pick = 0;
    }
    s.rush.tier_mode = s.rush.tier_pick;
    if (auto* wl = tbl["wishlist"].as_array()) {
      s.wishlist.clear();
      for (const auto& node : *wl) {
        const auto* pair = node.as_array();
        if (!pair || pair->size() != 2) continue;
        const auto t = (*pair)[0].value<int64_t>();
        const auto i = (*pair)[1].value<int64_t>();
        if (!t || !i || *t < 2 || *t > 15 || *i < 0 || *i > 0xFFFF) continue;
        if (harmony::retired_skills::Retired(static_cast<uint32_t>(*t), static_cast<uint32_t>(*i))) continue;
        s.wishlist.insert(ItemKey(static_cast<int>(*t), static_cast<int>(*i)));
      }
    }

    if (auto* pbs = tbl["boss_rush_pbs"].as_table()) {
      for (int t = 0; t < 4; ++t) {
        if (auto v = (*pbs)["full_" + std::to_string(t)].value<int64_t>()) {
          s.rush.pb_full_ms[t] = static_cast<uint32_t>(std::max<int64_t>(0, *v));
        }
        if (auto v = (*pbs)["base_" + std::to_string(t)].value<int64_t>()) {
          s.rush.pb_base_ms[t] = static_cast<uint32_t>(std::max<int64_t>(0, *v));
        }
        if (auto v = (*pbs)["dlc_" + std::to_string(t)].value<int64_t>()) {
          s.rush.pb_dlc_ms[t] = static_cast<uint32_t>(std::max<int64_t>(0, *v));
        }
        if (auto v = (*pbs)["endless_start_" + std::to_string(t)].value<int64_t>()) {
          s.rush.endless_best[t] = std::max(s.rush.endless_best[t], static_cast<int>(std::clamp<int64_t>(*v, 0, 99999)));
        }
        // v3.1.0 kept the best per final loot tier, and every run then started on Normal.
        if (auto v = (*pbs)["endless_" + std::to_string(t)].value<int64_t>()) {
          s.rush.endless_best[0] = std::max(s.rush.endless_best[0], static_cast<int>(std::clamp<int64_t>(*v, 0, 99999)));
        }
      }
    }

    if (auto* pal_root = tbl["palette"].as_table()) {
      for (int cid = 1; cid <= kCharCount; ++cid) {
        if (auto* pt = (*pal_root)["c" + std::to_string(cid)].as_table()) {
          ReadPaletteSpecToml(*pt, s.palettes[cid]);
        }
      }
    }
  } catch (const std::exception& err) {
    REXLOG_WARN("[extras] failed to parse mod_extras.toml: {}", err.what());
    harmony::safe_file::KeepUnreadable(s.extras_toml_path);
  }
}

void SaveLoadoutsLocked(const ExtrasState& s) {
  if (s.loadouts_toml_path.empty()) return;
  std::ostringstream out;
  out << "# Castlevania: Harmony of Despair - Per-Character Loadout Presets (v3.0.0)\n";
  for (int cid = 1; cid <= kCharCount; ++cid) {
    for (const auto& preset : s.loadouts[cid]) {
      out << "\n[[preset]]\n";
      out << "char_id = " << cid << "\n";
      out << "name = \"" << EscapeTomlStr(preset.name) << "\"\n";
      out << "slot14_qty = " << static_cast<int>(preset.slot14_qty) << "\n";
      out << "slots = [";
      for (int i = 0; i < 15; ++i) {
        if (i > 0) out << ", ";
        out << preset.slots[i];
      }
      out << "]\n";
    }
  }
  if (!harmony::safe_file::Write(s.loadouts_toml_path, out.str())) {
    REXLOG_WARN("[extras] couldn't save {}", PathToUtf8Safe(s.loadouts_toml_path));
  }
}

void LoadLoadoutsLocked(ExtrasState& s) {
  for (auto& v : s.loadouts) v.clear();
  std::error_code ec;
  if (s.loadouts_toml_path.empty() || !std::filesystem::exists(s.loadouts_toml_path, ec)) return;
  try {
    std::ifstream in(s.loadouts_toml_path, std::ios::binary);
    if (!in) return;
    auto tbl = toml::parse(in, PathToUtf8Safe(s.loadouts_toml_path));
    if (auto* arr = tbl["preset"].as_array()) {
      for (const auto& elem : *arr) {
        auto* pt = elem.as_table();
        if (!pt) continue;
        auto cid_v = (*pt)["char_id"].value<int64_t>();
        auto name_v = (*pt)["name"].value<std::string>();
        auto* slots_a = (*pt)["slots"].as_array();
        if (!cid_v || !name_v || !slots_a || slots_a->size() != 15) continue;
        const int cid = static_cast<int>(*cid_v);
        if (cid < 1 || cid > kCharCount) continue;
        LoadoutPreset lp;
        lp.name = *name_v;
        if (auto qv = (*pt)["slot14_qty"].value<int64_t>()) {
          lp.slot14_qty = static_cast<uint8_t>(std::clamp<int64_t>(*qv, 0, 9));
        }
        for (size_t i = 0; i < 15; ++i) {
          lp.slots[i] = static_cast<uint32_t>(
              std::max<int64_t>(0, (*slots_a)[i].value_or<int64_t>(0)));
        }
        // Presets of v3.2.6 to v3.2.8 may hold skills that are gone.
        harmony::retired_skills::ReplaceWorn([&](uint32_t slot) { return lp.slots[slot]; },
                                             [&](uint32_t slot, uint32_t gid) { lp.slots[slot] = gid; });
        if (cid == static_cast<int>(harmony::sorin::kCharId)) {
          harmony::sorin::EmptyYHand([&](uint32_t slot) { return lp.slots[slot]; },
                                     [&](uint32_t slot, uint32_t gid) { lp.slots[slot] = gid; });
        }
        s.loadouts[cid].push_back(std::move(lp));
      }
    }
  } catch (const std::exception& err) {
    REXLOG_WARN("[extras] failed to parse mod_loadouts.toml: {}", err.what());
    harmony::safe_file::KeepUnreadable(s.loadouts_toml_path);
  }
}

// ---- P2P Broadcast Helpers -----------------------------------------------------

void BroadcastLocalPalette() {
  PaletteSyncPacket pkt{};
  bool should_send = false;
  {
    std::lock_guard lock(E().mutex);
    if (!E().palettes_sync_enabled) return;
    int cid = ReadActiveCharId();
    if (cid < 1 || cid > kCharCount) cid = E().palette_ui_char;
    if (cid < 1 || cid > kCharCount) return;
    const auto& spec = E().palettes[cid];
    const int slot = ResolvePaletteSlotLocked(spec, cid);
    Stamp(pkt, kPktPaletteSync);
    pkt.char_id = static_cast<uint8_t>(cid);
    pkt.color_slot = static_cast<uint8_t>(std::clamp(slot, 0, 7));
    pkt.theme_id = static_cast<uint8_t>(spec.theme_id);
    pkt.preserve_skin = spec.preserve_skin ? 1u : 0u;
    PaletteSpec clamped = spec;
    ClampPaletteRanges(clamped);  // only the slider fields are sent from it: theme and masks go as they are
    pkt.hue_deg = static_cast<int16_t>(clamped.hue_deg);
    pkt.sat_pct = static_cast<uint16_t>(clamped.sat_pct);
    pkt.bri_pct = static_cast<uint16_t>(clamped.bri_pct);
    pkt.tint_r = static_cast<uint8_t>(std::lround(clamped.tint_rgb[0] * 255.0f));
    pkt.tint_g = static_cast<uint8_t>(std::lround(clamped.tint_rgb[1] * 255.0f));
    pkt.tint_b = static_cast<uint8_t>(std::lround(clamped.tint_rgb[2] * 255.0f));
    pkt.tint_pct = static_cast<uint8_t>(clamped.tint_pct);
    pkt.override_mask = spec.override_mask;
    pkt.lock_mask = spec.lock_mask;
    std::memcpy(pkt.override_rgb, spec.override_rgb, sizeof(pkt.override_rgb));
    const std::string tag = harmony::netplay::Gamertag();
    CopyName(pkt.player_name, tag);
    should_send = true;
  }
  if (should_send) {
    BroadcastNetBytes(&pkt, sizeof(pkt));
  }
}

void BroadcastBossRushStateLocked(const ExtrasState& s) {
  if (!harmony::netplay::online::Connected() || !harmony::netplay::sessions::IsHosting()) return;
  BossRushStatePacket pkt{};
  Stamp(pkt, kPktBossRushState);
  pkt.active = s.rush.active ? 1u : 0u;
  pkt.current_ch = static_cast<uint8_t>(s.rush.current_ch);
  pkt.start_ch = static_cast<uint8_t>(s.rush.start_ch);
  pkt.end_ch = static_cast<uint8_t>(s.rush.end_ch);
  pkt.tier_mode = static_cast<uint8_t>(s.rush.tier_mode);
  pkt.finished = s.rush.finished ? 1u : 0u;
  pkt.deaths = static_cast<uint16_t>(std::min(s.rush.deaths, 65535));
  pkt.endless_wave = s.rush.endless ? static_cast<uint16_t>(std::clamp(s.rush.wave, 0, 65535)) : 0u;
  pkt.endless_start_tier = static_cast<uint8_t>(std::clamp(s.rush.endless_start_tier, 0, 3));
  const auto now = Clock::now();
  if (s.rush.active && !s.rush.finished) {
    pkt.total_elapsed_ms = MsSince(s.rush.run_start, now);
    pkt.split_elapsed_ms = MsSince(s.rush.split_start, now);
  } else {
    pkt.total_elapsed_ms = s.rush.frozen_total_ms;
    pkt.split_elapsed_ms = s.rush.frozen_split_ms;
  }
  for (int i = 0; i < 11; ++i) {
    pkt.completed_splits_ms[i] = s.rush.splits_ms[i];
  }
  BroadcastNetBytes(&pkt, sizeof(pkt));
}

// Ch2 Puppet Master: the boss door (shutter at 2528,1080) opens from the lever in the room above
// the arena. Lever object: class harmony::world::kLeverVtable, box top-left (2400, 968) at +256;
// the byte at +234 turns non-zero once it has been pulled (bot test bed, 2026-12-18).
constexpr float kCh2LeverBoxX = 2400.0f, kCh2LeverBoxY = 968.0f;
constexpr float kCh2LeverStandX = 2432.0f, kCh2LeverStandY = 968.0f;

// 1 = pulled, 0 = still up, -1 = not known (not in Ch2, or the object wasn't seen yet).
int Ch2LeverState() {
  const uint32_t obj =
      harmony::world::FindObject(harmony::world::kLeverVtable, 256u, kCh2LeverBoxX, kCh2LeverBoxY);
  if (obj == 0) return -1;
  auto* mem = REX_KERNEL_MEMORY();
  const auto* p = mem ? mem->TranslateVirtual<const uint8_t*>(obj + 234u) : nullptr;
  if (!p) return -1;
  return *p != 0 ? 1 : 0;
}

// Pulls the Ch2 lever from code. Its update (sub_823A7E18) idles in state 2 (+228) and starts a
// pull when the requested position (+252) differs from the current one (+234): pull animation,
// then +234 flips and sub_823A82D0 opens the linked shutter. Every client does this on its own.
bool Ch2LeverPull() {
  const uint32_t obj =
      harmony::world::FindObject(harmony::world::kLeverVtable, 256u, kCh2LeverBoxX, kCh2LeverBoxY);
  auto* mem = REX_KERNEL_MEMORY();
  if (obj == 0 || !mem) return false;
  const auto* st = mem->TranslateVirtual<const uint8_t*>(obj + 228u);
  auto* cur = mem->TranslateVirtual<uint8_t*>(obj + 234u);
  auto* want = mem->TranslateVirtual<uint8_t*>(obj + 252u);
  if (!st || !cur || !want) return false;
  if (*cur != 0) return true;  // already pulled
  if (rex::memory::load_and_swap<uint32_t>(st) != 2u) return false;
  *want = 1u;
  REXLOG_INFO("[extras] Ch2: pulled Puppet Master's door lever");
  return true;
}

void TriggerBossWarpInternal(int chapter, bool use_alt, bool broadcast_party) {
  if (chapter < 1 || chapter > 11) return;
  const auto& tgt = kBossWarps[chapter];
  const float wx = use_alt ? tgt.alt_x : tgt.x;
  const float wy = use_alt ? tgt.alt_y : tgt.y;
  if (chapter == 2 && Ch2LeverState() == 0) {
    // Open the door first; the warp follows once the lever is down (see the lever watch).
    Ch2LeverPull();
    {
      std::lock_guard lock(E().mutex);
      E().lever_watch = true;
      E().lever_watch_alt = use_alt;
      E().lever_watch_bcast = broadcast_party;
      E().lever_pulled_at = {};
      E().lever_watch_started = Clock::now();
    }
    harmony::notice::Post("Opening Puppet Master's door...", 2.5);
    return;
  }

  BossWarpPacket pkt{};
  bool send_pkt = false;
  {
    std::lock_guard lock(E().mutex);
    E().pending_warp = true;
    E().pending_warp_x = wx;
    E().pending_warp_y = wy + E().test_warp_sink;  // test only: 0 outside bot tests
    E().pending_warp_label = std::string(tgt.boss_name);
    if (broadcast_party && harmony::netplay::online::Connected() &&
        harmony::netplay::sessions::IsHosting()) {
      E().warp_seq_id++;
      Stamp(pkt, kPktBossWarp);
      pkt.chapter = static_cast<uint8_t>(chapter);
      pkt.seq_id = E().warp_seq_id;
      pkt.x = wx;
      pkt.y = wy;
      const std::string tag = harmony::netplay::Gamertag();
      CopyName(pkt.host_name, tag);
      send_pkt = true;
    }
  }
  if (send_pkt) {
    BroadcastNetBytes(&pkt, sizeof(pkt));
  }
}

// A 6-star item just dropped for this player or a teammate (not bought, given or loaded).
static void ChimeForDrop(uint32_t global_item_id, const char* whose) {
  REXLOG_INFO("[mod] 6-star drop ({}): item {}, chime {}", whose, global_item_id,
              harmony::card_sound::SixStarEnabled() ? "on" : "off");
  harmony::card_sound::PlaySixStar();
}

// The sender hosts the room we are a guest in. 0 = the host's online address isn't known (it was only
// found over the LAN): any sender counts then, rather than ignoring our own host.
static bool FromOurHost(uint32_t from_vip) {
  if (harmony::netplay::sessions::IsHosting()) return false;
  const uint32_t host = harmony::netplay::sessions::JoinedHostOnlineIp();
  if (host == 0u || from_vip == host) return true;
  static std::atomic<int> ignored{0};
  if (ignored.fetch_add(1) < 5) {
    REXLOG_INFO("[extras] host packet from {:08X} ignored: not this session's host ({:08X})", from_vip, host);
  }
  return false;
}

void OnNetPacket(uint32_t from_vip, uint16_t /*from_port*/, const uint8_t* data, size_t len) {
  if (!data || len < 6) return;
  uint32_t magic = 0;
  std::memcpy(&magic, data, 4);
  if (magic != kExtrasMagic || data[4] != kExtrasWireVer) return;
  const uint8_t type = data[5];
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] extras packet type {} ({} bytes) from {:08X}", type, len, from_vip);
  }
  if (type == kPktDamageStats) {
    harmony::damage_meter::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == kPktMapPing) {
    harmony::map_ping::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == kPktTeammatePos) {
    harmony::teammates::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == harmony::sorin_moves::kPktSorin) {
    harmony::sorin_moves::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == kPktCardPickup) {
    harmony::cards::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == harmony::card_aura::kPktAura) {
    harmony::card_aura::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == harmony::voice_language::kPktVoice) {
    harmony::voice_language::OnNetPacket(from_vip, data, len);
    return;
  }
  if (type == kPktRunStats) {
    harmony::run_stats::OnNetPacket(from_vip, data, len);
    return;
  }

  // Loot, chest presses, revives, the boss warp and the Boss Rush state carry no session id. A search
  // connects this client to the public rooms it finds, so without a session of our own they are
  // another party's. (Palettes may come early: they only wait for their player to show up.)
  if (type != kPktPaletteSync && harmony::netplay::sessions::CurrentSessionId() == 0u) return;

  if (type == harmony::menu_modes::kPktMenuMode) {
    if (FromOurHost(from_vip)) harmony::menu_modes::OnNetPacket(data, len);
    return;
  }

  if (type == kPktLootPull && len >= sizeof(LootPullPacket)) {
    LootPullPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
    if (harmony::testbot::Active()) {
      REXLOG_INFO("[test] loot feed received: {} got item {} (count {}, ch {})", pkt.player_name,
                  pkt.global_item_id, pkt.new_count, pkt.chapter);
    }
    std::lock_guard lock(E().mutex);
    const auto [w_type, w_id] = FromGlobalItemId(pkt.global_item_id);
    // The packet's rating stops at 5; 6 comes from this machine's own list.
    const int rarity =
        harmony::special_items::Stars(w_type, w_id, std::clamp(static_cast<int>(pkt.rarity), 1, 5));
    const std::string item_name = LookupItemNameByGidLocked(E(), pkt.global_item_id, nullptr);
    RecordLootLocked(E(), PeerName(pkt.player_name), item_name,
                     rarity, pkt.new_count, pkt.chapter, (pkt.flags & 0x01u) != 0, true,
                     harmony::special_items::IsSpecialGid(pkt.global_item_id));
    const bool wished = E().wishlist.count(ItemKey(w_type, w_id)) != 0;
    if (wished && harmony::testbot::Active()) {
      REXLOG_INFO("[test] wishlist drop: {} got {} (remote)", pkt.player_name, item_name);
    }
    if (rarity >= 6) ChimeForDrop(pkt.global_item_id, "teammate");
    if (!E().loot_feed_enabled) return;
    if (rarity < E().loot_feed_min_rarity && !wished) return;
    LootToast toast;
    toast.wished = wished;
    toast.player = PeerName(pkt.player_name);
    toast.item_name = item_name;
    toast.rarity = rarity;
    toast.new_count = pkt.new_count;
    toast.full = FullStack(w_type, w_id);
    toast.is_absorb = (pkt.flags & 0x01u) != 0;
    toast.is_remote = true;
    toast.special = harmony::special_items::IsSpecialGid(pkt.global_item_id);
    toast.created = Clock::now();
    E().loot_toasts.push_back(std::move(toast));
    while (E().loot_toasts.size() > kMaxLootToasts) E().loot_toasts.pop_front();
  } else if (type == kPktPaletteSync && len >= sizeof(PaletteSyncPacket)) {
    PaletteSyncPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
    if (pkt.char_id < 1 || pkt.char_id > kCharCount || pkt.color_slot >= 8) return;
    std::lock_guard lock(E().mutex);
    RemotePeerPalette rp;
    rp.vip = from_vip;
    rp.player_name = PeerName(pkt.player_name);
    rp.char_id = pkt.char_id;
    rp.color_slot = pkt.color_slot;
    rp.spec.theme_id = pkt.theme_id;
    rp.spec.target_slot = pkt.color_slot;
    rp.spec.preserve_skin = (pkt.preserve_skin != 0);
    rp.spec.hue_deg = pkt.hue_deg;
    rp.spec.sat_pct = pkt.sat_pct;
    rp.spec.bri_pct = pkt.bri_pct;
    rp.spec.tint_rgb[0] = pkt.tint_r / 255.0f;
    rp.spec.tint_rgb[1] = pkt.tint_g / 255.0f;
    rp.spec.tint_rgb[2] = pkt.tint_b / 255.0f;
    rp.spec.tint_pct = pkt.tint_pct;
    rp.spec.override_mask = pkt.override_mask;
    rp.spec.lock_mask = pkt.lock_mask;
    std::memcpy(rp.spec.override_rgb, pkt.override_rgb, sizeof(rp.spec.override_rgb));
    ClampPaletteRanges(rp.spec);
    rp.last_seen = Clock::now();
    const auto prev = E().remote_palettes.find(from_vip);
    if (prev == E().remote_palettes.end() || prev->second.char_id != rp.char_id ||
        prev->second.color_slot != rp.color_slot || prev->second.spec.theme_id != rp.spec.theme_id) {
      REXLOG_INFO("[extras] palette: {} plays {} in Color {} with palette {}", rp.player_name,
                  kCharNames[rp.char_id], rp.color_slot + 1,
                  kThemeNames[std::clamp(rp.spec.theme_id, 0, kThemeCount - 1)]);
    }
    E().remote_palettes[from_vip] = std::move(rp);
  } else if (type == kPktBossWarp && len >= sizeof(BossWarpPacket)) {
    BossWarpPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    pkt.host_name[sizeof(pkt.host_name) - 1] = '\0';
    if (pkt.chapter < 1 || pkt.chapter > 11 || !std::isfinite(pkt.x) || !std::isfinite(pkt.y)) {
      return;
    }
    if (!FromOurHost(from_vip)) return;
    if (pkt.chapter == 2) Ch2LeverPull();  // the host opened its door: open ours too
    bool accepted = false;
    {
      std::lock_guard lock(E().mutex);
      if (pkt.seq_id != 0 &&
          (pkt.seq_id != E().last_recv_warp_seq || from_vip != E().last_recv_warp_vip)) {
        E().last_recv_warp_seq = pkt.seq_id;
        E().last_recv_warp_vip = from_vip;
        E().pending_warp = true;
        E().pending_warp_x = pkt.x;
        E().pending_warp_y = pkt.y;
        E().pending_warp_label = std::string(kBossWarps[pkt.chapter].boss_name);
        accepted = true;
      }
    }
    if (accepted) {
      harmony::notice::Post(std::string("Host warped party to ") +
                                kBossWarps[pkt.chapter].boss_name + "!",
                            3.5);
    }
  } else if (type == kPktBossRushState && len >= sizeof(BossRushStatePacket)) {
    // Only our own host's run: another room's would change our wave and enemy scaling.
    if (!FromOurHost(from_vip)) return;
    BossRushStatePacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    std::lock_guard lock(E().mutex);
    // Endless: a guest keeps its own scoreboard, started and ended by the host's packets.
    const bool was_endless_run = E().rush.is_remote_mirror && E().rush.active && E().rush.endless;
    const bool now_endless_run = pkt.active != 0 && pkt.endless_wave > 0;
    if (now_endless_run && !was_endless_run) harmony::endless::OnRunStarted();
    if (was_endless_run && !now_endless_run) {
      harmony::endless::RunSummary sum;
      sum.wave = std::max<int>(1, pkt.endless_wave ? pkt.endless_wave : E().rush.wave);
      sum.waves_cleared = sum.wave - 1;
      sum.loop = harmony::endless::core::LoopOf(sum.wave, std::clamp<int>(pkt.start_ch, 1, 11),
                                                std::clamp<int>(pkt.end_ch, 1, 11));
      // The host puts tier_mode back to the start tier when the run ends: the last loot tier is ours.
      sum.tier_mode = std::clamp<int>(E().rush.tier_mode, 0, 3);
      sum.start_tier = std::clamp<int>(pkt.endless_start_tier, 0, 3);
      sum.total_ms = pkt.total_elapsed_ms;
      sum.last_chapter = std::clamp<int>(pkt.current_ch, 1, 11);
      sum.reason = pkt.finished ? "ended on the host" : "stopped by the host";
      harmony::endless::OnRunEnded(sum);
      E().rush.endless_over_at = Clock::now();
    }
    E().rush.endless = pkt.endless_wave > 0;
    E().rush.wave = pkt.endless_wave;
    E().rush.endless_start_tier = std::clamp<int>(pkt.endless_start_tier, 0, 3);
    E().rush.is_remote_mirror = true;
    if (pkt.active != 0 && (!E().rush.active || pkt.total_elapsed_ms < E().rush.frozen_total_ms)) {
      E().rush.exclusives_rolled = 0;  // a new run
    }
    if (pkt.finished != 0 && !E().rush.finished) E().rush.ended_at = Clock::now();
    E().rush.active = (pkt.active != 0);
    E().rush.finished = (pkt.finished != 0);
    E().rush.current_ch = std::clamp<int>(pkt.current_ch, 1, 11);
    E().rush.start_ch = std::clamp<int>(pkt.start_ch, 1, 11);
    E().rush.end_ch = std::clamp<int>(pkt.end_ch, 1, 11);
    E().rush.tier_mode = std::clamp<int>(pkt.tier_mode, 0, 3);
    E().rush.deaths = pkt.deaths;
    E().rush.frozen_total_ms = pkt.total_elapsed_ms;
    E().rush.frozen_split_ms = pkt.split_elapsed_ms;
    for (int i = 0; i < 11; ++i) E().rush.splits_ms[i] = pkt.completed_splits_ms[i];
  } else if (type == kPktSkeletonReviveToast && len >= sizeof(SkeletonReviveToastPacket)) {
    SkeletonReviveToastPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
    std::string nm = PeerName(pkt.player_name);
    std::string detail = (pkt.reason == 1)
                             ? (" (" + std::to_string(pkt.value) + " Skeleton kills)")
                             : (" (" + std::to_string(pkt.value) + "s timer)");
    if (pkt.reason == 3) {
      harmony::notice::Post(nm + " was revived: the boss is down.", 4.0);
    } else {
      harmony::notice::Post(nm + " broke the Skeleton curse & self-revived!" + detail, 4.5);
    }
  } else if (type == kPktChestPress && len >= sizeof(ChestPressPacket)) {
    ChestPressPacket pkt{};
    std::memcpy(&pkt, data, sizeof(pkt));
    pkt.player_name[sizeof(pkt.player_name) - 1] = '\0';
    harmony::mod_tiers::OnRemoteChestPress(pkt.chest_type, pkt.x, pkt.y,
                                           pkt.player_name[0] ? std::string(pkt.player_name)
                                                              : std::string("Teammate"));
  }
}

// ---- Non-Interactive Floating HUD Overlays -------------------------------------

class ExtrasHudDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit ExtrasHudDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const auto now = Clock::now();
    HudSnapshot snap = TakeSnapshot(now);
    DrawLootFeed(io, snap, now);
    DrawLobbyLoot(io, snap);
    DrawSellPanel(io, snap);
    DrawSkeletonRevive(io, snap);
    DrawRushTimer(snap, now);
    DrawModuleOverlays(io);
  }

 private:
  static constexpr ImGuiWindowFlags kHudFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;

  // What the HUD shows this frame, copied under the lock.
  struct HudSnapshot {
    std::vector<LootToast> toasts;
    std::string feed_player;
    bool show_lobby_loot = false;
    std::vector<LootHistoryEntry> lobby_rows;
    int lobby_total = 0;
    int lobby_min_rarity = 1;
    bool in_skl = false;
    int skl_kills = 0;
    float skl_sec = 0.0f;
    BossRushState rush_snap;
    bool show_rush_timer = true;
    bool show_skl_revive = true;
    bool show_shop = false;
    std::vector<SellLine> shop_plan;
    bool shop_plan_valid = false, shop_capped = false, shop_armed = false;
    int shop_keep = kSellKeepMin;
    std::string shop_status;
    std::vector<std::string> shop_names;
  };

  static HudSnapshot TakeSnapshot(Clock::time_point now) {
    HudSnapshot snap;
    {
      std::lock_guard lock(E().mutex);
      snap.show_shop = E().shop_panel && SellMenuOpenLocked();
      if (snap.show_shop) {
        snap.shop_plan = E().sell_plan;
        snap.shop_plan_valid = E().sell_plan_valid;
        snap.shop_capped = E().sell_plan_capped;
        if (E().sell_armed && now - E().sell_armed_at > std::chrono::seconds(5)) E().sell_armed = false;
        snap.shop_armed = E().sell_armed;
        snap.shop_keep = E().sell_keep;
        if (now - E().sell_status_at < std::chrono::seconds(6)) snap.shop_status = E().sell_status;
        for (size_t i = 0; i < snap.shop_plan.size() && i < 8; ++i) {
          snap.shop_names.push_back(LookupItemNameByGidLocked(E(), snap.shop_plan[i].gid));
        }
      }
      // Prune expired loot snap.toasts (> 8.5s)
      while (!E().loot_toasts.empty() &&
             std::chrono::duration<double>(now - E().loot_toasts.front().created).count() > 8.5) {
        E().loot_toasts.pop_front();
      }
      snap.feed_player = E().loot_feed_player;
      if (E().loot_feed_enabled) {
        for (const auto& t : E().loot_toasts) {
          if (snap.feed_player.empty() || t.player == snap.feed_player) snap.toasts.push_back(t);
        }
        if (snap.toasts.size() > 8) snap.toasts.erase(snap.toasts.begin(), snap.toasts.end() - 8);
      }
      snap.show_lobby_loot = E().loot_lobby_panel && !E().loot_history.empty() &&
                        harmony::stage_flow::IsInLobby();
      if (snap.show_lobby_loot) {
        const int min_r = E().loot_feed_min_rarity;
        for (auto it = E().loot_history.rbegin(); it != E().loot_history.rend(); ++it) {
          if (!snap.feed_player.empty() && it->player != snap.feed_player) continue;
          ++snap.lobby_total;
          if (it->rarity < min_r) continue;
          if (snap.lobby_rows.size() < 14) snap.lobby_rows.push_back(*it);
        }
        snap.lobby_min_rarity = min_r;
      }
      snap.in_skl = E().in_skeleton;
      snap.skl_kills = E().skeleton_kills;
      snap.skl_sec = E().skeleton_elapsed_sec;
      snap.rush_snap = E().rush;
      snap.show_rush_timer = E().rush_timer_hud;
      snap.show_skl_revive = E().skeleton_revive_hud;
    }
    return snap;
  }

  // The loot feed (top right).
  void DrawLootFeed(ImGuiIO& io, const HudSnapshot& snap, Clock::time_point now) {
    // 1. Live Co-op Loot Feed HUD (top-right, below Tier Badge)
    if (!snap.toasts.empty()) {
      ImGui::SetNextWindowBgAlpha(0.76f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 7.0f));
      if (harmony::ui_layout::Begin("##hrmod_loot_feed",
                                    ImVec2(io.DisplaySize.x - 12.0f, 62.0f), ImVec2(1.0f, 0.0f), kHudFlags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.35f, 1.0f), "LOOT FEED");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.78f, 1.0f), "%s  [F1]",
                           snap.feed_player.empty() ? "All players" : snap.feed_player.c_str());
        ImGui::Separator();
        for (const auto& t : snap.toasts) {
          const double age = std::chrono::duration<double>(now - t.created).count();
          const float alpha = (age > 6.5) ? static_cast<float>(std::clamp((8.5 - age) / 2.0, 0.0, 1.0)) : 1.0f;
          ImVec4 col = RarityColor(t.rarity);
          col.w = alpha;
          ImVec4 nm_col = t.is_remote ? ImVec4(0.60f, 0.88f, 1.0f, alpha)
                                      : ImVec4(0.65f, 0.96f, 0.65f, alpha);
          if (t.wished) {
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.2f, alpha), "WISHLIST");
            ImGui::SameLine(0.0f, 6.0f);
          }
          ImGui::TextColored(nm_col, "%s", t.player.c_str());
          ImGui::SameLine(0.0f, 4.0f);
          ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, alpha), t.is_absorb ? "absorbed" : "pulled");
          ImGui::SameLine(0.0f, 4.0f);
          harmony::special_items::Name(t.item_name, col, t.special);
          if (t.rarity >= 4) {
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::TextColored(col, "(%d*)", t.rarity);
          }
          if (t.new_count > 0) {
            ImGui::SameLine(0.0f, 4.0f);
            const ImVec4 cnt_col = (t.new_count >= t.full) ? ImVec4(0.4f, 1.0f, 0.45f, alpha)
                                                      : ImVec4(0.75f, 0.75f, 0.78f, alpha);
            ImGui::TextColored(cnt_col, "[%d/%d]", std::min(t.full, t.new_count), t.full);
          }
        }
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
    }
  }

  // The Party Loot panel in the lobby.
  void DrawLobbyLoot(ImGuiIO& io, const HudSnapshot& snap) {
    // 1b. Party Loot panel in the lobby (what everyone pulled this session)
    if (snap.show_lobby_loot) {
      ImGui::SetNextWindowBgAlpha(0.80f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 7.0f));
      if (harmony::ui_layout::Begin("##hrmod_lobby_loot",
                                    ImVec2(io.DisplaySize.x - 12.0f, 62.0f), ImVec2(1.0f, 0.0f), kHudFlags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.35f, 1.0f), "PARTY LOOT");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.78f, 1.0f), "%s  [F1 switch]",
                           snap.feed_player.empty() ? "All players" : snap.feed_player.c_str());
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "%d pulls this session, showing %d*+",
                           snap.lobby_total, snap.lobby_min_rarity);
        ImGui::Separator();
        if (snap.lobby_rows.empty()) {
          ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "Nothing at this rarity yet.");
        }
        for (const auto& e : snap.lobby_rows) {
          const ImVec4 col = RarityColor(e.rarity);
          ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "%s", e.clock.c_str());
          if (snap.feed_player.empty()) {
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(e.is_remote ? ImVec4(0.60f, 0.88f, 1.0f, 1.0f)
                                           : ImVec4(0.65f, 0.96f, 0.65f, 1.0f),
                               "%s", e.player.c_str());
          }
          ImGui::SameLine(0.0f, 6.0f);
          harmony::special_items::Name(e.is_absorb ? e.item_name + " (absorbed)" : e.item_name, col,
                                       e.special && !e.is_absorb);
          if (e.rarity >= 4) {
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::TextColored(col, "(%d*)", e.rarity);
          }
          if (e.chapter > 0) {
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "Ch%d", e.chapter);
          }
        }
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
    }
  }

  // Sell Extras on the Make preparations screens.
  void DrawSellPanel(ImGuiIO& io, const HudSnapshot& snap) {
    // 1c. Sell Extras panel on the Make preparations screens (Single Player prep, co-op lobby; left side)
    if (snap.show_shop) {
      uint64_t total_gold = 0;
      int total_items = 0;
      for (const auto& l : snap.shop_plan) {
        total_gold += static_cast<uint64_t>(l.unit_gold) * static_cast<uint64_t>(l.sell);
        total_items += l.sell;
      }
      const std::string key = SellHotkeyName();
      ImGui::SetNextWindowBgAlpha(0.82f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 7.0f));
      if (harmony::ui_layout::Begin("##hrmod_shop_sell", ImVec2(12.0f, io.DisplaySize.y * 0.22f),
                                    ImVec2(0.0f, 0.0f), kHudFlags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.35f, 1.0f), "SELL EXTRAS");
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.78f, 1.0f), "keeps %d of each + equipped", snap.shop_keep);
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f),
                           "Weapons and armor only. Never consumables, magic,\nsubweapons or martial arts.");
        ImGui::Separator();
        if (!snap.shop_plan_valid) {
          ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "Reading inventory...");
        } else if (total_items == 0) {
          ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f),
                             snap.shop_capped ? "Gold is at the cap: nothing to sell."
                                         : "Nothing to sell.");
        } else {
          for (size_t i = 0; i < snap.shop_names.size(); ++i) {
            const auto& l = snap.shop_plan[i];
            ImGui::Text("%s", snap.shop_names[i].c_str());
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.78f, 1.0f), "x%d  %llu G", l.sell,
                               static_cast<unsigned long long>(l.unit_gold) * l.sell);
          }
          if (snap.shop_plan.size() > snap.shop_names.size()) {
            ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.65f, 1.0f), "...and %zu more",
                               snap.shop_plan.size() - snap.shop_names.size());
          }
          ImGui::Separator();
          ImGui::TextColored(ImVec4(0.55f, 0.95f, 0.65f, 1.0f), "%d item(s) for %llu G", total_items,
                             static_cast<unsigned long long>(total_gold));
          if (snap.shop_capped) {
            ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f), "Stops at the 99,999,999 G cap.");
          }
          if (snap.shop_armed) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "Press %s again to sell", key.c_str());
          } else {
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.35f, 1.0f), "Press %s to sell", key.c_str());
          }
        }
        if (!snap.shop_status.empty()) {
          ImGui::Separator();
          ImGui::TextColored(ImVec4(0.55f, 0.95f, 0.65f, 1.0f), "%s", snap.shop_status.c_str());
        }
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
    }
  }

  // Self-revive progress while the local player is a skeleton.
  void DrawSkeletonRevive(ImGuiIO& io, const HudSnapshot& snap) {
    // 2. Skeleton Self-Revive Progress HUD (bottom-center while local player is a Skeleton)
    const int skl_mode = harmony::mod_tiers::EffectiveSkeletonReviveMode();
    if (snap.show_skl_revive && snap.in_skl && skl_mode > 0 && harmony::stage_flow::IsInStage()) {
      const int target_kills = harmony::mod_tiers::EffectiveSkeletonReviveKills();
      const int target_secs = harmony::mod_tiers::EffectiveSkeletonReviveSeconds();
      // Above the boss HP bar when it is showing.
      ImGui::SetNextWindowBgAlpha(0.82f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
      ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.50f, 0.25f, 0.90f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
      if (harmony::ui_layout::Begin("##hrmod_skl_revive",
                                    ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - std::max(34.0f, harmony::boss_hud::ReservedBottom())),
                                    ImVec2(0.5f, 1.0f), kHudFlags)) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.35f, 1.0f), "SKELETON CURSE - SELF-REVIVE");
        float frac = 0.0f;
        char status[128] = {};
        if (skl_mode == 1) {
          frac = std::clamp(static_cast<float>(snap.skl_kills) / std::max(1, target_kills), 0.0f, 1.0f);
          std::snprintf(status, sizeof(status), "Kill Enemies: %d / %d", snap.skl_kills, target_kills);
        } else if (skl_mode == 2) {
          frac = std::clamp(snap.skl_sec / std::max(1, target_secs), 0.0f, 1.0f);
          const int left = std::max(0, target_secs - static_cast<int>(snap.skl_sec));
          std::snprintf(status, sizeof(status), "Auto-Revive in %ds", left);
        } else {
          const float fk = static_cast<float>(snap.skl_kills) / std::max(1, target_kills);
          const float ft = snap.skl_sec / std::max(1, target_secs);
          frac = std::clamp(std::max(fk, ft), 0.0f, 1.0f);
          const int left = std::max(0, target_secs - static_cast<int>(snap.skl_sec));
          std::snprintf(status, sizeof(status), "Kills: %d/%d  OR  Timer: %ds", snap.skl_kills,
                        target_kills, left);
        }
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.95f, 0.55f, 0.20f, 1.0f));
        const float ui_scale = harmony::ui_layout::Scale("##hrmod_skl_revive");
        ImGui::ProgressBar(frac, ImVec2(240.0f * ui_scale, 18.0f * ui_scale), status);
        ImGui::PopStyleColor();
      }
      ImGui::End();
      ImGui::PopStyleVar(3);
      ImGui::PopStyleColor();
    }
  }

  // The Boss Rush / Endless timer (top left).
  void DrawRushTimer(const HudSnapshot& snap, Clock::time_point now) {
    // 3. 11-Boss Rush Gauntlet Timer HUD (top-left, below FPS counter)
    const bool endless_over_hidden = snap.rush_snap.endless && snap.rush_snap.finished && !snap.rush_snap.active &&
                                     now - snap.rush_snap.endless_over_at >= kEndlessOverHudTime;
    if (snap.show_rush_timer && (snap.rush_snap.active || snap.rush_snap.finished) && !endless_over_hidden) {
      uint32_t total_ms = snap.rush_snap.frozen_total_ms;
      uint32_t split_ms = snap.rush_snap.frozen_split_ms;
      if (snap.rush_snap.active && !snap.rush_snap.finished && !snap.rush_snap.is_remote_mirror) {
        total_ms = MsSince(snap.rush_snap.run_start, now);
        split_ms = MsSince(snap.rush_snap.split_start, now);
      }
      ImGui::SetNextWindowBgAlpha(0.80f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
      ImGui::PushStyleColor(
          ImGuiCol_Border,
          snap.rush_snap.finished ? ImVec4(0.35f, 0.95f, 0.45f, 0.90f)
                             : ImVec4(0.95f, 0.78f, 0.28f, 0.85f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
      if (harmony::ui_layout::Begin("##hrmod_boss_rush",
                                    ImVec2(10.0f, 78.0f), ImVec2(0.0f, 0.0f), kHudFlags)) {
        const int total_bosses = std::max(1, snap.rush_snap.end_ch - snap.rush_snap.start_ch + 1);
        const int cur_idx = std::clamp(snap.rush_snap.current_ch - snap.rush_snap.start_ch + 1, 1, total_bosses);
        if (snap.rush_snap.endless) {
          const int wave = std::max(1, snap.rush_snap.wave);
          if (snap.rush_snap.finished) {
            ImGui::TextColored(ImVec4(0.85f, 0.55f, 1.0f, 1.0f), "ENDLESS OVER: WAVE %d  [from %s]", wave,
                               kTierModeNames[std::clamp(snap.rush_snap.endless_start_tier, 0, 3)]);
          } else {
            ImGui::TextColored(ImVec4(0.85f, 0.55f, 1.0f, 1.0f), "ENDLESS WAVE %d  (loop %d)  [%s]", wave,
                               harmony::endless::core::LoopOf(wave, snap.rush_snap.start_ch, snap.rush_snap.end_ch),
                               kTierModeNames[std::clamp(snap.rush_snap.tier_mode, 0, 3)]);
            ImGui::Text("%s", kChapterNames[std::clamp(snap.rush_snap.current_ch, 1, 11)]);
          }
          ImGui::TextDisabled("Loot: %s%s", kTierModeNames[std::clamp(snap.rush_snap.tier_mode, 0, 3)],
                              snap.rush_snap.tier_mode >= 3 ? " (max)" : "");
          const int start_tier = std::clamp(snap.rush_snap.endless_start_tier, 0, 3);
          ImGui::TextDisabled("Enemies over %s: HP x%.2f  damage x%.2f  speed x%.2f   Best: %d",
                              kTierModeNames[start_tier], harmony::endless::core::HpMult(wave),
                              harmony::endless::core::AtkMult(wave), harmony::endless::core::SpeedMult(wave),
                              snap.rush_snap.endless_best[start_tier]);
        } else if (snap.rush_snap.finished) {
          ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "BOSS RUSH COMPLETE! (%s)",
                             kTierModeNames[std::clamp(snap.rush_snap.tier_mode, 0, 3)]);
        } else {
          ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "BOSS RUSH %d/%d  [%s]", cur_idx,
                             total_bosses, kTierModeNames[std::clamp(snap.rush_snap.tier_mode, 0, 3)]);
          ImGui::Text("%s", kChapterNames[std::clamp(snap.rush_snap.current_ch, 1, 11)]);
        }
        ImGui::Separator();
        ImGui::Text("Total: %s   Split: %s   Deaths: %d", FormatTimerMs(total_ms).c_str(),
                    FormatTimerMs(split_ms).c_str(), snap.rush_snap.deaths);
      }
      ImGui::End();
      ImGui::PopStyleVar(3);
      ImGui::PopStyleColor();
    }
  }

  // The other modules' overlays, in their drawing order.
  void DrawModuleOverlays(ImGuiIO& io) {
    // Boss HP bar (bottom centre, local only) and the MVP card after a boss goes down.
    harmony::boss_hud::Draw(io);
    harmony::damage_meter::Draw(io);
    harmony::endless::Draw(io);
    harmony::sorin_moves::Draw(io);
    harmony::card_aura::Draw(io);  // before the crush: its darkness and its glass lie over the auras
    harmony::sorin_crush::Draw(io);
    harmony::teammates::Draw(io);
    harmony::map_ping::Draw(io);
    harmony::level_up::Draw(io);
    harmony::achievements::Draw();
    harmony::card_rewards::Draw();
    harmony::card_icons::Draw(io);
    harmony::cards::Draw(io);
    harmony::jukebox::DrawMiniPlayer(io);
  }
};

std::mutex g_ui_mutex;
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::WindowedAppContext* g_app_ctx = nullptr;
ExtrasHudDialog* g_hud_dialog = nullptr;

// ---- Loot History (in memory + user_data/loot_history.tsv) ----------------------

void RecordLootLocked(ExtrasState& s, const std::string& player, const std::string& item_name,
                      int rarity, int new_count, int chapter, bool is_absorb, bool is_remote,
                      bool special) {
  const std::time_t tt = std::time(nullptr);
  std::tm tmv{};
#if defined(_WIN32)
  localtime_s(&tmv, &tt);
#else
  localtime_r(&tt, &tmv);
#endif
  char clock_buf[16];
  char date_buf[32];
  std::strftime(clock_buf, sizeof(clock_buf), "%H:%M:%S", &tmv);
  std::strftime(date_buf, sizeof(date_buf), "%Y-%m-%d %H:%M:%S", &tmv);

  LootHistoryEntry e;
  e.clock = clock_buf;
  e.player = player;
  e.item_name = item_name;
  e.rarity = rarity;
  e.new_count = new_count;
  e.chapter = chapter;
  e.is_absorb = is_absorb;
  e.is_remote = is_remote;
  e.special = special;
  s.loot_history.push_back(e);
  while (s.loot_history.size() > kLootHistoryMax) s.loot_history.pop_front();
  s.loot_stage_counts[player]++;

  if (s.user_data_root.empty()) return;
  std::error_code ec;
  const auto path = s.user_data_root / "loot_history.tsv";
  if (std::filesystem::exists(path, ec) && std::filesystem::file_size(path, ec) > 4u * 1024u * 1024u) {
    std::filesystem::rename(path, s.user_data_root / "loot_history.old.tsv", ec);
  }
  const bool fresh = !std::filesystem::exists(path, ec);
  std::ofstream out(path, std::ios::app);
  if (!out) return;
  if (fresh) out << "time\tplayer\tchapter\titem\tstars\towned\thow\n";
  out << date_buf << '\t' << player << '\t' << chapter << '\t' << item_name << '\t' << rarity
      << '\t' << new_count << '\t' << (is_absorb ? "absorb" : "pickup") << '\n';
}

std::mt19937& RushRng() {
  static std::mt19937 rng{std::random_device{}()};
  return rng;
}

// Sets the stage tier for the next Boss Rush / Endless launch (1 Hard, 2 Hard+, 3 Legend).
// Returns the tier that applied (a locked tier falls back to the highest unlocked one).
int ApplyRushTier(int tier_mode) {
  using harmony::mod_tiers::HardTier;
  if (tier_mode <= 0) return 0;
  harmony::mod_tiers::SetSelectedTier(tier_mode == 1 ? HardTier::kHard
                                      : tier_mode == 2 ? HardTier::kHardPlus
                                                       : HardTier::kLegend);
  return 1 + static_cast<int>(harmony::mod_tiers::LocalTier());
}

// Shared by the F6 "Start Boss Rush Gauntlet!" button and the dev test driver.
void BeginBossRushLocked(ExtrasState& e) {
  auto& r = e.rush;
  r.active = true;
  r.finished = false;
  r.is_remote_mirror = false;
  r.exclusives_rolled = 0;
  r.current_ch = r.start_ch;
  r.deaths = 0;
  r.splits_ms.fill(0u);
  r.run_start = Clock::now();
  r.split_start = r.run_start;
  r.frozen_total_ms = 0;
  r.frozen_split_ms = 0;
  r.pending_auto_warp = false;
  r.pending_auto_advance = false;
  r.wave = r.endless ? 1 : 0;
  if (r.endless) {
    // An Endless run starts on the picked Difficulty (enemies and loot as in the regular game at
    // that difficulty) at a random boss of the route, and climbs from there.
    r.endless_start_tier = std::clamp(r.tier_mode, 0, 3);
    r.endless_tier_cap = 3;
    r.pre_run_hard_tier = -1;  // RememberPreRunTier takes it right before the launch sets the tier
    r.tier_mode = harmony::endless::core::LootTier(1, r.endless_start_tier);
    r.current_ch = harmony::endless::core::RandomChapter(RushRng()(), 0, r.start_ch, r.end_ch);
    harmony::endless::OnRunStarted();
  }
  BroadcastBossRushStateLocked(e);
}

// Ends this machine's own Endless run (host or solo): freezes the timer, saves a new best, tells
// the party and hands the summary to the scoreboard card. Returns the toast.
std::string EndEndlessRunLocked(ExtrasState& e, const std::string& reason) {
  auto& r = e.rush;
  if (!r.endless || !r.active || r.is_remote_mirror) return {};
  const auto now = Clock::now();
  r.frozen_total_ms = MsSince(r.run_start, now);
  r.frozen_split_ms = MsSince(r.split_start, now);
  r.active = false;
  r.finished = true;
  r.pending_auto_warp = false;
  r.pending_auto_advance = false;
  harmony::endless::RunSummary sum = MakeRunSummary(r, reason);
  // The Difficulty pick and the Expansion tier go back to what they were before the run (the loot
  // steps don't stick): a run started from Hard ends on Hard, a Legend player stays on Legend.
  r.tier_mode = sum.start_tier;
  r.endless_over_at = now;
  r.pending_restore_tier = r.pre_run_hard_tier >= 0;
  if (sum.waves_cleared > r.endless_best[sum.start_tier]) {
    r.endless_best[sum.start_tier] = sum.waves_cleared;
    sum.new_best = true;
    SaveExtrasConfigLocked(e);
  }
  harmony::endless::OnRunEnded(sum);
  BroadcastBossRushStateLocked(e);
  return "ENDLESS RUN OVER: wave " + std::to_string(sum.wave) + ", " + std::to_string(sum.waves_cleared) +
         " boss" + (sum.waves_cleared == 1 ? "" : "es") + " beaten in " + FormatTimerMs(sum.total_ms) +
         (sum.new_best ? " (NEW BEST!)" : "");
}

// F6 "Stop" and the test driver. An Endless run ends with its scoreboard; a normal Boss Rush
// just stops.
std::string StopBossRushLocked(ExtrasState& e) {
  if (e.rush.endless && e.rush.active && !e.rush.is_remote_mirror) {
    return EndEndlessRunLocked(e, "stopped by the host");
  }
  e.rush.active = false;
  e.rush.finished = false;
  e.rush.pending_auto_warp = false;
  e.rush.pending_auto_advance = false;
  BroadcastBossRushStateLocked(e);
  return "Boss Rush Gauntlet stopped.";
}

bool LaunchBossRush(int start_ch, bool is_hard, int tier_mode) {
  if (tier_mode == 1) {
    harmony::mod_tiers::SetSelectedTier(harmony::mod_tiers::HardTier::kHard);
  } else if (tier_mode == 2) {
    harmony::mod_tiers::SetSelectedTier(harmony::mod_tiers::HardTier::kHardPlus);
  } else if (tier_mode == 3) {
    harmony::mod_tiers::SetSelectedTier(harmony::mod_tiers::HardTier::kLegend);
  }
  if (harmony::stage_flow::RequestAdvanceToChapter(start_ch, is_hard)) {
    harmony::notice::Post(std::string("Boss Rush started! Launching ") + kChapterNames[start_ch] +
                              "...",
                          4.5);
    return true;
  }
  harmony::notice::Post(
      "Boss Rush armed! Enter Solo Chapter Select or Host a Co-op Lobby to launch.", 5.0);
  return false;
}

// Before an Endless launch sets the Expansion tier: remember the one the host/solo player had, once
// per run (a Skip mid-run launches again and must not overwrite it). Outside our lock.
void RememberPreRunTier() {
  const int tier = static_cast<int>(harmony::mod_tiers::LocalTier());
  std::lock_guard lock(E().mutex);
  auto& r = E().rush;
  if (!r.endless || !r.active || r.is_remote_mirror || r.pre_run_hard_tier >= 0) return;
  r.pre_run_hard_tier = std::clamp(tier, 0, 2);
}

// After an Endless launch: a tier the host hasn't unlocked falls back to the highest unlocked one
// (mod_tiers), so the run's start tier and loot tier follow what applied, and the loot steps stop
// at the highest unlocked tier. Called outside our lock (mod_tiers takes its own lock).
void SyncEndlessStartTier(int requested_tier) {
  using harmony::mod_tiers::HardTier;
  const int cap = harmony::mod_tiers::IsTierSelectable(HardTier::kLegend)     ? 3
                  : harmony::mod_tiers::IsTierSelectable(HardTier::kHardPlus) ? 2
                                                                              : 1;
  const int applied = requested_tier <= 0 ? 0 : 1 + static_cast<int>(harmony::mod_tiers::LocalTier());
  std::lock_guard lock(E().mutex);
  auto& r = E().rush;
  if (!r.endless || !r.active || r.is_remote_mirror || r.wave > 1) return;
  r.endless_tier_cap = std::max(cap, applied);
  if (requested_tier <= 0 || applied == requested_tier) return;
  r.endless_start_tier = applied;  // the cap was set above
  r.tier_mode = applied;
  BroadcastBossRushStateLocked(E());
}

}  // namespace

// ---- Public Lifecycle ----------------------------------------------------------

void Init(const std::filesystem::path& user_data_root,
          const std::filesystem::path& game_data_root) {
  std::lock_guard lock(E().mutex);
  E().user_data_root = user_data_root;
  E().game_data_root = game_data_root;
  E().extras_toml_path = user_data_root / "mod_extras.toml";
  E().loadouts_toml_path = user_data_root / "mod_loadouts.toml";
  E().saved_palettes_path = user_data_root / "mod_saved_palettes.toml";
  LoadExtrasConfigLocked(E());
  LoadSavedPalettesLocked(E());
  LoadLoadoutsLocked(E());
  LoadLootCatalogLocked(E());
  E().initialized = true;
  harmony::pity::Init(user_data_root);
  harmony::cards::Init(user_data_root);
  harmony::card_aura::Init(user_data_root);
  harmony::tier_records::Init(user_data_root);
}

void LogStatus() {
  std::lock_guard lock(E().mutex);
  size_t total_presets = 0;
  int active_pals = 0;
  for (int cid = 1; cid <= kCharCount; ++cid) {
    total_presets += E().loadouts[cid].size();
    if (E().palettes[cid].theme_id > 0) ++active_pals;
  }
  REXLOG_INFO(
      "[extras] Extras active (catalog={} items / {} drop rows [ver={}], "
      "loot_feed={}, loadouts={}, custom_palettes={})",
      E().item_meta.size(), E().drops.size(), E().catalog_version,
      E().loot_feed_enabled ? "on" : "off", total_presets, active_pals);
}

void StartNetSync() {
  {
    std::lock_guard lock(E().mutex);
    if (E().net_listening) return;
    E().net_listening = true;
  }
  harmony::netplay::online::Listen(kExtrasNetPort, &OnNetPacket);
  REXLOG_INFO("[extras] Virtual UDP sync listening on port {}", kExtrasNetPort);
}

void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context) {
  std::lock_guard lock(g_ui_mutex);
  g_drawer = drawer;
  g_app_ctx = app_context;
  if (drawer && !g_hud_dialog) {
    g_hud_dialog = new ExtrasHudDialog(drawer);
  }
}

void Shutdown() {
  bool was_listening = false;
  {
    std::lock_guard lock(E().mutex);
    was_listening = E().net_listening;
    E().net_listening = false;
  }
  if (was_listening) {
    harmony::netplay::online::Unlisten(kExtrasNetPort);
  }
  ExtrasHudDialog* dlg = nullptr;
  {
    std::lock_guard ui_lock(g_ui_mutex);
    dlg = g_hud_dialog;
    g_hud_dialog = nullptr;
    g_drawer = nullptr;
    g_app_ctx = nullptr;
  }
  delete dlg;
}

// ---- #5 Palette skins: sprite sheet retouches (called from HookNtReadFile) -------

int IdentifyPlayerCsrCharId(const std::string& path) {
  const std::string lower = ToLowerStr(path);
  if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".csr") != 0) return 0;
  for (int cid = 1; cid <= kCharCount; ++cid) {
    for (const char* sep : {"\\", "/"}) {
      const std::string dir = std::string("opd") + sep + "player" + sep + kChars[cid].folder + sep;
      const auto pos = lower.rfind(dir);
      // the sheet must sit directly in that folder
      if (pos != std::string::npos &&
          lower.find_first_of("\\/", pos + dir.size()) == std::string::npos) {
        return cid;
      }
    }
  }
  return 0;
}

namespace {

// The sheet fx in use for a character: the local player's skin/hair split on it, else a co-op
// peer's on that character (from their synced palette). The game reads every player sheet once,
// when Single Player opens, before the character is picked, so the local palette counts for every
// character, not only the one the save had selected (sandbox test 2026-12-20: switching to
// Richter in the menu left his sheets unsplit).
int ActiveSheetFxLocked(int char_id) {
  if (const int fx = SpecSheetFx(char_id, E().palettes[char_id]); fx != kSheetFxNone) return fx;
  const auto now = Clock::now();
  for (const auto& [vip, rp] : E().remote_palettes) {
    if (rp.char_id != char_id ||
        std::chrono::duration<double>(now - rp.last_seen).count() >= kPeerTimeoutSec) {
      continue;
    }
    if (const int fx = SpecSheetFx(char_id, rp.spec); fx != kSheetFxNone) return fx;
  }
  return kSheetFxNone;
}

}  // namespace

namespace {

uint64_t HashSheetPixels(const uint8_t* px) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (size_t i = 0; i < skin_fx::kCsrPixelBytes; ++i) h = (h ^ px[i]) * 0x100000001b3ull;
  return h;
}

// Characters some sheet fx (hair split) applies to: only their sheets are remembered.
bool CharHasSheetFx(int char_id) {
  if (char_id == 1) return true;  // Soma (kSomaGreenHair)
  for (const auto& h : skin_fx::kHairSplits) {
    if (h.char_id == char_id) return true;
  }
  return false;
}

// Rewrites the remembered sheets of every character whose sheet fx changed since they were read
// (a co-op peer's hair split arrived or went quiet, or the local palette changed). Keeps the .COL
// rewrite in step: outfits without the split give the hair entries their original shades.
// Caller holds E().mutex.
void RefreshLiveCsrSheetsLocked() {
  for (int cid = 1; cid <= kCharCount; ++cid) {
    auto& sheets = E().live_csr[cid];
    if (sheets.empty()) continue;
    const int want = ActiveSheetFxLocked(cid);
    int changed = 0;
    for (auto& sh : sheets) {
      if (sh.gone || sh.fx == want) continue;
      if (HashSheetPixels(sh.px) != sh.hash) {
        sh.gone = true;
        REXLOG_WARN("[extras] skin: the game no longer holds a {} sprite sheet where it was read; "
                    "it stays as it was until the game restarts", kCharNames[cid]);
        continue;
      }
      std::memcpy(sh.px, sh.pristine.data(), skin_fx::kCsrPixelBytes);
      skin_fx::ApplyToPixels(want, sh.px);
      sh.hash = HashSheetPixels(sh.px);
      sh.fx = want;
      ++changed;
    }
    E().live_col[cid].sheet_fx = want;
    if (changed > 0) {
      REXLOG_INFO("[extras] skin: retouched {} {} sprite sheets in game (fx {})", changed,
                  kCharNames[cid], want);
    }
  }
}

}  // namespace

void OnPlayerCsrRead(int char_id, uint64_t file_offset, uint8_t* buf, uint32_t bytes_read) {
  if (!buf || bytes_read == 0u || char_id < 1 || char_id > kCharCount) return;
  constexpr uint64_t kPixStart = skin_fx::kCsrHeader;
  constexpr uint64_t kPixEnd = skin_fx::kCsrFileSize;
  if (file_offset >= kPixEnd || file_offset + bytes_read <= kPixStart) return;
  if (!CharHasSheetFx(char_id)) return;
  if (file_offset > kPixStart || file_offset + bytes_read < kPixEnd) {
    static std::atomic<bool> warned{false};
    if (!warned.exchange(true)) {
      REXLOG_WARN("[extras] skin: {} sheet read in pieces (offset {}, {} bytes); sprites left vanilla",
                  kCharNames[char_id], file_offset, bytes_read);
    }
    return;
  }
  std::lock_guard lock(E().mutex);
  const int fx = ActiveSheetFxLocked(char_id);
  uint8_t* px = buf + (kPixStart - file_offset);
  auto& sheets = E().live_csr[char_id];
  auto it = std::find_if(sheets.begin(), sheets.end(),
                         [px](const LiveCsrSheet& sh) { return sh.px == px; });
  if (it == sheets.end()) it = sheets.insert(sheets.end(), LiveCsrSheet{});
  it->px = px;
  it->pristine.assign(px, px + skin_fx::kCsrPixelBytes);
  skin_fx::ApplyToPixels(fx, px);
  it->hash = HashSheetPixels(px);
  it->fx = fx;
  it->gone = false;
  static std::atomic<int> logged{0};
  if (fx != kSheetFxNone && logged.fetch_add(1) < 3) {
    REXLOG_INFO("[extras] skin: retouched a {} sprite sheet (fx {})", kCharNames[char_id], fx);
  }
}

// ---- #5 Live .COL Buffer Patcher (called from HookNtReadFile) ------------------

namespace {

// The custom spec each outfit colour (0..7) of a character gets right now: co-op teammates'
// palettes on the colour they wear, and your own palette wins its slot. Caller holds E().mutex.
void GatherColSlotSpecsLocked(int char_id, std::array<PaletteSpec, 8>& slot_specs,
                              std::array<bool, 8>& slot_active) {
  slot_active.fill(false);
  const auto now = Clock::now();
  for (const auto& [vip, rp] : E().remote_palettes) {
    if (rp.char_id == char_id && rp.spec.theme_id > 0 && rp.color_slot >= 0 && rp.color_slot < 8 &&
        std::chrono::duration<double>(now - rp.last_seen).count() < kPeerTimeoutSec) {
      slot_specs[rp.color_slot] = rp.spec;
      slot_active[rp.color_slot] = true;
    }
  }
  const auto& local_spec = E().palettes[char_id];
  if (local_spec.theme_id > 0) {
    const int target = FollowWornOutfitLocked(char_id, (local_spec.target_slot >= 0 && local_spec.target_slot < 8)
                                                           ? local_spec.target_slot
                                                           : ReadCharColorSlot(char_id));
    if (target >= 0 && target < 8) {
      slot_specs[target] = local_spec;
      slot_active[target] = true;
    }
  }
}

// One block of 8 outfit palettes as the game should hold it now: `pristine` is the file's own
// 512 bytes (B,G,R,A), `out` gets the patched bytes. Caller holds E().mutex.
void BuildColBlockLocked(int char_id, int sheet_fx, const uint8_t* pristine, uint8_t* out) {
  std::array<PaletteSpec, 8> slot_specs{};
  std::array<bool, 8> slot_active{};
  GatherColSlotSpecsLocked(char_id, slot_specs, slot_active);
  std::memcpy(out, pristine, kColPalBytes);
  for (int slot = 0; slot < 8; ++slot) {
    if (!slot_active[slot]) continue;
    uint8_t rgb[64], tmp[64];
    std::memcpy(rgb, pristine + slot * 64, 64);
    SwapColRedBlue(rgb, 16);  // file B,G,R -> R,G,B
    TransformPaletteSlot64(rgb, tmp, slot_specs[slot]);
    SwapColRedBlue(tmp, 16);  // back to the file's B,G,R
    std::memcpy(out + slot * 64, tmp, 64);
  }
  // The sheets are shared by every player on this character. When they are retouched for a
  // hair split (Soma's hair on entries 11/12...), outfits without the split give the hair entries
  // the shades they came from (Soma: 12 = light coat shade 2, 11 = mid shade 5), so they look
  // like vanilla hair.
  if (const HairSplitUi* hs = HairSplitForFx(sheet_fx)) {
    for (int slot = 0; slot < 8; ++slot) {
      if (slot_active[slot] && SpecSheetFx(char_id, slot_specs[slot]) == sheet_fx) continue;
      uint8_t* ptr = out + slot * 64;
      for (int k = 0; k < hs->n; ++k) {
        if (hs->entry[k] != hs->from[k]) std::memcpy(ptr + hs->entry[k] * 4, ptr + hs->from[k] * 4, 3);
      }
    }
  }
}

// Both blocks (palettes 0..7, then their repeat at 240..247), kColPalSetBytes in and out.
void BuildColPalettesLocked(int char_id, int sheet_fx, const uint8_t* pristine, uint8_t* out) {
  BuildColBlockLocked(char_id, sheet_fx, pristine, out);
  BuildColBlockLocked(char_id, sheet_fx, pristine + kColPalBytes, out + kColPalBytes);
}

void ReadColPaletteSet(const uint8_t* file, uint8_t* set) {
  std::memcpy(set, file + kColPalOffset, kColPalBytes);
  std::memcpy(set + kColPalBytes, file + kColTeamPalOffset, kColPalBytes);
}

void WriteColPaletteSet(uint8_t* file, const uint8_t* set) {
  std::memcpy(file + kColPalOffset, set, kColPalBytes);
  std::memcpy(file + kColTeamPalOffset, set + kColPalBytes, kColPalBytes);
}

uint64_t HashColFile(const uint8_t* p) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (uint32_t i = 0; i < kColFileSize; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
  return h;
}

// Older path for a .COL read in pieces (never seen: the game reads the whole file at once).
void PatchColPiecesLocked(int char_id, int sheet_fx, uint64_t file_offset, uint8_t* buf,
                          uint32_t bytes_read) {
  std::array<PaletteSpec, 8> slot_specs{};
  std::array<bool, 8> slot_active{};
  GatherColSlotSpecsLocked(char_id, slot_specs, slot_active);
  for (int slot = 0; slot < 8; ++slot) {
    if (!slot_active[slot]) continue;
    const uint64_t pal_start = kColPalOffset + static_cast<uint64_t>(slot) * 64ull;
    for (int i = 1; i < 16; ++i) {
      const uint64_t col_off = pal_start + static_cast<uint64_t>(i) * 4ull;
      if (col_off >= file_offset && col_off + 4ull <= file_offset + bytes_read) {
        uint8_t* p = buf + (col_off - file_offset);
        uint8_t rr = 0, gg = 0, bb = 0;
        TransformPaletteEntry(i, p[2], p[1], p[0], slot_specs[slot], &rr, &gg, &bb);  // B,G,R in file
        p[0] = bb;
        p[1] = gg;
        p[2] = rr;
      }
    }
  }
  (void)sheet_fx;
}

}  // namespace

// The game reads every character's .COL once, at boot, and draws from that copy for the whole
// session. So the palettes are patched as the file is read, and the copy is remembered: when a
// co-op peer's palette arrives (always later, in the lobby) or the local palette changes, the
// copy is rewritten in place (RefreshLiveColPalettes). A hash of the whole file guards the
// rewrite: if the game ever moved or reused that memory, it is left alone.
void OnPlayerColRead(int char_id, uint64_t file_offset, uint8_t* buf, uint32_t bytes_read) {
  if (!buf || bytes_read == 0u || char_id < 1 || char_id > kCharCount) return;
  // Player multiplayer color palettes pal[0..7] sit at bytes [32 .. 544) of every 16,416-byte .COL!
  if (file_offset >= kColPalOffset + kColPalBytes || file_offset + bytes_read <= kColPalOffset) return;

  std::lock_guard lock(E().mutex);
  const int sheet_fx = ActiveSheetFxLocked(char_id);  // the retouch this character's sheets get
  auto& live = E().live_col[char_id];
  if (file_offset == 0u && bytes_read == kColFileSize) {
    ReadColPaletteSet(buf, live.pristine.data());
    BuildColPalettesLocked(char_id, sheet_fx, live.pristine.data(), live.applied.data());
    WriteColPaletteSet(buf, live.applied.data());
    live.ptr = buf;
    live.hash = HashColFile(buf);
    live.sheet_fx = sheet_fx;
    live.gone = false;
    return;
  }
  live.ptr = nullptr;
  PatchColPiecesLocked(char_id, sheet_fx, file_offset, buf, bytes_read);
}

// The game built the texture of a palette object (sub_823CBD10 -> sub_82615BE8 returned
// `handle`). palobj+4 points at the .COL's palettes (file + 32), palobj+0 is its channel depth.
void OnPaletteTextureCreated(uint32_t palobj, uint32_t handle) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || !palobj || !handle) return;
  const auto* p = mem->TranslateVirtual<const uint8_t*>(palobj);
  if (!p) return;
  const uint32_t mode = rex::memory::load_and_swap<uint32_t>(p);
  const uint32_t pals = rex::memory::load_and_swap<uint32_t>(p + 4);
  const auto* pals_host = pals ? mem->TranslateVirtual<const uint8_t*>(pals) : nullptr;
  if (!pals_host) return;
  std::lock_guard lock(E().mutex);
  for (int cid = 1; cid <= kCharCount; ++cid) {
    auto& live = E().live_col[cid];
    if (!live.ptr || live.ptr + kColPalOffset != pals_host) continue;
    live.tex_handle = handle;
    live.tex_mode = mode;
    REXLOG_INFO("[extras] palette: {} colour texture {:08X} (depth {})", kCharNames[cid], handle, mode);
    return;
  }
}

namespace {

// Rewrites the game's .COL copies whose palettes changed (peer palettes, local edits, a peer
// gone quiet). Caller holds E().mutex.
void RefreshLiveColPalettesLocked() {
  for (int cid = 1; cid <= kCharCount; ++cid) {
    auto& live = E().live_col[cid];
    if (!live.ptr || live.gone) continue;
    std::array<uint8_t, kColPalSetBytes> want{};
    BuildColPalettesLocked(cid, live.sheet_fx, live.pristine.data(), want.data());
    if (want == live.applied) continue;
    if (HashColFile(live.ptr) != live.hash) {
      live.gone = true;
      REXLOG_WARN("[extras] palette: the game no longer holds {}'s colour file where it was read; "
                  "new colours for {} show after restarting the game", kCharNames[cid], kCharNames[cid]);
      continue;
    }
    WriteColPaletteSet(live.ptr, want.data());
    live.applied = want;
    live.hash = HashColFile(live.ptr);
    live.upload_pending = true;
    int own = 0, team = 0;
    for (int slot = 0; slot < 8; ++slot) {
      if (std::memcmp(want.data() + slot * 64, live.pristine.data() + slot * 64, 64) != 0) {
        own |= 1 << slot;
      }
      const size_t t = kColPalBytes + slot * 64;
      if (std::memcmp(want.data() + t, live.pristine.data() + t, 64) != 0) team |= 1 << slot;
    }
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 200) {
      REXLOG_INFO("[extras] palette: updated {} colours in game (custom outfit colours {:02X} / {:02X})",
                  kCharNames[cid], own, team);
    }
  }
}

// sub_823CBC30: one .COL entry (file B,G,R,A) -> the texel the game uploads (A,R,G,B bytes).
void ConvertColEntry(const uint8_t* e, uint32_t mode, uint8_t* out) {
  const int a = (255 - (static_cast<int>(e[3]) * 255) / 15) & 0xFF;
  if (mode >= 3) {
    out[0] = out[1] = out[2] = out[3] = 0;
    return;
  }
  auto conv = [mode](int v) -> uint8_t {
    if (mode == 0) return static_cast<uint8_t>(v);
    return static_cast<uint8_t>((v * 255) / (mode == 1 ? 63 : 31));
  };
  out[0] = static_cast<uint8_t>(a);
  out[1] = conv(e[2]);
  out[2] = conv(e[1]);
  out[3] = conv(e[0]);
}

}  // namespace

// ---- #1 Live Co-op Loot Feed Hook (called from sub_82459050) --------------------

void OnLocalItemObtained(uint32_t global_item_id, uint32_t /*count*/, bool is_absorb) {
  const auto [itype, iid] = FromGlobalItemId(global_item_id);
  if (itype == 1 || itype == 0) return;  // Ignore gold bags

  if (harmony::special_items::Stars(itype, iid, 0) >= 6) ChimeForDrop(global_item_id, "own");
  const int new_cnt = std::max(1, ReadOwnedCountByGid(global_item_id));
  LootPullPacket pkt{};
  bool should_bcast = false;
  {
    std::lock_guard lock(E().mutex);
    int rarity = 2;
    const std::string item_name = LookupItemNameLocked(E(), itype, iid, &rarity);
    if (is_absorb && harmony::testbot::Active()) {
      REXLOG_INFO("[test] absorbed {} {} ({}/9)", global_item_id, item_name, new_cnt);
    }
    if (is_absorb && rarity < 4) rarity = 4;  // Treat absorbed spells/glyphs as 4* notable
    const int cur_ch = std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 11);
    {
      const std::string tag = harmony::netplay::Gamertag();
      RecordLootLocked(E(), OwnName(tag), item_name, std::clamp(rarity, 1, 6), new_cnt,
                       cur_ch, is_absorb, false, harmony::special_items::IsSpecial(itype, iid));
    }

    const bool wished = E().wishlist.count(ItemKey(itype, iid)) != 0;
    if (wished && harmony::testbot::Active()) {
      REXLOG_INFO("[test] wishlist drop: You got {} (local, {}/9)", item_name, new_cnt);
    }
    if (E().loot_feed_enabled && (rarity >= E().loot_feed_min_rarity || wished)) {
      LootToast toast;
      toast.wished = wished;
      const std::string tag = harmony::netplay::Gamertag();
      toast.player = OwnName(tag);
      toast.item_name = item_name;
      toast.rarity = rarity;
      toast.new_count = new_cnt;
      toast.full = FullStack(itype, iid);
      toast.is_absorb = is_absorb;
      toast.is_remote = false;
      toast.special = harmony::special_items::IsSpecial(itype, iid);
      toast.created = Clock::now();
      E().loot_toasts.push_back(std::move(toast));
      while (E().loot_toasts.size() > kMaxLootToasts) E().loot_toasts.pop_front();
    }

    // Share every non-gold pull; each teammate's own filter decides what their HUD shows.
    if (E().loot_feed_broadcast && harmony::netplay::online::Connected()) {
      Stamp(pkt, kPktLootPull);
      pkt.rarity = static_cast<uint8_t>(std::clamp(rarity, 1, 5));
      pkt.flags = is_absorb ? 0x01u : 0x00u;
      pkt.global_item_id = global_item_id;
      pkt.new_count = static_cast<uint8_t>(std::clamp(new_cnt, 0, 15));
      pkt.chapter = static_cast<uint8_t>(cur_ch);
      const std::string tag = harmony::netplay::Gamertag();
      CopyName(pkt.player_name, tag);
      should_bcast = true;
    }
  }
  if (should_bcast) {
    BroadcastNetBytes(&pkt, sizeof(pkt));
  }
}

// ---- #9 Skeleton Self-Revive & #13 Boss Warp (game thread per-frame) -----------

namespace {

// What one step of the local player decided under the lock; the steps after the lock carry it out.
struct LocalTickPlan {
  bool trigger_revive = false;
  uint8_t revive_reason = 0;  // 1 kills, 2 seconds, 3 the boss is down
  uint8_t revive_val = 0;
  bool do_warp = false;
  bool bcast_auto_warp = false;
  int bcast_auto_warp_ch = 0;
  bool lever_pull_now = false;
  bool lever_fallback = false;
  bool lever_followup = false;
  bool lever_followup_alt = false;
  bool lever_followup_bcast = false;
  float warp_x = 0.0f;
  float warp_y = 0.0f;
  std::string warp_lbl;
  bool warp_settle = true;
  bool check_warp = false;
  int check_tries = 0;
};

// The skeleton revive rules, read from mod_tiers before our lock is taken.
struct SkeletonRules {
  int mode = 0;
  int kills = 0;
  int secs = 0;
};

// The local player's position (+2260), or false.
bool ReadLocalPos(uint32_t game_player, float* x, float* y) {
  auto* mem = REX_KERNEL_MEMORY();
  const auto* gp_pos = mem ? mem->TranslateVirtual<const uint8_t*>(game_player + 2260u) : nullptr;
  if (!gp_pos) return false;
  *x = LoadGuestFloat(gp_pos + 0u);
  *y = LoadGuestFloat(gp_pos + 4u);
  return true;
}

// Skeleton form: count the Boss Rush death, run the self-revive timer and kill count, and revive
// a skeleton once the boss is down.
void TrackSkeletonLocked(LocalTickPlan& plan, bool in_skl, float dt, const SkeletonRules& rules,
                         Clock::time_point now) {
  const int skl_mode = rules.mode, target_kills = rules.kills, target_secs = rules.secs;
  if (in_skl && !E().was_skeleton_prev) {
    // Just died -> entered Skeleton form
    E().skeleton_kills = 0;
    E().skeleton_elapsed_sec = 0.0f;
    if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror) {
      E().rush.deaths++;
    }
  } else if (!in_skl && E().was_skeleton_prev) {
    E().skeleton_kills = 0;
    E().skeleton_elapsed_sec = 0.0f;
  }
  E().was_skeleton_prev = in_skl;
  E().in_skeleton = in_skl;

  if (in_skl && skl_mode > 0) {
    E().skeleton_elapsed_sec += dt;
    const double since_rev =
        std::chrono::duration<double>(now - E().last_revive_trigger).count();
    if (since_rev >= 3.0) {
      if ((skl_mode == 1 || skl_mode == 3) && E().skeleton_kills >= target_kills) {
        plan.trigger_revive = true;
        plan.revive_reason = 1;
        plan.revive_val = static_cast<uint8_t>(std::clamp(E().skeleton_kills, 1, 255));
        E().last_revive_trigger = now;
      } else if ((skl_mode == 2 || skl_mode == 3) &&
                 E().skeleton_elapsed_sec >= static_cast<float>(target_secs)) {
        plan.trigger_revive = true;
        plan.revive_reason = 2;
        plan.revive_val = static_cast<uint8_t>(std::clamp(target_secs, 1, 255));
        E().last_revive_trigger = now;
      }
    }
  }
  // The boss went down: a dead (skeleton) player comes back so they get the boss chest too.
  // A player still in the death animation turns skeleton a few seconds later, so the signal
  // stays up for 15 s.
  if (E().boss_down_at != Clock::time_point{}) {
    const bool fresh = now - E().boss_down_at < std::chrono::seconds(15);
    if (!fresh) {
      E().boss_down_at = {};
    } else if (in_skl && !plan.trigger_revive &&
               now - E().last_revive_trigger >= std::chrono::milliseconds(500)) {
      plan.trigger_revive = true;
      plan.revive_reason = 3;
      plan.revive_val = 0;
      E().last_revive_trigger = now;
      E().boss_down_at = {};
    }
  }
}

// Boss Rush: warp to the boss once the stage has run 1.5 s (Ch 2: pull the door lever first).
void PlanAutoWarpLocked(LocalTickPlan& plan, int lever_state, Clock::time_point now) {
  // 4. Boss Rush automatic warp check (waits 1.5s after entering gameplay so boss spawns)
  if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror &&
      E().rush.pending_auto_warp && now >= E().rush.auto_warp_at &&
      harmony::stage_flow::IsInStage()) {
    E().rush.pending_auto_warp = false;
    const int ch = harmony::stage_flow::CurrentStageChapter();
    if (ch >= 1 && ch <= 11) {
      const bool alt = !E().rush.warp_into_arena && !E().rush.endless;
      const auto& tgt = kBossWarps[ch];
      if (ch == 2 && lever_state == 0) {
        // Door lever first (pulled below, outside the lock); the warp follows.
        E().lever_watch = true;
        E().lever_watch_alt = alt;
        E().lever_watch_bcast = true;
        E().lever_pulled_at = {};
        E().lever_watch_started = now;
        plan.lever_pull_now = true;
      } else {
      E().pending_warp = true;
      E().pending_warp_x = alt ? tgt.alt_x : tgt.x;
      E().pending_warp_y = alt ? tgt.alt_y : tgt.y;
      E().pending_warp_label = tgt.boss_name;
      if (harmony::netplay::online::Connected() && harmony::netplay::sessions::IsHosting()) {
        plan.bcast_auto_warp = true;
        plan.bcast_auto_warp_ch = ch;
      }
      }
    }
  }
}

// Ch 2: after the lever was pulled, wait for the door; if the pull didn't take, send the party to it.
void WatchCh2LeverLocked(LocalTickPlan& plan, int lever_state, Clock::time_point now) {
  if (E().lever_watch) {
    if (!harmony::stage_flow::IsInStage() || harmony::stage_flow::CurrentStageChapter() != 2) {
      E().lever_watch = false;
    } else if (lever_state != 1 && now - E().lever_watch_started >= std::chrono::seconds(5)) {
      // The pull didn't take: send the party to the lever instead.
      E().lever_watch = false;
      E().pending_warp = true;
      E().pending_warp_x = kCh2LeverStandX;
      E().pending_warp_y = kCh2LeverStandY;
      E().pending_warp_label = "the Puppet Master lever";
      plan.lever_fallback = true;
    } else if (lever_state == 1) {
      if (E().lever_pulled_at == Clock::time_point{}) {
        E().lever_pulled_at = now;  // give the door a moment to open
      } else if (now - E().lever_pulled_at >= std::chrono::milliseconds(1200)) {
        E().lever_watch = false;
        plan.lever_followup = true;
        plan.lever_followup_alt = E().lever_watch_alt;
        plan.lever_followup_bcast = E().lever_watch_bcast;
      }
    }
  }
}

// A warp asked for (F3, Boss Rush, a retry) is taken here; 700 ms later it is checked.
void TakePendingWarpLocked(LocalTickPlan& plan, Clock::time_point now) {
  if (E().pending_warp) {
    harmony::achievements::OnBossWarp();
    E().pending_warp = false;
    plan.do_warp = true;
    plan.warp_x = E().pending_warp_x;
    plan.warp_y = E().pending_warp_y;
    plan.warp_lbl = E().pending_warp_label;
    plan.warp_settle = E().pending_warp_settle;
    E().pending_warp_settle = true;
    if (!E().pending_warp_is_retry) E().warp_check_tries = 0;
    E().pending_warp_is_retry = false;
    E().warp_check_pending = true;
    E().warp_check_at = now + std::chrono::milliseconds(700);
    E().warp_check_x = plan.warp_x;
    E().warp_check_y = plan.warp_y;
    E().warp_check_label = plan.warp_lbl;
  } else if (E().warp_check_pending && now >= E().warp_check_at) {
    E().warp_check_pending = false;
    plan.check_warp = true;
    plan.warp_x = E().warp_check_x;
    plan.warp_y = E().warp_check_y;
    plan.warp_lbl = E().warp_check_label;
    plan.check_tries = E().warp_check_tries;
  }
}

void RunLeverSteps(const LocalTickPlan& plan) {
  if (plan.lever_pull_now) {
    Ch2LeverPull();
    harmony::notice::Post("Opening Puppet Master's door...", 2.5);
  }
  if (plan.lever_fallback) {
    harmony::notice::Post("Pull the lever (RT) to open Puppet Master's door.", 6.0);
  }
  if (plan.lever_followup) {
    TriggerBossWarpInternal(2, plan.lever_followup_alt, plan.lever_followup_bcast);
  }
}

// The host's Boss Rush warp goes to the party too.
void BroadcastAutoWarp(const LocalTickPlan& plan) {
  if (!(plan.bcast_auto_warp && plan.bcast_auto_warp_ch >= 1 && plan.bcast_auto_warp_ch <= 11)) return;
  BossWarpPacket pkt{};
  {
    std::lock_guard lock(E().mutex);
    E().warp_seq_id++;
    pkt.seq_id = E().warp_seq_id;
  }
  Stamp(pkt, kPktBossWarp);
  pkt.chapter = static_cast<uint8_t>(plan.bcast_auto_warp_ch);
  pkt.x = plan.warp_x;
  pkt.y = plan.warp_y;
  const std::string tag = harmony::netplay::Gamertag();
  CopyName(pkt.host_name, tag);
  BroadcastNetBytes(&pkt, sizeof(pkt));
}

// Test bed: an HP change or a status the test driver asked for, through the game's own calls.
void ApplyTestHitAndStatus(PPCContext& ctx, uint8_t* base, uint32_t game_player) {
  float hp_delta = 0.0f;
  int status = -1;
  float status_secs = 0.0f;
  {
    std::lock_guard lock(E().mutex);
    status = std::exchange(E().test_status, -1);
    status_secs = E().test_status_secs;
    hp_delta = E().test_hp_delta;
    E().test_hp_delta = 0.0f;
  }
  if (hp_delta != 0.0f) {
    // Test bed: through the hook, like a real hit (God Mode blocks it; run stats measures it).
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = game_player;
    ctx.f1.f64 = hp_delta;
    sub_8244E268(ctx, base);
    ctx = saved_ctx;
    REXLOG_INFO("[extras] Test: HP changed by {:.0f}", hp_delta);
  }
  if (status >= 0) {
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = game_player;
    ctx.r4.u64 = static_cast<uint32_t>(status);
    ctx.r5.u64 = 1;
    ctx.f1.f64 = status_secs;
    sub_8244DCA0(ctx, base);
    ctx = saved_ctx;
    REXLOG_INFO("[extras] Test: status {} for {:.1f}", status, status_secs);
  }
}

// Skeleton self-revive, on the game thread: back to human, full HP, and the party is told.
void SelfRevive(PPCContext& ctx, uint8_t* base, uint32_t game_player, uint8_t revive_reason, uint8_t revive_val) {
  auto* mem = REX_KERNEL_MEMORY();
  const PPCContext saved_ctx = ctx;
  // Step 1: Restore human OPD, base stats, equipment, clear skeleton flag (sub_8244ECE0(gp, 0))
  ctx.r3.u64 = game_player;
  ctx.r4.u64 = 0u;
  __imp__sub_8244ECE0(ctx, base);
  // Step 2: Native revive effect & clear dead state (sub_8244E608(gp))
  ctx.r3.u64 = game_player;
  __imp__sub_8244E608(ctx, base);
  // Step 3: Restore full HP (sub_8244E268(gp, +9999.0))
  ctx.r3.u64 = game_player;
  ctx.f1.f64 = 9999.0;
  __imp__sub_8244E268(ctx, base);
  ctx = saved_ctx;

  // Trigger native Water-of-Life revive sync packet fields on game_player so peers see us human!
  if (auto* pid_p = mem->TranslateVirtual<const uint8_t*>(game_player + 4u)) {
    const uint32_t pid = rex::memory::load_and_swap<uint32_t>(pid_p);
    if (auto* p2728 = mem->TranslateVirtual<uint8_t*>(game_player + 2728u)) {
      rex::memory::store_and_swap<uint32_t>(p2728, 4u);
    }
    if (auto* p2736 = mem->TranslateVirtual<uint8_t*>(game_player + 2736u)) {
      rex::memory::store_and_swap<uint32_t>(p2736, 0u);
    }
    if (auto* p2740 = mem->TranslateVirtual<uint8_t*>(game_player + 2740u)) {
      rex::memory::store_and_swap<uint32_t>(p2740, 2343u);  // Water of Life global ID
    }
    if (auto* p2744 = mem->TranslateVirtual<uint8_t*>(game_player + 2744u)) {
      rex::memory::store_and_swap<uint32_t>(p2744, pid);
    }
  }

  {
    std::lock_guard lock(E().mutex);
    E().in_skeleton = false;
    E().was_skeleton_prev = false;
    E().skeleton_kills = 0;
    E().skeleton_elapsed_sec = 0.0f;
  }

  const std::string why =
      (revive_reason == 3) ? std::string(" (the boss is down)")
      : (revive_reason == 1)
          ? (" (" + std::to_string(revive_val) + " Skeleton kills!)")
          : (" (" + std::to_string(revive_val) + "s Auto-Revive!)");
  harmony::notice::Post(revive_reason == 3 ? std::string("Boss down - you were revived!")
                                           : "Skeleton Curse Broken - Self-Revived!" + why,
                        4.5);
  REXLOG_INFO("[extras] Local player self-revived from Skeleton{}", why);

  // Notify co-op party over sideband channel
  if (harmony::netplay::online::Connected()) {
    SkeletonReviveToastPacket pkt{};
    Stamp(pkt, kPktSkeletonReviveToast);
    pkt.reason = revive_reason;
    pkt.value = revive_val;
    const std::string tag = harmony::netplay::Gamertag();
    CopyName(pkt.player_name, tag);
    BroadcastNetBytes(&pkt, sizeof(pkt));
  }
}

// The warp itself, the settle that lifts a character out of the floor, and the check 700 ms later.
void RunWarpSteps(const LocalTickPlan& plan, uint32_t game_player, uint32_t player_dll) {
  auto* mem = REX_KERNEL_MEMORY();
  uint32_t phys_obj = 0;
  if (auto* phys_ptr_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 88u)) {
    phys_obj = rex::memory::load_and_swap<uint32_t>(phys_ptr_p);
  }
  auto place_player = [&](float px, float py) {
    if (phys_obj) {
      if (auto* x_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 328u)) StoreGuestFloat(x_p, px);
      if (auto* y_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 332u)) StoreGuestFloat(y_p, py);
      if (auto* vx_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 336u)) StoreGuestFloat(vx_p, 0.0f);
      if (auto* vy_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 340u)) StoreGuestFloat(vy_p, 0.0f);
    }
    if (auto* gp_pos = mem->TranslateVirtual<uint8_t*>(game_player + 2260u)) {
      StoreGuestFloat(gp_pos + 0u, px);
      StoreGuestFloat(gp_pos + 4u, py);
      StoreGuestFloat(gp_pos + 8u, px);
      StoreGuestFloat(gp_pos + 12u, py);
    }
  };

  // Execute Boss Practice Warp cleanly on game thread!
  if (plan.do_warp) {
    place_player(plan.warp_x, plan.warp_y);
    {
      std::lock_guard lock(E().mutex);
      E().settle_active = plan.warp_settle && phys_obj != 0;
      E().settle_x = plan.warp_x;
      E().settle_y = plan.warp_y;
      E().settle_lift = 0.0f;
      E().settle_quiet_frames = 0;
      E().settle_frames = 0;
      E().settle_label = plan.warp_lbl;
    }
    REXLOG_INFO("[extras] Warped player to {} ({:.0f}, {:.0f})", plan.warp_lbl, plan.warp_x, plan.warp_y);
    harmony::notice::Post("Warped to " + plan.warp_lbl + "!", 3.0);
  } else if (phys_obj) {
    // Settle (see settle_active): a sideways shove right after the warp means the character's
    // feet are inside the floor; put them back a little higher until the spot is clear.
    constexpr float kSettleStepPx = 8.0f;
    constexpr float kSettleMaxLiftPx = 64.0f;
    constexpr float kSettleShovePx = 0.5f;
    constexpr int kSettleQuietFrames = 8;
    bool replace = false;
    float rx = 0.0f, ry = 0.0f, lift = 0.0f;
    std::string done_msg;
    {
      std::lock_guard lock(E().mutex);
      if (E().settle_active) {
        const auto* x_p = mem->TranslateVirtual<const uint8_t*>(phys_obj + 328u);
        const float now_x = x_p ? LoadGuestFloat(x_p) : E().settle_x;
        E().settle_frames++;
        if (std::fabs(now_x - E().settle_x) > kSettleShovePx) {
          E().settle_quiet_frames = 0;
          if (E().settle_lift + kSettleStepPx > kSettleMaxLiftPx || E().settle_frames > 120) {
            E().settle_active = false;
            done_msg = fmt::format("shoved to x {:.0f} even {:.0f} px up, leaving it", now_x,
                                   E().settle_lift);
          } else {
            E().settle_lift += kSettleStepPx;
            replace = true;
            rx = E().settle_x;
            ry = E().settle_y - E().settle_lift;
            lift = E().settle_lift;
          }
        } else if (++E().settle_quiet_frames >= kSettleQuietFrames) {
          E().settle_active = false;
          if (E().settle_lift > 0.0f) {
            done_msg = fmt::format("clear {:.0f} px above the spot", E().settle_lift);
          }
        }
        if (!done_msg.empty()) done_msg = E().settle_label + ": " + done_msg;
      }
    }
    if (replace) place_player(rx, ry);
    if (!done_msg.empty()) {
      REXLOG_INFO("[extras] Warp settle {}", done_msg);
    } else if (replace && lift == kSettleStepPx) {
      REXLOG_INFO("[extras] Warp settle: shoved sideways, lifting");
    }
  }

  if (plan.check_warp) {
    float now_x = 0.0f, now_y = 0.0f;
    bool have_pos = false;
    if (phys_obj) {
      auto* x_p = mem->TranslateVirtual<const uint8_t*>(phys_obj + 328u);
      auto* y_p = mem->TranslateVirtual<const uint8_t*>(phys_obj + 332u);
      if (x_p && y_p) {
        now_x = LoadGuestFloat(x_p);
        now_y = LoadGuestFloat(y_p);
        have_pos = true;
      }
    }
    if (have_pos) {
      const float dx = now_x - plan.warp_x;
      const float dy = now_y - plan.warp_y;
      // Falling a little onto the floor is fine; being somewhere else is not.
      const bool off_target = std::fabs(dx) > 96.0f || dy < -96.0f || dy > 320.0f;
      REXLOG_INFO("[extras] Warp check {}: player at ({:.0f}, {:.0f}), target ({:.0f}, {:.0f}){}",
                  plan.warp_lbl, now_x, now_y, plan.warp_x, plan.warp_y,
                  off_target ? (plan.check_tries < 2 ? " - moved away, warping again" : " - moved away, giving up")
                             : " - OK");
      if (off_target && plan.check_tries < 2) {
        std::lock_guard lock(E().mutex);
        E().warp_check_tries = plan.check_tries + 1;
        E().pending_warp = true;
        E().pending_warp_is_retry = true;
        E().pending_warp_x = plan.warp_x;
        E().pending_warp_y = plan.warp_y;
        E().pending_warp_label = plan.warp_lbl;
      }
    }
  }
}

}  // namespace

void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, uint32_t player_dll,
                       float dt) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || !game_player || !player_dll) return;
  if (!std::isfinite(dt) || dt < 0.0f || dt > 0.5f) dt = 1.0f / 60.0f;
  harmony::damage_meter::SetLocalPlayer(game_player);
  harmony::damage_meter::Tick();
  float pos_x = 0.0f, pos_y = 0.0f;
  if (ReadLocalPos(game_player, &pos_x, &pos_y)) harmony::boss_hud::OnLocalPlayerPos(pos_x, pos_y);
  if (harmony::testbot::Active()) {
    g_test_local_player.store(game_player, std::memory_order_relaxed);
    if (ReadLocalPos(game_player, &pos_x, &pos_y)) {
      g_test_pos_x.store(pos_x, std::memory_order_relaxed);
      g_test_pos_y.store(pos_y, std::memory_order_relaxed);
      harmony::balance_probe::OnPlayerStep(ctx, base, game_player, pos_x, pos_y, dt);
      g_test_pos_at.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                              Clock::now().time_since_epoch()).count(),
                          std::memory_order_relaxed);
    }
  }

  // 1. Detect Skeleton state cleanly via OPD pointer comparison (opd_cur == opd_skl).
  const auto* opd_cur_p = mem->TranslateVirtual<const uint8_t*>(game_player + 44u);
  const auto* opd_skl_p = mem->TranslateVirtual<const uint8_t*>(game_player + 52u);
  const uint32_t opd_cur = opd_cur_p ? rex::memory::load_and_swap<uint32_t>(opd_cur_p) : 0u;
  const uint32_t opd_skl = opd_skl_p ? rex::memory::load_and_swap<uint32_t>(opd_skl_p) : 0u;
  const bool in_skl = (opd_cur != 0u && opd_skl != 0u && opd_cur == opd_skl);
  harmony::cards::OnLocalPlayerTick(ctx, base, game_player, dt, in_skl);
  harmony::card_aura::OnLocalPlayerTick(game_player);
  if (ReadLocalPos(game_player, &pos_x, &pos_y)) {  // read again: the card step above may have moved things
    harmony::map_ping::SetLocalState(pos_x, pos_y, in_skl);
    harmony::teammates::SetLocalState(pos_x, pos_y, in_skl);
  }

  // 2. Skeleton Self-Revive state machine & Boss Rush death counter
  SkeletonRules rules;
  rules.mode = harmony::mod_tiers::EffectiveSkeletonReviveMode();
  rules.kills = harmony::mod_tiers::EffectiveSkeletonReviveKills();
  rules.secs = harmony::mod_tiers::EffectiveSkeletonReviveSeconds();

  LocalTickPlan plan;
  // Keep the Ch2 lever lookup registered so its state is known before anyone warps.
  const int lever_state = (harmony::stage_flow::IsInStage() &&
                           harmony::stage_flow::CurrentStageChapter() == 2)
                              ? Ch2LeverState()
                              : -1;
  {
    std::lock_guard lock(E().mutex);
    const auto now = Clock::now();
    TrackSkeletonLocked(plan, in_skl, dt, rules, now);
    PlanAutoWarpLocked(plan, lever_state, now);
    WatchCh2LeverLocked(plan, lever_state, now);
    TakePendingWarpLocked(plan, now);
  }
  RunLeverSteps(plan);
  BroadcastAutoWarp(plan);
  ApplyTestHitAndStatus(ctx, base, game_player);
  if (plan.trigger_revive) SelfRevive(ctx, base, game_player, plan.revive_reason, plan.revive_val);
  RunWarpSteps(plan, game_player, player_dll);
}

// ---- Sell Extras (game thread only: calls guest functions) ----------------------
// Runs on the "Make preparations" screens (Single Player prep, co-op lobby), where no player is
// loaded (checked: the player manager's 6 handles are all 0 there, bot test 2026-12-21): the
// items come off the save (sub_82224B48) and gold goes up by buy price / 4 per item (the vanilla
// shop's sell price), capped at 99,999,999. The Shop and the Preparations screen build the
// player's inventory from the save when they open, so they show the new counts. If a player is
// ever loaded there, the sale is refused (its inventory copy would go stale).

uint32_t ReadGold() {
  auto* mem = REX_KERNEL_MEMORY();
  const auto* p = mem ? mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveGoldOff) : nullptr;
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

int32_t GuestItemPrice(PPCContext& ctx, uint8_t* base, uint32_t gid) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = gid;
  __imp__sub_823C9C98(ctx, base);
  const int32_t price = ctx.r3.s32;
  ctx = saved;
  return price;
}

void GuestAddSaveItem(PPCContext& ctx, uint8_t* base, uint32_t gid, int delta) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = kSaveManagerAddr + kSaveBufOff;
  ctx.r4.u64 = gid;
  ctx.r5.u64 = static_cast<uint64_t>(static_cast<int64_t>(delta));
  __imp__sub_82224B48(ctx, base);
  ctx = saved;
}

// Copies to keep of each item: at least keep_min, and never fewer than the characters that
// have it equipped, or than a character's consumable-slot quantity.
// Stops adding items once the gold would pass the 99,999,999 G cap (the vanilla shop clamps
// gold but still takes the item), so a sale never throws value away; *gold_capped says so.
std::vector<SellLine> BuildSellPlan(PPCContext& ctx, uint8_t* base, int keep_min,
                                    bool* gold_capped = nullptr) {
  std::vector<SellLine> plan;
  if (gold_capped) *gold_capped = false;
  uint64_t room = kGoldMax - std::min(kGoldMax, ReadGold());
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return plan;
  std::vector<int> must_keep(kItemIdEnd, 0);
  for (int cid = 1; cid <= kCharCount; ++cid) {
    const uint32_t base_off = kSaveEquipBaseOff + static_cast<uint32_t>(cid - 1) * 60u;
    for (uint32_t s = 0; s < 15; ++s) {
      const auto* sp = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + base_off + s * 4u);
      const uint32_t gid = sp ? rex::memory::load_and_swap<uint32_t>(sp) : 0u;
      if (gid == 0u || gid >= kItemIdEnd) continue;
      int need = 1;
      if (s == 14) {
        if (const auto* qp = mem->TranslateVirtual<const uint8_t*>(
                kSaveManagerAddr + kSaveSlot14QtyOff + static_cast<uint32_t>(cid - 1))) {
          need = std::max<int>(1, *qp);
        }
      }
      must_keep[gid] += need;
    }
  }
  const auto b = ReadCategoryBounds();
  for (int t = 0; t < 16; ++t) {
    if (!IsSellableCategory(t)) continue;
    for (uint32_t gid = b[static_cast<size_t>(t)];
         gid < b[static_cast<size_t>(t + 1)] && gid < kItemIdEnd; ++gid) {
      const int owned = ReadOwnedCountByGid(gid);
      const int keep = std::max(keep_min, must_keep[gid]);
      if (owned <= keep) continue;
      const int32_t price = GuestItemPrice(ctx, base, gid);
      if (price <= 0) continue;  // not sellable in the vanilla shop either
      const uint32_t unit = static_cast<uint32_t>(price) >> 2;
      if (unit == 0u) continue;
      const int n = static_cast<int>(
          std::min<uint64_t>(static_cast<uint64_t>(owned - keep), room / unit));
      if (n < owned - keep && gold_capped) *gold_capped = true;
      if (n <= 0) continue;
      room -= static_cast<uint64_t>(n) * unit;
      plan.push_back({gid, owned, keep, n, unit});
    }
  }
  return plan;
}

// Bot test bed only: gives 9 of one sellable item of each category and of protected ones.
void SeedSellTestInventory(PPCContext& ctx, uint8_t* base) {
  const auto b = ReadCategoryBounds();
  for (int t : {3, 4, 13, 5, 6, 8, 12}) {
    for (uint32_t gid = b[static_cast<size_t>(t)];
         gid < b[static_cast<size_t>(t + 1)] && gid < kItemIdEnd; ++gid) {
      if (IsSellableCategory(t) && GuestItemPrice(ctx, base, gid) < 4) continue;
      if (!IsSellableCategory(t) && gid == b[static_cast<size_t>(t)]) continue;  // skip id 0
      GuestAddSaveItem(ctx, base, gid, 9);
      REXLOG_INFO("[test] sell seed gid {} type {} owned {}", gid, t, ReadOwnedCountByGid(gid));
      break;
    }
  }
}

// The game's player manager (sub_8245CD58): *0x8291D968 holds 6 player handles at +20; a
// handle's player is at (*(*0x8291D9F0 + 172) + ((handle << 4) & 0xFFFF0)) + 4 when the entry
// there still holds that handle. A player's inventory object is at +2508 (the shop uses it).
int LoadedPlayersForSell(bool log) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return 0;
  int loaded = 0;
  auto rd = [&](uint32_t a) -> uint32_t {
    const auto* p = a ? mem->TranslateVirtual<const uint8_t*>(a) : nullptr;
    return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
  };
  const uint32_t mgr = rd(0x8291D968u);
  const uint32_t tblh = rd(0x8291D9F0u);
  const uint32_t tbl = tblh ? rd(tblh + 172u) : 0u;
  std::string s;
  if (mgr) {
    const uint32_t arr = rd(mgr + 20u);
    for (uint32_t i = 0; i < 6u && arr; ++i) {
      const uint32_t h = rd(arr + i * 4u);
      uint32_t player = 0, inv = 0;
      if (h && tbl) {
        const uint32_t e = tbl + ((h << 4) & 0xFFFF0u);
        if (rd(e) == h) player = rd(e + 4u);
        if (player) inv = rd(player + 2508u);
      }
      if (player) ++loaded;
      s += fmt::format(" [{}] h={:#x} player={:#x} inv={:#x}", i, h, player, inv);
    }
  }
  if (log) REXLOG_INFO("[extras] Sell Extras: player manager {:#x} table {:#x}{}", mgr, tbl, s);
  return loaded;
}

void RunSellExtras(PPCContext& ctx, uint8_t* base, int keep_min, bool test_mode,
                   int64_t test_gold) {
  std::string status;
  if (harmony::stage_flow::IsInStage()) {
    status = "Sell Extras only works on the Make preparations screen.";
  } else if (const int loaded = LoadedPlayersForSell(true); loaded > 0) {
    REXLOG_INFO("[extras] Sell Extras: refused, {} player(s) loaded on this screen", loaded);
    status = "Sell Extras: can't sell right now. Go back to the main menu and open this screen again.";
  } else {
    if (test_mode) SeedSellTestInventory(ctx, base);
    if (test_mode && test_gold >= 0) {
      if (auto* mem = REX_KERNEL_MEMORY()) {
        if (auto* gp = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr + kSaveGoldOff)) {
          rex::memory::store_and_swap<uint32_t>(
              gp, static_cast<uint32_t>(std::min<int64_t>(test_gold, kGoldMax)));
        }
      }
    }
    std::vector<int> before(kItemIdEnd, 0);
    const bool verify = test_mode || harmony::testbot::Active();
    if (verify) for (uint32_t g = 1; g < kItemIdEnd; ++g) before[g] = ReadOwnedCountByGid(g);
    const uint32_t gold_before = ReadGold();

    bool capped = false;
    const auto plan = BuildSellPlan(ctx, base, keep_min, &capped);
    uint64_t gained = 0;
    int pieces = 0;
    for (const auto& line : plan) {
      const int had = ReadOwnedCountByGid(line.gid);
      GuestAddSaveItem(ctx, base, line.gid, -line.sell);
      const int now = ReadOwnedCountByGid(line.gid);
      const int sold = std::max(0, had - now);
      pieces += sold;
      gained += static_cast<uint64_t>(line.unit_gold) * static_cast<uint64_t>(sold);
      REXLOG_INFO("[extras] Sell Extras: gid {} {} -> {} (+{} G each)", line.gid, had, now,
                  line.unit_gold);
    }
    const uint64_t gold_after64 = std::min<uint64_t>(kGoldMax, uint64_t{gold_before} + gained);
    const uint32_t gold_after = static_cast<uint32_t>(gold_after64);
    if (gained > 0u) {
      if (auto* mem = REX_KERNEL_MEMORY()) {
        if (auto* gp = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr + kSaveGoldOff)) {
          rex::memory::store_and_swap<uint32_t>(gp, gold_after);
        }
      }
      if (gold_after >= 1000000u) {
        const PPCContext saved = ctx;
        ctx.r3.u64 = 10;
        sub_82227480(ctx, base);
        ctx = saved;
      }
    }
    REXLOG_INFO("[extras] Sell Extras: sold {} item(s) of {} kind(s) for {} G (gold {} -> {}), keep {}, "
                "prep screen",
                pieces, plan.size(), gained, gold_before, gold_after, keep_min);
    status = pieces > 0 ? "Sold " + std::to_string(pieces) + " item(s) for " +
                              std::to_string(gold_after - gold_before) + " G."
             : capped   ? std::string("Nothing sold: your gold is at the 99,999,999 G cap.")
                        : "Nothing to sell: you have no more than " + std::to_string(keep_min) +
                              " of any sellable item.";
    if (pieces > 0 && capped) status += " Stopped at the 99,999,999 G gold cap; the rest was kept.";

    if (verify) {
      int changed = 0, bad = 0;
      const auto bnd = ReadCategoryBounds();
      for (uint32_t g = 1; g < kItemIdEnd; ++g) {
        const int now = ReadOwnedCountByGid(g);
        if (now == before[g]) continue;
        ++changed;
        int t = 0;
        while (t < 16 && g >= bnd[static_cast<size_t>(t + 1)]) ++t;
        const bool ok = IsSellableCategory(t) && now >= keep_min && now < before[g];
        if (!ok) ++bad;
        REXLOG_INFO("[test] sell changed gid {} type {} {} -> {} {}", g, t, before[g], now,
                    ok ? "ok" : "BAD");
      }
      int over = 0;  // sellable items still above keep without a reason (equipped)
      for (const auto& line : BuildSellPlan(ctx, base, keep_min)) over += line.sell;
      const uint64_t lost = (uint64_t{gold_before} + gained > kGoldMax)
                                ? uint64_t{gold_before} + gained - kGoldMax
                                : 0u;
      REXLOG_INFO("[test] sell result changed={} bad={} left_over={} gold {} -> {} expected {} "
                  "lost={} capped={}",
                  changed, bad, over, gold_before, ReadGold(),
                  std::min<uint64_t>(kGoldMax, uint64_t{gold_before} + gained), lost, capped);
    }
  }
  if (!status.empty()) harmony::notice::Post(status, 4.0);
  std::lock_guard lock(E().mutex);
  E().sell_status = status;
  E().sell_status_at = Clock::now();
  E().sell_plan_valid = false;
  E().sell_scan_requested = true;
  E().sell_test_gold = -1;
  ++E().sell_done_seq;
}

// Called from the "Make preparations" screens' update (game thread, before their own update,
// hooks in stage_flow.cpp): page 40 Single Player prep (sub_8243CE40), page 12 co-op host
// lobby (sub_824077B8), page 13 co-op guest lobby (sub_82405AD0).
void OnSellMenuTick(PPCContext& ctx, uint8_t* base, int page) {
  bool do_sell = false, do_scan = false, sell_seed = false;
  std::vector<std::pair<uint32_t, int>> give;
  int sell_keep = kSellKeepMin;
  int64_t sell_gold = -1;
  {
    std::lock_guard lock(E().mutex);
    const auto now = Clock::now();
    if (now - E().menu_tick > std::chrono::milliseconds(300) || E().menu_page != page) {
      REXLOG_INFO("[extras] Sell Extras: preparations screen open (page {})", page);
      LoadedPlayersForSell(true);
      E().menu_page = page;
      E().sell_scan_requested = true;
      E().sell_armed = false;
    }
    E().menu_tick = now;
    give.swap(E().test_give);
    if (now - E().sell_plan_at >= std::chrono::milliseconds(500)) E().sell_scan_requested = true;
    do_sell = E().sell_requested;
    do_scan = E().sell_scan_requested;
    sell_seed = E().sell_test_seed && do_sell;
    sell_gold = E().sell_test_gold;
    sell_keep = std::max(kSellKeepMin, E().sell_keep);
    if (do_sell) {
      E().sell_requested = false;
      E().sell_test_seed = false;
    }
    E().sell_scan_requested = false;
  }
  for (const auto& [gid, count] : give) {
    GuestAddSaveItem(ctx, base, gid, count);
    REXLOG_INFO("[test] give gid {} ({}): owned {}", gid, TestDescribeItem(gid), ReadOwnedCountByGid(gid));
  }
  if (do_sell) {
    RunSellExtras(ctx, base, sell_keep, sell_seed, sell_gold);
    do_scan = true;
  }
  if (do_scan) {
    bool capped = false;
    auto plan = BuildSellPlan(ctx, base, sell_keep, &capped);
    std::lock_guard lock(E().mutex);
    E().sell_plan = std::move(plan);
    E().sell_plan_capped = capped;
    E().sell_plan_valid = true;
    E().sell_plan_at = Clock::now();
  }
}

bool SellMenuOpenLocked() {
  return E().menu_tick != Clock::time_point{} &&
         Clock::now() - E().menu_tick <= std::chrono::milliseconds(300);
}

std::string SellHotkeyName() {
  std::string k = rex::cvar::GetFlagByName("bind_sell_extras");
  return k.empty() ? std::string("F12") : k;
}

// ---- Main Loop Heartbeat (called every frame in BOTH menus & stages) -----------

// Fills a character's colour texture again from its (rewritten) .COL, the way sub_823CBD10 did
// at boot: convert all 4096 entries into a 16 KB buffer, then sub_826163F0(handle, 1, 1,
// {pitch 16384, 16384, buffer}) copies it into the texture. sub_826163F0 takes and drops its
// own reference on the handle (sub_826153B0 / sub_82616180); sub_82616180 is a release, so it
// is not called again here. A handle that was freed fails the table check (generation bits)
// and is skipped. Game thread only (guest calls on the caller's stack, like loadout validation).
void UploadColTexture(PPCContext& ctx, uint8_t* base, int cid, const uint8_t* pals, uint32_t handle,
                      uint32_t mode, uint32_t& buf) {
  constexpr uint32_t kTexBytes = 4096u * 4u;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;
  if (buf == 0u) {
    const auto* alloc_p = mem->TranslateVirtual<const uint8_t*>(0x828F57A4u);  // lis -32113 + 22392 + 44 (sub_823CBD10)
    const uint32_t allocator = alloc_p ? rex::memory::load_and_swap<uint32_t>(alloc_p) : 0u;
    // Sanity: an allocator object starts with a vtable pointer into the game's image.
    const auto* vt_p = allocator ? mem->TranslateVirtual<const uint8_t*>(allocator) : nullptr;
    const uint32_t vtable = vt_p ? rex::memory::load_and_swap<uint32_t>(vt_p) : 0u;
    if (vtable < 0x82000000u || vtable >= 0x83000000u) {
      static std::atomic<bool> warned{false};
      if (!warned.exchange(true)) {
        REXLOG_WARN("[extras] palette: game allocator not found ({:08X} / {:08X}); colours show after a restart",
                    allocator, vtable);
      }
      return;
    }
    const PPCContext saved = ctx;
    ctx.r3.u64 = allocator;
    ctx.r4.u64 = kTexBytes + 16u;
    ctx.r5.u64 = 0;
    __imp__sub_825FC4B0(ctx, base);
    buf = ctx.r3.u32;
    ctx = saved;
    if (!buf) {
      REXLOG_WARN("[extras] palette: no memory to refresh {}'s colours", kCharNames[cid]);
      return;
    }
  }
  // Texture table *(0x8291CF84): 116-byte entries, +0 = the handle while it is alive,
  // +14 / +15 nonzero (sub_826163F0 checks the same before copying).
  const auto* tbl_p = mem->TranslateVirtual<const uint8_t*>(0x8291CF84u);
  const uint32_t tbl = tbl_p ? rex::memory::load_and_swap<uint32_t>(tbl_p) : 0u;
  const auto* entry = tbl ? mem->TranslateVirtual<const uint8_t*>(tbl + (handle & 0x7FFFu) * 116u)
                          : nullptr;
  if (!entry || rex::memory::load_and_swap<uint32_t>(entry) != handle || !entry[14] || !entry[15]) {
    static std::atomic<int> warned{0};
    if (warned.fetch_add(1) < 20) {
      REXLOG_WARN("[extras] palette: {}'s colour texture {:08X} is gone; colours show after a restart",
                  kCharNames[cid], handle);
    }
    return;
  }
  auto* out = mem->TranslateVirtual<uint8_t*>(buf);
  if (!out) return;
  for (uint32_t i = 0; i < 4096u; ++i) ConvertColEntry(pals + i * 4u, mode, out + i * 4u);
  rex::memory::store_and_swap<uint32_t>(out + kTexBytes + 0, kTexBytes);  // pitch
  rex::memory::store_and_swap<uint32_t>(out + kTexBytes + 4, kTexBytes);
  rex::memory::store_and_swap<uint32_t>(out + kTexBytes + 8, buf);        // source
  const PPCContext saved = ctx;
  ctx.r3.u64 = handle;
  ctx.r4.u64 = 1;
  ctx.r5.u64 = 1;
  ctx.r6.u64 = buf + kTexBytes;
  __imp__sub_826163F0(ctx, base);
  ctx = saved;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 200) {
    REXLOG_INFO("[extras] palette: refreshed {}'s colour texture", kCharNames[cid]);
  }
}

void FlushColTextures(PPCContext& ctx, uint8_t* base) {
  struct Job {
    int cid;
    uint32_t handle, mode, buf;
    std::vector<uint8_t> pals;
  };
  std::vector<Job> jobs;
  {
    std::lock_guard lock(E().mutex);
    for (int cid = 1; cid <= kCharCount; ++cid) {
      auto& live = E().live_col[cid];
      if (!live.upload_pending) continue;
      live.upload_pending = false;
      if (!live.ptr || live.gone || !live.tex_handle) continue;
      Job j{cid, live.tex_handle, live.tex_mode, live.upload_buf, {}};
      j.pals.assign(live.ptr + kColPalOffset, live.ptr + kColFileSize);
      jobs.push_back(std::move(j));
    }
  }
  for (auto& j : jobs) {
    UploadColTexture(ctx, base, j.cid, j.pals.data(), j.handle, j.mode, j.buf);
    std::lock_guard lock(E().mutex);
    E().live_col[j.cid].upload_buf = j.buf;
  }
}

void OnMainLoopTick(PPCContext& ctx, uint8_t* base) {
  int validate_cid = 0;
  bool should_bcast_palette = false;
  bool should_bcast_rush = false;
  int advance_ch = 0;
  bool advance_hard = false;
  int advance_tier = -1;  // Endless: the tier (loot) the next wave launches on
  bool advance_skip_lobby = false;
  int restore_tier = -1;  // an Endless run just ended here: Expansion tier back to its pre-run value
  // The loaded stage, for Endless scaling (read outside our lock: mod_tiers/stage_flow locks).
  const bool stage_loaded = harmony::stage_flow::IsInStage();
  const int stage_ch = harmony::stage_flow::CurrentStageChapter();
  const int stage_tier = !stage_loaded || !harmony::stage_flow::CurrentStageIsHard()
                             ? 0
                             : 1 + std::clamp(harmony::mod_tiers::ActiveHardTierLevel(), 0, 2);

  harmony::party_scale::Worn worn{};
  for (int slot = 0; stage_loaded && slot < 6; ++slot) {
    const auto w = harmony::party_scale::WornBy(base, slot);
    if (w.local) worn = w;
    static std::array<harmony::party_scale::Worn, 6> seen{};
    if (harmony::testbot::Active() && w.outfit >= 0 && !(w == seen[slot])) {
      seen[slot] = w;
      REXLOG_INFO("[test] worn slot {}: character {} outfit {} local {}", slot, w.char_id, w.outfit, w.local);
    }
  }

  {
    std::lock_guard lock(E().mutex);
    const auto now = Clock::now();
    if (!(worn == E().worn)) {
      E().worn = worn;
      E().last_col_refresh = {};  // recolour now, and tell the party
      E().last_palette_bcast = {};
      if (worn.outfit >= 0 && worn.char_id >= 1 && worn.char_id <= kCharCount &&
          worn.outfit != ReadCharColorSlot(worn.char_id)) {
        REXLOG_INFO("[extras] palette: you play {} in Color {} here (your save has Color {}, a teammate wears it)",
                    kCharNames[worn.char_id], worn.outfit + 1, ReadCharColorSlot(worn.char_id) + 1);
      }
    }
    if (E().pending_validate_char_id >= 1 && E().pending_validate_char_id <= kCharCount) {
      validate_cid = E().pending_validate_char_id;
      E().pending_validate_char_id = 0;
    }

    if (std::chrono::duration<double>(now - E().last_col_refresh).count() >= 0.5) {
      E().last_col_refresh = now;
      RefreshLiveCsrSheetsLocked();
      RefreshLiveColPalettesLocked();
    }

    if (harmony::netplay::online::Connected()) {
      if (E().palettes_sync_enabled &&
          std::chrono::duration<double>(now - E().last_palette_bcast).count() >= 3.0) {
        E().last_palette_bcast = now;
        should_bcast_palette = true;
      }
      if ((E().rush.active || E().rush.finished) && !E().rush.is_remote_mirror &&
          harmony::netplay::sessions::IsHosting() &&
          std::chrono::duration<double>(now - E().last_rush_bcast).count() >= 0.5) {
        E().last_rush_bcast = now;
        should_bcast_rush = true;
      }
    }

    // The host's run ends here once we are no longer that host's guest (left the room, or host now):
    // nobody sends its end any more, and its wave must not scale our next stage.
    if (E().rush.is_remote_mirror && (harmony::netplay::sessions::CurrentSessionId() == 0u ||
                                      harmony::netplay::sessions::IsHosting())) {
      auto& r = E().rush;
      if (r.active) REXLOG_INFO("[extras] Left the host's {} run", r.endless ? "Endless" : "Boss Rush");
      if (r.active && r.endless) {
        harmony::endless::OnRunEnded(MakeRunSummary(r, "you left the host's room"));
      }
      r.is_remote_mirror = r.active = r.finished = r.endless = false;
      r.wave = 0;
      r.tier_mode = r.tier_pick;
    }

    // Endless scaling: this machine's own run, or the host's (mirrored while connected).
    {
      const auto& r = E().rush;
      const bool live = r.endless && r.active && !r.finished &&
                        (!r.is_remote_mirror || harmony::netplay::online::Connected());
      // While a wave's stage loads (state < 11) it is not flagged yet, so stage_tier reads Normal and
      // the first enemies were scaled for a Normal stage (x3.33 at wave 3 on a Hard start) until it
      // settled. The wave launches on the run's loot tier, so scale for that until it is flagged.
      const int tier = (live && !stage_loaded) ? std::clamp(r.tier_mode, 0, 3) : stage_tier;
      harmony::endless::SetScaling(live ? std::max(1, r.wave) : 0, stage_ch, tier, r.endless_start_tier);
      harmony::crush_scale::SetStage(stage_ch, tier, live ? std::max(1, r.wave) : 0, r.endless_start_tier);
    }

    // Endless over: the summary HUD clears itself after kEndlessOverHudTime (the host tells the
    // party, which also hides it on its own clock), and the Difficulty goes back to Hard.
    if (E().rush.endless && E().rush.finished && !E().rush.active && !E().rush.is_remote_mirror &&
        now - E().rush.endless_over_at >= kEndlessOverHudTime) {
      E().rush.finished = false;
      should_bcast_rush = true;
    }
    if (E().rush.pending_restore_tier) {
      E().rush.pending_restore_tier = false;
      restore_tier = E().rush.pre_run_hard_tier;
      E().rush.pre_run_hard_tier = -1;
    }

    // Boss Rush auto-advance on Results screen
    if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror &&
        E().rush.pending_auto_advance && now >= E().rush.auto_advance_at &&
        harmony::stage_flow::IsOnResultsScreen()) {
      E().rush.pending_auto_advance = false;
      advance_ch = E().rush.current_ch;
      advance_hard = (E().rush.tier_mode > 0);
      advance_skip_lobby = E().rush.skip_lobby;
      if (E().rush.endless) advance_tier = E().rush.tier_mode;
    }
  }

  if (validate_cid > 0) {
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = kSaveManagerAddr + kSaveBufOff;
    ctx.r4.u64 = static_cast<uint64_t>(validate_cid);
    __imp__sub_82224DD0(ctx, base);
    ctx = saved_ctx;
    REXLOG_INFO("[extras] Validated applied loadout for {} (char_id={})",
                kCharNames[validate_cid], validate_cid);
  }

  if (should_bcast_palette) {
    BroadcastLocalPalette();
  }

  FlushColTextures(ctx, base);

  if (should_bcast_rush) {
    std::lock_guard lock(E().mutex);
    BroadcastBossRushStateLocked(E());
  }

  if (restore_tier >= 0 && restore_tier <= 2) {
    harmony::mod_tiers::SetSelectedTier(static_cast<harmony::mod_tiers::HardTier>(restore_tier));
  }

  if (advance_ch >= 1 && advance_ch <= 11) {
    if (advance_tier >= 1) {
      // Endless loot step: the next wave's stage loads on this tier (host-synced like a lobby pick;
      // a tier the host hasn't unlocked yet stays at the highest unlocked one).
      const int applied = ApplyRushTier(advance_tier);
      if (applied != advance_tier) {
        std::lock_guard lock(E().mutex);
        E().rush.tier_mode = applied;
        E().rush.endless_tier_cap = std::min(E().rush.endless_tier_cap, applied);
        BroadcastBossRushStateLocked(E());
      }
    }
    harmony::stage_flow::RequestAdvanceToChapter(advance_ch, advance_hard, advance_skip_lobby);
  }
  harmony::endless::Tick();
  harmony::cards::OnMainLoopTick();
  harmony::menu_modes::OnMainLoopTick();
  harmony::voice_language::OnMainLoopTick(base);
  harmony::skill_levels::OnMainLoopTick(base);
  harmony::sorin_slot::OnMainLoopTick(base);
  harmony::achievements::OnMainLoopTick(ctx, base);
}

// ---- Boss Rush exclusives (called from mod_tiers.cpp) --------------------------

uint32_t RollBossRushExclusive() {
  namespace rl = harmony::rush_loot;
  // Enough for a teammate's late press: the host's "finished" can arrive before our own chest opens.
  constexpr auto kLateChest = std::chrono::seconds(10);
  rl::Situation at;
  at.chapter = harmony::stage_flow::CurrentStageChapter();
  // What the stage really runs on: the run's own pick may have fallen back to an unlocked tier.
  at.tier = harmony::mod_tiers::InGameIsHard() ? 1 + static_cast<int>(harmony::mod_tiers::EffectiveTier()) : 0;
  at.char_id = ReadActiveCharId();

  static std::mt19937_64 rng{std::random_device{}()};
  std::lock_guard lock(E().mutex);
  auto& r = E().rush;
  at.rush = r.active || (r.finished && Clock::now() - r.ended_at < kLateChest);
  at.endless = r.endless;
  for (int i = 0; i < rl::kExclusiveCount; ++i) {
    const auto& x = rl::kExclusives[i];
    const uint32_t gid = ToGlobalItemId(x.item_type, x.item_id);
    at.owned = ReadOwnedCountByGid(gid);
    if (gid == 0u || (r.exclusives_rolled & (1u << i)) || !rl::Eligible(x, at)) continue;
    r.exclusives_rolled |= 1u << i;
    const uint32_t roll = std::uniform_int_distribution<uint32_t>(0, 9999)(rng);
    const bool hit = rl::Hits(x, roll);
    REXLOG_INFO("[mod] Boss Rush exclusive: {} rolled {} (needs below {}){}",
                LookupItemNameLocked(E(), x.item_type, x.item_id), roll, x.per_10000, hit ? ": DROP" : "");
    if (hit) return gid;
  }
  return 0;
}

// ---- Stage Lifecycle Events (called from stage_flow.cpp) -----------------------

void BroadcastChestPress(uint32_t chest_type, int x, int y) {
  if (!harmony::netplay::online::Connected()) return;
  ChestPressPacket pkt{};
  Stamp(pkt, kPktChestPress);
  pkt.chest_type = static_cast<uint8_t>(chest_type);
  pkt.x = x;
  pkt.y = y;
  const std::string tag = harmony::netplay::Gamertag();
  CopyName(pkt.player_name, tag);
  BroadcastNetBytes(&pkt, sizeof(pkt));
}

void RequestBossDownRevive() {
  std::lock_guard lock(E().mutex);
  E().boss_down_at = Clock::now();
}

void OnStageLifecycleEvent(int event_type, int chapter, bool /*is_hard*/, int end_reason) {
  harmony::cards::OnStageChange(event_type == 2 || event_type == 3);
  std::string toast;
  {
    std::lock_guard lock(E().mutex);
    const auto now = Clock::now();
    if (event_type == 1) {
      E().loot_stage_counts.clear();
    } else if ((event_type == 2 || event_type == 3) && !E().loot_stage_counts.empty()) {
      // One line per stage: shows whether every teammate's pulls reached us.
      std::string summary;
      for (const auto& [who, n] : E().loot_stage_counts) {
        if (!summary.empty()) summary += ", ";
        summary += who + " " + std::to_string(n);
      }
      REXLOG_INFO("[extras] Loot this stage (Chapter {}): {}", chapter, summary);
      E().loot_stage_counts.clear();
    }
    if (event_type == 1) {
      // Entered active gameplay (stage_state == 11)
      E().in_skeleton = false;
      E().was_skeleton_prev = false;
      E().skeleton_kills = 0;
      E().skeleton_elapsed_sec = 0.0f;
      harmony::endless::OnStageStarted();
      if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror) {
        if (chapter >= 1 && chapter <= 11) {
          E().rush.current_ch = chapter;
        }
        E().rush.split_start = now;
        if (E().rush.auto_warp || E().rush.endless) {  // Endless always starts at the boss
          E().rush.pending_auto_warp = true;
          E().rush.auto_warp_at = now + std::chrono::milliseconds(1500);
        }
      }
    } else if (event_type == 2) {
      // Boss cleared!
      if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror &&
          chapter >= 1 && chapter <= 11) {
        const uint32_t split_ms = MsSince(E().rush.split_start, now);
        E().rush.splits_ms[chapter - 1] = split_ms;
        if (E().rush.endless) {
          // Endless: the route loops and the next boss is a wave stronger.
          const int beaten = std::max(1, E().rush.wave);
          E().rush.wave = beaten + 1;
          E().rush.current_ch = harmony::endless::core::RandomChapter(RushRng()(), chapter, E().rush.start_ch,
                                                                       E().rush.end_ch);
          const int prev_tier = E().rush.tier_mode;
          E().rush.tier_mode = std::max(
              prev_tier, std::min(E().rush.endless_tier_cap,
                                  harmony::endless::core::LootTier(E().rush.wave, E().rush.endless_start_tier)));
          char mult[96];
          std::snprintf(mult, sizeof(mult), " (enemies x%.2f HP, x%.2f damage)",
                        harmony::endless::core::HpMult(E().rush.wave),
                        harmony::endless::core::AtkMult(E().rush.wave));
          toast = "Wave " + std::to_string(beaten) + ": " + kBossWarps[chapter].boss_name + " defeated in " +
                  FormatTimerMs(split_ms) + "! Wave " + std::to_string(E().rush.wave) + ": " +
                  kChapterNames[E().rush.current_ch] + mult;
          if (E().rush.tier_mode > prev_tier) {
            toast += std::string(". LOOT UP: ") + kTierModeNames[E().rush.tier_mode] + " drops!";
          }
          REXLOG_INFO("[mod] Endless: wave {} cleared (Chapter {} in {} ms), next wave {} is Chapter {}", beaten,
                      chapter, split_ms, E().rush.wave, E().rush.current_ch);
          BroadcastBossRushStateLocked(E());
        } else if (chapter >= E().rush.end_ch) {
          const uint32_t total_ms = MsSince(E().rush.run_start, now);
          E().rush.finished = true;
          E().rush.active = false;
          E().rush.ended_at = now;
          E().rush.frozen_total_ms = total_ms;
          E().rush.frozen_split_ms = split_ms;
          // Record Personal Best!
          bool is_pb = false;
          if (uint32_t* pb = PbFor(E().rush, E().rush.start_ch, E().rush.end_ch, E().rush.tier_mode);
              pb && (*pb == 0 || total_ms < *pb)) {
            *pb = total_ms;
            is_pb = true;
          }
          if (is_pb) SaveExtrasConfigLocked(E());
          toast = "BOSS RUSH COMPLETE! Total: " + FormatTimerMs(total_ms) +
                  (is_pb ? " (NEW PB!)" : "") + " | Deaths: " + std::to_string(E().rush.deaths);
          BroadcastBossRushStateLocked(E());
        } else {
          E().rush.current_ch = chapter + 1;
          toast = std::string(kBossWarps[chapter].boss_name) + " defeated in " +
                  FormatTimerMs(split_ms) + "! Next: " + kChapterNames[E().rush.current_ch];
          BroadcastBossRushStateLocked(E());
        }
      }
    } else if (event_type == 3 && E().rush.endless && E().rush.active && !E().rush.is_remote_mirror &&
               !harmony::stage_flow::LastStageEndedByMod()) {
      // Endless: a stage that fails (wipe, time-out, quitting it) ends the run. Stages the mod
      // ends itself (Skip, F5 restart, return to lobby) don't.
      toast = EndEndlessRunLocked(E(), "the stage failed");
    } else if (event_type == 4 && end_reason == 2) {
      // Entered Post-Boss Results after Boss Clear -> schedule Boss Rush auto-advance!
      if (E().rush.active && !E().rush.finished && !E().rush.is_remote_mirror &&
          (E().rush.auto_advance || E().rush.endless)) {
        E().rush.pending_auto_advance = true;
        E().rush.auto_advance_at = now + std::chrono::milliseconds(1400);
      }
    }
  }

  if (!toast.empty()) {
    harmony::notice::Post(std::move(toast), 6.0);
  }
}

void CycleLootFeedPlayerHotkey() {
  std::string shown;
  {
    std::lock_guard lock(E().mutex);
    std::vector<std::string> players;
    const std::string me = OwnName(harmony::netplay::Gamertag());
    players.push_back(me);
    for (const auto& e : E().loot_history) {
      if (std::find(players.begin(), players.end(), e.player) == players.end()) {
        players.push_back(e.player);
      }
    }
    for (const auto& t : E().loot_toasts) {
      if (std::find(players.begin(), players.end(), t.player) == players.end()) {
        players.push_back(t.player);
      }
    }
    // Order: All -> players[0] -> players[1] -> ... -> All
    if (E().loot_feed_player.empty()) {
      E().loot_feed_player = players.front();
    } else {
      auto it = std::find(players.begin(), players.end(), E().loot_feed_player);
      if (it == players.end() || std::next(it) == players.end()) {
        E().loot_feed_player.clear();
      } else {
        E().loot_feed_player = *std::next(it);
      }
    }
    shown = E().loot_feed_player.empty() ? "All players" : E().loot_feed_player;
  }
  harmony::notice::Post("Loot feed: " + shown + " (F1 to switch)", 2.5);
}

void WarpToBossHotkey() {
  if (!harmony::stage_flow::IsInStage()) {
    harmony::notice::Post("Boss Warp is only available inside an active chapter.", 3.0);
    return;
  }
  const bool solo = harmony::stage_flow::CurrentStageIsSolo();
  const bool host = harmony::netplay::sessions::IsHosting();
  if (!solo && !host) {
    harmony::notice::Post("Only the Host can warp the party to the boss.", 3.0);
    return;
  }
  const int ch = harmony::stage_flow::CurrentStageChapter();
  if (ch < 1 || ch > 11) return;
  bool use_alt = false;
  {
    std::lock_guard lock(E().mutex);
    use_alt = !E().rush.warp_into_arena;
  }
  TriggerBossWarpInternal(ch, use_alt, !solo);
}

// ================================================================================
// F6 Tab #1: LootTab (In-Game Drop Table Viewer + Live Co-op Loot Feed)
// ================================================================================

// ---- Wishlist & farm planner (v3.2, local only) ---------------------------------
// Items ticked in the Loot viewer's Wish column. The planner ranks where to farm them for one
// character from the catalog's per-character chest rows (wishlist_core.h); drops of a wished item
// (yours or a teammate's from the loot feed) always pop up in the feed, marked WISHLIST.

// Highest tier the planner ranks: the tiers this profile can start (or all with the option on).
int WishlistMaxModeLocked(const ExtrasState& s) {
  if (s.wishlist_locked_tiers || harmony::mod_tiers::FreePlayUnlockAll()) return 3;
  if (harmony::mod_tiers::IsLegendUnlocked()) return 3;
  if (harmony::mod_tiers::IsHardPlusUnlocked()) return 2;
  if (harmony::mod_tiers::IsHardUnlockedInSave()) return 1;
  return 0;
}

// The character the planner and the viewer plan for (the viewer's Character pick).
int WishlistCharLocked(const ExtrasState& s) {
  if (s.loot_viewer_char >= 1 && s.loot_viewer_char <= kCharCount) return s.loot_viewer_char;
  const int live = ReadActiveCharId();
  return (live >= 1 && live <= kCharCount) ? live : 1;
}

std::vector<harmony::wishlist::SourceRow> WishlistRowsLocked(const ExtrasState& s, int char_id) {
  std::vector<harmony::wishlist::SourceRow> rows;
  for (const auto& d : s.char_drops) {
    if (d.char_id != char_id) continue;
    const uint64_t key = ItemKey(d.item_type, d.item_id);
    if (!s.wishlist.count(key)) continue;
    rows.push_back({d.chapter, d.mode, d.chest_class, key, d.chests_with_item, d.c_min, d.c_max});
  }
  return rows;
}

std::string FormatSourceShort(const harmony::wishlist::SourceRow& r) {
  char buf[160];
  const double per_clear = harmony::wishlist::ExpectedPerRun(r);
  const double clears = harmony::wishlist::ClearsForOne(per_clear);
  const std::string chance = (r.c_min == r.c_max)
                                 ? fmt::format("{:.2f}%", r.c_max / 100.0)
                                 : fmt::format("{:.2f}-{:.2f}%", r.c_min / 100.0, r.c_max / 100.0);
  std::snprintf(buf, sizeof(buf), "Ch%d %s, %s chest%s: %s each, about 1 per %.0f clear%s", r.chapter,
                kTierModeNames[std::clamp(r.mode, 0, 3)], ChestClassName(r.chest_class),
                r.chests == 1 ? "" : fmt::format(" x{}", r.chests).c_str(), chance.c_str(),
                std::max(1.0, clears), clears <= 1.0 ? "" : "s");
  return buf;
}

// The tick box in the Loot viewer's Wish column. Returns true when the list changed.
bool WishCell(ExtrasState& s, int item_type, int item_id, int row) {
  if (item_type <= 1) return false;  // gold
  const uint64_t key = ItemKey(item_type, item_id);
  bool on = s.wishlist.count(key) != 0;
  ImGui::PushID(row);
  const bool changed = ImGui::Checkbox("##wish", &on);
  ImGui::PopID();
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(on ? "On your wishlist (F6 > Loot > Wishlist & Farm Planner)"
                         : "Add to your wishlist: the planner shows where to farm it, and the loot\n"
                           "feed always pops it up, marked WISHLIST, when you or a teammate gets it.");
  }
  if (!changed) return false;
  if (on) {
    s.wishlist.insert(key);
  } else {
    s.wishlist.erase(key);
  }
  return true;
}

const harmony::rush_loot::Exclusive* FindBossRushExclusive(int item_type, int item_id) {
  for (const auto& x : harmony::rush_loot::kExclusives) {
    if (x.item_type == item_type && x.item_id == item_id) return &x;
  }
  return nullptr;
}

std::string FormatBossRushSource(const harmony::rush_loot::Exclusive& x) {
  char chance[16];
  std::snprintf(chance, sizeof(chance), "%.2f%%", x.per_10000 / 100.0f);
  return std::string("Boss Rush, ") + kTierModeNames[x.min_tier] + ": " + kChapterNames[x.chapter] + ", " + chance;
}

void DrawWishlistPlannerLocked() {
  auto& s = E();
  char header[96];
  std::snprintf(header, sizeof(header), "Wishlist & Farm Planner (%zu item%s)###wishlist_hdr",
                s.wishlist.size(), s.wishlist.size() == 1 ? "" : "s");
  if (!ImGui::CollapsingHeader(header, s.wishlist.empty() ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) {
    return;
  }
  if (!s.catalog_loaded || s.char_drops.empty()) {
    ImGui::TextDisabled("Needs the loot catalog (game/assets/data/hrmod/loot_catalog.tsv).");
    return;
  }
  if (s.wishlist.empty()) {
    ImGui::TextWrapped(
        "Tick the Wish box next to any item in the Drop Table Viewer below. The planner then shows "
        "the best chapter, tier and chest to farm each one for your character, ranks the stages "
        "for your whole list, and the loot feed always pops up a wished item (yours or a "
        "teammate's) marked WISHLIST.");
    return;
  }

  // The catalog lists the unshuffled game: with the Loot Randomizer on, its chests hand out other
  // items, so the planner would point at the wrong places. Wished drops still pop up in the feed.
  {
    int rando_mode = 0;
    uint32_t rando_seed = 0;
    harmony::mod_tiers::EffectiveRando(&rando_mode, &rando_seed);
    if (rando_mode != 0) {
      ImGui::TextWrapped(
          "The Loot Randomizer is on, so chests give shuffled items and the farm planner is paused "
          "(the loot feed still marks wished drops WISHLIST). Turn the randomizer off to plan.");
      return;
    }
  }

  bool dirty = false;
  if (ImGui::Checkbox("Plan for online co-op##wl", &s.wishlist_online)) dirty = true;
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Online every blue chest gives Water of Life (base game rule), so blue chests\n"
                      "are left out. Untick to plan solo runs.");
  }
  ImGui::SameLine();
  if (ImGui::Checkbox("Include locked tiers##wl", &s.wishlist_locked_tiers)) dirty = true;
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Also rank Hard / Hard+ / Legend before you have unlocked them\n"
                      "(a host with the tier can still take you there).");
  }

  const int char_id = WishlistCharLocked(s);
  const int max_mode = WishlistMaxModeLocked(s);
  const auto rows = WishlistRowsLocked(s, char_id);
  ImGui::TextDisabled("For %s (the Character pick below), chests only, solo luck. Up to %s.",
                      kCharNames[char_id], kTierModeNames[max_mode]);

  std::set<uint64_t> still_needed;
  uint64_t remove_key = 0;
  if (ImGui::BeginTable("##wish_tbl", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
    ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthFixed, 170.0f);
    ImGui::TableSetupColumn("Owned", ImGuiTableColumnFlags_WidthFixed, 56.0f);
    ImGui::TableSetupColumn("Best place to farm", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 74.0f);
    ImGui::TableHeadersRow();
    int row = 0;
    for (const uint64_t key : s.wishlist) {
      const int itype = static_cast<int>(key >> 32);
      const int iid = static_cast<int>(key & 0xFFFFFFFFull);
      int rarity = 2;
      const std::string name = LookupItemNameLocked(s, itype, iid, &rarity);
      const int owned = ReadOwnedCountByGid(ToGlobalItemId(itype, iid)), full = FullStack(itype, iid);
      if (owned < full) still_needed.insert(key);
      const auto best = harmony::wishlist::BestSources(rows, key, s.wishlist_online, max_mode, 3);

      ImGui::PushID(row++);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      harmony::special_items::Name(name, LootTabColor(rarity), harmony::special_items::IsSpecial(itype, iid));
      ImGui::TableNextColumn();
      if (owned >= full) {
        ImGui::TextColored(ImVec4(0.38f, 0.96f, 0.48f, 1.0f), "%d/%d MAX", full, full);
      } else if (owned >= 0) {
        ImGui::Text("%d/%d", owned, full);
      } else {
        ImGui::TextDisabled("--");
      }
      ImGui::TableNextColumn();
      const auto* rush_only = FindBossRushExclusive(itype, iid);
      if (rush_only != nullptr) {
        ImGui::TextUnformatted(FormatBossRushSource(*rush_only).c_str());
      } else if (best.empty()) {
        ImGui::TextDisabled("No chest gives %s this item%s", kCharNames[char_id],
                            max_mode < 3 ? " on the tiers you have" : "");
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Enemy drops aren't planned here. Pick another Character below, tick\n"
                            "Include locked tiers, or untick Plan for online co-op for solo blue chests.");
        }
      } else {
        ImGui::TextUnformatted(FormatSourceShort(best[0]).c_str());
        if (best.size() > 1 && ImGui::IsItemHovered()) {
          std::string tip = "Next best:";
          for (size_t i = 1; i < best.size(); ++i) tip += "\n" + FormatSourceShort(best[i]);
          ImGui::SetTooltip("%s", tip.c_str());
        }
      }
      ImGui::TableNextColumn();
      if (!best.empty() && ImGui::SmallButton("Show")) {
        s.loot_viewer_follow_stage = false;
        s.loot_viewer_chapter = best[0].chapter;
        s.loot_viewer_mode = best[0].mode;
        s.loot_viewer_class_filter = -1;
        s.loot_viewer_missing_only = false;  // an item owned in full would stay hidden
        std::snprintf(s.loot_viewer_search, sizeof(s.loot_viewer_search), "%s", name.c_str());
      }
      ImGui::SameLine(0.0f, 4.0f);
      if (ImGui::SmallButton("x")) remove_key = key;
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove from the wishlist");
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (remove_key != 0) {
    s.wishlist.erase(remove_key);
    dirty = true;
  }

  const auto stages = harmony::wishlist::RankStages(rows, still_needed, s.wishlist_online, max_mode, 5);
  if (still_needed.empty()) {
    ImGui::TextColored(ImVec4(0.38f, 0.96f, 0.48f, 1.0f), "You own all copies of every wished item.");
  } else if (stages.empty()) {
    ImGui::TextDisabled("No stage has a chest with the items you still need for %s.", kCharNames[char_id]);
  } else {
    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.38f, 1.0f), "Best stages for what you still need:");
    for (size_t i = 0; i < stages.size(); ++i) {
      const auto& st = stages[i];
      ImGui::Text("%zu. %s on %s: %.2f wished drops per clear (%d of %zu item%s)", i + 1,
                  kChapterNames[std::clamp(st.chapter, 0, 11)], kTierModeNames[std::clamp(st.mode, 0, 3)],
                  st.expected, st.items, still_needed.size(), still_needed.size() == 1 ? "" : "s");
    }
  }
  if (dirty) SaveExtrasConfigLocked(s);
}

// The Owned column of the loot tables.
void OwnedCell(int item_type, int local_id, int owned) {
  const int full = FullStack(item_type, local_id);
  if (item_type == 1) {
    ImGui::TextDisabled("Gold");
  } else if (owned < 0) {
    ImGui::TextDisabled("--");
  } else if (owned >= full) {
    ImGui::TextColored(ImVec4(0.38f, 0.96f, 0.48f, 1.0f), "%d/%d MAX", full, full);
  } else if (owned > 0) {
    ImGui::TextColored(ImVec4(0.95f, 0.90f, 0.60f, 1.0f), "%d/%d", owned, full);
  } else {
    ImGui::TextDisabled("0/%d", full);
  }
}

// Special items that no chest's own table has (any chapter, tier or character), for a character who can
// use them. An item leaves this list by itself once the catalog has a drop for it.
void DrawNoDropItemsLocked(int char_id, const std::string& needle) {
  if (char_id < 1) return;
  for (const auto& item : harmony::special_items::All()) {
    if (!((item.char_mask >> (char_id - 1)) & 1u)) continue;
    const auto same = [&](const auto& d) {
      return d.item_type == item.item_type && d.item_id == item.local_id;
    };
    if (!E().item_meta.count(ItemKey(item.item_type, item.local_id)) ||
        std::any_of(E().char_drops.begin(), E().char_drops.end(), same) ||
        std::any_of(E().drops.begin(), E().drops.end(), same)) {
      continue;
    }
    int stars = 0;
    const std::string name = LookupItemNameLocked(E(), item.item_type, item.local_id, &stars);
    if (!needle.empty() && ToLowerStr(name).find(needle) == std::string::npos) continue;
    const int owned = ReadOwnedCountByGid(ToGlobalItemId(item.item_type, item.local_id));
    if (E().loot_viewer_missing_only && owned >= FullStack(item.item_type, item.local_id)) continue;
    harmony::special_items::Name(name, LootTabColor(stars), true);
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(LootTabColor(stars), "(%d*)", stars);
    ImGui::SameLine(0.0f, 8.0f);
    const auto* rush_only = FindBossRushExclusive(item.item_type, item.local_id);
    ImGui::TextDisabled("%s. Owned:", rush_only ? "Boss Rush only, see the Boss Rush tab" : "No drop location yet");
    ImGui::SameLine(0.0f, 4.0f);
    OwnedCell(item.item_type, item.local_id, owned);
  }
}

// The Character pick, shared by both Loot sub-tabs. Returns the character shown (1..kCharCount).
int LootCharacterComboLocked(ExtrasState& s) {
  const int shown = WishlistCharLocked(s);
  ImGui::SetNextItemWidth(170.0f);
  const std::string preview = s.loot_viewer_char == 0 ? std::string("Me (") + kCharNames[shown] + ")"
                                                      : std::string(kCharNames[shown]);
  if (ImGui::BeginCombo("Character##lt_char", preview.c_str())) {
    if (ImGui::Selectable("Me (the character I'm playing)", s.loot_viewer_char == 0)) {
      s.loot_viewer_char = 0;
    }
    for (int c = 1, n = ListedCharCount(); c <= n; ++c) {
      if (ImGui::Selectable(kCharNames[c], s.loot_viewer_char == c)) s.loot_viewer_char = c;
    }
    ImGui::EndCombo();
  }
  return WishlistCharLocked(s);
}

// F6 > Loot > Boss Rush: loot that only drops in a Boss Rush (rush_loot_core.h, the table the roll uses).
void DrawBossRushLootLocked() {
  ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.38f, 1.0f), "Boss Rush exclusive loot");
  ImGui::TextWrapped(
      "Only drops in a Boss Rush, not in the normal chapter and not in Endless. When the boss chest opens, "
      "you get one roll per run on top of the chest's own item. Luck and pity don't change the chance.");
  const int char_id = LootCharacterComboLocked(E());
  bool wish_dirty = false;
  if (ImGui::BeginTable("##rush_loot_tbl", 7,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable)) {
    ImGui::TableSetupColumn("Boss", ImGuiTableColumnFlags_WidthFixed, 150.0f);
    ImGui::TableSetupColumn("Difficulty", ImGuiTableColumnFlags_WidthFixed, 82.0f);
    ImGui::TableSetupColumn("Item Name", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Chance", ImGuiTableColumnFlags_WidthFixed, 60.0f);
    ImGui::TableSetupColumn("Who can get it", ImGuiTableColumnFlags_WidthFixed, 150.0f);
    ImGui::TableSetupColumn("Owned", ImGuiTableColumnFlags_WidthFixed, 68.0f);
    ImGui::TableSetupColumn("Wish", ImGuiTableColumnFlags_WidthFixed, 36.0f);
    ImGui::TableHeadersRow();
    int row = 0;
    for (const auto& x : harmony::rush_loot::kExclusives) {
      int stars = 0;
      const std::string name = LookupItemNameLocked(E(), x.item_type, x.item_id, &stars);
      std::string who;
      for (int c = 1; c <= kCharCount; ++c) {
        if (harmony::rush_loot::CanUse(x, c)) who += (who.empty() ? "" : ", ") + std::string(kCharNames[c]);
      }
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(kChapterNames[x.chapter]);
      ImGui::TableNextColumn();
      ImGui::Text("%s%s", kTierModeNames[x.min_tier], x.min_tier < 3 ? " and up" : "");
      ImGui::TableNextColumn();
      harmony::special_items::Name(name, LootTabColor(stars),
                                   harmony::special_items::IsSpecial(x.item_type, x.item_id));
      ImGui::SameLine(0.0f, 4.0f);
      ImGui::TextColored(LootTabColor(stars), "(%d*)", stars);
      ImGui::TableNextColumn();
      ImGui::Text("%.2f%%", x.per_10000 / 100.0f);
      ImGui::TableNextColumn();
      if (harmony::rush_loot::CanUse(x, char_id)) {
        ImGui::TextUnformatted(who.c_str());
      } else {
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.35f, 1.0f), "%s", who.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s can't get this item.", kCharNames[char_id]);
      }
      ImGui::TableNextColumn();
      OwnedCell(x.item_type, x.item_id, ReadOwnedCountByGid(ToGlobalItemId(x.item_type, x.item_id)));
      ImGui::TableNextColumn();
      if (WishCell(E(), x.item_type, x.item_id, row++)) wish_dirty = true;
    }
    ImGui::EndTable();
  }
  if (wish_dirty) SaveExtrasConfigLocked(E());
}

void DrawDropTablesLocked() {
  // Sync viewer dropdowns to active stage if "Follow Active Stage" is checked
  if (E().loot_viewer_follow_stage) {
    int ch = harmony::stage_flow::CurrentStageChapter();
    if (ch < 1 || ch > 11) ch = harmony::mod_tiers::ActiveChapter();
    if (ch >= 1 && ch <= 11) E().loot_viewer_chapter = ch;

    const bool hard = harmony::mod_tiers::InGameIsHard() || harmony::stage_flow::CurrentStageIsHard();
    if (!hard) {
      E().loot_viewer_mode = 0;
    } else {
      const auto tier = harmony::mod_tiers::EffectiveTier();
      E().loot_viewer_mode = (tier == harmony::mod_tiers::HardTier::kLegend)     ? 3
                             : (tier == harmony::mod_tiers::HardTier::kHardPlus) ? 2
                                                                                 : 1;
    }
  }

  // ---- Top Bar: Live Co-op Loot Feed Controls ----
  if (ImGui::CollapsingHeader("Live Co-op Loot Feed (HUD & P2P)", ImGuiTreeNodeFlags_DefaultOpen)) {
    bool dirty = false;
    if (ImGui::Checkbox("Show Loot Feed HUD", &E().loot_feed_enabled)) dirty = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("Share My Pulls with Party", &E().loot_feed_broadcast)) dirty = true;
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Sends every item you pick up (not gold) to your teammates.\n"
                        "Each player's own Feed Min Rarity decides what pops up on their HUD;\n"
                        "Loot History always lists everything.");
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Party Loot in Lobby", &E().loot_lobby_panel)) dirty = true;
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Shows everyone's pulls from this session in the lobby (top right).\n"
                        "Uses the Feed Min Rarity and the feed's player (F1 switches).");
    }
    {
      std::vector<std::string> players;
      for (const auto& e : E().loot_history) {
        if (std::find(players.begin(), players.end(), e.player) == players.end()) {
          players.push_back(e.player);
        }
      }
      ImGui::SetNextItemWidth(170.0f);
      if (ImGui::BeginCombo("Feed Player (F1)", E().loot_feed_player.empty()
                                                    ? "All players"
                                                    : E().loot_feed_player.c_str())) {
        if (ImGui::Selectable("All players", E().loot_feed_player.empty())) E().loot_feed_player.clear();
        for (const auto& p : players) {
          if (ImGui::Selectable(p.c_str(), p == E().loot_feed_player)) E().loot_feed_player = p;
        }
        ImGui::EndCombo();
      }
    }

    ImGui::SetNextItemWidth(170.0f);
    static constexpr const char* kMinRarityLabels[] = {
        "All Items (1*+)", "2*+ Uncommon", "3*+ Notable", "4*+ Rare", "5*+ Ultra Rare", "6* Only",
    };
    int r_idx = std::clamp(E().loot_feed_min_rarity - 1, 0, 5);
    if (ImGui::Combo("Feed Min Rarity", &r_idx, kMinRarityLabels, 6)) {
      E().loot_feed_min_rarity = r_idx + 1;
      dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Test Toast")) {
      LootToast t;
      t.player = OwnName(harmony::netplay::Gamertag());
      t.item_name = "Yasutsuna +2";
      t.rarity = 5;
      t.new_count = 1;
      t.created = Clock::now();
      E().loot_toasts.push_back(std::move(t));
      while (E().loot_toasts.size() > kMaxLootToasts) E().loot_toasts.pop_front();
    }
    if (dirty) SaveExtrasConfigLocked(E());
  }

  // ---- Loot History (everyone's pulls this session) ----
  if (ImGui::CollapsingHeader("Loot History (everyone, this session)")) {
    std::vector<std::string> players;
    for (const auto& e : E().loot_history) {
      if (std::find(players.begin(), players.end(), e.player) == players.end()) {
        players.push_back(e.player);
      }
    }
    ImGui::SetNextItemWidth(170.0f);
    if (ImGui::BeginCombo("Player##lh_pl",
                          E().loot_hist_player.empty() ? "All players" : E().loot_hist_player.c_str())) {
      if (ImGui::Selectable("All players", E().loot_hist_player.empty())) E().loot_hist_player.clear();
      for (const auto& p : players) {
        if (ImGui::Selectable(p.c_str(), p == E().loot_hist_player)) E().loot_hist_player = p;
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f);
    static constexpr const char* kHistRarity[] = {"All (1*+)", "2*+", "3*+", "4*+", "5*+", "6* only"};
    int hr = std::clamp(E().loot_hist_min_rarity - 1, 0, 5);
    if (ImGui::Combo("Min stars##lh_r", &hr, kHistRarity, 6)) E().loot_hist_min_rarity = hr + 1;
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear##lh")) E().loot_history.clear();
    ImGui::TextDisabled("Saved to user_data/loot_history.tsv. Teammates need v3.0.6+ to show up here.");

    const ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                               ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##loot_hist", 5, tf, ImVec2(0.0f, 240.0f))) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 62.0f);
      ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthFixed, 26.0f);
      ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch, 1.6f);
      ImGui::TableSetupColumn("Stars", ImGuiTableColumnFlags_WidthFixed, 46.0f);
      ImGui::TableHeadersRow();
      for (auto it = E().loot_history.rbegin(); it != E().loot_history.rend(); ++it) {
        const auto& e = *it;
        if (e.rarity < E().loot_hist_min_rarity) continue;
        if (!E().loot_hist_player.empty() && e.player != E().loot_hist_player) continue;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(e.clock.c_str());
        ImGui::TableSetColumnIndex(1);
        if (e.is_remote) {
          ImGui::TextColored(ImVec4(0.65f, 0.90f, 1.0f, 1.0f), "%s", e.player.c_str());
        } else {
          ImGui::TextUnformatted(e.player.c_str());
        }
        ImGui::TableSetColumnIndex(2);
        if (e.chapter > 0) ImGui::Text("%d", e.chapter); else ImGui::TextDisabled("-");
        ImGui::TableSetColumnIndex(3);
        const ImVec4 col = e.rarity >= 6   ? LootTabColor(e.rarity)
                           : e.rarity >= 5 ? ImVec4(1.0f, 0.55f, 0.2f, 1.0f)
                           : e.rarity >= 4 ? ImVec4(0.80f, 0.55f, 1.0f, 1.0f)
                           : e.rarity >= 3 ? ImVec4(0.45f, 0.75f, 1.0f, 1.0f)
                                           : ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
        harmony::special_items::Name(e.is_absorb ? e.item_name + " (absorbed)" : e.item_name, col,
                                       e.special && !e.is_absorb);
        ImGui::TableSetColumnIndex(4);
        ImGui::Text("%d* x%d", e.rarity, e.new_count);
      }
      ImGui::EndTable();
    }
  }

  DrawWishlistPlannerLocked();

  ImGui::Separator();

  // ---- Drop Table Viewer Filters ----
  ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.38f, 1.0f), "In-Game Drop Table Viewer");
  if (!E().catalog_loaded) {
    ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f),
                       "loot_catalog.tsv not found in game/assets/data/hrmod/. Run build_mod.py!");
    return;
  }

  ImGui::SameLine();
  ImGui::Checkbox("Follow Active Stage", &E().loot_viewer_follow_stage);

  ImGui::SetNextItemWidth(205.0f);
  if (ImGui::BeginCombo("Chapter##lt_ch", kChapterNames[E().loot_viewer_chapter])) {
    for (int c = 1; c <= 11; ++c) {
      const bool sel = (c == E().loot_viewer_chapter);
      if (ImGui::Selectable(kChapterNames[c], sel)) {
        E().loot_viewer_chapter = c;
        E().loot_viewer_follow_stage = false;
      }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(105.0f);
  if (ImGui::BeginCombo("Tier##lt_mode", kTierModeNames[E().loot_viewer_mode])) {
    for (int m = 0; m < 4; ++m) {
      const bool sel = (m == E().loot_viewer_mode);
      if (ImGui::Selectable(kTierModeNames[m], sel)) {
        E().loot_viewer_mode = m;
        E().loot_viewer_follow_stage = false;
      }
    }
    ImGui::EndCombo();
  }

  // Character: chests give each character different things (the random pool only holds what
  // that character can use), so the per-character table needs one.
  const bool per_char = !E().char_drops.empty();
  int view_char = 0;
  if (per_char) {
    ImGui::SameLine();
    view_char = LootCharacterComboLocked(E());
  }

  // Chest filter buttons
  static constexpr const char* kFilterLabels[7] = {"All", "Boss", "Purple", "Green", "Blue", "Brown", "Red"};
  for (int f = -1; f <= 5; ++f) {
    if (f > -1) ImGui::SameLine(0.0f, 4.0f);
    const bool active = (E().loot_viewer_class_filter == f);
    if (active) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.52f, 0.80f, 1.0f));
    }
    if (ImGui::SmallButton(kFilterLabels[f + 1])) {
      E().loot_viewer_class_filter = f;
    }
    if (active) ImGui::PopStyleColor();
  }
  ImGui::SameLine();
  ImGui::Checkbox("Missing (not full)", &E().loot_viewer_missing_only);
  if (E().loot_viewer_class_filter < 0 || E().loot_viewer_class_filter == 3) {
    ImGui::TextDisabled(
        "Online co-op: every blue chest gives Water of Life (base game rule). The blue tables here "
        "apply solo.");
  }

  if (per_char) {
    ImGui::TextDisabled(
        "Chance per chest, solo, base luck. Each chest rolls once: its own list, then an even pick "
        "from the random gear this character can use (marked random).");
  }

  ImGui::SetNextItemWidth(240.0f);
  ImGui::InputTextWithHint("##lt_search", "Search item name...", E().loot_viewer_search,
                           sizeof(E().loot_viewer_search));
  const std::string needle = ToLowerStr(E().loot_viewer_search);
  DrawNoDropItemsLocked(view_char, needle);

  // Drop Table Scroll Region
  const float tbl_h = std::max(180.0f, ImGui::GetContentRegionAvail().y - 6.0f);
  bool wish_dirty = false;
  if (ImGui::BeginTable("##loot_tbl", 5,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_Resizable,
                        ImVec2(0.0f, tbl_h))) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Chest", ImGuiTableColumnFlags_WidthFixed, 68.0f);
    ImGui::TableSetupColumn("Item Name", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(per_char ? "Chance" : "Base Rate", ImGuiTableColumnFlags_WidthFixed,
                            per_char ? 96.0f : 82.0f);
    ImGui::TableSetupColumn("Owned", ImGuiTableColumnFlags_WidthFixed, 68.0f);
    ImGui::TableSetupColumn("Wish", ImGuiTableColumnFlags_WidthFixed, 36.0f);
    ImGui::TableHeadersRow();

    int shown = 0;
    for (const auto& d : E().char_drops) {
      if (!per_char) break;
      if (d.char_id != view_char || d.chapter != E().loot_viewer_chapter ||
          d.mode != E().loot_viewer_mode) {
        continue;
      }
      if (E().loot_viewer_class_filter >= 0 && d.chest_class != E().loot_viewer_class_filter) {
        continue;
      }
      int rarity = 2;
      const std::string name = LookupItemNameLocked(E(), d.item_type, d.item_id, &rarity);
      if (!needle.empty() && ToLowerStr(name).find(needle) == std::string::npos) continue;
      const uint32_t gid = ToGlobalItemId(d.item_type, d.item_id);
      const int owned = (d.item_type == 1) ? -1 : ReadOwnedCountByGid(gid), full = FullStack(d.item_type, d.item_id);
      if (E().loot_viewer_missing_only && (d.item_type == 1 || owned >= full)) continue;

      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextColored(ChestClassColor(d.chest_class), "%s", ChestClassName(d.chest_class));
      ImGui::TableNextColumn();
      ImGui::BeginGroup();
      harmony::special_items::Name(name, LootTabColor(rarity),
                                   harmony::special_items::IsSpecial(d.item_type, d.item_id));
      if (d.from_pool && !d.from_listed) {
        ImGui::SameLine();
        ImGui::TextDisabled("(random)");
      }
      ImGui::EndGroup();
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("In %d of %d %s chest(s)%s", d.chests_with_item, d.chest_count,
                          ChestClassName(d.chest_class),
                          d.from_pool ? (d.from_listed ? "; listed, plus the random pick"
                                                       : "; from the random pick")
                                      : "; on the chest's own list");
      }
      ImGui::TableNextColumn();
      if (d.c_min == d.c_max) {
        ImGui::Text("%.2f%%", d.c_max / 100.0f);
      } else {
        ImGui::Text("%.2f-%.2f%%", d.c_min / 100.0f, d.c_max / 100.0f);
      }
      ImGui::TableNextColumn();
      OwnedCell(d.item_type, d.item_id, owned);
      ImGui::TableNextColumn();
      if (WishCell(E(), d.item_type, d.item_id, shown)) wish_dirty = true;
      ++shown;
    }
    for (const auto& d : E().drops) {
      if (per_char) break;
      if (d.chapter != E().loot_viewer_chapter || d.mode != E().loot_viewer_mode) continue;
      if (E().loot_viewer_class_filter >= 0 && d.chest_class != E().loot_viewer_class_filter) {
        continue;
      }
      int rarity = 2;
      const std::string name = LookupItemNameLocked(E(), d.item_type, d.item_id, &rarity);
      if (!needle.empty() && ToLowerStr(name).find(needle) == std::string::npos) continue;

      const uint32_t gid = ToGlobalItemId(d.item_type, d.item_id);
      const int owned = (d.item_type == 1) ? -1 : ReadOwnedCountByGid(gid), full = FullStack(d.item_type, d.item_id);
      if (E().loot_viewer_missing_only && (d.item_type == 1 || owned >= full)) continue;

      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextColored(ChestClassColor(d.chest_class), "%s", ChestClassName(d.chest_class));

      ImGui::TableNextColumn();
      harmony::special_items::Name(name, LootTabColor(rarity),
                                   harmony::special_items::IsSpecial(d.item_type, d.item_id));

      ImGui::TableNextColumn();
      if (d.w_min == d.w_max) {
        ImGui::Text("%.1f%%", d.w_max / 10.0f);
      } else {
        ImGui::Text("%.1f-%.1f%%", d.w_min / 10.0f, d.w_max / 10.0f);
      }

      ImGui::TableNextColumn();
      OwnedCell(d.item_type, d.item_id, owned);
      ImGui::TableNextColumn();
      if (WishCell(E(), d.item_type, d.item_id, shown)) wish_dirty = true;
      ++shown;
    }
    if (shown == 0) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextDisabled("-");
      ImGui::TableNextColumn();
      ImGui::TextDisabled("No matching drops in this filter.");
    }
    ImGui::EndTable();
  }
  if (wish_dirty) SaveExtrasConfigLocked(E());
}

void LootTab::Draw() {
  std::lock_guard lock(E().mutex);
  if (!ImGui::BeginTabBar("##loot_subtabs")) return;
  if (ImGui::BeginTabItem("Drop Tables & Feed")) {
    DrawDropTablesLocked();
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Boss Rush")) {
    DrawBossRushLootLocked();
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
}

// ---- Custom Character Color Palettes (#5): F6 > Character and the main menu's Customization page ----

void DrawPaletteEditor() {
  bool should_bcast = false;
  {
    std::lock_guard lock(E().mutex);
    const int live_cid = ReadActiveCharId();
    if (E().palette_ui_char < 1 || E().palette_ui_char > kCharCount) {
      E().palette_ui_char = (live_cid >= 1) ? live_cid : 1;
    }

    bool dirty = false;
    // The main menu's page has larger text than F6: sizes go with it.
    const float ui = std::max(1.0f, ImGui::GetFontSize() / ImGui::GetStyle().FontSizeBase);
    const float names_w = std::max(80.0f, ImGui::CalcTextSize("Original").x + 16.0f);  // the names left of the swatches
    ImGui::PushTextWrapPos(0.0f);
    ImGui::SetNextItemWidth(190.0f * ui);
    if (ImGui::BeginCombo("Character##pal_char", kCharNames[E().palette_ui_char])) {
      for (int c = 1, n = ListedCharCount(); c <= n; ++c) {
        const bool sel = (c == E().palette_ui_char);
        std::string lbl = kCharNames[c];
        if (c == live_cid) lbl += " (Active)";
        if (E().palettes[c].theme_id > 0) lbl += " *";
        if (ImGui::Selectable(lbl.c_str(), sel)) {
          E().palette_ui_char = c;
        }
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Sync Palettes in Co-op", &E().palettes_sync_enabled)) {
      dirty = true;
      should_bcast = true;
    }

    const int cid = E().palette_ui_char;
    EnsureOrigColLoadedLocked(E(), cid);
    auto& spec = E().palettes[cid];

    // ---- Skins: ready-made exact palettes for this character ----
    if (ImGui::CollapsingHeader("Skins##pal_skins", ImGuiTreeNodeFlags_DefaultOpen)) {
      auto& ex = E();
      const SkinPreset* active = MatchSkinPreset(cid, spec);
      int active_saved = -1;  // index into saved_palettes
      if (!active && spec.theme_id != 0) {
        for (size_t i = 0; i < ex.saved_palettes.size(); ++i) {
          if (ex.saved_palettes[i].char_id == cid && SamePaletteLook(ex.saved_palettes[i].spec, spec)) {
            active_saved = static_cast<int>(i);
            break;
          }
        }
      }
      int n_saved = 0;
      for (const auto& sp : ex.saved_palettes) n_saved += (sp.char_id == cid) ? 1 : 0;
      const std::string preview =
          active                ? std::string(active->name)
          : active_saved >= 0   ? ex.saved_palettes[active_saved].name
          : spec.theme_id == 0  ? std::string("None")
                                : std::string("Your own colors (not saved)");
      auto set_name_buf = [&](const std::string& n) {
        std::snprintf(ex.saved_palette_name, sizeof(ex.saved_palette_name), "%s", n.c_str());
      };
      ImGui::SetNextItemWidth(260.0f * ui);
      if (ImGui::BeginCombo("Skin##pal_skin", preview.c_str())) {
        if (ImGui::Selectable("None##skin_none", spec.theme_id == 0) && spec.theme_id != 0) {
          const int slot = spec.target_slot;
          spec = PaletteSpec{};
          spec.target_slot = slot;
          dirty = true;
          should_bcast = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Vanilla colors.");
        for (const auto& sk : kSkinPresets) {
          if (sk.char_id != cid) continue;
          ImGui::PushID(sk.name);
          const bool sel = (active == &sk);
          if (ImGui::Selectable(sk.name, sel) && !sel) {
            ApplySkinPreset(spec, sk);
            dirty = true;
            should_bcast = true;
          }
          if (sel) ImGui::SetItemDefaultFocus();
          if (ImGui::IsItemHovered() && sk.note && *sk.note) ImGui::SetTooltip("%s", sk.note);
          ImGui::PopID();
        }
        if (n_saved > 0) {
          ImGui::Separator();
          ImGui::TextDisabled("Your saved palettes");
          for (size_t i = 0; i < ex.saved_palettes.size(); ++i) {
            const auto& sp = ex.saved_palettes[i];
            if (sp.char_id != cid) continue;
            ImGui::PushID(static_cast<int>(i));
            const bool sel = (active_saved == static_cast<int>(i));
            if (ImGui::Selectable(sp.name.c_str(), sel) && !sel) {
              const int slot = spec.target_slot;
              spec = sp.spec;
              spec.target_slot = slot;
              set_name_buf(sp.name);
              dirty = true;
              should_bcast = true;
            }
            if (sel) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
          }
        }
        ImGui::EndCombo();
      }
      if (active && active->note && *active->note && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", active->note);
      }

      // Save the colors on screen under a name (overwrites a saved palette of the same name).
      ImGui::SetNextItemWidth(180.0f * ui);
      ImGui::InputTextWithHint("##pal_save_name", "Name your palette", ex.saved_palette_name,
                               sizeof(ex.saved_palette_name));
      std::string want(ex.saved_palette_name);
      while (!want.empty() && std::isspace(static_cast<unsigned char>(want.back()))) want.pop_back();
      while (!want.empty() && std::isspace(static_cast<unsigned char>(want.front()))) want.erase(0, 1);
      int same_name = -1;
      for (size_t i = 0; i < ex.saved_palettes.size(); ++i) {
        if (ex.saved_palettes[i].char_id == cid && EqualsNoCase(ex.saved_palettes[i].name, want)) {
          same_name = static_cast<int>(i);
        }
      }
      const bool can_save = !want.empty() && spec.theme_id != 0 &&
                            (same_name >= 0 || n_saved < static_cast<int>(kSavedPalettesPerChar));
      ImGui::SameLine();
      ImGui::BeginDisabled(!can_save);
      if (ImGui::Button(same_name >= 0 ? "Overwrite##pal_save" : "Save##pal_save")) {
        SavedPalette sp;
        sp.char_id = cid;
        sp.name = want;
        sp.spec = spec;
        if (same_name >= 0) {
          ex.saved_palettes[same_name] = std::move(sp);
        } else {
          ex.saved_palettes.push_back(std::move(sp));
        }
        SaveSavedPalettesLocked(ex);
        ex.saved_palette_status = "Saved \"" + want + "\" for " + kCharNames[cid] + ".";
        ex.saved_palette_status_at = Clock::now();
        ex.saved_palette_delete_armed = -1;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (spec.theme_id == 0) {
          ImGui::SetTooltip("Pick or make some colors first (None is the vanilla look).");
        } else if (want.empty()) {
          ImGui::SetTooltip("Type a name to save these colors under.");
        } else if (!can_save) {
          ImGui::SetTooltip("50 saved palettes per character at most: delete one first.");
        } else {
          ImGui::SetTooltip("Saves the colors on screen for %s, so you can pick them again from\n"
                            "the Skin list. Your outfit slot isn't part of it.",
                            kCharNames[cid]);
        }
      }
      if (active_saved >= 0) {
        ImGui::SameLine();
        const auto now = Clock::now();
        const bool armed =
            ex.saved_palette_delete_armed == active_saved &&
            std::chrono::duration<double>(now - ex.saved_palette_delete_armed_at).count() < 4.0;
        if (ImGui::Button(armed ? "Click again to delete##pal_del" : "Delete##pal_del")) {
          if (armed) {
            const std::string gone = ex.saved_palettes[active_saved].name;
            ex.saved_palettes.erase(ex.saved_palettes.begin() + active_saved);
            SaveSavedPalettesLocked(ex);
            ex.saved_palette_status = "Deleted \"" + gone + "\" (the colors stay on until you pick another).";
            ex.saved_palette_status_at = now;
            ex.saved_palette_delete_armed = -1;
          } else {
            ex.saved_palette_delete_armed = active_saved;
            ex.saved_palette_delete_armed_at = now;
          }
        }
      }
      if (!ex.saved_palette_status.empty() &&
          std::chrono::duration<double>(Clock::now() - ex.saved_palette_status_at).count() < 6.0) {
        ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), "%s", ex.saved_palette_status.c_str());
      }
      ImGui::TextDisabled("A skin fills in every color exactly; tweak single colors below, then save them.");
      ImGui::Separator();
    }

    ImGui::SetNextItemWidth(220.0f * ui);
    if (ImGui::Combo("Color Theme", &spec.theme_id, kThemeNames, kThemeCount)) {
      dirty = true;
      should_bcast = true;
    }

    static constexpr const char* kSlotChoices[9] = {
        "Auto (Your Active Color)", "Color 1", "Color 2", "Color 3", "Color 4",
        "Color 5",                  "Color 6", "Color 7", "Color 8",
    };
    int slot_idx = spec.target_slot + 1;
    ImGui::SetNextItemWidth(220.0f * ui);
    if (ImGui::Combo("Target Color Slot", &slot_idx, kSlotChoices, 9)) {
      spec.target_slot = slot_idx - 1;
      dirty = true;
      should_bcast = true;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(
          "Which of the 8 outfit colors your colors replace.\n"
          "Auto = whichever outfit color you play this character in (changes with your pick on\n"
          "the character color screen). Click an outfit below to lock it to that one instead.\n"
          "Teammates running the Expansion see your colors too.");
    }

    // ---- Live preview: the real character sprite, original vs yours, plus all 8 outfits ----
    int slot_how = 0;
    const int eff_slot = ResolvePaletteSlotLocked(spec, cid, &slot_how);
    {
      const ImVec4 info(0.62f, 0.85f, 1.0f, 1.0f), warn(1.0f, 0.78f, 0.35f, 1.0f);
      switch (slot_how) {
        case 0:
          ImGui::TextColored(info, "Your colors go on outfit Color %d (locked). Pick Auto above to follow the outfit you play in.", eff_slot + 1);
          break;
        case 1:
          ImGui::TextColored(info, "Your colors go on Color %d, the outfit you are playing %s in.", eff_slot + 1, kCharNames[cid]);
          break;
        case 2:
          ImGui::TextColored(info, "Your colors go on Color %d, the outfit %s uses in your save.", eff_slot + 1, kCharNames[cid]);
          break;
        default:
          ImGui::TextColored(warn, "Couldn't read which outfit color %s uses from your save (showing Color 1). Click an outfit below to choose.", kCharNames[cid]);
          break;
      }
    }
    const uint8_t* orig64 = E().orig_col_pal0_7[cid].data() + eff_slot * 64;
    uint8_t custom64[64];
    TransformPaletteSlot64(orig64, custom64, spec);
    const auto& sprite = PreviewSpriteLocked(cid, spec);
    const uint16_t hl = (std::fmod(ImGui::GetTime(), 0.7) < 0.45) ? E().palette_hover_mask : 0;
    uint16_t hover_mask = 0;

    ImGui::Spacing();
    if (sprite.ok) {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const size_t frame = static_cast<size_t>(ImGui::GetTime() * 4.0);
      const float big = 3.0f * ui;
      const float bw = sprite.frame_w * big + 8.0f, bh = sprite.frame_h * big + 8.0f;
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      const ImU32 bg = IM_COL32(26, 26, 32, 255);
      dl->AddRectFilled(p0, ImVec2(p0.x + bw, p0.y + bh), bg, 4.0f);
      dl->AddRectFilled(ImVec2(p0.x + bw + 8.0f, p0.y), ImVec2(p0.x + 2.0f * bw + 8.0f, p0.y + bh), bg, 4.0f);
      DrawSpriteFrame(dl, ImVec2(p0.x + 4.0f, p0.y + 4.0f), big, E().sprites[cid], frame, orig64, hl);
      DrawSpriteFrame(dl, ImVec2(p0.x + bw + 12.0f, p0.y + 4.0f), big, sprite, frame, custom64, hl);
      dl->AddText(ImVec2(p0.x + 4.0f, p0.y + bh + 2.0f), IM_COL32(170, 170, 180, 255), "Original");
      dl->AddText(ImVec2(p0.x + bw + 12.0f, p0.y + bh + 2.0f), IM_COL32(250, 210, 90, 255), "Yours");
      ImGui::Dummy(ImVec2(2.0f * bw + 8.0f, bh + ImGui::GetTextLineHeight() + 6.0f));

      ImGui::SameLine(0.0f, 18.0f);
      ImGui::BeginGroup();
      ImGui::TextDisabled("All 8 outfit colors - click one to recolor it:");
      const float sm = 1.5f * ui;
      const float tw = sprite.frame_w * sm + 6.0f, th = sprite.frame_h * sm + 6.0f;
      const float cell = std::max(tw, ImGui::CalcTextSize("Color 8").x + 4.0f);  // a narrow sprite leaves room for its name
      for (int slot = 0; slot < 8; ++slot) {
        if (slot % 4 != 0) ImGui::SameLine(0.0f, 6.0f);
        const uint8_t* src = E().orig_col_pal0_7[cid].data() + slot * 64;
        uint8_t shown[64];
        if (slot == eff_slot) {
          TransformPaletteSlot64(src, shown, spec);
        } else {
          std::memcpy(shown, src, 64);
        }
        const ImVec2 q = ImGui::GetCursorScreenPos();
        ImGui::PushID(slot);
        if (ImGui::InvisibleButton("outfit", ImVec2(cell, th + ImGui::GetTextLineHeight() + 4.0f))) {
          spec.target_slot = slot;
          dirty = true;
        }
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(q, ImVec2(q.x + tw, q.y + th), slot == eff_slot ? IM_COL32(58, 50, 22, 255) : bg, 3.0f);
        if (slot == eff_slot || hov) {
          dl->AddRect(q, ImVec2(q.x + tw, q.y + th),
                      slot == eff_slot ? IM_COL32(250, 205, 80, 255) : IM_COL32(150, 150, 170, 255), 3.0f, 0, 2.0f);
        }
        DrawSpriteFrame(dl, ImVec2(q.x + 3.0f, q.y + 3.0f), sm, slot == eff_slot ? sprite : E().sprites[cid], frame, shown, 0);
        if (hov) {
          ImGui::SetTooltip(slot == eff_slot ? "Color %d: your colors go here" : "Color %d: click to put your colors on this outfit", slot + 1);
        }
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "Color %d", slot + 1);
        dl->AddText(ImVec2(q.x + 2.0f, q.y + th + 1.0f),
                    slot == eff_slot ? IM_COL32(250, 210, 90, 255) : IM_COL32(170, 170, 180, 255), lbl);
      }
      ImGui::EndGroup();
    } else {
      ImGui::TextDisabled("(Sprite preview unavailable for %s - is its DLC installed?)", kCharNames[cid]);
    }

    // ---- Split shared colors: hair that shares its shades with another part gets its own ----
    // The hair split (a sheet fx, see kHairSplitUi / skin_fx.h) moves the hair onto entries of
    // its own as the sprites load, merging two near-identical shades elsewhere to make room.
    if (const HairSplitUi* hs = HairSplitForChar(cid)) {
      ImGui::Spacing();
      const uint16_t hair_mask = HairSplitMask(*hs);
      bool split = SpecSheetFx(cid, spec) == hs->fx;
      if (ImGui::Checkbox(hs->label, &split)) {
        if (split) {
          E().hair_split_undo[cid] = spec;
          if (spec.theme_id != kCustomThemeId) {
            // Keep the current look: bake every shown color in before switching to Custom.
            for (int i = 1; i < 16; ++i) {
              if ((spec.lock_mask >> i) & 1u) continue;
              for (int c = 0; c < 3; ++c) spec.override_rgb[i][c] = custom64[i * 4 + c];
              spec.override_mask |= static_cast<uint16_t>(1u << i);
            }
            spec.theme_id = kCustomThemeId;
          }
          // The hair starts as it looks now: each hair entry takes its source shade's color.
          uint8_t start[3][3];
          for (int k = 0; k < hs->n; ++k) {
            for (int c = 0; c < 3; ++c) start[k][c] = custom64[hs->from[k] * 4 + c];
          }
          for (int k = 0; k < hs->n; ++k) {
            for (int c = 0; c < 3; ++c) spec.override_rgb[hs->entry[k]][c] = start[k][c];
          }
          spec.override_mask |= hair_mask;
          spec.lock_mask &= static_cast<uint16_t>(~hair_mask);
          spec.override_rgb[0][0] = static_cast<uint8_t>(hs->fx);
          E().hair_split_after[cid] = spec;
        } else if (auto& undo = E().hair_split_undo[cid];
                   undo && undo->override_rgb[0][0] != hs->fx && E().hair_split_after[cid] &&
                   SameOutsideHair(spec, *E().hair_split_after[cid], hair_mask)) {
          // Back to the palette from before the tick (theme, picks and slot), so a vanilla
          // character goes back to vanilla. Only while nothing but the hair changed since the tick;
          // otherwise the else branch just takes the split out and keeps the other edits.
          const int slot = spec.target_slot;
          spec = *undo;
          spec.target_slot = slot;
          undo.reset();
          E().hair_split_after[cid].reset();
        } else {
          E().hair_split_undo[cid].reset();
          E().hair_split_after[cid].reset();
          spec.override_rgb[0][0] = kSheetFxNone;
          spec.override_mask &= static_cast<uint16_t>(~hair_mask);
        }
        dirty = true;
        should_bcast = true;
      }
      if (ImGui::IsItemHovered()) {
        char shades[32] = {};
        size_t at = 0;
        for (int k = 0; k < hs->n && at + 4 < sizeof(shades); ++k) {
          at += std::snprintf(shades + at, sizeof(shades) - at, k ? (k + 1 == hs->n ? " and %d" : ", %d") : "%d", hs->entry[k]);
        }
        ImGui::SetTooltip(
            "%s's hair shares colors with another part. This moves the hair onto colors %s\n"
            "so you can color it on its own. To make room, %s.\n"
            "The sprites change from the next stage you start from the menu (an F5 restart keeps\n"
            "the old ones). In some moves a few hair pixels may keep the old colors.\n"
            "Teammates on this build see it too.",
            kCharNames[cid], shades, hs->merged);
      }
      if (split) {
        ImGui::SameLine(0.0f, 16.0f);
        // One pick colors every hair shade: the lightest gets it exactly, the others keep their
        // original brightness relative to it, so the hair keeps its shading.
        const uint8_t e0 = hs->entry[0];
        float hair[3] = {spec.override_rgb[e0][0] / 31.0f, spec.override_rgb[e0][1] / 31.0f, spec.override_rgb[e0][2] / 31.0f};
        if (ImGui::ColorEdit3("Hair color", hair, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoOptions)) {
          float h = 0.0f, sat = 0.0f, v = 0.0f;
          RgbToHsv(hair[0], hair[1], hair[2], &h, &sat, &v);
          auto bright = [&](int e) { return std::max({orig64[e * 4], orig64[e * 4 + 1], orig64[e * 4 + 2]}) / 31.0f; };
          const float v0 = std::max(bright(hs->from[0]), 1.0f / 31.0f);
          for (int k = 0; k < hs->n; ++k) {
            float rgb[3] = {hair[0], hair[1], hair[2]};
            if (k > 0) HsvToRgb(h, sat, std::clamp(v * bright(hs->from[k]) / v0, 0.0f, 1.0f), &rgb[0], &rgb[1], &rgb[2]);
            for (int c = 0; c < 3; ++c) {
              spec.override_rgb[hs->entry[k]][c] = To5Bit(rgb[c]);
            }
          }
          dirty = true;
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) hover_mask = hair_mask;
        ImGui::SameLine();
        ImGui::TextDisabled("(or pick the hair shades one by one below)");
      }
    }

    // ---- Per-color editor: exact picks + keep-original locks ----
    ImGui::Spacing();
    ImGui::Text("Colors of outfit Color %d: click a swatch to pick its exact color.", eff_slot + 1);
    ImGui::TextDisabled("Hover one to see it flash green on the sprite. Tick the box under it to keep the original (skin, eyes...).");
    const float sw = ImGui::GetFrameHeight();
    ImGui::TextDisabled("Original");
    ImGui::SameLine(names_w);
    for (int i = 1; i < 16; ++i) {
      if (i > 1) ImGui::SameLine(0.0f, 4.0f);
      ImGui::PushID(100 + i);
      ImGui::ColorButton("##orig", ImVec4(orig64[i * 4] / 31.0f, orig64[i * 4 + 1] / 31.0f, orig64[i * 4 + 2] / 31.0f, 1.0f),
                         ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(sw, sw));
      if (ImGui::IsItemHovered()) hover_mask = static_cast<uint16_t>(1u << i);
      ImGui::PopID();
    }
    ImGui::TextUnformatted("Yours");
    ImGui::SameLine(names_w);
    for (int i = 1; i < 16; ++i) {
      if (i > 1) ImGui::SameLine(0.0f, 4.0f);
      ImGui::PushID(i);
      const uint16_t bit = static_cast<uint16_t>(1u << i);
      float f3[3] = {custom64[i * 4] / 31.0f, custom64[i * 4 + 1] / 31.0f, custom64[i * 4 + 2] / 31.0f};
      if (ImGui::ColorEdit3("##pick", f3,
                            ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                                ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoOptions)) {
        spec.override_mask |= bit;
        spec.lock_mask &= static_cast<uint16_t>(~bit);
        for (int k = 0; k < 3; ++k) {
          spec.override_rgb[i][k] = To5Bit(f3[k]);
        }
        if (spec.theme_id == 0) spec.theme_id = kCustomThemeId;
        dirty = true;
      }
      const ImVec2 rmin = ImGui::GetItemRectMin(), rmax = ImGui::GetItemRectMax();
      if (ImGui::IsItemHovered()) {
        hover_mask = static_cast<uint16_t>(1u << i);
        ImGui::SetTooltip("Color %d: %s\nOriginal %d,%d,%d  ->  now %d,%d,%d (of 31)\nRight-click for options",
                          i, (spec.override_mask & bit) ? "picked by you" : ((spec.lock_mask & bit) ? "kept original" : "from theme"),
                          orig64[i * 4], orig64[i * 4 + 1], orig64[i * 4 + 2], custom64[i * 4], custom64[i * 4 + 1], custom64[i * 4 + 2]);
      }
      if (spec.override_mask & bit) {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(rmax.x - 3.0f, rmin.y + 3.0f), 3.0f, IM_COL32(255, 255, 255, 255));
      }
      if (ImGui::BeginPopupContextItem("ctx")) {
        if (ImGui::MenuItem("Back to the theme's color", nullptr, false, (spec.override_mask & bit) != 0)) {
          spec.override_mask &= static_cast<uint16_t>(~bit);
          dirty = true;
        }
        if (ImGui::MenuItem("Keep the original color", nullptr, (spec.lock_mask & bit) != 0)) {
          spec.lock_mask ^= bit;
          if (spec.lock_mask & bit) spec.override_mask &= static_cast<uint16_t>(~bit);
          if (spec.theme_id == 0) spec.theme_id = kCustomThemeId;
          dirty = true;
        }
        ImGui::EndPopup();
      }
      ImGui::PopID();
    }
    ImGui::TextDisabled("Keep");
    ImGui::SameLine(names_w);
    for (int i = 1; i < 16; ++i) {
      if (i > 1) ImGui::SameLine(0.0f, 4.0f);
      ImGui::PushID(200 + i);
      const uint16_t bit = static_cast<uint16_t>(1u << i);
      bool keep = (spec.lock_mask & bit) != 0;
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2((sw - ImGui::GetFontSize()) * 0.5f, ImGui::GetStyle().FramePadding.y));
      if (ImGui::Checkbox("##keep", &keep)) {
        if (keep) {
          spec.lock_mask |= bit;
          spec.override_mask &= static_cast<uint16_t>(~bit);
        } else {
          spec.lock_mask &= static_cast<uint16_t>(~bit);
        }
        if (spec.theme_id == 0) spec.theme_id = kCustomThemeId;
        dirty = true;
      }
      ImGui::PopStyleVar();
      if (ImGui::IsItemHovered()) {
        hover_mask = static_cast<uint16_t>(1u << i);
        ImGui::SetTooltip("Keep color %d exactly as the original", i);
      }
      ImGui::PopID();
    }
    // ---- Parts: several shades recolored together with one pick, shading kept ----
    ImGui::TextUnformatted("Part");
    ImGui::SameLine(names_w);
    for (int i = 1; i < 16; ++i) {
      if (i > 1) ImGui::SameLine(0.0f, 4.0f);
      ImGui::PushID(300 + i);
      const uint16_t bit = static_cast<uint16_t>(1u << i);
      bool sel = (E().part_sel_mask & bit) != 0;
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2((sw - ImGui::GetFontSize()) * 0.5f, ImGui::GetStyle().FramePadding.y));
      if (ImGui::Checkbox("##part", &sel)) {
        E().part_sel_mask = sel ? (E().part_sel_mask | bit) : (E().part_sel_mask & static_cast<uint16_t>(~bit));
      }
      ImGui::PopStyleVar();
      if (ImGui::IsItemHovered()) {
        hover_mask = bit;
        ImGui::SetTooltip("Tick the shades that make up one part (a coat, its trim, hair...),\nthen pick the part's color below.");
      }
      ImGui::PopID();
    }
    {
      const uint16_t sel_mask = E().part_sel_mask;
      int sel_count = 0;
      float vref = 0.0f;
      for (int i = 1; i < 16; ++i) {
        if (!((sel_mask >> i) & 1u)) continue;
        ++sel_count;
        vref = std::max(vref, std::max({orig64[i * 4], orig64[i * 4 + 1], orig64[i * 4 + 2]}) / 31.0f);
      }
      ImGui::BeginDisabled(sel_count == 0);
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::ColorEdit3("##partcolor", E().part_rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoOptions) && sel_count > 0) {
        float ph = 0.0f, ps = 0.0f, pv = 0.0f;
        RgbToHsv(E().part_rgb[0], E().part_rgb[1], E().part_rgb[2], &ph, &ps, &pv);
        if (vref < 1.0f / 31.0f) vref = 1.0f / 31.0f;
        for (int i = 1; i < 16; ++i) {
          const uint16_t bit = static_cast<uint16_t>(1u << i);
          if (!(sel_mask & bit)) continue;
          // The brightest ticked shade becomes exactly the picked color; darker ones keep their
          // brightness relative to it, so folds and outlines inside the part stay visible.
          const float vo = std::max({orig64[i * 4], orig64[i * 4 + 1], orig64[i * 4 + 2]}) / 31.0f;
          float r = 0.0f, g = 0.0f, b = 0.0f;
          HsvToRgb(ph, ps, std::clamp(pv * vo / vref, 0.0f, 1.0f), &r, &g, &b);
          spec.override_rgb[i][0] = To5Bit(r);
          spec.override_rgb[i][1] = To5Bit(g);
          spec.override_rgb[i][2] = To5Bit(b);
          spec.override_mask |= bit;
          spec.lock_mask &= static_cast<uint16_t>(~bit);
        }
        if (spec.theme_id == 0) spec.theme_id = kCustomThemeId;
        dirty = true;
      }
      if (ImGui::IsItemHovered() || ImGui::IsItemActive()) hover_mask = sel_mask;
      ImGui::SameLine();
      if (sel_count == 0) {
        ImGui::TextDisabled("Tick shades in the Part row to color them together (shading is kept).");
      } else {
        ImGui::Text("Color the %d ticked shade%s as one part (shading kept)", sel_count, sel_count == 1 ? "" : "s");
      }
      ImGui::EndDisabled();
      if (sel_count > 0) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Untick all")) E().part_sel_mask = 0;
      }
    }
    E().palette_hover_mask = hover_mask;

    if (spec.theme_id > 0) {
      if (ImGui::Checkbox("Auto-keep skin-like colors", &spec.preserve_skin)) {
        dirty = true;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("A guess based on color (warm, light tones). For exact control use the Keep boxes.");
      }
      ImGui::SameLine();
      if (ImGui::SmallButton("Keep all skin-like colors")) {
        for (int i = 1; i < 16; ++i) {
          if (LooksLikeSkin5Bit(orig64[i * 4], orig64[i * 4 + 1], orig64[i * 4 + 2])) {
            spec.lock_mask |= static_cast<uint16_t>(1u << i);
            spec.override_mask &= static_cast<uint16_t>(~(1u << i));
          }
        }
        dirty = true;
      }
    }

    if (spec.theme_id == kCustomThemeId && ImGui::CollapsingHeader("Adjust all colors at once (sliders)")) {
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::SliderInt("Hue Shift", &spec.hue_deg, -180, 180, "%d deg")) dirty = true;
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::SliderInt("Saturation", &spec.sat_pct, 0, 200, "%d%%")) dirty = true;
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::SliderInt("Brightness", &spec.bri_pct, 30, 180, "%d%%")) dirty = true;
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::ColorEdit3("Blend Color", spec.tint_rgb)) dirty = true;
      ImGui::SetNextItemWidth(220.0f * ui);
      if (ImGui::SliderInt("Blend Strength", &spec.tint_pct, 0, 100, "%d%%")) dirty = true;
      ImGui::TextDisabled("Sliders change every color you haven't picked or kept.");
    }

    ImGui::Spacing();
    if (ImGui::SmallButton("Clear picked & kept colors")) {
      spec.override_mask = 0;
      spec.lock_mask = 0;
      dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset Character to Vanilla")) {
      spec = PaletteSpec{};
      dirty = true;
    }
    ImGui::TextDisabled("The preview is live. In game (and for your co-op party) the new colors show within a second.");

    // Show synced peer palettes in Co-op
    if (!E().remote_palettes.empty()) {
      ImGui::Separator();
      ImGui::TextColored(ImVec4(0.60f, 0.88f, 1.0f, 1.0f), "Synced Teammate Palettes:");
      const auto now = Clock::now();
      for (const auto& [vip, rp] : E().remote_palettes) {
        if (std::chrono::duration<double>(now - rp.last_seen).count() > kPeerTimeoutSec) continue;
        ImGui::Text("  %s: %s (Color %d) -> %s", rp.player_name.c_str(),
                    kCharNames[std::clamp(rp.char_id, 1, kCharCount)], rp.color_slot + 1,
                    kThemeNames[std::clamp(rp.spec.theme_id, 0, kThemeCount - 1)]);
      }
    }

    ImGui::PopTextWrapPos();

    // Save + tell teammates once nothing is being dragged (not every frame of a color drag)
    if (dirty) E().palette_save_pending = true;
    if (E().palette_save_pending && !ImGui::IsAnyItemActive()) {
      SaveExtrasConfigLocked(E());
      E().palette_save_pending = false;
      should_bcast = true;
    }
  }
  if (should_bcast) {
    BroadcastLocalPalette();
  }
}

// ================================================================================
// F6 Tab #2: BuildsTab (Per-Character Loadout Presets + Synced Color Palettes)
// ================================================================================

void BuildsTab::Draw() {
  if (!ImGui::BeginTabBar("##builds_subtabs")) return;

  // ---- Sub-Tab A: Per-Character Loadout Presets (#3) ----
  if (ImGui::BeginTabItem("Loadout Presets")) {
    std::lock_guard lock(E().mutex);

    const int live_cid = ReadActiveCharId();
    const bool safe_to_apply = harmony::stage_flow::IsInMenusOrLobby();

    ImGui::SetNextItemWidth(190.0f);
    if (ImGui::BeginCombo("Character##lo_char", kCharNames[E().loadout_ui_char])) {
      for (int c = 1, n = ListedCharCount(); c <= n; ++c) {
        const bool sel = (c == E().loadout_ui_char);
        std::string lbl = kCharNames[c];
        if (c == live_cid) lbl += " (Active)";
        if (ImGui::Selectable(lbl.c_str(), sel)) {
          E().loadout_ui_char = c;
        }
      }
      ImGui::EndCombo();
    }
    if (live_cid >= 1 && live_cid <= kCharCount && live_cid != E().loadout_ui_char) {
      ImGui::SameLine();
      if (ImGui::SmallButton("Use Active Character")) {
        E().loadout_ui_char = live_cid;
      }
    }

    const int cid = E().loadout_ui_char;
    auto* mem = REX_KERNEL_MEMORY();
    const bool have_save = (mem != nullptr &&
                            mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveEquipBaseOff) != nullptr);

    if (!safe_to_apply) {
      ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f),
                         "Equip here only works in the lobby and menus. In a stage, press X at a grimoire.");
    }
    if (!E().loadout_status.empty()) {
      ImGui::TextColored(ImVec4(0.55f, 0.95f, 0.65f, 1.0f), "%s", E().loadout_status.c_str());
    }

    // Preset name + Save Current
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("##lo_name", "Preset name (e.g. Speedrun)...", E().loadout_new_name,
                             sizeof(E().loadout_new_name));
    ImGui::SameLine();
    if (!have_save) ImGui::BeginDisabled();
    if (ImGui::Button("Save Current Build")) {
      std::string nm = E().loadout_new_name;
      if (nm.empty()) {
        nm = "Build #" + std::to_string(E().loadouts[cid].size() + 1);
      }
      LoadoutPreset lp;
      lp.name = nm;
      const uint32_t base_off = kSaveEquipBaseOff + static_cast<uint32_t>(cid - 1) * 60u;
      for (int s = 0; s < 15; ++s) {
        const auto* sp = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + base_off + s * 4u);
        lp.slots[s] = sp ? rex::memory::load_and_swap<uint32_t>(sp) : 0u;
      }
      const auto* qp = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + kSaveSlot14QtyOff +
                                                             static_cast<uint32_t>(cid - 1));
      lp.slot14_qty = qp ? *qp : 0u;

      // Replace if same name exists, else append
      bool replaced = false;
      for (auto& existing : E().loadouts[cid]) {
        if (existing.name == lp.name) {
          existing = lp;
          replaced = true;
          break;
        }
      }
      if (!replaced) E().loadouts[cid].push_back(std::move(lp));
      SaveLoadoutsLocked(E());
      E().loadout_new_name[0] = '\0';
      E().loadout_status = std::string(replaced ? "Updated '" : "Saved '") + nm + "' for " +
                           kCharNames[cid] + "!";
    }
    if (!have_save) ImGui::EndDisabled();

    ImGui::Separator();

    // Saved Presets List
    auto& list = E().loadouts[cid];
    if (list.empty()) {
      ImGui::TextDisabled("No presets saved for %s yet. Equip your favorite build and click Save!",
                          kCharNames[cid]);
    } else {
      const float list_h = std::max(160.0f, ImGui::GetContentRegionAvail().y - 6.0f);
      if (ImGui::BeginChild("##lo_list", ImVec2(0.0f, list_h), true)) {
        int delete_idx = -1;
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
          auto& preset = list[i];
          ImGui::PushID(i);
          ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.38f, 1.0f), "%s", preset.name.c_str());
          ImGui::SameLine();

          if (!have_save || !safe_to_apply) ImGui::BeginDisabled();
          if (ImGui::SmallButton("Equip")) {
            const uint32_t base_off = kSaveEquipBaseOff + static_cast<uint32_t>(cid - 1) * 60u;
            int equipped = 0;
            int skipped = 0;
            for (int s = 0; s < 15; ++s) {
              const uint32_t gid = preset.slots[s];
              if (gid != 0u && ReadOwnedCountByGid(gid) <= 0) {
                ++skipped;
                continue;  // Never equip unowned items!
              }
              if (auto* sp = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr + base_off + s * 4u)) {
                rex::memory::store_and_swap<uint32_t>(sp, gid);
                ++equipped;
              }
            }
            if (auto* qp = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr + kSaveSlot14QtyOff +
                                                           static_cast<uint32_t>(cid - 1))) {
              const int max_own = (preset.slots[14] != 0u) ? std::max(0, ReadOwnedCountByGid(preset.slots[14])) : 0;
              *qp = static_cast<uint8_t>(std::min<int>(preset.slot14_qty, max_own));
            }
            E().pending_validate_char_id = cid;
            E().loadout_status = "Equipped '" + preset.name + "' (" + std::to_string(equipped) +
                                 " slots" +
                                 (skipped > 0 ? (", " + std::to_string(skipped) + " unowned skipped") : "") +
                                 ")!";
            harmony::notice::Post("Loadout equipped: " + preset.name, 3.0);
          }
          if (!have_save || !safe_to_apply) ImGui::EndDisabled();

          ImGui::SameLine();
          if (!have_save) ImGui::BeginDisabled();
          if (ImGui::SmallButton("Overwrite")) {
            const uint32_t base_off = kSaveEquipBaseOff + static_cast<uint32_t>(cid - 1) * 60u;
            for (int s = 0; s < 15; ++s) {
              const auto* sp = mem->TranslateVirtual<const uint8_t*>(kSaveManagerAddr + base_off + s * 4u);
              preset.slots[s] = sp ? rex::memory::load_and_swap<uint32_t>(sp) : 0u;
            }
            const auto* qp = mem->TranslateVirtual<const uint8_t*>(
                kSaveManagerAddr + kSaveSlot14QtyOff + static_cast<uint32_t>(cid - 1));
            preset.slot14_qty = qp ? *qp : 0u;
            SaveLoadoutsLocked(E());
            E().loadout_status = "Overwrote '" + preset.name + "' with current gear!";
          }
          if (!have_save) ImGui::EndDisabled();

          ImGui::SameLine();
          if (ImGui::SmallButton("Delete")) {
            delete_idx = i;
          }

          // Compact item summary preview
          const std::string w0 = LookupItemNameByGidLocked(E(), preset.slots[0]);
          const std::string w1 = LookupItemNameByGidLocked(E(), preset.slots[1]);
          const std::string body = LookupItemNameByGidLocked(E(), preset.slots[3]);
          const std::string a1 = LookupItemNameByGidLocked(E(), preset.slots[6]);
          const std::string a2 = LookupItemNameByGidLocked(E(), preset.slots[7]);
          const ImVec4 dim = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
          ImGui::TextDisabled("  Wpn: ");
          ImGui::SameLine(0.0f, 0.0f);
          harmony::special_items::Name(w0, dim, harmony::special_items::IsSpecialGid(preset.slots[0]));
          ImGui::SameLine(0.0f, 0.0f);
          // Sorin (kCharCount, the last one) has no Y hand: Y is his distant cut and the row is off in his record
          // (patchers/sorin_gear.py), so no "/ (Empty)" for him. LoadLoadoutsLocked empties it in older loadouts.
          if (cid != kCharCount) {
            ImGui::TextDisabled(" / ");
            ImGui::SameLine(0.0f, 0.0f);
            harmony::special_items::Name(w1, dim, harmony::special_items::IsSpecialGid(preset.slots[1]));
            ImGui::SameLine(0.0f, 0.0f);
          }
          ImGui::TextDisabled(" | Body: %s", body.c_str());
          ImGui::TextDisabled("  Acc: %s, %s", a1.c_str(), a2.c_str());
          if (ImGui::TreeNode("All 15 Slots")) {
            for (int s = 0; s < 15; ++s) {
              if (preset.slots[s] == 0u) continue;
              const std::string nm = LookupItemNameByGidLocked(E(), preset.slots[s]);
              ImGui::TextDisabled("  %-13s: ", kSlotLabels[s]);
              ImGui::SameLine(0.0f, 0.0f);
              harmony::special_items::Name(nm, dim, harmony::special_items::IsSpecialGid(preset.slots[s]));
            }
            ImGui::TreePop();
          }
          ImGui::Separator();
          ImGui::PopID();
        }
        if (delete_idx >= 0) {
          E().loadout_status = "Deleted preset '" + list[delete_idx].name + "'.";
          list.erase(list.begin() + delete_idx);
          SaveLoadoutsLocked(E());
        }
      }
      ImGui::EndChild();
    }

    ImGui::EndTabItem();
  }

  if (ImGui::BeginTabItem("Color Palettes (P2P)")) {
    DrawPaletteEditor();
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Aura")) {
    harmony::card_aura::DrawPanel();
    ImGui::EndTabItem();
  }
  // Sorin's move list: only where this install has him.
  if (ListedCharCount() == kCharCount && ImGui::BeginTabItem("Sorin's Moves")) {
    harmony::sorin_movelist::DrawPanel(ReadActiveCharId() == kCharCount);
    ImGui::EndTabItem();
  }

  ImGui::EndTabBar();
}

// ================================================================================
// F6 > HUD tab: on/off for every extras overlay (all local, saved in mod_extras.toml)
// ================================================================================

void SaveSettings() {
  std::lock_guard lock(E().mutex);
  SaveExtrasConfigLocked(E());
}

void DrawHudToggles() {
  std::unique_lock lock(E().mutex);
  bool dirty = false;
  auto tip = [](const char* text) {
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
  };

  ImGui::TextDisabled("Boss fights");
  bool bar = harmony::boss_hud::Enabled();
  if (ImGui::Checkbox("Boss HP bar##hud", &bar)) {
    harmony::boss_hud::SetEnabled(bar);
    dirty = true;
  }
  tip("Bottom centre, once you are near the boss or it is hit.");
  ImGui::SameLine();
  ImGui::BeginDisabled(!bar);
  bool numbers = harmony::boss_hud::ShowNumbers();
  if (ImGui::Checkbox("HP numbers##hud", &numbers)) {
    harmony::boss_hud::SetShowNumbers(numbers);
    dirty = true;
  }
  ImGui::EndDisabled();
  bool card = harmony::damage_meter::CardEnabled();
  if (ImGui::Checkbox("MVP card when the boss goes down##hud", &card)) {
    harmony::damage_meter::SetCardEnabled(card);
    dirty = true;
  }
  tip("Party damage card after a boss kill. Sharing your damage with the party is a\n"
      "separate option (Boss Rush tab) and stays on even when the card is hidden.");
  if (ImGui::Checkbox("Boss Rush timer##hud", &E().rush_timer_hud)) dirty = true;
  tip("Top left during a Boss Rush. The run is still timed and personal bests still save.");
  bool endless_card = harmony::endless::CardEnabled();
  if (ImGui::Checkbox("Endless run scoreboard##hud", &endless_card)) {
    harmony::endless::SetCardEnabled(endless_card);
    dirty = true;
  }
  tip("The card that sums up an Endless run per player when it ends.\n"
      "Best waves still save; F6 > Boss Rush can show the last card again.");

  ImGui::Spacing();
  ImGui::TextDisabled("Loot");
  if (ImGui::Checkbox("Loot feed pop-ups##hud", &E().loot_feed_enabled)) dirty = true;
  tip("Top right, when you or a teammate picks something up.\n"
      "Minimum rarity and the feed's player are in the Loot tab.");
  if (ImGui::Checkbox("Party Loot panel in the lobby##hud", &E().loot_lobby_panel)) dirty = true;

  ImGui::Spacing();
  ImGui::TextDisabled("Sell Extras");
  {
    const std::string lbl = "Sell Extras panel on the Make preparations screen (" + SellHotkeyName() + ")##hud";
    if (ImGui::Checkbox(lbl.c_str(), &E().shop_panel)) dirty = true;
  }
  tip("Shows on the Make preparations screen (Single Player / co-op lobby): what Sell Extras would sell and the gold.\n"
      "Press the key twice there to sell. It sells spare weapons, armor and accessories;\n"
      "consumables, subweapons, spells, souls, glyphs, other magic and martial arts are never sold, and\n"
      "equipped items are always kept. The key works even when the panel is hidden.");
  ImGui::SetNextItemWidth(120.0f);
  if (ImGui::SliderInt("Sell Extras: keep at least##hud", &E().sell_keep, kSellKeepMin, 9)) {
    E().sell_keep = std::clamp(E().sell_keep, kSellKeepMin, 9);
    E().sell_scan_requested = true;
    E().sell_armed = false;
    dirty = true;
  }
  tip("Copies of each item Sell Extras always keeps (at least 2).");

  ImGui::Spacing();
  ImGui::TextDisabled("Voices");
  int voice = static_cast<int>(harmony::voice_language::Choice()) + 1;
  ImGui::SetNextItemWidth(160.0f);
  if (ImGui::Combo("Voice language##hud", &voice, "The game's language\0English\0Japanese\0")) {
    harmony::voice_language::SetChoice(static_cast<harmony::voice_language::Voice>(voice - 1));
    dirty = true;
  }
  tip("The language your character speaks. It stays until you change it, here or on character select\n"
      "(hold RT while you confirm your character: the other language).\n"
      "Teammates hear you in it, and you hear each of them in theirs.");

  ImGui::Spacing();
  ImGui::TextDisabled("Other");
  bool mates = harmony::teammates::Enabled();
  if (ImGui::Checkbox("Teammate arrows##hud", &mates)) {
    harmony::teammates::SetEnabled(mates);
    dirty = true;
  }
  tip("Co-op: a small arrow at the screen edge for each teammate who is far away in the stage,\n"
      "with their name and distance; red DOWN when they are a skeleton waiting for a revive.\n"
      "Your own position is still sent, so teammates keep their arrow to you.");
  if (ImGui::Checkbox("Skeleton self-revive progress##hud", &E().skeleton_revive_hud)) dirty = true;
  tip("Bottom centre while you are a skeleton. Reviving still works when hidden.");
  if (harmony::level_up::DrawSettings()) dirty = true;
  bool popup = harmony::achievements::PopupEnabled();
  if (ImGui::Checkbox("Achievement pop-ups##hud", &popup)) {
    harmony::achievements::SetPopupEnabled(popup);
    dirty = true;
  }
  tip("Lower middle, when you unlock an achievement. The list is in the Achievements tab and the main menu.");
  ImGui::SameLine();
  bool popup_sound = harmony::achievements::SoundEnabled();
  if (ImGui::Checkbox("Sound##hud_achievement", &popup_sound)) {
    harmony::achievements::SetSoundEnabled(popup_sound);
    dirty = true;
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Test##hud_achievement")) harmony::achievements::ShowTestPopup();
  bool chime = harmony::card_sound::SixStarEnabled();
  if (ImGui::Checkbox("6-star drop chime##hud", &chime)) {
    harmony::card_sound::SetSixStarEnabled(chime);
    dirty = true;
  }
  tip("Plays when you or a teammate gets a 6-star drop, at your game SFX volume.\n"
      "It goes before the level-up jingle and the card sounds.");
  ImGui::SameLine();
  ImGui::BeginDisabled(!chime);
  if (ImGui::SmallButton("Test##hud_six_star")) harmony::card_sound::PlaySixStar();
  ImGui::EndDisabled();
  int shatter = harmony::sorin_crush::ScreenEffect();
  ImGui::SetNextItemWidth(120.0f);
  if (ImGui::Combo("Sorin's dual crush on screen##hud", &shatter, "Full\0Light\0Off\0")) {
    harmony::sorin_crush::SetScreenEffect(shatter);
    dirty = true;
  }
  tip("Full: every player's screen shakes, is cut up, stops for a moment and shatters.\n"
      "Light: clear glass and a little shake, the picture never stops. Off: only faint cuts.\n"
      "The damage is the same, and nobody can be hurt while it plays.");
  ImGui::SameLine();
  if (ImGui::SmallButton("Test##hud_sorin_crush")) harmony::sorin_crush::Preview();
  if (dirty) SaveExtrasConfigLocked(E());
  lock.unlock();  // stage_flow takes its own lock

  bool prompt = harmony::stage_flow::ShowPostBossPrompt();
  if (ImGui::Checkbox("Quick Farm banner on the results screen##hud", &prompt)) {
    harmony::stage_flow::SetShowPostBossPrompt(prompt);
  }
  tip("Top centre after a boss. Quick Farm itself (F5, [Y] if allowed) still works.");
}

// ================================================================================
// F6 Tab #3: BossRushTab (Boss Practice Warp & 11-Boss Rush Gauntlet)
// ================================================================================

void BossRushTab::Draw() {
  const bool in_stage = harmony::stage_flow::IsInStage();
  const bool solo = harmony::stage_flow::CurrentStageIsSolo();
  const bool hosting = harmony::netplay::sessions::IsHosting();
  const bool is_guest = !solo && !hosting && harmony::netplay::online::Connected();
  const int active_ch = harmony::stage_flow::CurrentStageChapter();

  // ---- Section 0: Boss HP Bar (local only) ----
  if (ImGui::CollapsingHeader("Boss HP Bar", ImGuiTreeNodeFlags_DefaultOpen)) {
    std::lock_guard lock(E().mutex);
    bool bar = harmony::boss_hud::Enabled(), numbers = harmony::boss_hud::ShowNumbers();
    bool dirty = false;
    if (ImGui::Checkbox("Show boss HP bar", &bar)) {
      harmony::boss_hud::SetEnabled(bar);
      dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Show HP numbers", &numbers)) {
      harmony::boss_hud::SetShowNumbers(numbers);
      dirty = true;
    }
    ImGui::TextDisabled("Appears near the boss or once it is hit. Only on your screen; nothing is sent to the party.");
    bool card = harmony::damage_meter::CardEnabled(), share = harmony::damage_meter::ShareEnabled();
    if (ImGui::Checkbox("MVP / results card when a stage ends", &card)) {
      harmony::damage_meter::SetCardEnabled(card);
      dirty = true;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Boss down: the MVP card (damage dealt, kills, deaths, damage taken, heals).\n"
                        "Failed stage (wipe or time-out): a results card with the same numbers.\n"
                        "Every stage is logged to hrmod/run_stats.tsv either way.");
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Share my damage with the party", &share)) {
      harmony::damage_meter::SetShareEnabled(share);
      dirty = true;
    }
    if (dirty) SaveExtrasConfigLocked(E());
  }

  // ---- Co-op Map Pings (local display; the ping itself goes to the party) ----
  if (ImGui::CollapsingHeader("Co-op Map Pings", ImGuiTreeNodeFlags_DefaultOpen)) {
    std::lock_guard lock(E().mutex);
    bool pings = harmony::map_ping::Enabled(), pad = harmony::map_ping::PadCombo();
    bool dirty = false;
    if (ImGui::Checkbox("Map pings", &pings)) {
      harmony::map_ping::SetEnabled(pings);
      dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Click both sticks (L3 + R3) to ping", &pad)) {
      harmony::map_ping::SetPadCombo(pad);
      dirty = true;
    }
    ImGui::TextDisabled("Press G (rebind in Settings > Keybinds) to mark where you stand. Teammates in "
                        "the same chapter see an arrow to it with your name and distance for 8 s; "
                        "as a skeleton it says HELP.");
    if (dirty) SaveExtrasConfigLocked(E());
  }

  // ---- Section 1: Boss Practice Warp ----
  if (ImGui::CollapsingHeader("Boss Practice Warp (Solo & Co-op)", ImGuiTreeNodeFlags_DefaultOpen)) {
    bool do_warp = false;
    int warp_ch = 0;
    bool warp_alt = false;
    {
      std::lock_guard lock(E().mutex);
      if (in_stage && active_ch >= 1 && active_ch <= 11) {
        E().practice_warp_ch = active_ch;
      }
      const int ch = std::clamp(E().practice_warp_ch, 1, 11);
      ImGui::Text("Active Chapter: %s",
                  (in_stage && active_ch >= 1 && active_ch <= 11) ? kChapterNames[active_ch]
                                                                  : "Not in stage");
      if (in_stage && active_ch >= 1 && active_ch <= 11) {
        ImGui::TextDisabled("Target: %s", kBossWarps[active_ch].note);
      }

      if (!in_stage || is_guest) ImGui::BeginDisabled();
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.54f, 0.80f, 1.0f));
      const char* btn_lbl = solo ? "Warp to Boss (Now)" : "Warp Party to Boss (P2P)";
      if (ImGui::Button(btn_lbl)) {
        do_warp = true;
        warp_ch = ch;
        warp_alt = !E().rush.warp_into_arena;
      }
      ImGui::PopStyleColor();
      if (!in_stage || is_guest) ImGui::EndDisabled();

      ImGui::SameLine();
      if (ImGui::Checkbox("Warp inside the boss arena", &E().rush.warp_into_arena)) {
        SaveExtrasConfigLocked(E());
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "ON (default): land inside the boss room, next to its entrance.\n"
            "OFF: stop just outside the boss door.\n"
            "Used by the warp button, F3 and Boss Rush.");
      }
      if (is_guest) {
        ImGui::TextColored(ImVec4(0.65f, 0.90f, 1.0f, 1.0f),
                           "Co-op Guest: When the Host warps, you will warp together automatically.");
      }
    }
    if (do_warp && warp_ch >= 1 && warp_ch <= 11) {
      TriggerBossWarpInternal(warp_ch, warp_alt, !solo);
    }
  }

  ImGui::Separator();

  // ---- Section 2: 11-Boss Rush Gauntlet ----
  if (ImGui::CollapsingHeader("11-Boss Rush Gauntlet (Timed Ch. 1-11 Chain)",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    bool start_rush = false;
    int start_ch_req = 1;
    bool start_hard_req = true;
    int start_tier_mode = 2;
    bool stop_rush = false;

    {
      std::lock_guard lock(E().mutex);
      auto& r = E().rush;

      if (r.active) {
        const auto now = Clock::now();
        const uint32_t tot =
            r.is_remote_mirror
                ? r.frozen_total_ms
                : MsSince(r.run_start, now);
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.32f, 1.0f),
                           "GAUNTLET ACTIVE: Ch. %d -> Ch. %d (%s) | Current: %s", r.start_ch,
                           r.end_ch, kTierModeNames[std::clamp(r.tier_mode, 0, 3)],
                           kChapterNames[std::clamp(r.current_ch, 1, 11)]);
        ImGui::Text("Elapsed: %s   |   Deaths: %d", FormatTimerMs(tot).c_str(), r.deaths);
        if (r.endless) {
          const int wave = std::max(1, r.wave);
          ImGui::TextColored(ImVec4(0.85f, 0.55f, 1.0f, 1.0f),
                             "ENDLESS: wave %d (loop %d), %d boss%s beaten. Enemies over %s: HP x%.2f, damage x%.2f, "
                             "speed x%.2f",
                             wave, harmony::endless::core::LoopOf(wave, r.start_ch, r.end_ch), wave - 1,
                             wave == 2 ? "" : "es", kTierModeNames[std::clamp(r.endless_start_tier, 0, 3)],
                             harmony::endless::core::HpMult(wave), harmony::endless::core::AtkMult(wave),
                             harmony::endless::core::SpeedMult(wave));
        }
        if (!is_guest) {
          if (ImGui::Button(r.endless ? "End Endless Run (show scoreboard)" : "Stop / Abandon Gauntlet")) {
            stop_rush = true;
          }
          ImGui::SameLine();
          if (ImGui::Button("Skip / Force Next Boss") && (r.endless || r.current_ch < r.end_ch)) {
            // Endless: skipping doesn't count as a wave: same strength, next chapter of the loop.
            r.current_ch = r.endless ? harmony::endless::core::NextChapter(r.current_ch, r.start_ch, r.end_ch)
                                     : r.current_ch + 1;
            start_ch_req = r.current_ch;
            start_hard_req = (r.tier_mode > 0);
            start_tier_mode = r.tier_mode;
            start_rush = true;
          }
        }
      } else {
        if (is_guest) ImGui::BeginDisabled();

        // Preset Route buttons
        ImGui::TextDisabled("Quick Route:");
        ImGui::SameLine();
        if (ImGui::SmallButton("Full 11-Boss (1-11)")) { r.start_ch = 1; r.end_ch = 11; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Base Castle (1-6)")) { r.start_ch = 1; r.end_ch = 6; }
        ImGui::SameLine();
        if (ImGui::SmallButton("DLC Gauntlet (7-11)")) { r.start_ch = 7; r.end_ch = 11; }

        ImGui::SetNextItemWidth(130.0f);
        if (ImGui::Combo("Difficulty##br_tier", &r.tier_mode, kTierModeNames, 4)) {
          r.tier_pick = std::clamp(r.tier_mode, 0, 3);
          SaveExtrasConfigLocked(E());
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::SliderInt("Start Ch", &r.start_ch, 1, 11)) {
          if (r.end_ch < r.start_ch) r.end_ch = r.start_ch;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::SliderInt("End Ch", &r.end_ch, r.start_ch, 11)) {}

        bool dirty = false;
        if (ImGui::Checkbox("Auto-Warp to the Boss on Stage Start", &r.auto_warp)) dirty = true;
        ImGui::SameLine();
        if (ImGui::Checkbox("Auto-Advance on Boss Clear", &r.auto_advance)) dirty = true;
        if (harmony::stage_flow::LobbySkipBuilt()) {
          // Shown once the start step exists for at least one kind of player (stage_flow.cpp, kStartStepBuilt).
          if (ImGui::Checkbox("Skip the lobby between bosses", &r.skip_lobby)) dirty = true;
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(
                "After a boss clear the Results screen still saves your loot, then everyone goes straight\n"
                "into the next stage instead of through the lobby. Guests follow the host. If the skip\n"
                "can't happen, the party goes through the lobby as before.");
          }
        }
        if (ImGui::Checkbox("Endless mode: random bosses, each one stronger, from the Difficulty above to Legend",
                            &r.endless)) {
          dirty = true;
        }
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(
              "Random bosses from the route (Start Ch -> End Ch), never the same one twice in a row, until\n"
              "the party fails a stage (wipe, time-out, quitting it) or the host ends the run. The party\n"
              "always lands in the boss room. Wave 1 plays like the regular game on the Difficulty picked\n"
              "above (enemies and loot). Every boss beaten is a wave: enemies get HP x%.2f and damage\n"
              "x%.2f per wave on top of that, compounding (wave 12: HP x%.2f), and speed +%.0f%% per wave\n"
              "(at most x%.2f). Loot climbs a tier (Normal, Hard, Hard+, Legend; up to the highest one you\n"
              "have unlocked) once boss HP has caught up with that tier: at waves %d, %d and %d until it is\n"
              "Legend. A step only upgrades the loot: the enemies keep following the wave curve.\n"
              "When the run ends, a scoreboard sums up each player's whole run.",
              1.0f + harmony::endless::core::kHpPerWave, 1.0f + harmony::endless::core::kAtkPerWave,
              harmony::endless::core::HpMult(12), harmony::endless::core::kSpeedPerWave * 100.0f,
              harmony::endless::core::kSpeedCap, harmony::endless::core::LootStepWave(1),
              harmony::endless::core::LootStepWave(2), harmony::endless::core::LootStepWave(3));
        }
        if (dirty) SaveExtrasConfigLocked(E());

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.58f, 0.28f, 1.0f));
        if (ImGui::Button(r.endless ? "Start Endless Run!" : "Start Boss Rush Gauntlet!")) {
          BeginBossRushLocked(E());
          start_rush = true;
          start_ch_req = r.current_ch;
          start_hard_req = (r.tier_mode > 0);
          start_tier_mode = r.tier_mode;
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(
              "Start from Solo Chapter Select, Co-op Host Lobby, or mid-stage!\n"
              "Automatically sets the selected tier, launches Chapter 1 (or your Start Ch),\n"
              "warps straight to each boss door, saves boss loot after every kill, and\n"
              "chains right into the next chapter back-to-back!");
        }
        if (r.finished) {
          ImGui::SameLine();
          if (ImGui::SmallButton("Clear Summary HUD")) {
            r.finished = false;
            BroadcastBossRushStateLocked(E());
          }
        }
        if (is_guest) ImGui::EndDisabled();
      }

      // Personal Bests & Split Table
      ImGui::Separator();
      const int tm = std::clamp(r.tier_mode, 0, 3);
      ImGui::TextDisabled("Personal Bests (%s):  11-Boss: %s  |  Base 1-6: %s  |  DLC 7-11: %s",
                          kTierModeNames[tm],
                          r.pb_full_ms[tm] ? FormatTimerMs(r.pb_full_ms[tm]).c_str() : "--:--.-",
                          r.pb_base_ms[tm] ? FormatTimerMs(r.pb_base_ms[tm]).c_str() : "--:--.-",
                          r.pb_dlc_ms[tm] ? FormatTimerMs(r.pb_dlc_ms[tm]).c_str() : "--:--.-");
      // Endless bests are kept per start Difficulty (during a run tier_mode is the loot tier).
      const int etm = r.endless && r.active ? std::clamp(r.endless_start_tier, 0, 3) : tm;
      ImGui::TextDisabled("Endless best (from %s): %d boss%s beaten", kTierModeNames[etm], r.endless_best[etm],
                          r.endless_best[etm] == 1 ? "" : "es");
      if (harmony::endless::HaveLastCard()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Show last Endless scoreboard")) harmony::endless::ShowLastCard();
      }

      bool has_splits = false;
      for (uint32_t s : r.splits_ms) {
        if (s > 0) { has_splits = true; break; }
      }
      if (has_splits && ImGui::BeginTable("##br_splits", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg,
                                          ImVec2(0.0f, 150.0f))) {
        ImGui::TableSetupColumn("Boss", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Split", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableHeadersRow();
        for (int c = r.start_ch; c <= r.end_ch; ++c) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::Text("%s", kChapterNames[c]);
          ImGui::TableNextColumn();
          if (r.splits_ms[c - 1] > 0) {
            ImGui::TextColored(ImVec4(0.45f, 0.96f, 0.55f, 1.0f), "%s",
                               FormatTimerMs(r.splits_ms[c - 1]).c_str());
          } else if (r.active && c == r.current_ch) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "In Progress");
          } else {
            ImGui::TextDisabled("--");
          }
        }
        ImGui::EndTable();
      }
    }

    if (stop_rush) {
      std::string msg;
      {
        std::lock_guard lock(E().mutex);
        msg = StopBossRushLocked(E());
      }
      harmony::stage_flow::CancelPendingTransition();
      if (!msg.empty()) harmony::notice::Post(msg, 5.0);
    }

    if (start_rush) {
      RememberPreRunTier();
      LaunchBossRush(start_ch_req, start_hard_req, start_tier_mode);
      SyncEndlessStartTier(start_tier_mode);
    }
  }
}

// ---- Optional Debug Image Dumper -----------------------------------------------

void MaybeStartImageDump() {
  const char* dir = std::getenv("HRMOD_DUMP_IMAGE");
  if (!dir || !*dir) return;
  std::string out_dir = dir;
  std::thread([out_dir]() {
    std::this_thread::sleep_for(std::chrono::seconds(4));
    auto* mem = REX_KERNEL_MEMORY();
    if (!mem) return;
    constexpr uint32_t kBase = 0x82000000u;
    constexpr uint32_t kEnd = 0x83800000u;
    std::ofstream out(std::filesystem::path(out_dir) / "guest_image.bin",
                      std::ios::binary | std::ios::trunc);
    if (!out) return;
    std::vector<uint8_t> zero(0x1000, 0);
    uint32_t dumped = 0;
    for (uint32_t a = kBase; a < kEnd; a += 0x1000u) {
      const auto* p = mem->TranslateVirtual<const uint8_t*>(a);
      bool ok = false;
#if defined(_WIN32)
      MEMORY_BASIC_INFORMATION mbi{};
      if (p && VirtualQuery(p, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.State == MEM_COMMIT &&
          !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        ok = true;
      }
#endif
      if (ok) {
        out.write(reinterpret_cast<const char*>(p), 0x1000);
        ++dumped;
      } else {
        out.write(reinterpret_cast<const char*>(zero.data()), 0x1000);
      }
    }
    REXLOG_INFO("[extras] Guest image dump written ({} committed pages)", dumped);
  }).detach();
}

// ---- Dev test driver entry points (testbot.cpp) --------------------------------

bool OutfitHasCustomColours(int char_id, int outfit) {
  if (char_id < 1 || char_id > kCharCount || outfit < 0 || outfit > 7) return false;
  std::array<PaletteSpec, 8> specs{};
  std::array<bool, 8> active{};
  std::lock_guard lock(E().mutex);
  GatherColSlotSpecsLocked(char_id, specs, active);
  return active[outfit];
}

void TestOutfit(int char_id, int slot) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || char_id < 1 || char_id > kCharCount) return;  // the outfit table has one byte per character
  const uint8_t v = static_cast<uint8_t>(std::clamp(slot, 0, 7));
  auto* p = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr);
  p[kSaveCharColorBaseOff + static_cast<uint32_t>(char_id)] = v;
  p[kSaveColorSlotOff] = v;
  REXLOG_INFO("[test] outfit of character {} set to {}", char_id, v);
}

// Dev (bot test "roster"): log the roster; select_id > 0 also picks that character.
void TestRoster(int select_id) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;
  auto rd = [&](uint32_t addr) {
    return rex::memory::load_and_swap<uint32_t>(mem->TranslateVirtual<const uint8_t*>(addr));
  };
  const uint32_t mgr = rd(kRosterPtrAddr);
  if (!mgr) {
    REXLOG_WARN("[test] roster: not built yet");
    return;
  }
  const uint32_t begin = rd(mgr + 4u), end = rd(mgr + 8u);
  const uint32_t count = end > begin ? (end - begin) / kRosterStride : 0u;
  int index = -1;
  for (uint32_t i = 0; i < count && i < 32u; ++i) {
    const uint32_t rec = begin + i * kRosterStride;
    const uint32_t id = rd(rec);
    if (static_cast<int>(id) == select_id) index = static_cast<int>(i);
    REXLOG_INFO("[test] roster {}: id {} module '{}' sprite '{}'", i, id,
                mem->TranslateVirtual<const char*>(rec + 5u),
                mem->TranslateVirtual<const char*>(rec + 517u));
  }
  if (select_id <= 0) return;
  if (index < 0 || select_id > kCharCount) {
    REXLOG_WARN("[test] roster: character {} is not in the roster", select_id);
    return;
  }
  // What the select screen stores when a character is confirmed (sub_82411980)
  auto* sm = mem->TranslateVirtual<uint8_t*>(kSaveManagerAddr);
  sm[4032] = static_cast<uint8_t>(index);
  sm[kSaveCharIdOff] = static_cast<uint8_t>(select_id);
  sm[kSaveColorSlotOff] = 0;
  sm[17120] = static_cast<uint8_t>(select_id);
  sm[kSaveCharColorBaseOff + select_id] = 0;
  std::lock_guard lock(E().mutex);
  E().pending_validate_char_id = select_id;  // default equipment, on the game's own thread
  REXLOG_INFO("[test] roster: selected character {} (entry {})", select_id, index);
}

// Dev probe (bot test "palette_scan"): where else does guest memory hold a character's outfit
// palettes? Looks for entries 1..8 of slots 0 and 4 in the file's own form and in the usual
// converted forms (8-bit channels in 4 orders and 3 expansions, 15-bit words BE/LE).
void TestPaletteScan(int char_id) {
#if defined(_WIN32)
  if (char_id < 1 || char_id > kCharCount) return;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;
  std::array<uint8_t, kColPalSetBytes> pristine{};
  uint8_t* col_ptr = nullptr;
  {
    std::lock_guard lock(E().mutex);
    if (!E().live_col[char_id].ptr) {
      REXLOG_INFO("[extras] palscan: no .COL copy known for {}", kCharNames[char_id]);
      return;
    }
    pristine = E().live_col[char_id].pristine;
    col_ptr = E().live_col[char_id].ptr;
  }
  struct Pat {
    std::string name;
    int slot;
    std::vector<uint8_t> val, mask;
  };
  std::vector<Pat> pats;
  auto expand = [](int how, int v) -> uint8_t {
    if (how == 0) return static_cast<uint8_t>(v << 3);
    if (how == 1) return static_cast<uint8_t>((v << 3) | (v >> 2));
    if (how == 2) return static_cast<uint8_t>((v * 255 + 15) / 31);
    return static_cast<uint8_t>(v);  // how 3: 5-bit value kept, any alpha
  };
  for (int slot : {0, 4}) {
    const uint8_t* e = pristine.data() + slot * 64;
    Pat raw{"file BGRA", slot, {}, {}};
    for (int i = 1; i <= 8; ++i) {
      for (int k = 0; k < 4; ++k) {
        raw.val.push_back(e[i * 4 + k]);
        raw.mask.push_back(0xFF);
      }
    }
    pats.push_back(raw);
    // Big-endian 32-bit words, i.e. the 5-bit file bytes reversed per entry (A,R,G,B).
    Pat rev{"file ARGB(5bit)", slot, {}, {}};
    for (int i = 1; i <= 8; ++i) {
      for (int k = 3; k >= 0; --k) {
        rev.val.push_back(e[i * 4 + k]);
        rev.mask.push_back(k == 3 ? 0x00 : 0xFF);
      }
    }
    pats.push_back(rev);
    static constexpr const char* kOrders[4] = {"ARGB", "RGBA", "BGRA", "ABGR"};
    for (int how = 0; how < 4; ++how) {
      for (int o = 0; o < 4; ++o) {
        Pat p{std::string("8bit ") + kOrders[o] + " x" + std::to_string(how), slot, {}, {}};
        for (int i = 1; i <= 8; ++i) {
          const uint8_t b = expand(how, e[i * 4 + 0]), g = expand(how, e[i * 4 + 1]),
                        r = expand(how, e[i * 4 + 2]);
          for (const char c : std::string_view(kOrders[o])) {
            p.val.push_back(c == 'R' ? r : c == 'G' ? g : c == 'B' ? b : 0);
            p.mask.push_back(c == 'A' ? 0x00 : 0xFF);
          }
        }
        pats.push_back(p);
      }
    }
    for (int swap = 0; swap < 2; ++swap) {
      for (int be = 0; be < 2; ++be) {
        Pat p{std::string("15bit ") + (swap ? "BGR " : "RGB ") + (be ? "BE" : "LE"), slot, {}, {}};
        for (int i = 1; i <= 8; ++i) {
          const int b = e[i * 4 + 0], g = e[i * 4 + 1], r = e[i * 4 + 2];
          const uint16_t w = static_cast<uint16_t>(swap ? ((b << 10) | (g << 5) | r)
                                                        : ((r << 10) | (g << 5) | b));
          const uint8_t hi = static_cast<uint8_t>(w >> 8), lo = static_cast<uint8_t>(w & 0xFF);
          p.val.push_back(be ? hi : lo);
          p.mask.push_back(be ? 0x7F : 0xFF);
          p.val.push_back(be ? lo : hi);
          p.mask.push_back(be ? 0xFF : 0x7F);
        }
        pats.push_back(p);
      }
    }
    // 16-bit 565 (R,B 5-bit, G 6-bit) and 4444 (top 4 bits), BE/LE, RGB and BGR order.
    for (int fmt = 0; fmt < 2; ++fmt) {
      for (int swap = 0; swap < 2; ++swap) {
        for (int be = 0; be < 2; ++be) {
          Pat p{std::string(fmt ? "4444 " : "565 ") + (swap ? "BGR " : "RGB ") + (be ? "BE" : "LE"),
                slot, {}, {}};
          for (int i = 1; i <= 8; ++i) {
            const int b = e[i * 4 + 0], g = e[i * 4 + 1], r = e[i * 4 + 2];
            const int c0 = swap ? b : r, c2 = swap ? r : b;
            uint16_t w = 0, m = 0;
            if (fmt == 0) {
              w = static_cast<uint16_t>((c0 << 11) | ((g << 1) << 5) | c2);
              m = 0xFFDF;  // ignore the low green bit
            } else {
              w = static_cast<uint16_t>(((c0 >> 1) << 8) | ((g >> 1) << 4) | (c2 >> 1));
              m = 0x0FFF;
            }
            const uint8_t hi = static_cast<uint8_t>(w >> 8), lo = static_cast<uint8_t>(w & 0xFF);
            const uint8_t mh = static_cast<uint8_t>(m >> 8), ml = static_cast<uint8_t>(m & 0xFF);
            p.val.push_back(be ? hi : lo);
            p.mask.push_back(be ? mh : ml);
            p.val.push_back(be ? lo : hi);
            p.mask.push_back(be ? ml : mh);
          }
          pats.push_back(p);
        }
      }
    }
  }
  int hits = 0;
  const auto t0 = Clock::now();
  for (uint64_t a = 0x10000; a < 0x100000000ull && hits < 200; a += 0x10000) {
    const uint32_t ga = static_cast<uint32_t>(a);
    const auto* p = mem->TranslateVirtual<const uint8_t*>(ga);
    if (!p) continue;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || mbi.Protect == 0) {
      continue;
    }
    const auto* region_end = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
    const size_t len = static_cast<size_t>(std::min<ptrdiff_t>(region_end - p, 0x10000));
    for (const auto& pat : pats) {
      const size_t n = pat.val.size();
      if (len < n) continue;
      for (size_t i = 0; i + n <= len && hits < 200; ++i) {
        if ((p[i] & pat.mask[0]) != pat.val[0]) continue;
        size_t k = 1;
        while (k < n && (p[i + k] & pat.mask[k]) == (pat.val[k] & pat.mask[k])) ++k;
        if (k < n) continue;
        const bool is_col = p + i == col_ptr + kColPalOffset + pat.slot * 64 + 4;
        REXLOG_INFO("[extras] palscan: {} slot {} [{}] at {:08X}{}", kCharNames[char_id], pat.slot,
                    pat.name, ga + static_cast<uint32_t>(i), is_col ? " (the .COL read buffer)" : "");
        ++hits;
      }
    }
  }
  REXLOG_INFO("[extras] palscan: done, {} hit(s) in {:.1f} s", hits,
              std::chrono::duration<double>(Clock::now() - t0).count());
#else
  (void)char_id;
#endif
}

void TestAdjustHp(float delta) {
  std::lock_guard lock(E().mutex);
  E().test_hp_delta += delta;
}

void TestSetStatus(int id, float secs) {
  std::lock_guard lock(E().mutex);
  E().test_status = id;
  E().test_status_secs = secs;
}

size_t TestSetWish(int item_type, int item_id, bool on) {
  std::lock_guard lock(E().mutex);
  const uint64_t key = ItemKey(item_type, item_id);
  if (on) {
    E().wishlist.insert(key);
  } else {
    E().wishlist.erase(key);
  }
  SaveExtrasConfigLocked(E());  // same path as ticking the Wish box in F6 > Loot
  return E().wishlist.size();
}

void TestRequestWarp(float x, float y, const std::string& label) {
  std::lock_guard lock(E().mutex);
  E().pending_warp = true;
  E().pending_warp_x = x;
  E().pending_warp_y = y;
  E().pending_warp_label = label;
  E().pending_warp_settle = false;  // raw test warps land exactly where asked
}

bool TestBossWarp(int chapter, bool outside_door, float sink_px) {
  if (chapter < 1 || chapter > 11) return false;
  {
    std::lock_guard lock(E().mutex);
    E().test_warp_sink = sink_px;
  }
  TriggerBossWarpInternal(chapter, outside_door, !harmony::stage_flow::CurrentStageIsSolo());
  return true;
}

bool TestStartBossRush(int start_ch, int end_ch, int tier_mode, bool endless, int start_wave) {
  start_ch = std::clamp(start_ch, 1, 11);
  end_ch = std::clamp(end_ch, start_ch, 11);
  tier_mode = std::clamp(tier_mode, 0, 3);
  {
    std::lock_guard lock(E().mutex);
    E().rush.start_ch = start_ch;
    E().rush.end_ch = end_ch;
    E().rush.tier_mode = tier_mode;
    E().rush.endless = endless;
    BeginBossRushLocked(E());
    if (endless && start_wave > 1) {
      // Test bed: start further into a run (that wave's curve and loot tier).
      E().rush.wave = start_wave;
      E().rush.tier_mode = harmony::endless::core::LootTier(start_wave, E().rush.endless_start_tier);
      BroadcastBossRushStateLocked(E());
    }
    start_ch = E().rush.current_ch;  // Endless: a random boss of the route
    tier_mode = E().rush.tier_mode;
  }
  if (endless) RememberPreRunTier();
  const bool launched = LaunchBossRush(start_ch, tier_mode > 0, tier_mode);
  if (endless) SyncEndlessStartTier(tier_mode);
  return launched;
}

std::pair<int, int> RushRoute() {
  std::lock_guard lock(E().mutex);
  const int start = std::clamp(E().rush.start_ch, 1, 11);
  return {start, std::clamp(E().rush.end_ch, start, 11)};
}

RushBest BestRun(int start_ch, int end_ch, int tier) {
  tier = std::clamp(tier, 0, 3);
  std::lock_guard lock(E().mutex);
  const auto& r = E().rush;
  RushBest best;
  best.endless_bosses = r.endless_best[tier];
  if (const uint32_t* pb = PbFor(r, start_ch, end_ch, tier)) best.boss_rush_ms = *pb;
  return best;
}

harmony::achievements::Rush RushNow() {
  std::lock_guard lock(E().mutex);
  const auto& r = E().rush;
  return {r.active && !r.finished, r.endless, r.start_ch, r.end_ch, r.wave};
}

bool HasSorin() { return ListedCharCount() == kCharCount; }

std::vector<uint32_t> PlusItems() {
  std::vector<uint32_t> out;
  std::lock_guard lock(E().mutex);
  for (const auto& [key, item] : E().item_meta) {
    const int type = static_cast<int>(key >> 32), id = static_cast<int>(key & 0xFFFFFFFFu);
    if ((type != 3 && type != 4) || !(item.name.ends_with(" +1") || item.name.ends_with(" +2"))) continue;
    if (const uint32_t gid = ToGlobalItemId(type, id)) out.push_back(gid);
  }
  return out;
}

void BeginRushFromMenu(bool endless, int first_ch, int start_ch, int end_ch, int tier) {
  {
    std::lock_guard lock(E().mutex);
    auto& r = E().rush;
    if (r.active && !r.is_remote_mirror) {
      StopBossRushLocked(E());
      r.pending_restore_tier = false;  // the player has just picked the tier
    }
    r.start_ch = start_ch;
    r.end_ch = end_ch;
    r.tier_mode = std::clamp(tier, 0, 3);
    r.endless = endless;
    BeginBossRushLocked(E());
    r.current_ch = first_ch;  // Endless: the random chapter chapter select came up with
    BroadcastBossRushStateLocked(E());
  }
  if (endless) {
    RememberPreRunTier();
    SyncEndlessStartTier(tier);
  }
  REXLOG_INFO("[mod] {} started from the game's menu: Chapters {}-{}, first Chapter {}, tier {}",
              endless ? "Endless" : "Boss Rush", start_ch, end_ch, first_ch, kTierModeNames[std::clamp(tier, 0, 3)]);
}

std::string TestStopBossRush() {
  std::string msg;
  {
    std::lock_guard lock(E().mutex);
    msg = StopBossRushLocked(E());
  }
  harmony::stage_flow::CancelPendingTransition();
  return msg;
}

std::string TestDescribeRush() {
  std::lock_guard lock(E().mutex);
  const auto& r = E().rush;
  return fmt::format("active={} finished={} mirror={} endless={} wave={} ch={} route={}-{} tier={} | {}", r.active,
                     r.finished, r.is_remote_mirror, r.endless, r.wave, r.current_ch, r.start_ch, r.end_ch,
                     r.tier_mode, harmony::endless::DescribeForTest());
}

uint32_t TestLocalPlayer() { return g_test_local_player.load(std::memory_order_relaxed); }

int TestOwnedCount(uint32_t global_item_id) { return ReadOwnedCountByGid(global_item_id); }

uint32_t TestSellExtras(int keep, bool seed, int64_t gold) {
  std::lock_guard lock(E().mutex);
  E().sell_keep = std::clamp(keep, kSellKeepMin, 9);
  E().sell_test_seed = seed;
  E().sell_test_gold = seed ? gold : -1;
  E().sell_requested = true;
  return E().sell_done_seq;
}

void TestGiveItems(uint32_t first_gid, uint32_t last_gid, int count) {
  std::lock_guard lock(E().mutex);
  for (uint32_t gid = first_gid; gid <= last_gid && gid < kItemIdEnd; ++gid) {
    E().test_give.emplace_back(gid, count);
  }
}

bool TestSellMenuOpen() {
  std::lock_guard lock(E().mutex);
  return SellMenuOpenLocked();
}

void SellExtrasHotkey() {
  std::string msg;
  {
    std::lock_guard lock(E().mutex);
    const auto now = Clock::now();
    int items = 0;
    for (const auto& l : E().sell_plan) items += l.sell;
    if (!SellMenuOpenLocked()) {
      msg = "Sell Extras works on the Make preparations screen (Single Player / co-op lobby).";
    } else if (!E().sell_plan_valid || items == 0) {
      msg = "Sell Extras: nothing to sell.";
    } else if (!E().sell_armed || now - E().sell_armed_at > std::chrono::seconds(5)) {
      E().sell_armed = true;
      E().sell_armed_at = now;
      if (!E().shop_panel) {
        msg = "Sell Extras: press " + SellHotkeyName() + " again to sell " + std::to_string(items) +
              " item(s).";
      }
    } else {
      E().sell_armed = false;
      E().sell_requested = true;
    }
  }
  if (!msg.empty()) harmony::notice::Post(msg, 3.0);
}

uint32_t TestSellDoneSeq() {
  std::lock_guard lock(E().mutex);
  return E().sell_done_seq;
}

int ItemCategory(uint32_t global_item_id) { return FromGlobalItemId(global_item_id).first; }

int ItemStars(uint32_t global_item_id) {
  const auto [itype, iid] = FromGlobalItemId(global_item_id);
  std::lock_guard lock(E().mutex);
  const auto it = E().item_meta.find(ItemKey(itype, iid));
  return it != E().item_meta.end() ? it->second.rarity : 0;
}

int OwnedCount(uint32_t global_item_id) { return ReadOwnedCountByGid(global_item_id); }

bool GetStandingPicture(double seconds, StandingPicture* out) {
  std::lock_guard lock(E().mutex);
  const int live = ReadActiveCharId(), cid = live >= 1 ? live : 1;
  EnsureOrigColLoadedLocked(E(), cid);
  const PaletteSpec& spec = E().palettes[cid];
  const SpritePreview& sp = PreviewSpriteLocked(cid, spec);
  if (!sp.ok) return false;
  uint8_t pal[64];
  const uint8_t* orig = E().orig_col_pal0_7[cid].data() + ResolvePaletteSlotLocked(spec, cid) * 64;
  if (spec.theme_id > 0) TransformPaletteSlot64(orig, pal, spec);
  else std::memcpy(pal, orig, sizeof(pal));
  const auto& f = sp.frames[static_cast<size_t>(seconds * 4.0) % sp.frames.size()];
  out->w = sp.frame_w;
  out->h = f[3] - f[1];
  out->rgb.assign(static_cast<size_t>(out->w * out->h), 0u);
  const int left = (out->w - (f[2] - f[0])) / 2;
  for (int y = 0; y < out->h; ++y) {
    for (int x = f[0]; x < f[2]; ++x) {
      const uint8_t v = sp.idx[static_cast<size_t>((f[1] + y) * 128 + x)];
      if (!v) continue;
      const auto c = [&](int k) { return static_cast<uint32_t>(pal[v * 4 + k] * 255 / 31); };
      out->rgb[static_cast<size_t>(y * out->w + left + x - f[0])] = 0xFF000000u | (c(0) << 16) | (c(1) << 8) | c(2);
    }
  }
  return true;
}

int ActiveCharId() { return ReadActiveCharId(); }

std::vector<SavedLoadout> SavedLoadouts(int char_id) {
  std::vector<SavedLoadout> out;
  if (char_id < 1 || char_id > kCharCount) return out;
  std::lock_guard lock(E().mutex);
  for (const auto& preset : E().loadouts[char_id]) {
    auto& loadout = out.emplace_back();
    loadout.name = preset.name;
    loadout.slots = preset.slots;
    loadout.slot14_qty = preset.slot14_qty;
    for (size_t s = 0; s < loadout.items.size(); ++s) loadout.items[s] = LookupItemNameByGidLocked(E(), preset.slots[s]);
  }
  return out;
}

const char* CharacterName(int char_id) { return kCharNames[char_id >= 1 && char_id <= kCharCount ? char_id : 0]; }

std::string ItemName(uint32_t global_item_id) {
  std::lock_guard lock(E().mutex);
  return LookupItemNameByGidLocked(E(), global_item_id, nullptr);
}

std::string TestDescribeItem(uint32_t global_item_id) {
  const auto [itype, iid] = FromGlobalItemId(global_item_id);
  std::lock_guard lock(E().mutex);
  return std::to_string(itype) + ":" + std::to_string(iid) + " " +
         LookupItemNameLocked(E(), itype, iid, nullptr);
}

uint32_t ItemGlobalId(int item_type, int local_id) { return ToGlobalItemId(item_type, local_id); }

std::pair<int, int> ItemFromGlobalId(uint32_t global_item_id) {
  return FromGlobalItemId(global_item_id);
}

bool TestLocalPlayerPos(float* x, float* y) {
  const int64_t at = g_test_pos_at.load(std::memory_order_relaxed);
  if (at == 0) return false;
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          Clock::now().time_since_epoch()).count();
  if (now - at > 1000) return false;
  if (x) *x = g_test_pos_x.load(std::memory_order_relaxed);
  if (y) *y = g_test_pos_y.load(std::memory_order_relaxed);
  return true;
}

}  // namespace harmony::extras

// ---- Guest PPC Hooks: palette textures (co-op palette sync) ------------------------
// sub_823CBD10(palobj) builds a .COL's 4096-texel texture once; the handle comes back from
// sub_82615BE8 inside it. Remembered so changed palettes can be uploaded again later.
namespace {
thread_local uint32_t t_building_palobj = 0;
}

REX_HOOK_RAW(sub_823CBD10) {
  const uint32_t prev = t_building_palobj;
  t_building_palobj = ctx.r3.u32;
  __imp__sub_823CBD10(ctx, base);
  t_building_palobj = prev;
}

REX_HOOK_RAW(sub_82615BE8) {
  const uint32_t palobj = t_building_palobj;
  t_building_palobj = 0;  // only the call made by sub_823CBD10 itself
  __imp__sub_82615BE8(ctx, base);
  t_building_palobj = palobj;
  if (palobj) harmony::extras::OnPaletteTextureCreated(palobj, ctx.r3.u32);
}

// ---- Guest PPC Hook: sub_82223E70(delta) -> AddEnemyKillCount (#9) -------------
// Increments local Skeleton kill counter whenever local player kills an enemy while in Skeleton form.
REX_HOOK_RAW(sub_82223E70) {
  const int32_t delta = ctx.r3.s32;
  if (delta > 0) {
    std::lock_guard lock(harmony::extras::E().mutex);
    if (harmony::extras::E().in_skeleton) {
      harmony::extras::E().skeleton_kills += delta;
    }
  }
  __imp__sub_82223E70(ctx, base);
}
