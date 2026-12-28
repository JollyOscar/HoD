// harmonyrecomp - Unified 4-Tier Difficulty Progression & Expansion Manager

#include "mod_tiers.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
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
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xio.h>
#include <rex/system/xmemory.h>
#include <rex/system/xtypes.h>
#include <rex/types.h>
#include <rex/ui/windowed_app_context.h>

#include "ui_layout.h"
#include "mod_extras.h"
#include "achievements.h"
#include "asset_patch.h"
#include "stage_flow.h"
#include "skill_levels.h"
#include "testbot.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "randomizer.h"
#include "level_up.h"
#include "menu_tiers.h"
#include "card_rewards.h"
#include "card_rewards_core.h"
#include "cards.h"
#include "pity.h"
#include "curses.h"
#include "curses_page.h"
#include "party_scale.h"
#include "party_scale_core.h"
#include "pity_core.h"
#include "stage_flow.h"
#include "rival.h"
#include "rival_core.h"
#include "run_stats.h"
#include "safe_file.h"
#include "sorin_crush.h"
#include "rafe.h"
#include "rafe_cards.h"
#include "sorin_moves.h"
#include "sorin_skills_core.h"
#include "endless.h"
#include "practice.h"
#include "voice_language.h"
#include "weapon_special.h"
#include "yamato_wave.h"

using rex::X_STATUS;

// SDK kernel I/O implementations exported by rexruntime.dll.
namespace rex::system {
struct X_FILE_NETWORK_OPEN_INFORMATION;
}  // namespace rex::system

namespace rex::kernel::xboxkrnl {
u32 NtCreateFile_entry(mapped_u32 handle_out, u32 desired_access,
                       ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
                       ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                       mapped_u64 alloc_size, u32 file_attrs, u32 share_access,
                       u32 creation_disp, u32 create_opts);
u32 NtOpenFile_entry(mapped_u32 handle_out, u32 desired_access,
                     ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
                     ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                     u32 open_options);
u32 NtQueryFullAttributesFile_entry(
    ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
    ppc_ptr_t<rex::system::X_FILE_NETWORK_OPEN_INFORMATION> file_info);
u32 NtReadFile_entry(u32 handle, u32 event_handle, mapped_void apc_routine,
                     mapped_void apc_context,
                     ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                     mapped_void buffer, u32 buffer_length,
                     mapped_u64 byte_offset);
u32 NtWriteFile_entry(u32 handle, u32 event_handle, u32 apc_routine,
                      mapped_void apc_context,
                      ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                      mapped_void buffer, u32 buffer_length,
                      mapped_u64 byte_offset);
u32 NtClose_entry(u32 handle);
}  // namespace rex::kernel::xboxkrnl

namespace harmony::mod_tiers {
namespace {

// SaveData layout verified from TU2 default.xex (sub_82223348 / sub_822251E0 / sub_82479998):
//   - Global SaveManager singleton (TU2 2.04): 0x82933588
//   - SaveManager + 4028 (0xFBC): u32 stage_result (2 = stage cleared, 1 = failed/timeout, 0 = abort)
//   - SaveManager + 4036 (0xFC4): u8  is_hard (0 = Normal, 1 = Hard)
//   - SaveManager + 4120 (0x1018): 0x3B00-byte savedata.dat buffer
//   - savedata + 14012 + (chapter - 1) * 2 + 0: Normal clear flag (chapter 1..11)
//   - savedata + 14012 + (chapter - 1) * 2 + 1: Hard clear flag   (chapter 1..11)
constexpr uint32_t kSaveDataSize = 0x3B00;
constexpr uint32_t kSaveStageClearsOffset = 14012;  // 0x36BC
constexpr uint32_t kSaveCh6NormalClearOff = kSaveStageClearsOffset + 5 * 2 + 0;  // 14022
constexpr uint32_t kSaveCh6HardClearOff = kSaveStageClearsOffset + 5 * 2 + 1;    // 14023
constexpr uint32_t kSaveManagerTu2Addr = 0x82933588u;
constexpr uint32_t kSaveManagerResultOff = 4028;
constexpr uint32_t kSaveManagerIsHardOff = 4036;
constexpr uint32_t kSaveManagerBufferOff = 4120;

constexpr const char* kCurrentModVersion = "3.3.5";
// Bumped when stat-changing defaults change; older settings files get them reset once on load.
constexpr int kStatDefaultsRev = 1;

struct PatchNotesData {
  std::string version;
  std::string prev_version;
  std::string sync_hash;
  int files_updated = 0;
  std::vector<std::string> notes;
};

std::vector<std::string> BuiltinPatchNotes() {
  return {
      "NEW (v3.0.0): In-Game Drop Table Viewer (F6 > Loot) with Chapter 1-11 & 4-Tier drop rates + live [x/9] owned checks, plus Live Co-op Loot Feed toasts!",
      "NEW (v3.0.0): Per-Character Loadout Presets (F6 > Builds) — save & 1-click swap named 15-slot gear/skill builds in Lobby or menus!",
      "NEW (v3.0.0): Custom Character Color Palettes (F6 > Builds) — 12 curated themes + custom RGB/Hue tints synced over P2P so teammates see your custom outfit!",
      "NEW (v3.0.0): Underdog Character Kit Pass — Yoko Dive Kick, Yoko/Simon/Fuma speed boost, Shanoa Glyph Fluidity (+2 MP regen & -35% MP cost), and Jonathan 2x Subweapon Mastery Boost!",
      "NEW (v3.0.0): Host-Synced Skeleton Self-Revive (Kill X enemies or Auto-Revive Timer + Bonus Water of Life charges) with live on-screen progress HUD!",
      "NEW (v3.0.0): Boss Practice Warp & 11-Boss Rush Gauntlet (F6 > Boss Rush) — warp the party straight to any boss door or chain Ch. 1-11 back-to-back with live split timers & PBs!",
  };
}

std::string PathToUtf8Safe(const std::filesystem::path& p) {
  try {
    auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
  } catch (...) {
    return {};
  }
}

struct State {
  std::mutex mutex;
  std::filesystem::path user_data_root;
  std::filesystem::path progress_path;
  bool initialized = false;
  bool stat_defaults_migrated = false;  // set by LoadProgressLocked, saved by Init

  // Persisted progression & preferences
  HardTier selected_tier = HardTier::kHard;
  bool free_play_unlock_all = false;
  int normal_room_warned_chapter = 0;  // last chapter the "room is on Normal" notice was shown for
  bool show_tier_hud = true;
  bool auto_patch_notes = true;  // show the patch notes card once after an update

  // Progression & Economy (Host-synced)
  int mastery_exp_mult = 5;              // 1..10x subweapon / hunter skill / spell mastery XP
  int gold_mult = 2;                     // 1..10x in-stage gold drops & chest gold
  int bonus_luck = 0;                    // 0..50 global LCK bonus (drops, souls, crits)

  // Spell, Glyph & Soul Farming (Host-synced)
  int charlotte_absorb_mult = 5;         // 1..10x Charlotte spell absorb chance (5x matches Shanoa)
  bool charlotte_absorb_guaranteed = false;
  int charlotte_absorb_copies = 1;       // 1..9 copies granted per successful absorb
  int shanoa_absorb_mult = 2;            // 1..5x Shanoa glyph absorb multiplier (on top of vanilla 5x)
  bool shanoa_absorb_guaranteed = false;
  int soma_soul_bonus = 0;               // 0..3 virtual Soul Eater Ring stacks for mob soul drops

  // Combat & Mobility QoL (Host-synced)
  int bonus_mp_regen = 0;                // 0..5 virtual MP regen tiers (+1 = 1 Sage Ring)
  bool charlotte_dive_kick = true;       // Always on since v3.0.11 (kept for the wire format)
  bool yoko_dive_kick = true;            // Always on since v3.0.11 (kept for the wire format)
  bool infinite_mana = false;            // Infinite MP for all 11 characters (default OFF)
  bool god_mode = false;                 // Invincibility + status/crush immunity (default OFF)

  // Skeleton Self-Revive / Death Rework (v3, Host-synced)
  int skeleton_revive_mode = 1;          // 0=Off, 1=Kill X, 2=Timer, 3=Kill X or Timer
  int skeleton_revive_kills = 5;         // 1..20 kills
  int skeleton_revive_seconds = 45;      // 10..180 seconds

  // Tech & Glitch Consistency (Host-synced)
  int chest_dupe_mode = 1;               // 0=Off, 1=Dupe; old 2 (Generous) reads as 1, old 3 (Always Share) as 0
  int chest_dupe_window_ms = 500;        // dupe window, 100..500 ms
  int boss_chest_sync_mode = 1;          // 0=Off, 1=Classic (500ms), 2=Generous (1000ms)
  int tech_fps_mode = 1;                 // 0=Off, 1=Classic 60 FPS Feel, 2=30 FPS Glitch Feel
  int pity_mode = harmony::pity::kDefaultMode;  // 0=Off, 1=Gentle, 2=Strong
  int party_boss_scaling = harmony::party_scale::kDefaultMode;  // 0=Off, 1=Light, 2=Standard
  harmony::curses::Set curses = 0;  // of the coming stage; not in the file
  std::optional<harmony::curses::Set> daily;  // the daily challenge is on, with these curses (SetDailyRules)

  // Loot Randomizer (Host-synced): 0=Off, 1=Balanced, 2=Chaos
  int rando_mode = 0;
  uint32_t rando_seed = 0;

  bool hard_unlocked_in_save = false;
  bool hard_ch6_cleared = false;
  bool hardplus_ch6_cleared = false;
  bool hardplus_ch11_cleared = false;
  uint32_t hardplus_mask = 0;  // bits 0..10 = Ch1..Ch11 cleared on Hard+
  uint32_t legend_mask = 0;    // bits 0..10 = Ch1..Ch11 cleared on Legend

  // Co-op host override (Tier + Host QoL sliders)
  std::optional<ModSettings> host_override;
  std::string host_name;

  // Runtime state (set once guest starts opening files)
  bool guest_active = false;

  // Currently loaded Hard stage run (for automatic clear detection on save)
  int active_chapter = 0;
  HardTier active_tier = HardTier::kHard;
  bool active_clear_recorded = false;

  // Debounce for live host-tier sync before stage load
  std::chrono::steady_clock::time_point last_host_sync{};

  // Guest file handles currently open to savedata.dat
  std::unordered_set<uint32_t> save_handles;
  // Guest file handles currently open to playable character .COL palette files
  struct ColHandleState {
    int char_id = 0;
    uint64_t offset = 0;
  };
  std::unordered_map<uint32_t, ColHandleState> col_handles;
  // ... and to player sprite sheets (.CSR), for palette skins that retouch them
  std::unordered_map<uint32_t, ColHandleState> csr_handles;
  // ... and to the picture files asset_patch.h changes (char_id = asset_patch::File)
  std::unordered_map<uint32_t, ColHandleState> asset_handles;

  // Post-update patch notes tracking (persisted in mod_progress.toml)
  std::string last_seen_mod_version;
  PatchNotesData latest_patch_notes;
  bool pending_startup_patch_notes = false;
};

State& S() {
  static State state;
  return state;
}

HardTier ClampTierLocked(const State& s, HardTier t) {
  if (s.free_play_unlock_all) return t;
  const bool hp_ok = s.hard_ch6_cleared;
  const bool leg_ok = s.hardplus_ch6_cleared || s.hardplus_ch11_cleared;
  if (t == HardTier::kLegend && !leg_ok) {
    t = hp_ok ? HardTier::kHardPlus : HardTier::kHard;
  }
  if (t == HardTier::kHardPlus && !hp_ok) {
    t = HardTier::kHard;
  }
  return t;
}

void SaveProgressLocked(const State& s) {
  if (s.progress_path.empty()) return;
  std::ostringstream out;
  out << "# Castlevania: Harmony of Despair - 4-Tier Expansion Mod Progression\n";
  out << "selected_tier = " << static_cast<int>(s.selected_tier) << "\n";
  out << "free_play_unlock_all = " << (s.free_play_unlock_all ? "true" : "false") << "\n";
  out << "show_tier_hud = " << (s.show_tier_hud ? "true" : "false") << "\n";
  out << "auto_patch_notes = " << (s.auto_patch_notes ? "true" : "false") << "\n";
  out << "stat_defaults_rev = " << kStatDefaultsRev << "\n";
  out << "mastery_exp_mult = " << s.mastery_exp_mult << "\n";
  out << "gold_mult = " << s.gold_mult << "\n";
  out << "bonus_luck = " << s.bonus_luck << "\n";
  out << "charlotte_absorb_mult = " << s.charlotte_absorb_mult << "\n";
  out << "charlotte_absorb_guaranteed = " << (s.charlotte_absorb_guaranteed ? "true" : "false")
      << "\n";
  out << "charlotte_absorb_copies = " << s.charlotte_absorb_copies << "\n";
  out << "shanoa_absorb_mult = " << s.shanoa_absorb_mult << "\n";
  out << "shanoa_absorb_guaranteed = " << (s.shanoa_absorb_guaranteed ? "true" : "false") << "\n";
  out << "soma_soul_bonus = " << s.soma_soul_bonus << "\n";
  out << "bonus_mp_regen = " << s.bonus_mp_regen << "\n";
  out << "charlotte_dive_kick = " << (s.charlotte_dive_kick ? "true" : "false") << "\n";
  out << "yoko_dive_kick = " << (s.yoko_dive_kick ? "true" : "false") << "\n";
  out << "skeleton_revive_mode = " << s.skeleton_revive_mode << "\n";
  out << "skeleton_revive_kills = " << s.skeleton_revive_kills << "\n";
  out << "skeleton_revive_seconds = " << s.skeleton_revive_seconds << "\n";
  out << "infinite_mana = " << (s.infinite_mana ? "true" : "false") << "\n";
  out << "god_mode = " << (s.god_mode ? "true" : "false") << "\n";
  out << "chest_dupe_mode = " << s.chest_dupe_mode << "\n";
  out << "chest_dupe_window_ms = " << s.chest_dupe_window_ms << "\n";
  out << "boss_chest_sync_mode = " << s.boss_chest_sync_mode << "\n";
  out << "tech_fps_mode = " << s.tech_fps_mode << "\n";
  out << "rando_mode = " << s.rando_mode << "\n";
  out << "rando_seed = " << s.rando_seed << "\n";
  out << "pity_mode = " << s.pity_mode << "\n";
  out << "party_boss_scaling = " << s.party_boss_scaling << "\n";
  out << "hard_ch6_cleared = " << (s.hard_ch6_cleared ? "true" : "false") << "\n";
  out << "hardplus_ch6_cleared = " << (s.hardplus_ch6_cleared ? "true" : "false") << "\n";
  out << "hardplus_ch11_cleared = " << (s.hardplus_ch11_cleared ? "true" : "false") << "\n";
  out << "hardplus_mask = " << s.hardplus_mask << "\n";
  out << "legend_mask = " << s.legend_mask << "\n";
  if (!s.last_seen_mod_version.empty()) {
    out << "last_seen_mod_version = \"" << s.last_seen_mod_version << "\"\n";
  }
  if (!harmony::safe_file::Write(s.progress_path, out.str())) {
    REXLOG_WARN("[mod] could not write {}", PathToUtf8Safe(s.progress_path));
  }
}

void LoadProgressLocked(State& s) {
  std::error_code ec;
  if (s.progress_path.empty() || !std::filesystem::exists(s.progress_path, ec)) {
    return;
  }
  try {
    std::ifstream in(s.progress_path, std::ios::binary);
    if (!in) return;
    auto tbl = toml::parse(in, PathToUtf8Safe(s.progress_path));
    if (auto v = tbl["selected_tier"].value<int64_t>()) {
      int iv = static_cast<int>(std::clamp<int64_t>(*v, 0, 2));
      s.selected_tier = static_cast<HardTier>(iv);
    }
    if (auto v = tbl["free_play_unlock_all"].value<bool>()) s.free_play_unlock_all = *v;
    if (auto v = tbl["show_tier_hud"].value<bool>()) s.show_tier_hud = *v;
    if (auto v = tbl["auto_patch_notes"].value<bool>()) s.auto_patch_notes = *v;
    if (auto v = tbl["mastery_exp_mult"].value<int64_t>()) {
      s.mastery_exp_mult = static_cast<int>(std::clamp<int64_t>(*v, 1, 10));
    }
    if (auto v = tbl["gold_mult"].value<int64_t>()) {
      s.gold_mult = static_cast<int>(std::clamp<int64_t>(*v, 1, 10));
    }
    if (auto v = tbl["bonus_luck"].value<int64_t>()) {
      s.bonus_luck = static_cast<int>(std::clamp<int64_t>(*v, 0, 50));
    }
    if (auto v = tbl["charlotte_absorb_mult"].value<int64_t>()) {
      s.charlotte_absorb_mult = static_cast<int>(std::clamp<int64_t>(*v, 1, 10));
    }
    if (auto v = tbl["charlotte_absorb_guaranteed"].value<bool>()) {
      s.charlotte_absorb_guaranteed = *v;
    }
    if (auto v = tbl["charlotte_absorb_copies"].value<int64_t>()) {
      s.charlotte_absorb_copies = static_cast<int>(std::clamp<int64_t>(*v, 1, 9));
    }
    if (auto v = tbl["shanoa_absorb_mult"].value<int64_t>()) {
      s.shanoa_absorb_mult = static_cast<int>(std::clamp<int64_t>(*v, 1, 5));
    }
    if (auto v = tbl["shanoa_absorb_guaranteed"].value<bool>()) {
      s.shanoa_absorb_guaranteed = *v;
    }
    if (auto v = tbl["soma_soul_bonus"].value<int64_t>()) {
      s.soma_soul_bonus = static_cast<int>(std::clamp<int64_t>(*v, 0, 3));
    }
    if (auto v = tbl["bonus_mp_regen"].value<int64_t>()) {
      s.bonus_mp_regen = static_cast<int>(std::clamp<int64_t>(*v, 0, 5));
    }
    // v3.0.11: Charlotte and Yoko dive kicks are always on; older settings files may say false.
    s.charlotte_dive_kick = true;
    s.yoko_dive_kick = true;
    if (auto v = tbl["skeleton_revive_mode"].value<int64_t>()) {
      s.skeleton_revive_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 3));
    }
    if (auto v = tbl["skeleton_revive_kills"].value<int64_t>()) {
      s.skeleton_revive_kills = static_cast<int>(std::clamp<int64_t>(*v, 1, 20));
    }
    if (auto v = tbl["skeleton_revive_seconds"].value<int64_t>()) {
      s.skeleton_revive_seconds = static_cast<int>(std::clamp<int64_t>(*v, 10, 180));
    }
    if (auto v = tbl["infinite_mana"].value<bool>()) {
      s.infinite_mana = *v;
    }
    if (auto v = tbl["god_mode"].value<bool>()) {
      s.god_mode = *v;
    }
    if (auto v = tbl["rando_mode"].value<int64_t>()) {
      s.rando_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 2));
    }
    if (auto v = tbl["rando_seed"].value<int64_t>()) {
      s.rando_seed = static_cast<uint32_t>(std::clamp<int64_t>(*v, 0, 0xFFFFFFFFll));
    }
    if (auto v = tbl["chest_dupe_mode"].value<int64_t>()) {
      s.chest_dupe_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 3));
      s.chest_dupe_mode = NormalizeChestDupeMode(s.chest_dupe_mode);
    }
    if (auto v = tbl["chest_dupe_window_ms"].value<int64_t>()) {
      s.chest_dupe_window_ms = ClampDupeWindowMs(static_cast<int>(std::clamp<int64_t>(*v, 0, 10000)));
    }
    if (auto v = tbl["boss_chest_sync_mode"].value<int64_t>()) {
      s.boss_chest_sync_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 2));
    }
    if (auto v = tbl["tech_fps_mode"].value<int64_t>()) {
      s.tech_fps_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, 2));
    }
    if (auto v = tbl["pity_mode"].value<int64_t>()) {
      s.pity_mode = static_cast<int>(std::clamp<int64_t>(*v, 0, harmony::pity::kModeCount - 1));
    }
    if (auto v = tbl["party_boss_scaling"].value<int64_t>()) {
      s.party_boss_scaling =
          static_cast<int>(std::clamp<int64_t>(*v, 0, harmony::party_scale::kModeCount - 1));
    }
    if (auto v = tbl["hard_ch6_cleared"].value<bool>()) s.hard_ch6_cleared = *v;
    if (auto v = tbl["hardplus_ch6_cleared"].value<bool>()) s.hardplus_ch6_cleared = *v;
    if (auto v = tbl["hardplus_ch11_cleared"].value<bool>()) s.hardplus_ch11_cleared = *v;
    if (auto v = tbl["hardplus_mask"].value<int64_t>()) s.hardplus_mask = static_cast<uint32_t>(*v);
    if (auto v = tbl["legend_mask"].value<int64_t>()) s.legend_mask = static_cast<uint32_t>(*v);
    if (auto v = tbl["last_seen_mod_version"].value<std::string>()) {
      s.last_seen_mod_version = *v;
    }
    // v3.0.10: character stats stay vanilla. Settings files written before then carry the old
    // stat-changing defaults (MP regen, 7x mastery XP):
    // put them back to the vanilla-stat defaults once, and keep whatever the host sets afterwards.
    const int64_t rev = tbl["stat_defaults_rev"].value<int64_t>().value_or(0);
    if (rev < kStatDefaultsRev) {
      s.mastery_exp_mult = 5;
      s.bonus_mp_regen = 0;
      s.stat_defaults_migrated = true;
      REXLOG_INFO("[mod] Settings from an older version: stat options reset to vanilla "
                  "(no bonus MP regen, 5x mastery XP)");
    }
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[mod] failed to parse {}: {}", PathToUtf8Safe(s.progress_path), err.description());
    harmony::safe_file::KeepUnreadable(s.progress_path);
  }
}

void ScanSaveBufferLocked(State& s, const uint8_t* buf, size_t size, bool post_unlock_toast) {
  if (!buf || size < kSaveDataSize) return;
  if (buf[kSaveCh6NormalClearOff] != 0) {
    s.hard_unlocked_in_save = true;
  }
  if (buf[kSaveCh6HardClearOff] != 0 && !s.hard_ch6_cleared) {
    s.hard_ch6_cleared = true;
    SaveProgressLocked(s);
    REXLOG_INFO("[mod] Chapter 6 Hard clear detected in savedata.dat -> Hard+ unlocked!");
    if (post_unlock_toast) {
      harmony::notice::Post(
          "Hard+ Difficulty Unlocked! Pick it with LB / RB on chapter select, or in F6 > Expansion.", 8.0);
    }
  }
}

void ScanExistingSaveOnDiskLocked(State& s) {
  if (s.user_data_root.empty()) return;
  const auto save_path = s.user_data_root / "B13EBABEBABEBABE" / "58410A7A" / "00000001" /
                         "dchd_savedata" / "savedata.dat";
  std::error_code ec;
  if (!std::filesystem::exists(save_path, ec)) return;
  std::ifstream in(save_path, std::ios::binary);
  if (!in) return;
  std::vector<uint8_t> buf(kSaveDataSize);
  in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
  if (static_cast<size_t>(in.gcount()) == kSaveDataSize) {
    ScanSaveBufferLocked(s, buf.data(), buf.size(), /*post_unlock_toast=*/false);
  }
}

// ---- Guest path inspection & stage redirection ---------------------------------

std::string ToLower(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// Maps stage00_XX stem number -> Chapter 1..11 (0 if not a main chapter).
int StageNumToChapter(int stage_num) {
  switch (stage_num) {
    case 0: return 1;
    case 1: return 2;
    case 2: return 3;
    case 5: return 4;
    case 7: return 5;
    case 8: return 6;
    case 4: return 7;
    case 3: return 8;
    case 9: return 9;
    case 10: return 10;
    case 11: return 11;
    default: return 0;
  }
}

bool ReadObjectAttrPath(ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
                        std::string* out_path) {
  if (!obj_attr || !out_path) return false;
  uint32_t name_ptr = obj_attr->name_ptr;
  if (!name_ptr) return false;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return false;
  auto* ansi = mem->TranslateVirtual<rex::system::X_ANSI_STRING*>(name_ptr);
  if (!ansi) return false;
  uint16_t len = ansi->length;
  uint32_t str_ptr = ansi->pointer;
  if (!str_ptr || len == 0 || len > 512) return false;
  const char* chars = mem->TranslateVirtual<const char*>(str_ptr);
  if (!chars) return false;
  out_path->assign(chars, len);
  while (!out_path->empty() && out_path->back() == '\0') out_path->pop_back();
  return !out_path->empty();
}

// RAII guest allocation for a rewritten X_OBJECT_ATTRIBUTES + X_ANSI_STRING + path string.
class ScopedGuestObjAttr {
 public:
  ScopedGuestObjAttr() = default;
  ~ScopedGuestObjAttr() { Reset(); }
  ScopedGuestObjAttr(const ScopedGuestObjAttr&) = delete;
  ScopedGuestObjAttr& operator=(const ScopedGuestObjAttr&) = delete;

  bool Create(ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> orig, const std::string& new_path) {
    auto* mem = REX_KERNEL_MEMORY();
    if (!mem || !orig) return false;
    const uint32_t attr_off = 0;
    const uint32_t ansi_off = 16;  // sizeof(X_OBJECT_ATTRIBUTES) == 12, align to 16
    const uint32_t str_off = 32;   // sizeof(X_ANSI_STRING) == 8, align to 16
    const uint32_t total = str_off + static_cast<uint32_t>(new_path.size()) + 4;
    guest_addr_ = mem->SystemHeapAlloc(total);
    if (!guest_addr_) return false;
    auto* base = mem->TranslateVirtual<uint8_t*>(guest_addr_);
    std::memset(base, 0, total);

    auto* dst_attr = reinterpret_cast<rex::system::X_OBJECT_ATTRIBUTES*>(base + attr_off);
    dst_attr->root_directory = static_cast<uint32_t>(orig->root_directory);
    dst_attr->name_ptr = guest_addr_ + ansi_off;
    dst_attr->attributes = static_cast<uint32_t>(orig->attributes);

    auto* dst_ansi = reinterpret_cast<rex::system::X_ANSI_STRING*>(base + ansi_off);
    dst_ansi->length = static_cast<uint16_t>(new_path.size());
    dst_ansi->maximum_length = static_cast<uint16_t>(new_path.size() + 1);
    dst_ansi->pointer = guest_addr_ + str_off;

    std::memcpy(base + str_off, new_path.data(), new_path.size());
    base[str_off + new_path.size()] = '\0';

    ptr_ = ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES>(dst_attr, guest_addr_);
    return true;
  }

  void Reset() {
    if (guest_addr_) {
      if (auto* mem = REX_KERNEL_MEMORY()) {
        mem->SystemHeapFree(guest_addr_);
      }
      guest_addr_ = 0;
    }
  }

  ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> ptr() const { return ptr_; }

 private:
  uint32_t guest_addr_ = 0;
  ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> ptr_{nullptr, 0};
};

// Safely reads SaveManager + 4036 (is_hard: 0 = Normal, 1 = Hard) once the guest is running.
bool ReadInGameIsHard() {
  {
    std::lock_guard lock(S().mutex);
    if (!S().guest_active) return false;
  }
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return false;
  const auto* sm = mem->TranslateVirtual<const uint8_t*>(kSaveManagerTu2Addr);
  if (!sm) return false;
  return sm[kSaveManagerIsHardOff] != 0;
}

// Returns redirected path (if Hard+ or Legend is active for a stage00_XX_set_hard.dat open),
// or empty string if no redirect is needed. Also tracks active chapter/tier.
// NOTE: HoD always preloads BOTH stage00_XX_set.dat (Normal) and stage00_XX_set_hard.dat (Hard)
// on every stage load and chooses between them via SaveManager+4036 (is_hard), so we MUST NOT
// clear active_chapter when _set.dat opens; HandleSaveWritten checks SaveManager+4036 directly.
std::string MaybeRedirectHardStage(const std::string& orig_path, bool is_file_open) {
  if (is_file_open) {
    std::lock_guard lock(S().mutex);
    S().guest_active = true;
  }
  const std::string lower = ToLower(orig_path);

  constexpr std::string_view kHardSuffix = "_set_hard.dat";
  if (lower.size() <= kHardSuffix.size() ||
      lower.compare(lower.size() - kHardSuffix.size(), kHardSuffix.size(), kHardSuffix) != 0) {
    return {};
  }
  const size_t pos = lower.find("stage00_");
  if (pos == std::string::npos || pos + 10 > lower.size()) {
    return {};
  }
  const char d0 = lower[pos + 8];
  const char d1 = lower[pos + 9];
  if (!std::isdigit(static_cast<unsigned char>(d0)) ||
      !std::isdigit(static_cast<unsigned char>(d1))) {
    return {};
  }
  const int stage_num = (d0 - '0') * 10 + (d1 - '0');
  const int chapter = StageNumToChapter(stage_num);
  if (chapter == 0) {
    return {};
  }

  // If playing as a guest in a P2P co-op session, refresh the host's live tier
  // (debounced so consecutive Query + Open calls only perform one ~5ms UDP query).
  bool should_sync = false;
  {
    std::lock_guard lock(S().mutex);
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - S().last_host_sync).count() >=
        2000) {
      S().last_host_sync = now;
      should_sync = true;
    }
  }
  if (should_sync) {
    harmony::netplay::sessions::SyncHostTierBeforeStageLoad();
  }

  if (is_file_open) {
    // Boss Rush guest: the host set chapter/difficulty in its own memory only, so make sure this
    // guest loads the same difficulty before the stage picks its Normal or Hard data.
    int rush_ch = 0;
    bool rush_hard = false;
    if (harmony::stage_flow::GuestRushTarget(&rush_ch, &rush_hard) && rush_ch == chapter &&
        ReadInGameIsHard() != rush_hard) {
      if (auto* mem = REX_KERNEL_MEMORY()) {
        if (auto* sm = mem->TranslateVirtual<uint8_t*>(kSaveManagerTu2Addr)) {
          sm[kSaveManagerIsHardOff] = rush_hard ? 1u : 0u;
          REXLOG_INFO("[mod] Boss Rush: set Chapter {} to the host's {} before loading", chapter,
                      rush_hard ? "Hard" : "Normal");
        }
      }
    }
  }

  const HardTier tier = EffectiveTier();
  const bool in_game_hard = ReadInGameIsHard();
  if (is_file_open) {
    std::lock_guard lock(S().mutex);
    S().active_chapter = chapter;
    S().active_tier = tier;
    S().active_clear_recorded = false;
  }

  if (tier == HardTier::kHard) {
    if (is_file_open) {
      REXLOG_INFO("[mod] Loading Chapter {} Hard data (tier=Hard, in-game mode={})", chapter,
                  in_game_hard ? "Hard" : "Normal");
    }
    return {};
  }

  if (is_file_open && !in_game_hard) {
    // Tiers only replace the Hard stage data; a Normal room plays plain Normal.
    bool warn = false;
    {
      std::lock_guard lock(S().mutex);
      warn = S().normal_room_warned_chapter != chapter;
      S().normal_room_warned_chapter = chapter;
    }
    if (warn) {
      harmony::notice::Post(std::string(TierName(tier)) +
                                " only applies on Hard. This room is on Normal, so this chapter plays as"
                                " plain Normal. Pick Hard when choosing the chapter.",
                            9.0);
    }
  }
  const char* new_suffix = (tier == HardTier::kHardPlus) ? "_set_hardplus.dat" : "_set_legend.dat";
  std::string redirected = orig_path.substr(0, orig_path.size() - kHardSuffix.size()) + new_suffix;
  if (is_file_open) {
    REXLOG_INFO("[mod] Redirecting Chapter {} ({}) -> {} (in-game mode={})", chapter,
                TierName(tier), redirected, in_game_hard ? "Hard" : "Normal");
  }
  return redirected;
}

bool IsSaveDataPath(const std::string& path) {
  const std::string lower = ToLower(path);
  constexpr std::string_view kSaveName = "savedata.dat";
  return lower.size() >= kSaveName.size() &&
         lower.compare(lower.size() - kSaveName.size(), kSaveName.size(), kSaveName) == 0;
}

// Identifies playable character .COL palette files (returns char_id 1..12, or 0 if not a player .COL).
int IdentifyPlayerColCharId(const std::string& path) {
  const std::string lower = ToLower(path);
  if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".col") != 0) return 0;
  if (lower.find("opd\\player\\") == std::string::npos &&
      lower.find("opd/player/") == std::string::npos) {
    return 0;
  }
  auto ends = [&](std::string_view suffix) {
    return lower.size() >= suffix.size() &&
           lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  if (ends("c_soma.col")) return 1;     // Soma Cruz
  if (ends("c_x2base.col")) return 2;   // Alucard
  if (ends("c_tpm.col")) return 3;      // Jonathan Morris
  if (ends("c_juli.col")) return 4;     // Julius Belmont
  if (ends("c_0s_ric.col")) return 5;   // Richter Belmont
  if (ends("c_rplay.col")) return 6;    // Shanoa
  if (ends("c_tpf.col")) return 7;      // Charlotte Aulin
  if (ends("c_yoko.col")) return 8;     // Yoko Belnades
  if (ends("c_2play.col")) return 9;    // Maria Renard
  if (ends("c_simon.col")) return 10;   // Simon Belmont
  if (ends("c_fuma.col")) return 11;    // Getsu Fuma
  if (ends("c_sorin.col")) return 12;   // Sorin Valcrest
  if (ends("c_rafe.col")) return 13;    // Rafe Harrow
  return 0;
}

void HandleSaveWritten(const uint8_t* buf, uint32_t length) {
  if (!buf || length < kSaveDataSize) return;
  auto* mem = REX_KERNEL_MEMORY();

  std::string toast_msg;
  {
    std::lock_guard lock(S().mutex);
    // 1. Always refresh vanilla Ch6 Normal/Hard flags from the save payload.
    const bool had_hard_ch6 = S().hard_ch6_cleared;
    ScanSaveBufferLocked(S(), buf, length, /*post_unlock_toast=*/false);
    if (!had_hard_ch6 && S().hard_ch6_cleared) {
      toast_msg = "Hard+ Difficulty Unlocked! Pick it with LB / RB on chapter select, or in F6 > Expansion.";
    }

    // 2. Check if we just finished an active Hard / Hard+ / Legend chapter with CLEAR status!
    if (mem && S().active_chapter >= 1 && S().active_chapter <= 11 && !S().active_clear_recorded) {
      const auto* sm = mem->TranslateVirtual<const uint8_t*>(kSaveManagerTu2Addr);
      // Verify SaveManager pointer matches the save buffer being written (first 64 bytes).
      if (sm && std::memcmp(sm + kSaveManagerBufferOff, buf, 64) == 0) {
        const uint32_t stage_result =
            rex::memory::load_and_swap<uint32_t>(sm + kSaveManagerResultOff);
        const uint8_t is_hard = sm[kSaveManagerIsHardOff];
        if (stage_result == 2 && is_hard != 0 && !harmony::practice::Active() && !menu_tiers::SpecialStage(mem->virtual_membase())) {
          S().active_clear_recorded = true;
          const int ch = S().active_chapter;
          const HardTier tier = S().active_tier;
          const uint32_t bit = 1u << (ch - 1);

          if (tier == HardTier::kHard && ch == 6 && !S().hard_ch6_cleared) {
            S().hard_ch6_cleared = true;
            toast_msg = "Hard+ Difficulty Unlocked! Pick it with LB / RB on chapter select, or in F6 > Expansion.";
          } else if (tier == HardTier::kHardPlus) {
            S().hardplus_mask |= bit;
            const bool had_legend = S().hardplus_ch6_cleared || S().hardplus_ch11_cleared;
            if (ch == 6) S().hardplus_ch6_cleared = true;
            if (ch == 11) S().hardplus_ch11_cleared = true;
            if (!had_legend && (S().hardplus_ch6_cleared || S().hardplus_ch11_cleared)) {
              toast_msg =
                  "LEGEND Difficulty Unlocked! Pick it with LB / RB on chapter select, or in F6 > Expansion.";
            } else {
              toast_msg = "Hard+ Chapter " + std::to_string(ch) + " Cleared!";
            }
          } else if (tier == HardTier::kLegend) {
            S().legend_mask |= bit;
            toast_msg = "LEGEND Chapter " + std::to_string(ch) + " Cleared!";
          }
          SaveProgressLocked(S());
          REXLOG_INFO("[mod] Recorded {} clear for Chapter {} (Hard+ mask={:#x}, Legend mask={:#x})",
                      TierName(tier), ch, S().hardplus_mask, S().legend_mask);
        }
      }
    }
  }
  if (!toast_msg.empty()) {
    harmony::notice::Post(std::move(toast_msg), 8.0);
  }
}

// The path to open instead of the one the game asks for, else "".
std::string RedirectedPath(const std::string& orig_path, bool is_file_open) {
  const std::string stage = MaybeRedirectHardStage(orig_path, is_file_open);
  return !stage.empty() ? stage : harmony::asset_patch::Redirect(orig_path);
}

void TrackAsset(uint32_t handle, const std::string& orig_path) {
  const auto file = harmony::asset_patch::Identify(orig_path);
  if (file == harmony::asset_patch::File::kNone) return;
  std::lock_guard lock(S().mutex);
  S().asset_handles[handle] = State::ColHandleState{static_cast<int>(file), 0u};
}

// ---- Kernel I/O hooks ----------------------------------------------------------

u32 HookNtCreateFile(mapped_u32 handle_out, u32 desired_access,
                     ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
                     ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                     mapped_u64 alloc_size, u32 file_attrs, u32 share_access,
                     u32 creation_disp, u32 create_opts) {
  std::string orig_path;
  const bool has_path = ReadObjectAttrPath(obj_attr, &orig_path);
  u32 status = 0;

  if (has_path) {
    const std::string redirected = RedirectedPath(orig_path, /*is_file_open=*/true);
    if (!redirected.empty()) {
      ScopedGuestObjAttr temp_attr;
      if (temp_attr.Create(obj_attr, redirected)) {
        status = rex::kernel::xboxkrnl::NtCreateFile_entry(
            handle_out, desired_access, temp_attr.ptr(), io_status, alloc_size, file_attrs,
            share_access, creation_disp, create_opts);
        if (XSUCCEEDED(status)) {
          if (handle_out) TrackAsset(handle_out.value(), orig_path);
          return status;
        }
        REXLOG_WARN("[mod] NtCreateFile({}) failed ({:#x}), falling back to {}", redirected,
                    status, orig_path);
      }
    }
  }

  status = rex::kernel::xboxkrnl::NtCreateFile_entry(handle_out, desired_access, obj_attr,
                                                     io_status, alloc_size, file_attrs,
                                                     share_access, creation_disp, create_opts);
  if (has_path && XSUCCEEDED(status) && handle_out) {
    if (IsSaveDataPath(orig_path)) {
      std::lock_guard lock(S().mutex);
      S().save_handles.insert(handle_out.value());
    } else if (const int cid = IdentifyPlayerColCharId(orig_path); cid > 0) {
      std::lock_guard lock(S().mutex);
      S().col_handles[handle_out.value()] = State::ColHandleState{cid, 0u};
    } else if (const int scid = harmony::extras::IdentifyPlayerCsrCharId(orig_path); scid > 0) {
      std::lock_guard lock(S().mutex);
      S().csr_handles[handle_out.value()] = State::ColHandleState{scid, 0u};
    } else {
      TrackAsset(handle_out.value(), orig_path);
    }
  }
  return status;
}

u32 HookNtOpenFile(mapped_u32 handle_out, u32 desired_access,
                   ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
                   ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status,
                   u32 open_options) {
  std::string orig_path;
  const bool has_path = ReadObjectAttrPath(obj_attr, &orig_path);
  u32 status = 0;

  if (has_path) {
    const std::string redirected = RedirectedPath(orig_path, /*is_file_open=*/true);
    if (!redirected.empty()) {
      ScopedGuestObjAttr temp_attr;
      if (temp_attr.Create(obj_attr, redirected)) {
        status = rex::kernel::xboxkrnl::NtOpenFile_entry(handle_out, desired_access,
                                                         temp_attr.ptr(), io_status, open_options);
        if (XSUCCEEDED(status)) {
          if (handle_out) TrackAsset(handle_out.value(), orig_path);
          return status;
        }
        REXLOG_WARN("[mod] NtOpenFile({}) failed ({:#x}), falling back to {}", redirected, status,
                    orig_path);
      }
    }
  }

  status = rex::kernel::xboxkrnl::NtOpenFile_entry(handle_out, desired_access, obj_attr, io_status,
                                                   open_options);
  if (has_path && XSUCCEEDED(status) && handle_out) {
    if (IsSaveDataPath(orig_path)) {
      std::lock_guard lock(S().mutex);
      S().save_handles.insert(handle_out.value());
    } else if (const int cid = IdentifyPlayerColCharId(orig_path); cid > 0) {
      std::lock_guard lock(S().mutex);
      S().col_handles[handle_out.value()] = State::ColHandleState{cid, 0u};
    } else if (const int scid = harmony::extras::IdentifyPlayerCsrCharId(orig_path); scid > 0) {
      std::lock_guard lock(S().mutex);
      S().csr_handles[handle_out.value()] = State::ColHandleState{scid, 0u};
    } else {
      TrackAsset(handle_out.value(), orig_path);
    }
  }
  return status;
}

u32 HookNtQueryFullAttributesFile(
    ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> obj_attr,
    ppc_ptr_t<rex::system::X_FILE_NETWORK_OPEN_INFORMATION> file_info) {
  std::string orig_path;
  if (ReadObjectAttrPath(obj_attr, &orig_path)) {
    const std::string redirected = RedirectedPath(orig_path, /*is_file_open=*/false);
    if (!redirected.empty()) {
      ScopedGuestObjAttr temp_attr;
      if (temp_attr.Create(obj_attr, redirected)) {
        u32 status =
            rex::kernel::xboxkrnl::NtQueryFullAttributesFile_entry(temp_attr.ptr(), file_info);
        if (XSUCCEEDED(status)) {
          return status;
        }
      }
    }
  }
  return rex::kernel::xboxkrnl::NtQueryFullAttributesFile_entry(obj_attr, file_info);
}

u32 HookNtReadFile(u32 handle, u32 event_handle, mapped_void apc_routine, mapped_void apc_context,
                   ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status, mapped_void buffer,
                   u32 buffer_length, mapped_u64 byte_offset) {
  u32 status = rex::kernel::xboxkrnl::NtReadFile_entry(
      handle, event_handle, apc_routine, apc_context, io_status, buffer, buffer_length,
      byte_offset);
  if (XSUCCEEDED(status) && buffer && buffer_length > 0u) {
    int col_char_id = 0;
    uint64_t read_off = 0u;
    const uint32_t bytes_read =
        (io_status && static_cast<uint32_t>(io_status->information) > 0u)
            ? std::min<uint32_t>(buffer_length, static_cast<uint32_t>(io_status->information))
            : buffer_length;
    int csr_char_id = 0;
    int asset_file = 0;
    {
      std::lock_guard lock(S().mutex);
      auto track = [&](std::unordered_map<uint32_t, State::ColHandleState>& map, int* cid) {
        auto it = map.find(handle);
        if (it == map.end()) return;
        *cid = it->second.char_id;
        if (byte_offset) {
          const uint64_t req_off = static_cast<uint64_t>(byte_offset.value());
          if (req_off < 0xFFFFFF00ull) {
            it->second.offset = req_off;
          }
        }
        read_off = it->second.offset;
        it->second.offset += bytes_read;
      };
      track(S().col_handles, &col_char_id);
      if (col_char_id == 0) track(S().csr_handles, &csr_char_id);
      if (col_char_id == 0 && csr_char_id == 0) track(S().asset_handles, &asset_file);
    }
    if (col_char_id > 0 && bytes_read > 0u) {
      harmony::extras::OnPlayerColRead(col_char_id, read_off,
                                       static_cast<uint8_t*>(buffer.host_address()), bytes_read);
    } else if (csr_char_id > 0 && bytes_read > 0u) {
      harmony::extras::OnPlayerCsrRead(csr_char_id, read_off,
                                       static_cast<uint8_t*>(buffer.host_address()), bytes_read);
    } else if (asset_file > 0 && bytes_read > 0u) {
      harmony::asset_patch::OnRead(static_cast<harmony::asset_patch::File>(asset_file), read_off,
                                   static_cast<uint8_t*>(buffer.host_address()), bytes_read);
    }
  }
  return status;
}

u32 HookNtWriteFile(u32 handle, u32 event_handle, u32 apc_routine, mapped_void apc_context,
                    ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status, mapped_void buffer,
                    u32 buffer_length, mapped_u64 byte_offset) {
  u32 status = rex::kernel::xboxkrnl::NtWriteFile_entry(
      handle, event_handle, apc_routine, apc_context, io_status, buffer, buffer_length,
      byte_offset);
  if (XSUCCEEDED(status) && buffer && buffer_length >= kSaveDataSize) {
    bool is_save = false;
    {
      std::lock_guard lock(S().mutex);
      is_save = S().save_handles.count(handle) != 0;
    }
    if (is_save) {
      HandleSaveWritten(static_cast<const uint8_t*>(buffer.host_address()), buffer_length);
    }
  }
  return status;
}

u32 HookNtClose(u32 handle) {
  {
    std::lock_guard lock(S().mutex);
    S().save_handles.erase(handle);
    S().col_handles.erase(handle);
    S().csr_handles.erase(handle);
    S().asset_handles.erase(handle);
  }
  return rex::kernel::xboxkrnl::NtClose_entry(handle);
}

int PopCount11(uint32_t mask) {
  int c = 0;
  for (int i = 0; i < 11; ++i) {
    if (mask & (1u << i)) ++c;
  }
  return c;
}

}  // namespace

// ---- Public API ----------------------------------------------------------------

// The release's changelog, written by build_mod.py next to mod_version.txt (one note per line).
static std::vector<std::string> ShippedPatchNotes(const std::filesystem::path& game_data_root,
                                           const std::filesystem::path& user_data_root) {
  std::vector<std::filesystem::path> candidates;
  if (!game_data_root.empty()) candidates.push_back(game_data_root / "data" / "hrmod" / "patch_notes.txt");
  if (!user_data_root.empty()) {
    candidates.push_back(user_data_root.parent_path() / "game" / "assets" / "data" / "hrmod" /
                         "patch_notes.txt");
  }
  std::error_code ec;
  for (const auto& p : candidates) {
    if (!std::filesystem::exists(p, ec)) continue;
    std::ifstream in(p, std::ios::binary);
    std::vector<std::string> out;
    std::string line;
    while (std::getline(in, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line.erase(0, 3);  // BOM
      if (!line.empty()) out.push_back(line);
    }
    if (!out.empty()) return out;
  }
  return {};
}

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  std::lock_guard lock(S().mutex);
  S().user_data_root = user_data_root;
  S().progress_path = user_data_root / "mod_progress.toml";
  LoadProgressLocked(S());
  ScanExistingSaveOnDiskLocked(S());
  S().selected_tier = ClampTierLocked(S(), S().selected_tier);
  S().initialized = true;

  // Prepare default built-in patch notes for the current version.
  PatchNotesData notes;
  notes.version = kCurrentModVersion;
  notes.prev_version = S().last_seen_mod_version;
  notes.notes = ShippedPatchNotes(game_data_root, user_data_root);
  if (notes.notes.empty()) notes.notes = BuiltinPatchNotes();

  // Check if update_mod.ps1 dropped a pending_update_notes.toml (covers BOTH exe & data-only updates!).
  bool should_save = !std::filesystem::exists(S().progress_path) || S().stat_defaults_migrated;
  std::error_code ec;
  const auto pending_path = user_data_root / "pending_update_notes.toml";
  bool loaded_from_updater = false;
  if (!user_data_root.empty() && std::filesystem::exists(pending_path, ec)) {
    try {
      std::ifstream in(pending_path, std::ios::binary);
      auto tbl = toml::parse(in, PathToUtf8Safe(pending_path));
      if (auto v = tbl["version"].value<std::string>(); v && !v->empty()) {
        notes.version = *v;
      }
      if (auto v = tbl["prev_version"].value<std::string>()) {
        notes.prev_version = *v;
      }
      if (auto v = tbl["sync_hash"].value<std::string>()) {
        notes.sync_hash = *v;
      }
      if (auto v = tbl["files_updated"].value<int64_t>()) {
        notes.files_updated = static_cast<int>(*v);
      }
      if (auto* arr = tbl["notes"].as_array()) {
        std::vector<std::string> parsed_notes;
        for (const auto& elem : *arr) {
          if (auto s = elem.value<std::string>(); s && !s->empty()) {
            parsed_notes.push_back(*s);
          }
        }
        if (!parsed_notes.empty()) {
          notes.notes = std::move(parsed_notes);
        }
      }
      loaded_from_updater = true;
    } catch (const std::exception& err) {
      REXLOG_WARN("[mod] failed to parse {}: {}", PathToUtf8Safe(pending_path), err.what());
    }
    std::filesystem::remove(pending_path, ec);
  }

  if (loaded_from_updater || S().last_seen_mod_version != notes.version) {
    S().pending_startup_patch_notes = true;
    S().last_seen_mod_version = notes.version;
    should_save = true;
  }
  S().latest_patch_notes = std::move(notes);

  if (should_save) {
    SaveProgressLocked(S());
  }
}

void LogStatus() {
  std::lock_guard lock(S().mutex);
  REXLOG_INFO(
      "[mod] 4-Tier Expansion v{} active (root={}, tier={}, Hard+={}, Legend={}, FreePlay={}, "
      "XP={}x, Gold={}x, LCK=+{}, Cha={}+{}, Sha={}, Soma=+{}, MP=+{}, ChaDive={}, "
      "InfMP={}, God={}, Dupe={}, BossSync={}, TechFPS={}, HUD={})",
      kCurrentModVersion, PathToUtf8Safe(S().user_data_root), TierName(S().selected_tier),
      S().hard_ch6_cleared ? "unlocked" : "locked",
      (S().hardplus_ch6_cleared || S().hardplus_ch11_cleared) ? "unlocked" : "locked",
      S().free_play_unlock_all ? "on" : "off", S().mastery_exp_mult, S().gold_mult, S().bonus_luck,
      S().charlotte_absorb_guaranteed ? "100%" : (std::to_string(S().charlotte_absorb_mult) + "x"),
      S().charlotte_absorb_copies,
      S().shanoa_absorb_guaranteed ? "100%" : (std::to_string(S().shanoa_absorb_mult) + "x"),
      S().soma_soul_bonus, S().bonus_mp_regen,
      S().charlotte_dive_kick ? "on" : "off", S().infinite_mana ? "on" : "off",
      S().god_mode ? "on" : "off", S().chest_dupe_mode, S().boss_chest_sync_mode,
      S().tech_fps_mode, S().show_tier_hud ? "on" : "off");
}

const char* ModVersion() { return kCurrentModVersion; }

const char* TierName(HardTier tier) {
  switch (tier) {
    case HardTier::kHard: return "Hard";
    case HardTier::kHardPlus: return "Hard+";
    case HardTier::kLegend: return "Legend";
  }
  return "Hard";
}

const char* TierTag(HardTier tier) {
  switch (tier) {
    case HardTier::kHard: return "HARD (Tier 1)";
    case HardTier::kHardPlus: return "HARD+ (Tier 2)";
    case HardTier::kLegend: return "LEGEND (Tier 3)";
  }
  return "HARD (Tier 1)";
}

namespace {
ModSettings LocalSettingsLocked(const State& s) {
  ModSettings out;
  out.tier = ClampTierLocked(s, s.selected_tier);
  out.mastery_exp_mult = s.mastery_exp_mult;
  out.gold_mult = s.gold_mult;
  out.bonus_luck = s.bonus_luck;
  out.charlotte_absorb_mult = s.charlotte_absorb_mult;
  out.charlotte_absorb_guaranteed = s.charlotte_absorb_guaranteed;
  out.charlotte_absorb_copies = s.charlotte_absorb_copies;
  out.shanoa_absorb_mult = s.shanoa_absorb_mult;
  out.shanoa_absorb_guaranteed = s.shanoa_absorb_guaranteed;
  out.soma_soul_bonus = s.soma_soul_bonus;
  out.bonus_mp_regen = s.bonus_mp_regen;
  out.charlotte_dive_kick = s.charlotte_dive_kick;
  out.yoko_dive_kick = s.yoko_dive_kick;
  out.infinite_mana = s.infinite_mana;
  out.god_mode = s.god_mode;
  out.skeleton_revive_mode = s.skeleton_revive_mode;
  out.skeleton_revive_kills = s.skeleton_revive_kills;
  out.skeleton_revive_seconds = s.skeleton_revive_seconds;
  out.chest_dupe_mode = s.chest_dupe_mode;
  out.chest_dupe_window_ms = s.chest_dupe_window_ms;
  out.boss_chest_sync_mode = s.boss_chest_sync_mode;
  out.tech_fps_mode = s.tech_fps_mode;
  out.free_play = s.free_play_unlock_all;
  out.rando_mode = s.rando_mode;
  out.rando_seed = s.rando_seed;
  out.pity_mode = s.pity_mode;
  out.party_boss_scaling = s.party_boss_scaling;
  out.curses = s.curses;
  out.shared_cast = harmony::rival::SharedCastNow();
  if (s.daily.has_value()) {  // the same for everybody who plays it; what doesn't change the fight stays the host's
    const ModSettings plain;
    out.curses = *s.daily;
    out.god_mode = out.infinite_mana = false;
    out.bonus_mp_regen = plain.bonus_mp_regen;
    out.skeleton_revive_mode = plain.skeleton_revive_mode;
    out.skeleton_revive_kills = plain.skeleton_revive_kills;
    out.skeleton_revive_seconds = plain.skeleton_revive_seconds;
    out.party_boss_scaling = 0;
  }
  if (harmony::practice::Picked()) {
    const auto practice = harmony::practice::Get();
    out.god_mode = practice.safe;
    out.infinite_mana = practice.full_mp;
  }
  return out;
}

bool SettingsEqual(const ModSettings& a, const ModSettings& b) {
  return a.tier == b.tier && a.mastery_exp_mult == b.mastery_exp_mult &&
         a.gold_mult == b.gold_mult && a.bonus_luck == b.bonus_luck &&
         a.charlotte_absorb_mult == b.charlotte_absorb_mult &&
         a.charlotte_absorb_guaranteed == b.charlotte_absorb_guaranteed &&
         a.charlotte_absorb_copies == b.charlotte_absorb_copies &&
         a.shanoa_absorb_mult == b.shanoa_absorb_mult &&
         a.shanoa_absorb_guaranteed == b.shanoa_absorb_guaranteed &&
         a.soma_soul_bonus == b.soma_soul_bonus && a.bonus_mp_regen == b.bonus_mp_regen &&
         a.charlotte_dive_kick == b.charlotte_dive_kick &&
         a.yoko_dive_kick == b.yoko_dive_kick &&
         a.skeleton_revive_mode == b.skeleton_revive_mode &&
         a.skeleton_revive_kills == b.skeleton_revive_kills &&
         a.skeleton_revive_seconds == b.skeleton_revive_seconds &&
         a.infinite_mana == b.infinite_mana && a.god_mode == b.god_mode &&
         a.chest_dupe_mode == b.chest_dupe_mode &&
         a.chest_dupe_window_ms == b.chest_dupe_window_ms &&
         a.boss_chest_sync_mode == b.boss_chest_sync_mode && a.tech_fps_mode == b.tech_fps_mode &&
         a.free_play == b.free_play && a.pity_mode == b.pity_mode &&
         a.rando_mode == b.rando_mode && a.rando_seed == b.rando_seed &&
         a.party_boss_scaling == b.party_boss_scaling && a.curses == b.curses;
}

const char* ChestDupeLabel(int mode) {
  switch (mode) {
    case 0: return "Off (Vanilla Ping)";
    case 1: return "Dupe (window below)";
    case 2: return "Dupe (window below)";
    default: return "Dupe (window below)";
  }
}

const char* BossChestSyncLabel(int mode) {
  switch (mode) {
    case 0: return "Off (Vanilla 1 Drop)";
    case 1: return "Classic (500ms Sync)";
    case 2: return "Generous (1000ms Sync)";
    default: return "Classic (500ms Sync)";
  }
}

const char* TechFpsLabel(int mode) {
  switch (mode) {
    case 0: return "Off (Vanilla)";
    case 1: return "Classic 60 FPS Feel";
    case 2: return "30 FPS Glitch Feel";
    default: return "Classic 60 FPS Feel";
  }
}

const char* SkeletonReviveLabel(int mode) {
  switch (mode) {
    case 0: return "Off (Vanilla)";
    case 1: return "Kill X Enemies";
    case 2: return "Auto-Revive Timer";
    case 3: return "Kill X or Timer";
    default: return "Kill X Enemies";
  }
}

std::string FormatQolSummary(const ModSettings& ms) {
  std::string out = "XP " + std::to_string(ms.mastery_exp_mult) + "x";
  if (ms.gold_mult > 1) out += " | Gold " + std::to_string(ms.gold_mult) + "x";
  if (ms.bonus_mp_regen > 0) out += " | MP +" + std::to_string(ms.bonus_mp_regen);
  if (ms.bonus_luck > 0) out += " | LCK +" + std::to_string(ms.bonus_luck);
  out += " | Cha ";
  out += ms.charlotte_absorb_guaranteed ? "100%" : (std::to_string(ms.charlotte_absorb_mult) + "x");
  if (ms.charlotte_absorb_copies > 1) {
    out += "(+" + std::to_string(ms.charlotte_absorb_copies) + ")";
  }
  if (ms.shanoa_absorb_guaranteed || ms.shanoa_absorb_mult > 1) {
    out += " | Sha ";
    out += ms.shanoa_absorb_guaranteed ? "100%" : (std::to_string(ms.shanoa_absorb_mult) + "x");
  }
  if (ms.soma_soul_bonus > 0) {
    out += " | Soul +" + std::to_string(ms.soma_soul_bonus);
  }
  if (ms.free_play) {
    out += " | FreePlay";
  }
  if (ms.rando_mode > 0) {
    out += std::string(" | Rando ") + (ms.rando_mode == 2 ? "Chaos" : "Balanced") + " #" +
           std::to_string(ms.rando_seed);
  }
  if (ms.chest_dupe_mode == 1) {
    out += " | Dupe " + std::to_string(ClampDupeWindowMs(ms.chest_dupe_window_ms)) + "ms";
  }
  if (ms.boss_chest_sync_mode == 2) {
    out += " | BossSync 1000ms";
  } else if (ms.boss_chest_sync_mode == 1) {
    out += " | BossSync 500ms";
  }
  if (ms.tech_fps_mode == 2) {
    out += " | 30HzTech";
  } else if (ms.tech_fps_mode == 1) {
    out += " | 60HzTech";
  }
  if (ms.skeleton_revive_mode == 1) {
    out += " | SklRev(" + std::to_string(ms.skeleton_revive_kills) + "k)";
  } else if (ms.skeleton_revive_mode == 2) {
    out += " | SklRev(" + std::to_string(ms.skeleton_revive_seconds) + "s)";
  } else if (ms.skeleton_revive_mode == 3) {
    out += " | SklRev(" + std::to_string(ms.skeleton_revive_kills) + "k/" +
           std::to_string(ms.skeleton_revive_seconds) + "s)";
  }
  if (ms.infinite_mana) {
    out += " | InfMP";
  }
  if (ms.god_mode) {
    out += " | GOD";
  }
  if (ms.party_boss_scaling > 0) {
    out += " | BossHP +" + std::to_string(harmony::party_scale::PercentPerPlayer(ms.party_boss_scaling)) +
           "%/player";
  }
  if (ms.curses != 0) out += " | Curses: " + harmony::curses::Names(ms.curses);
  if (ms.pity_mode == 1) {
    out += " | Pity";
  } else if (ms.pity_mode == 2) {
    out += " | Pity+";
  }
  return out;
}
}  // namespace

HardTier LocalTier() {
  std::lock_guard lock(S().mutex);
  return ClampTierLocked(S(), S().selected_tier);
}

ModSettings LocalSettings() {
  std::lock_guard lock(S().mutex);
  return LocalSettingsLocked(S());
}

std::vector<uint8_t> EncodeLocalModSettings() {
  const ModSettings ms = LocalSettings();
  uint8_t flags = 0u;
  if (ms.charlotte_absorb_guaranteed) flags |= 0x01u;
  if (ms.shanoa_absorb_guaranteed) flags |= 0x02u;
  if (ms.charlotte_dive_kick) flags |= 0x04u;
  if (ms.infinite_mana) flags |= 0x08u;
  if (ms.god_mode) flags |= 0x10u;
  if (ms.yoko_dive_kick) flags |= 0x20u;
  // 0x40 / 0x80 (Shanoa Glyph Fluidity, Jonathan mastery boost) were removed in v3.2.2: always 0.
  return {
      static_cast<uint8_t>(ms.tier),
      13u,  // wire version 13: v12 ([28] party boss scaling) + [29] curses, [30..31] shared cast
      static_cast<uint8_t>(std::clamp(ms.mastery_exp_mult, 1, 10)),
      static_cast<uint8_t>(std::clamp(ms.charlotte_absorb_mult, 1, 10)),
      static_cast<uint8_t>(std::clamp(ms.charlotte_absorb_copies, 1, 9)),
      flags,
      static_cast<uint8_t>(std::clamp(ms.shanoa_absorb_mult, 1, 5)),
      static_cast<uint8_t>(std::clamp(ms.soma_soul_bonus, 0, 3)),
      static_cast<uint8_t>(std::clamp(ms.bonus_luck, 0, 50)),
      static_cast<uint8_t>(std::clamp(ms.gold_mult, 1, 10)),
      static_cast<uint8_t>(std::clamp(ms.bonus_mp_regen, 0, 5)),
      0u,  // [11] was Bonus Move Speed (removed in v3.2.2)
      static_cast<uint8_t>(std::clamp(ms.chest_dupe_mode, 0, 3)),
      static_cast<uint8_t>(std::clamp(ms.tech_fps_mode, 0, 2)),
      static_cast<uint8_t>(std::clamp(ms.boss_chest_sync_mode, 0, 2)),
      0u,  // [15] was Underdog Speed (removed in v3.2.2)
      static_cast<uint8_t>(std::clamp(ms.skeleton_revive_mode, 0, 3)),
      static_cast<uint8_t>(std::clamp(ms.skeleton_revive_kills, 1, 20)),
      static_cast<uint8_t>(std::clamp(ms.skeleton_revive_seconds, 10, 180)),
      0u,  // [19] was Bonus Water of Life (removed in v3.2.2)
      static_cast<uint8_t>(ms.free_play ? 1u : 0u),
      static_cast<uint8_t>(std::clamp(ms.pity_mode, 0, harmony::pity::kModeCount - 1)),
      static_cast<uint8_t>(std::clamp(ms.rando_mode, 0, 2)),
      static_cast<uint8_t>(ms.rando_seed >> 24),
      static_cast<uint8_t>(ms.rando_seed >> 16),
      static_cast<uint8_t>(ms.rando_seed >> 8),
      static_cast<uint8_t>(ms.rando_seed),
      static_cast<uint8_t>(ClampDupeWindowMs(ms.chest_dupe_window_ms) / 10),
      static_cast<uint8_t>(harmony::party_scale::ClampMode(ms.party_boss_scaling)),
      harmony::curses::Known(ms.curses),
      static_cast<uint8_t>(ms.shared_cast >> 8),
      static_cast<uint8_t>(ms.shared_cast),
  };
}

bool DecodeModSettings(const std::vector<uint8_t>& payload, ModSettings* out) {
  if (!out || payload.empty() || payload[0] > 2u) return false;
  ModSettings ms;
  ms.tier = static_cast<HardTier>(payload[0]);
  if (payload.size() >= 6 && payload[1] >= 2u) {
    ms.mastery_exp_mult = std::clamp<int>(payload[2], 1, 10);
    ms.charlotte_absorb_mult = std::clamp<int>(payload[3], 1, 10);
    ms.charlotte_absorb_copies = std::clamp<int>(payload[4], 1, 9);
    ms.charlotte_absorb_guaranteed = (payload[5] & 0x01u) != 0;
  }
  if (payload.size() >= 12 && payload[1] >= 3u) {
    ms.shanoa_absorb_guaranteed = (payload[5] & 0x02u) != 0;
    ms.shanoa_absorb_mult = std::clamp<int>(payload[6], 1, 5);
    ms.soma_soul_bonus = std::clamp<int>(payload[7], 0, 3);
    ms.bonus_luck = std::clamp<int>(payload[8], 0, 50);
    ms.gold_mult = std::clamp<int>(payload[9], 1, 10);
    ms.bonus_mp_regen = std::clamp<int>(payload[10], 0, 5);
  }
  if (payload.size() >= 14 && payload[1] >= 4u) {
    ms.charlotte_dive_kick = (payload[5] & 0x04u) != 0;
    ms.chest_dupe_mode = std::clamp<int>(payload[12], 0, 3);
    ms.chest_dupe_mode = NormalizeChestDupeMode(ms.chest_dupe_mode);
    ms.tech_fps_mode = std::clamp<int>(payload[13], 0, 2);
  }
  if (payload.size() >= 15 && payload[1] >= 5u) {
    ms.boss_chest_sync_mode = std::clamp<int>(payload[14], 0, 2);
    ms.infinite_mana = (payload[5] & 0x08u) != 0;
    ms.god_mode = (payload[5] & 0x10u) != 0;
  }
  // v6/v7 fields: pre-v3 hosts stay vanilla on v3-only rules.
  ms.yoko_dive_kick = false;
  ms.skeleton_revive_mode = 0;
  ms.skeleton_revive_kills = 5;
  ms.skeleton_revive_seconds = 45;
  if (payload.size() >= 16 && payload[1] >= 6u) {
    ms.yoko_dive_kick = (payload[5] & 0x20u) != 0;
  }
  if (payload.size() >= 20 && payload[1] >= 7u) {
    ms.skeleton_revive_mode = std::clamp<int>(payload[16], 0, 3);
    ms.skeleton_revive_kills = std::clamp<int>(payload[17], 1, 20);
    ms.skeleton_revive_seconds = std::clamp<int>(payload[18], 10, 180);
  }
  ms.free_play = false;
  if (payload.size() >= 21 && payload[1] >= 8u) {
    ms.free_play = (payload[20] & 0x01u) != 0;
  }
  // v9: a pre-3.1 host has no pity protection.
  ms.pity_mode = 0;
  if (payload.size() >= 22 && payload[1] >= 9u) {
    ms.pity_mode = std::clamp<int>(payload[21], 0, harmony::pity::kModeCount - 1);
  }
  // v10: a host without the Loot Randomizer plays unshuffled.
  ms.rando_mode = 0;
  ms.rando_seed = 0;
  if (payload.size() >= 27 && payload[1] >= 10u) {
    ms.rando_mode = std::clamp<int>(payload[22], 0, 2);
    ms.rando_seed = (static_cast<uint32_t>(payload[23]) << 24) |
                    (static_cast<uint32_t>(payload[24]) << 16) |
                    (static_cast<uint32_t>(payload[25]) << 8) | static_cast<uint32_t>(payload[26]);
  }
  // v11: a host without the dupe window setting used 500 ms.
  ms.chest_dupe_window_ms = kDupeWindowMaxMs;
  if (payload.size() >= 28 && payload[1] >= 11u) {
    ms.chest_dupe_window_ms = ClampDupeWindowMs(static_cast<int>(payload[27]) * 10);
  }
  // v12: a host without party boss scaling plays bosses at vanilla HP.
  ms.party_boss_scaling = 0;
  if (payload.size() >= 29 && payload[1] >= 12u) {
    ms.party_boss_scaling = harmony::party_scale::ClampMode(payload[28]);
  }
  // v13: a host without curses has none.
  ms.curses = payload.size() >= 30 && payload[1] >= 13u ? harmony::curses::Known(payload[29]) : harmony::curses::Set{0};
  if (payload.size() >= 32 && payload[1] >= 13u) {
    ms.shared_cast = static_cast<uint16_t>((payload[30] << 8 | payload[31]) & harmony::rival::kWholeCast);
  }
  *out = ms;
  return true;
}

HardTier LoadedTier(int chapter) {
  std::lock_guard lock(S().mutex);
  return S().active_chapter == chapter ? S().active_tier : HardTier::kHard;
}

HardTier EffectiveTier() {
  std::lock_guard lock(S().mutex);
  if (S().host_override.has_value()) {
    return S().host_override->tier;
  }
  return ClampTierLocked(S(), S().selected_tier);
}

ModSettings EffectiveSettings() {
  std::lock_guard lock(S().mutex);
  if (S().host_override.has_value()) {
    return *S().host_override;
  }
  return LocalSettingsLocked(S());
}

bool IsHardUnlockedInSave() {
  std::lock_guard lock(S().mutex);
  return S().hard_unlocked_in_save;
}

bool IsHardPlusUnlocked() {
  std::lock_guard lock(S().mutex);
  return S().hard_ch6_cleared;
}

bool IsLegendUnlocked() {
  std::lock_guard lock(S().mutex);
  return S().hardplus_ch6_cleared || S().hardplus_ch11_cleared;
}

bool IsTierSelectable(HardTier tier) {
  std::lock_guard lock(S().mutex);
  if (S().free_play_unlock_all) return true;
  if (S().host_override.has_value() && S().host_override->free_play) return true;
  if (tier == HardTier::kHard) return true;
  if (tier == HardTier::kHardPlus) return S().hard_ch6_cleared;
  if (tier == HardTier::kLegend) return S().hardplus_ch6_cleared || S().hardplus_ch11_cleared;
  return false;
}

// Local Free Play, or the host's when you're a guest in their room.
bool FreePlayUnlockAll() {
  std::lock_guard lock(S().mutex);
  return S().free_play_unlock_all ||
         (S().host_override.has_value() && S().host_override->free_play);
}

void SetFreePlayUnlockAll(bool enabled) {
  std::lock_guard lock(S().mutex);
  S().free_play_unlock_all = enabled;
  if (!enabled) {
    S().selected_tier = ClampTierLocked(S(), S().selected_tier);
  }
  SaveProgressLocked(S());
}

void SetSelectedTier(HardTier tier) {
  HardTier applied = HardTier::kHard;
  {
    std::lock_guard lock(S().mutex);
    S().selected_tier = ClampTierLocked(S(), tier);
    applied = S().selected_tier;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Active Hard tier set to {}", TierName(applied));
}

int MasteryExpMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().mastery_exp_mult;
}

void SetMasteryExpMultiplier(int mult) {
  const int clamped = std::clamp(mult, 1, 10);
  {
    std::lock_guard lock(S().mutex);
    if (S().mastery_exp_mult == clamped) return;
    S().mastery_exp_mult = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Subweapon / Spell Mastery XP rate set to {}x", clamped);
}

int GoldMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().gold_mult;
}

void SetGoldMultiplier(int mult) {
  const int clamped = std::clamp(mult, 1, 10);
  {
    std::lock_guard lock(S().mutex);
    if (S().gold_mult == clamped) return;
    S().gold_mult = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Gold earned multiplier set to {}x", clamped);
}

int BonusLuck() {
  std::lock_guard lock(S().mutex);
  return S().bonus_luck;
}

void SetBonusLuck(int luck) {
  const int clamped = std::clamp(luck, 0, 50);
  {
    std::lock_guard lock(S().mutex);
    if (S().bonus_luck == clamped) return;
    S().bonus_luck = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Global Bonus Luck set to +{}", clamped);
}

int CharlotteAbsorbMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().charlotte_absorb_mult;
}

void SetCharlotteAbsorbMultiplier(int mult) {
  const int clamped = std::clamp(mult, 1, 10);
  {
    std::lock_guard lock(S().mutex);
    if (S().charlotte_absorb_mult == clamped) return;
    S().charlotte_absorb_mult = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Charlotte spell absorb chance set to {}x", clamped);
}

bool CharlotteAbsorbGuaranteed() {
  std::lock_guard lock(S().mutex);
  return S().charlotte_absorb_guaranteed;
}

void SetCharlotteAbsorbGuaranteed(bool guaranteed) {
  {
    std::lock_guard lock(S().mutex);
    if (S().charlotte_absorb_guaranteed == guaranteed) return;
    S().charlotte_absorb_guaranteed = guaranteed;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Charlotte guaranteed spell absorb set to {}", guaranteed ? "ON" : "OFF");
}

int CharlotteAbsorbCopies() {
  std::lock_guard lock(S().mutex);
  return S().charlotte_absorb_copies;
}

void SetCharlotteAbsorbCopies(int copies) {
  const int clamped = std::clamp(copies, 1, 9);
  {
    std::lock_guard lock(S().mutex);
    if (S().charlotte_absorb_copies == clamped) return;
    S().charlotte_absorb_copies = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Charlotte copies per absorb set to +{}", clamped);
}

int ShanoaAbsorbMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().shanoa_absorb_mult;
}

void SetShanoaAbsorbMultiplier(int mult) {
  const int clamped = std::clamp(mult, 1, 5);
  {
    std::lock_guard lock(S().mutex);
    if (S().shanoa_absorb_mult == clamped) return;
    S().shanoa_absorb_mult = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Shanoa glyph absorb multiplier set to {}x", clamped);
}

bool ShanoaAbsorbGuaranteed() {
  std::lock_guard lock(S().mutex);
  return S().shanoa_absorb_guaranteed;
}

void SetShanoaAbsorbGuaranteed(bool guaranteed) {
  {
    std::lock_guard lock(S().mutex);
    if (S().shanoa_absorb_guaranteed == guaranteed) return;
    S().shanoa_absorb_guaranteed = guaranteed;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Shanoa guaranteed glyph absorb set to {}", guaranteed ? "ON" : "OFF");
}

int SomaSoulBonus() {
  std::lock_guard lock(S().mutex);
  return S().soma_soul_bonus;
}

void SetSomaSoulBonus(int stacks) {
  const int clamped = std::clamp(stacks, 0, 3);
  {
    std::lock_guard lock(S().mutex);
    if (S().soma_soul_bonus == clamped) return;
    S().soma_soul_bonus = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Soma mob soul boost set to +{} Soul Eater stack(s)", clamped);
}

int BonusMpRegen() {
  std::lock_guard lock(S().mutex);
  return S().bonus_mp_regen;
}

void SetBonusMpRegen(int tiers) {
  const int clamped = std::clamp(tiers, 0, 5);
  {
    std::lock_guard lock(S().mutex);
    if (S().bonus_mp_regen == clamped) return;
    S().bonus_mp_regen = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Global Bonus MP Recovery set to +{} tier(s)", clamped);
}

int SkeletonReviveMode() {
  std::lock_guard lock(S().mutex);
  return S().skeleton_revive_mode;
}

void SetSkeletonReviveMode(int mode) {
  const int clamped = std::clamp(mode, 0, 3);
  {
    std::lock_guard lock(S().mutex);
    if (S().skeleton_revive_mode == clamped) return;
    S().skeleton_revive_mode = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Skeleton Self-Revive mode set to {} ({})", clamped,
              SkeletonReviveLabel(clamped));
}

int SkeletonReviveKills() {
  std::lock_guard lock(S().mutex);
  return S().skeleton_revive_kills;
}

void SetSkeletonReviveKills(int kills) {
  const int clamped = std::clamp(kills, 1, 20);
  {
    std::lock_guard lock(S().mutex);
    if (S().skeleton_revive_kills == clamped) return;
    S().skeleton_revive_kills = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Skeleton Self-Revive kill target set to {}", clamped);
}

int SkeletonReviveSeconds() {
  std::lock_guard lock(S().mutex);
  return S().skeleton_revive_seconds;
}

void SetSkeletonReviveSeconds(int seconds) {
  const int clamped = std::clamp(seconds, 10, 180);
  {
    std::lock_guard lock(S().mutex);
    if (S().skeleton_revive_seconds == clamped) return;
    S().skeleton_revive_seconds = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Skeleton Auto-Revive timer set to {}s", clamped);
}

bool InfiniteMana() {
  std::lock_guard lock(S().mutex);
  return S().infinite_mana;
}

void SetInfiniteMana(bool enabled) {
  {
    std::lock_guard lock(S().mutex);
    if (S().infinite_mana == enabled) return;
    S().infinite_mana = enabled;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Infinite Mana set to {}", enabled ? "ON" : "OFF");
}

bool GodMode() {
  std::lock_guard lock(S().mutex);
  return S().god_mode;
}

void SetGodMode(bool enabled) {
  {
    std::lock_guard lock(S().mutex);
    if (S().god_mode == enabled) return;
    S().god_mode = enabled;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] God Mode set to {}", enabled ? "ON" : "OFF");
}

int ChestDupeMode() {
  std::lock_guard lock(S().mutex);
  return S().chest_dupe_mode;
}

void SetChestDupeMode(int mode) {
  const int clamped = NormalizeChestDupeMode(mode);
  {
    std::lock_guard lock(S().mutex);
    if (S().chest_dupe_mode == clamped) return;
    S().chest_dupe_mode = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Co-op Chest Dupe mode set to {} ({})", clamped, ChestDupeLabel(clamped));
}

int ChestDupeWindowMs() {
  std::lock_guard lock(S().mutex);
  return S().chest_dupe_window_ms;
}

void SetChestDupeWindowMs(int ms) {
  const int clamped = ClampDupeWindowMs(ms);
  {
    std::lock_guard lock(S().mutex);
    if (S().chest_dupe_window_ms == clamped) return;
    S().chest_dupe_window_ms = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Co-op Chest Dupe window set to {} ms", clamped);
}

int RandoMode() {
  std::lock_guard lock(S().mutex);
  return S().rando_mode;
}

uint32_t RandoSeed() {
  std::lock_guard lock(S().mutex);
  return S().rando_seed;
}

void SetRando(int mode, uint32_t seed) {
  const int clamped = std::clamp(mode, 0, 2);
  {
    std::lock_guard lock(S().mutex);
    if (S().rando_mode == clamped && S().rando_seed == seed) return;
    S().rando_mode = clamped;
    S().rando_seed = seed;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Loot Randomizer set to mode {} seed {}", clamped, seed);
}

int PityMode() {
  std::lock_guard lock(S().mutex);
  return S().pity_mode;
}

void SetPityMode(int mode) {
  const int clamped = std::clamp(mode, 0, harmony::pity::kModeCount - 1);
  {
    std::lock_guard lock(S().mutex);
    if (S().pity_mode == clamped) return;
    S().pity_mode = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Rare-drop pity protection set to {} ({})", clamped,
              harmony::pity::ModeLabel(clamped));
}

int PartyBossScaling() {
  std::lock_guard lock(S().mutex);
  return S().party_boss_scaling;
}

void SetPartyBossScaling(int mode) {
  const int clamped = harmony::party_scale::ClampMode(mode);
  {
    std::lock_guard lock(S().mutex);
    if (S().party_boss_scaling == clamped) return;
    S().party_boss_scaling = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Party-size boss scaling set to {} ({})", clamped,
              harmony::party_scale::ModeLabel(clamped));
}

int BossChestSyncMode() {
  std::lock_guard lock(S().mutex);
  return S().boss_chest_sync_mode;
}

void SetBossChestSyncMode(int mode) {
  const int clamped = std::clamp(mode, 0, 2);
  {
    std::lock_guard lock(S().mutex);
    if (S().boss_chest_sync_mode == clamped) return;
    S().boss_chest_sync_mode = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] Co-op Boss Chest Sync Bonus set to {} ({})", clamped,
              BossChestSyncLabel(clamped));
}

int TechFpsMode() {
  std::lock_guard lock(S().mutex);
  return S().tech_fps_mode;
}

void SetTechFpsMode(int mode) {
  const int clamped = std::clamp(mode, 0, 2);
  {
    std::lock_guard lock(S().mutex);
    if (S().tech_fps_mode == clamped) return;
    S().tech_fps_mode = clamped;
    SaveProgressLocked(S());
  }
  REXLOG_INFO("[mod] High-FPS Tech Consistency set to {} ({})", clamped, TechFpsLabel(clamped));
}

void ResetQolDefaults() {
  {
    std::lock_guard lock(S().mutex);
    S().mastery_exp_mult = 5;
    S().gold_mult = 2;
    S().bonus_luck = 0;
    S().charlotte_absorb_mult = 5;
    S().charlotte_absorb_guaranteed = false;
    S().charlotte_absorb_copies = 1;
    S().shanoa_absorb_mult = 2;
    S().shanoa_absorb_guaranteed = false;
    S().soma_soul_bonus = 0;
    S().bonus_mp_regen = 0;
    S().charlotte_dive_kick = true;
    S().yoko_dive_kick = true;
    S().skeleton_revive_mode = 1;
    S().skeleton_revive_kills = 5;
    S().skeleton_revive_seconds = 45;
    S().infinite_mana = false;
    S().god_mode = false;
    S().chest_dupe_mode = 1;
    S().chest_dupe_window_ms = kDupeWindowMaxMs;
    S().boss_chest_sync_mode = 1;
    S().tech_fps_mode = 1;
    S().pity_mode = harmony::pity::kDefaultMode;
    S().party_boss_scaling = harmony::party_scale::kDefaultMode;
    SaveProgressLocked(S());
  }
  REXLOG_INFO(
      "[mod] QoL sliders reset to defaults (XP=5x, Gold=2x, LCK=+0, Cha=5x +1, Sha=2x, "
      "Soma=+0, MP=+0, ChaKick=ON, YokoKick=ON, "
      "SklRev=Kill 5, InfMP=OFF, God=OFF, Dupe=500ms, BossSync=Classic, TechFPS=60Hz)");
}

int EffectiveMasteryExpMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->mastery_exp_mult : S().mastery_exp_mult;
}

int EffectiveGoldMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->gold_mult : S().gold_mult;
}

int EffectiveBonusLuck() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->bonus_luck : S().bonus_luck;
}

int ActiveHardTierLevel() {
  if (!harmony::stage_flow::IsInStage() || !ReadInGameIsHard()) return 0;
  std::lock_guard lock(S().mutex);
  return static_cast<int>(S().active_tier);
}

int TierLuckBonus() {
  // Hard+ / Legend reward: drop tables stay vanilla in EnemyParam (shared with Normal/Hard), so
  // the harder tiers get their extra mob drops through LCK and virtual Soul Eater stacks.
  switch (ActiveHardTierLevel()) {
    case 1: return 15;
    case 2: return 30;
    default: return 0;
  }
}

int TierSoulBonus() { return ActiveHardTierLevel(); }

float TierEnemySpeed() {
  switch (ActiveHardTierLevel()) {
    case 1: return 1.15f;
    case 2: return 1.30f;
    default: return 1.0f;
  }
}

int EffectiveCharlotteAbsorbMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->charlotte_absorb_mult
                                       : S().charlotte_absorb_mult;
}

bool EffectiveCharlotteAbsorbGuaranteed() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->charlotte_absorb_guaranteed
                                       : S().charlotte_absorb_guaranteed;
}

int EffectiveCharlotteAbsorbCopies() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->charlotte_absorb_copies
                                       : S().charlotte_absorb_copies;
}

int EffectiveShanoaAbsorbMultiplier() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->shanoa_absorb_mult
                                       : S().shanoa_absorb_mult;
}

bool EffectiveShanoaAbsorbGuaranteed() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->shanoa_absorb_guaranteed
                                       : S().shanoa_absorb_guaranteed;
}

int EffectiveSomaSoulBonus() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->soma_soul_bonus : S().soma_soul_bonus;
}

int EffectiveBonusMpRegen() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->bonus_mp_regen : LocalSettingsLocked(S()).bonus_mp_regen;
}

// Charlotte and Yoko dive kicks are part of the mod and always on (no toggle since v3.0.11).
// The lobby payload still carries their flags for wire compatibility; they are ignored.
bool EffectiveCharlotteDiveKick() { return true; }

bool EffectiveYokoDiveKick() { return true; }

int EffectiveSkeletonReviveMode() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->skeleton_revive_mode
                                       : LocalSettingsLocked(S()).skeleton_revive_mode;
}

int EffectiveSkeletonReviveKills() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->skeleton_revive_kills
                                       : LocalSettingsLocked(S()).skeleton_revive_kills;
}

int EffectiveSkeletonReviveSeconds() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->skeleton_revive_seconds
                                       : LocalSettingsLocked(S()).skeleton_revive_seconds;
}

bool EffectiveInfiniteMana() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->infinite_mana : LocalSettingsLocked(S()).infinite_mana;
}

static std::atomic<bool> g_test_god{false};
static std::atomic<uint32_t> g_test_chest_gives{0};
void TestChestGives(uint32_t gid) { g_test_chest_gives.store(harmony::testbot::Active() ? gid : 0u, std::memory_order_relaxed); }

void TestGodMode(bool on) { g_test_god.store(on, std::memory_order_relaxed); }

bool EffectiveGodMode() { return g_test_god.load(std::memory_order_relaxed) || GodModeSetting(); }

bool GodModeSetting() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->god_mode : LocalSettingsLocked(S()).god_mode;
}

int EffectiveChestDupeMode() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->chest_dupe_mode : S().chest_dupe_mode;
}

int EffectiveChestDupeWindowMs() {
  std::lock_guard lock(S().mutex);
  return ClampDupeWindowMs(S().host_override.has_value() ? S().host_override->chest_dupe_window_ms
                                                         : S().chest_dupe_window_ms);
}

void EffectiveRando(int* mode, uint32_t* seed) {
  std::lock_guard lock(S().mutex);
  const bool host = S().host_override.has_value();
  if (mode) *mode = host ? S().host_override->rando_mode : S().rando_mode;
  if (seed) *seed = host ? S().host_override->rando_seed : S().rando_seed;
}

int EffectiveBossChestSyncMode() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->boss_chest_sync_mode
                                       : S().boss_chest_sync_mode;
}

int EffectiveTechFpsMode() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->tech_fps_mode : S().tech_fps_mode;
}

int EffectivePityMode() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->pity_mode : S().pity_mode;
}

int EffectivePartyBossScaling() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->party_boss_scaling : LocalSettingsLocked(S()).party_boss_scaling;
}

bool SetCurses(uint8_t set) {
  if (harmony::stage_flow::IsInStage()) return false;
  const auto known = harmony::curses::Known(set);
  {
    std::lock_guard lock(S().mutex);
    if (S().curses == known) return true;
    S().curses = known;
  }
  REXLOG_INFO("[mod] Curses: {}", known ? harmony::curses::Names(known) : std::string("none"));
  return true;
}

uint8_t OwnCurses() {
  std::lock_guard lock(S().mutex);
  return S().curses;
}

void SetDailyRules(std::optional<uint8_t> curses) {
  std::lock_guard lock(S().mutex);
  S().daily = curses;
}

uint8_t EffectiveCurses() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->curses : LocalSettingsLocked(S()).curses;
}

uint16_t EffectiveSharedCast() {
  std::lock_guard lock(S().mutex);
  return S().host_override.has_value() ? S().host_override->shared_cast : harmony::rival::SharedCastNow();
}

bool ShowTierHud() {
  std::lock_guard lock(S().mutex);
  return S().show_tier_hud;
}

void SetShowTierHud(bool show) {
  std::lock_guard lock(S().mutex);
  S().show_tier_hud = show;
  SaveProgressLocked(S());
}

bool AutoPatchNotes() {
  std::lock_guard lock(S().mutex);
  return S().auto_patch_notes;
}

void SetAutoPatchNotes(bool show) {
  std::lock_guard lock(S().mutex);
  S().auto_patch_notes = show;
  SaveProgressLocked(S());
}

void SetHostOverride(const ModSettings& settings, std::string host_name) {
  bool changed = false;
  std::string display_host;
  {
    std::lock_guard lock(S().mutex);
    changed = !S().host_override.has_value() || !SettingsEqual(*S().host_override, settings);
    S().host_override = settings;
    if (!host_name.empty()) S().host_name = std::move(host_name);
    display_host = S().host_name;
  }
  if (changed) {
    std::string msg = "Synced to Host";
    if (!display_host.empty()) msg += " (" + display_host + ")";
    msg += ": ";
    msg += TierName(settings.tier);
    msg += " | ";
    msg += FormatQolSummary(settings);
    REXLOG_INFO("[mod] {}", msg);
    harmony::notice::Post(std::move(msg), 6.0);
  }
}

void ClearHostOverride() {
  bool had = false;
  {
    std::lock_guard lock(S().mutex);
    had = S().host_override.has_value();
    S().host_override.reset();
    S().host_name.clear();
  }
  if (had) {
    REXLOG_INFO("[mod] Left co-op session; restored local tier ({})", TierName(LocalTier()));
  }
}

std::optional<HardTier> HostOverrideTier() {
  std::lock_guard lock(S().mutex);
  if (!S().host_override.has_value()) return std::nullopt;
  return S().host_override->tier;
}

std::optional<ModSettings> HostOverrideSettings() {
  std::lock_guard lock(S().mutex);
  return S().host_override;
}

std::string HostOverrideHostName() {
  std::lock_guard lock(S().mutex);
  return S().host_name;
}

int HardPlusClearedCount() {
  std::lock_guard lock(S().mutex);
  return PopCount11(S().hardplus_mask);
}

int LegendClearedCount() {
  std::lock_guard lock(S().mutex);
  return PopCount11(S().legend_mask);
}

uint32_t HardPlusClearedMask() {
  std::lock_guard lock(S().mutex);
  return S().hardplus_mask;
}

uint32_t LegendClearedMask() {
  std::lock_guard lock(S().mutex);
  return S().legend_mask;
}

int ActiveChapter() {
  std::lock_guard lock(S().mutex);
  return S().active_chapter;
}

bool InGameIsHard() {
  return ReadInGameIsHard();
}

// ---- Unintrusive Post-Update Patch Notes Popup (F9) ----------------------------

namespace {

class PatchNotesDialog;

std::mutex g_patch_ui_mutex;
rex::ui::ImGuiDrawer* g_patch_drawer = nullptr;
rex::ui::WindowedAppContext* g_patch_app_ctx = nullptr;
PatchNotesDialog* g_patch_dialog = nullptr;  // UI thread only

constexpr double kPatchNotesDurationSec = 24.0;
constexpr double kPatchNotesFadeSec = 2.0;

class PatchNotesDialog final : public rex::ui::ImGuiDialog {
 public:
  PatchNotesDialog(rex::ui::ImGuiDrawer* drawer, PatchNotesData data, double duration_sec)
      : ImGuiDialog(drawer),
        data_(std::move(data)),
        shown_at_(std::chrono::steady_clock::now()),
        duration_sec_(duration_sec) {}

  // Never steal mouse, keyboard, or controller focus from the game!
  bool WantsMouse() const override { return false; }
  void Dismiss() { Close(); }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - shown_at_).count();
    if (elapsed >= duration_sec_) {
      Close();
      return;
    }

    const double remaining = std::max(0.0, duration_sec_ - elapsed);
    const float alpha =
        remaining < kPatchNotesFadeSec ? static_cast<float>(remaining / kPatchNotesFadeSec) : 1.0f;

    const float ui_scale = harmony::ui_layout::Scale("##harmony_mod_patch_notes");
    ImGui::SetNextWindowSizeConstraints(ImVec2(390.0f * ui_scale, 0.0f), ImVec2(455.0f * ui_scale, 360.0f * ui_scale));
    ImGui::SetNextWindowBgAlpha(0.84f * alpha);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.92f, 0.76f, 0.34f, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);

    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;

    if (harmony::ui_layout::Begin("##harmony_mod_patch_notes",
                                  ImVec2(io.DisplaySize.x - 14.0f, io.DisplaySize.y - 14.0f),
                                  ImVec2(1.0f, 1.0f), kFlags)) {
      std::string header = "Expansion Mod Updated -> v" + data_.version;
      if (!data_.prev_version.empty() && data_.prev_version != data_.version) {
        header = "Expansion Mod Updated (v" + data_.prev_version + " -> v" + data_.version + ")";
      }
      ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.38f, 1.0f), "%s", header.c_str());

      if (!data_.sync_hash.empty()) {
        ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 0.95f),
                           "Auto-update installed & verified (%d file%s | Sync: %s)",
                           data_.files_updated, data_.files_updated == 1 ? "" : "s",
                           data_.sync_hash.c_str());
      } else {
        ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 0.95f),
                           "Installed & ready for co-op (Build 2.04-ExMod%s)", kCurrentModVersion);
      }

      ImGui::Separator();
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 425.0f);
      // The changelog lists every release; show this version's notes (tagged "(vX.Y.Z)"),
      // or the newest 8 when none are tagged.
      std::vector<const std::string*> shown;
      const std::string tag = "(v" + data_.version + ")";
      for (const auto& line : data_.notes) {
        if (line.find(tag) != std::string::npos) shown.push_back(&line);
      }
      if (shown.empty()) {
        for (const auto& line : data_.notes) {
          if (shown.size() >= 8) break;
          shown.push_back(&line);
        }
      }
      for (const auto* line : shown) {
        // BulletText doesn't wrap; Bullet + TextWrapped keeps long notes inside the card.
        ImGui::Bullet();
        ImGui::TextWrapped("%s", line->c_str());
      }
      ImGui::PopTextWrapPos();
      if (shown.size() < data_.notes.size()) {
        ImGui::TextDisabled("All patch notes: github.com/JollyOscar/HoD/blob/main/PATCH_NOTES.md");
      }

      ImGui::Spacing();
      // Subtle gold countdown bar showing auto-dismiss progress.
      const float frac = static_cast<float>(std::clamp(remaining / duration_sec_, 0.0, 1.0));
      ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.76f, 0.34f, 0.85f));
      ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.18f, 0.18f, 0.20f, 0.65f));
      ImGui::ProgressBar(frac, ImVec2(-1.0f, 3.0f), "");
      ImGui::PopStyleColor(2);

      ImGui::TextDisabled("Auto-closes in %ds  |  F9 to dismiss  |  F6 > Expansion",
                          static_cast<int>(std::ceil(remaining)));
    }
    ImGui::End();

    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(1);
  }

  void OnClose() override {
    if (g_patch_dialog == this) {
      g_patch_dialog = nullptr;
    }
  }

 private:
  PatchNotesData data_;
  std::chrono::steady_clock::time_point shown_at_;
  double duration_sec_ = kPatchNotesDurationSec;
};

void OpenPatchNotesOnUiThread() {
  PatchNotesData data;
  rex::ui::ImGuiDrawer* drawer = nullptr;
  {
    std::lock_guard lock(g_patch_ui_mutex);
    drawer = g_patch_drawer;
  }
  if (!drawer) return;
  if (g_patch_dialog) {
    g_patch_dialog->Dismiss();
    g_patch_dialog = nullptr;
  }
  {
    std::lock_guard lock(S().mutex);
    data = S().latest_patch_notes;
  }
  if (data.version.empty()) data.version = kCurrentModVersion;
  if (data.notes.empty()) data.notes = BuiltinPatchNotes();
  g_patch_dialog = new PatchNotesDialog(drawer, std::move(data), kPatchNotesDurationSec);
}

void TogglePatchNotesOnUiThread() {
  if (g_patch_dialog) {
    g_patch_dialog->Dismiss();
    g_patch_dialog = nullptr;
    return;
  }
  OpenPatchNotesOnUiThread();
}

}  // namespace

void InitPatchNotesUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context) {
  std::lock_guard lock(g_patch_ui_mutex);
  g_patch_drawer = drawer;
  g_patch_app_ctx = app_context;
}

void ShutdownPatchNotesUi() {
  {
    std::lock_guard lock(g_patch_ui_mutex);
    g_patch_drawer = nullptr;
    g_patch_app_ctx = nullptr;
  }
  delete g_patch_dialog;
  g_patch_dialog = nullptr;
}

void MaybeShowStartupPatchNotes() {
  bool should_show = false;
  {
    std::lock_guard lock(S().mutex);
    should_show = S().pending_startup_patch_notes && S().auto_patch_notes;
    S().pending_startup_patch_notes = false;
  }
  if (!should_show) return;

  rex::ui::WindowedAppContext* app_ctx = nullptr;
  {
    std::lock_guard lock(g_patch_ui_mutex);
    app_ctx = g_patch_app_ctx;
  }
  if (app_ctx) {
    app_ctx->CallInUIThread(&OpenPatchNotesOnUiThread);
  }
}

void TogglePatchNotes() {
  rex::ui::WindowedAppContext* app_ctx = nullptr;
  {
    std::lock_guard lock(g_patch_ui_mutex);
    app_ctx = g_patch_app_ctx;
  }
  if (app_ctx) {
    app_ctx->CallInUIThread(&TogglePatchNotesOnUiThread);
  }
}

// ---- HUD Tier Badge ------------------------------------------------------------

TierHudDialog::TierHudDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

void TierHudDialog::OnDraw(ImGuiIO& io) {
  if (harmony::curses_page::IsShown()) return;
  const ModSettings eff = EffectiveSettings();
  const HardTier tier = eff.tier;
  const auto host_override = HostOverrideSettings();
  const bool in_game_hard = ReadInGameIsHard();

  ImVec4 color(0.85f, 0.88f, 0.95f, 1.0f);  // Hard: silver-blue
  if (tier == HardTier::kHardPlus) {
    color = ImVec4(1.0f, 0.80f, 0.28f, 1.0f);  // Hard+: warm gold
  } else if (tier == HardTier::kLegend) {
    color = ImVec4(1.0f, 0.38f, 0.45f, 1.0f);  // Legend: crimson
  }

  ImGui::SetNextWindowBgAlpha(0.58f);
  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
  if (harmony::ui_layout::Begin("##harmony_mod_tier",
                                ImVec2(io.DisplaySize.x - 8.0f, 8.0f), ImVec2(1.0f, 0.0f), kFlags)) {
    if (host_override.has_value()) {
      ImGui::TextColored(color, "Host Tier: %s", TierName(tier));
    } else if (in_game_hard) {
      ImGui::TextColored(color, "ACTIVE: %s", TierName(tier));
    } else {
      ImGui::TextColored(color, "Hard Tier: %s", TierName(tier));
    }
    // The tier only applies to Hard stages (the game picks the Normal or Hard stage file from
    // SaveManager+4036), so say so on Normal for every tier, Hard included: a bare "Hard Tier:
    // Hard" on a Normal stage read as if Hard were loaded.
    if (!in_game_hard) {
      ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.45f, 0.95f),
                         "Mode: Normal (pick Hard in Stage Select)");
    }
    const std::string qol = FormatQolSummary(eff);
    ImGui::TextDisabled("%s  |  F6", qol.c_str());
  }
  ImGui::End();
}

// ---- F6 Expansion Tab ----------------------------------------------------------

ModTierTab::ModTierTab(ToggleHud toggle_hud) : toggle_hud_(std::move(toggle_hud)) {}

void ModTierTab::Draw() {
  const bool hp_unlocked = IsHardPlusUnlocked();
  const bool leg_unlocked = IsLegendUnlocked();
  bool free_play = FreePlayUnlockAll();
  const auto host_override = HostOverrideSettings();
  const std::string host_name = HostOverrideHostName();
  const bool hosting = harmony::netplay::sessions::IsHosting();
  const bool is_guest = host_override.has_value();

  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
  ImGui::TextColored(ImVec4(0.95f, 0.82f, 0.40f, 1.0f),
                     "Castlevania HoD 4-Tier Expansion (v%s)", kCurrentModVersion);
  ImGui::TextDisabled(
      "Choose which difficulty tier loads for Hard Mode and tune Host QoL sliders. "
      "Normal Mode keeps vanilla enemy stats with boosted drops.");
  ImGui::PopTextWrapPos();
  ImGui::Spacing();

  // Live co-op sync banner (pinned above scroll area)
  if (is_guest) {
    ImGui::TextColored(ImVec4(0.45f, 0.90f, 1.0f, 1.0f),
                       "Co-op Synced to Host%s: %s",
                       host_name.empty() ? "" : (" (" + host_name + ")").c_str(),
                       TierTag(host_override->tier));
    const std::string qol = FormatQolSummary(*host_override);
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
    ImGui::TextColored(ImVec4(0.65f, 0.92f, 1.0f, 1.0f), "  Host Rules: %s", qol.c_str());
    ImGui::TextDisabled("  Guests inherit the host's tier & QoL settings until leaving the lobby.");
    ImGui::PopTextWrapPos();
    ImGui::Separator();
  } else if (hosting) {
    const ModSettings local = LocalSettings();
    const std::string qol = FormatQolSummary(local);
    ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.55f, 1.0f),
                       "Hosting Lobby - Broadcasting: %s", TierTag(local.tier));
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
    ImGui::TextColored(ImVec4(0.60f, 0.95f, 0.68f, 1.0f), "  Host Rules: %s", qol.c_str());
    ImGui::TextDisabled("  Friends automatically sync to your tier & sliders before each stage.");
    ImGui::PopTextWrapPos();
    ImGui::Separator();
  }

  // Responsive scroll container so Expansion adapts smoothly to resized / popped-out windows!
  const float footer_reserve = ImGui::GetFrameHeightWithSpacing() * 2.5f + 22.0f;
  const float max_panel_h = std::max(140.0f, ImGui::GetContentRegionAvail().y - footer_reserve);
  if (ImGui::BeginChild("##exp_host_sections", ImVec2(0.0f, max_panel_h), false)) {
    // ---- Section 0: Stage Control & Quick Farm (Solo & Co-op) ------------------
    harmony::stage_flow::DrawMenuSection();
    // ---- Stage results card & run log (local display, never host-locked) ----------
    harmony::run_stats::DrawMenuSection();

    if (is_guest) ImGui::BeginDisabled();

    // ---- Section 1: Difficulty Tier --------------------------------------------
    if (ImGui::CollapsingHeader("Difficulty Tier (Host)", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);
      int current = static_cast<int>(LocalTier());

      if (ImGui::RadioButton("Hard (Tier 1) - Vanilla Hard (stats and drops)", current == 0)) {
        SetSelectedTier(HardTier::kHard);
        harmony::notice::Post("Hard Tier set to: Hard (Tier 1)", 3.5);
      }

      const bool can_hp = hp_unlocked || free_play;
      if (!can_hp) ImGui::BeginDisabled();
      if (ImGui::RadioButton("Hard+ (Tier 2) - 2x HP, 1.5x ATK, 1.15x speed + boosted chests, +1 gear",
                             current == 1)) {
        SetSelectedTier(HardTier::kHardPlus);
        harmony::notice::Post("Hard Tier set to: Hard+ (Tier 2)", 3.5);
      }
      if (!can_hp) ImGui::EndDisabled();
      if (!hp_unlocked) {
        ImGui::TextColored(ImVec4(0.85f, 0.65f, 0.35f, 1.0f),
                           "  Unlock: Clear Chapter 6 (Dracula) on Hard%s",
                           free_play ? " [Bypassed via Free Play]" : "");
      } else {
        ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.50f, 1.0f),
                           "  Unlocked! (Hard+ Chapters Cleared: %d/11)", HardPlusClearedCount());
      }

      const bool can_leg = leg_unlocked || free_play;
      if (!can_leg) ImGui::BeginDisabled();
      if (ImGui::RadioButton("Legend (Tier 3) - 4x HP, 2.25x ATK, 1.3x speed + elites, +2 gear",
                             current == 2)) {
        SetSelectedTier(HardTier::kLegend);
        harmony::notice::Post("Hard Tier set to: LEGEND (Tier 3)", 3.5);
      }
      if (!can_leg) ImGui::EndDisabled();
      if (!leg_unlocked) {
        ImGui::TextColored(ImVec4(0.90f, 0.45f, 0.45f, 1.0f),
                           "  Unlock: Clear Chapter 6 or Chapter 11 on Hard+%s",
                           free_play ? " [Bypassed via Free Play]" : "");
      } else {
        ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.50f, 1.0f),
                           "  Unlocked! (Legend Chapters Cleared: %d/11)", LegendClearedCount());
      }
      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    ImGui::PushItemWidth(195.0f);

    // ---- Section 1b: Loot Randomizer (randomizer.cpp) ---------------------------
    harmony::rando::DrawMenuSection();

    // ---- Section 2: Progression & Economy --------------------------------------
    if (ImGui::CollapsingHeader("Progression & Economy (Host)", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);

      int xp_mult = MasteryExpMultiplier();
      if (ImGui::SliderInt("Skill / Spell Mastery XP", &xp_mult, 1, 10, "%dx")) {
        SetMasteryExpMultiplier(xp_mult);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Multiplies subweapon, hunter skill, and spell mastery XP.\n"
                          "Applies to Jonathan, Julius, Richter, Simon, Maria, Yoko, Shanoa & Fuma.\n"
                          "1x = Vanilla, 5x = Expansion default.");
      }

      int gold_mult = GoldMultiplier();
      if (ImGui::SliderInt("Gold Earned Multiplier", &gold_mult, 1, 10, "%dx")) {
        SetGoldMultiplier(gold_mult);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Multiplies in-stage coin, gold bag, and chest gold pickups.\n"
                          "Helps shop purchases & Miser Ring (10M cap, 20M for the +1) without altering shop prices.\n"
                          "1x = Vanilla, 2x = Expansion default.");
      }

      int bonus_lck = BonusLuck();
      if (ImGui::SliderInt("Bonus Luck (Drops & Crits)", &bonus_lck, 0, 50,
                           bonus_lck == 0 ? "Off (Vanilla)" : "+%d LCK")) {
        SetBonusLuck(bonus_lck);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Adds flat bonus Luck to ALL 11 characters.\n"
                          "Boosts chest drops, enemy item/soul drops, spell/glyph absorb, and crits.\n"
                          "0 = Vanilla default.");
      }

      int pity_mode = PityMode();
      if (ImGui::SliderInt("Rare Drop Pity Protection", &pity_mode, 0,
                           harmony::pity::kModeCount - 1, harmony::pity::ModeLabel(pity_mode))) {
        SetPityMode(pity_mode);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Long dry streaks on chests eventually pay out. Every chest roll that could have\n"
            "given a 5-star item (one you have fewer than 9 of) and didn't adds 1 to your\n"
            "streak; only a 5-star item resets it. Past half the cap, a dry roll can turn into\n"
            "one of that chest's own 5-star items, with the chest's own odds between them and\n"
            "items you don't own yet first. At the cap it always does.\n"
            "Chests that can't give your character a 5-star item don't count: nearly all of\n"
            "Normal, and on Hard usually everything but the boss chest.\n"
            "  Off (Vanilla): chests roll exactly as the base game.\n"
            "  Gentle [Default]: from 25 dry rolls, guaranteed by 50.\n"
            "  Strong: from 12 dry rolls, guaranteed by 25.\n"
            "Each player keeps their own streak per character. Host-synced.");
      }
      {
        const int cap = harmony::pity::CurrentCap();
        if (cap > 0) {
          ImGui::TextDisabled("Your dry streak (this character): %d / %d",
                              harmony::pity::CurrentDryStreak(), cap);
        } else {
          ImGui::TextDisabled("Your dry streak (this character): %d (pity off)",
                              harmony::pity::CurrentDryStreak());
        }
      }

      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    // ---- Section 3: Spell, Glyph & Soul Farming --------------------------------
    if (ImGui::CollapsingHeader("Spell, Glyph & Soul Farming (Host)",
                                ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);

      bool cha_guaranteed = CharlotteAbsorbGuaranteed();
      int cha_mult = CharlotteAbsorbMultiplier();
      if (cha_guaranteed) ImGui::BeginDisabled();
      if (ImGui::SliderInt("Charlotte Absorb Chance", &cha_mult, 1, 10, "%dx")) {
        SetCharlotteAbsorbMultiplier(cha_mult);
      }
      if (cha_guaranteed) ImGui::EndDisabled();
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Multiplies Charlotte's Seal (RB) spell absorption chance.\n"
                          "1x = Vanilla, 5x = Default (matches Shanoa's native glyph absorb rate).");
      }
      ImGui::SameLine();
      if (ImGui::Checkbox("100%##cha100", &cha_guaranteed)) {
        SetCharlotteAbsorbGuaranteed(cha_guaranteed);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Guaranteed 100%% spell absorption on every absorbable projectile.");
      }

      int cha_copies = CharlotteAbsorbCopies();
      if (ImGui::SliderInt("Charlotte Copies / Absorb", &cha_copies, 1, 9, "+%d")) {
        SetCharlotteAbsorbCopies(cha_copies);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Number of spell copies Charlotte gains per successful Seal absorb.\n"
                          "+1 = Default (still maxes safely at 9/9 per spell).");
      }

      bool sha_guaranteed = ShanoaAbsorbGuaranteed();
      int sha_mult = ShanoaAbsorbMultiplier();
      if (sha_guaranteed) ImGui::BeginDisabled();
      if (ImGui::SliderInt("Shanoa Glyph Absorb", &sha_mult, 1, 5, "%dx")) {
        SetShanoaAbsorbMultiplier(sha_mult);
      }
      if (sha_guaranteed) ImGui::EndDisabled();
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Multiplies Shanoa's enemy glyph absorption rate on top of vanilla.\n"
                          "1x = Vanilla, 2x = Default.");
      }
      ImGui::SameLine();
      if (ImGui::Checkbox("100%##sha100", &sha_guaranteed)) {
        SetShanoaAbsorbGuaranteed(sha_guaranteed);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Guaranteed 100%% glyph absorption whenever absorbing an enemy glyph.");
      }

      int soma_bonus = SomaSoulBonus();
      if (ImGui::SliderInt("Soma Mob Soul Boost", &soma_bonus, 0, 3,
                           soma_bonus == 0 ? "Off (vanilla rates)" : "+%d Soul Eater")) {
        SetSomaSoulBonus(soma_bonus);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Adds virtual Soul Eater Ring stacks when Soma kills enemies.\n"
                          "Stacks with real Soul Eater Rings (+1). Mob soul rates are vanilla;\n"
                          "Hard+ adds +1 and Legend +2 stacks on their own.\n"
                          "0 = Default (vanilla rates).");
      }

      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    // ---- Section 4: Combat & Mobility QoL --------------------------------------
    if (ImGui::CollapsingHeader("Combat & Mobility QoL (Host)", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);

      int party_scaling = PartyBossScaling();
      if (ImGui::SliderInt("Party-Size Boss HP", &party_scaling, 0, harmony::party_scale::kModeCount - 1,
                           harmony::party_scale::ModeLabel(party_scaling))) {
        SetPartyBossScaling(party_scaling);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Gives bosses a little more HP per extra player in the stage, on top of the game's own\n"
            "co-op boost (+40%% per extra player), so a full party doesn't melt them. Bosses only (every form); regular\n"
            "enemies and boss damage stay as they are. Solo is never affected.\n"
            "  Off (Vanilla) [Default]\n"
            "  Light: +5%% per extra player (2p x1.05, 4p x1.15, 6p x1.25)\n"
            "  Standard: +10%% per extra player (2p x1.10, 4p x1.30, 6p x1.50)\n"
            "Even on Standard every extra player still makes the fight shorter. Host-synced.");
      }
      {
        const int players = harmony::party_scale::PlayersInStage();
        if (players > 0) {
          ImGui::TextDisabled("This stage: %d player(s) -> boss HP x%.2f", players,
                              harmony::party_scale::BossMult());
        }
      }

      int mp_regen = BonusMpRegen();
      if (ImGui::SliderInt("Bonus MP Recovery", &mp_regen, 0, 5,
                           mp_regen == 0 ? "Off (Vanilla)" : "+%d tier(s)")) {
        SetBonusMpRegen(mp_regen);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Adds built-in MP recovery tiers to ALL 11 characters.\n"
                          "+1 = Sage Ring, +2 = Chaos Ring, +3 = Bishamon Raiment.\n"
                          "Default = Off (vanilla). Applies when entering a stage or changing gear (Grimoire).");
      }

      bool inf_mp = InfiniteMana();
      if (ImGui::Checkbox("Infinite Mana (All Characters)", &inf_mp)) {
        SetInfiniteMana(inf_mp);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Keeps MP topped off at 100%% Max MP for all 11 characters (including continuous\n"
            "skills like Mist, Bat, Final Guard, Heal, and Dual Crushes). Host-synced; live!");
      }
      ImGui::SameLine();
      bool god = GodMode();
      if (ImGui::Checkbox("God Mode (Invincible)", &god)) {
        SetGodMode(god);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Blocks all incoming HP damage, knockback, status ailments (Poison/Curse/Stone),\n"
            "HP drains, and instant-death crushers while still letting Charlotte absorb spells\n"
            "and Shanoa absorb glyphs! Host-synced; toggles live mid-stage!");
      }

      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    // ---- Section 4b: Skeleton Self-Revive / Death Rework (Host) ----------------
    if (ImGui::CollapsingHeader("Skeleton Self-Revive / Death Rework (Host)",
                                ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);

      int skl_mode = SkeletonReviveMode();
      if (ImGui::SliderInt("Self-Revive Mode", &skl_mode, 0, 3, SkeletonReviveLabel(skl_mode))) {
        SetSkeletonReviveMode(skl_mode);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Escape skeleton purgatory without waiting 15 minutes for a teammate!\n"
            "  Off (Vanilla): standard Water of Life revive only.\n"
            "  Kill X Enemies: kill enemies as a Skeleton to break the curse and self-revive.\n"
            "  Auto-Revive Timer: automatically revive after surviving N seconds as a Skeleton.\n"
            "  Kill X or Timer: whichever finishes first revives you! Host-synced.");
      }

      if (skl_mode == 1 || skl_mode == 3) {
        int kills = SkeletonReviveKills();
        if (ImGui::SliderInt("Kills to Self-Revive", &kills, 1, 20, "%d kills")) {
          SetSkeletonReviveKills(kills);
        }
      }
      if (skl_mode == 2 || skl_mode == 3) {
        int secs = SkeletonReviveSeconds();
        if (ImGui::SliderInt("Auto-Revive Timer", &secs, 10, 180, "%d sec")) {
          SetSkeletonReviveSeconds(secs);
        }
      }

      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    // ---- Section 5: Tech & Glitch Consistency ----------------------------------
    if (ImGui::CollapsingHeader("Tech & Glitch Consistency (Host)",
                                ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Indent(6.0f);

      int dupe_pos = NormalizeChestDupeMode(ChestDupeMode());  // 0 Off, 1 Dupe
      if (ImGui::SliderInt("Co-op Chest Dupe", &dupe_pos, 0, 1, ChestDupeLabel(dupe_pos))) {
        SetChestDupeMode(dupe_pos);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Every chest colour except the boss chest (brown, green, red, blue, purple).\n"
            "Dupe: when several players press open (RT / R2) within the window, everyone gets\n"
            "one drop per player who pressed in time (2 in time = 2 drops each, 3 = 3 each...).\n"
            "Ping is allowed for on top of the window.\n"
            "Blue chests are not duped: each player who pressed open in time gets one drop,\n"
            "anyone who missed the window gets none.\n"
            "Online every blue chest gives Water of Life (base game rule, every difficulty).\n"
            "  Off (Vanilla Ping): raw network race (<1 frame on low-ping P2P).\n"
            "  Dupe [Default]: open within the window set below (100 to 500 ms).");
      }
      if (dupe_pos == 1) {
        int window_ms = ChestDupeWindowMs();
        if (ImGui::SliderInt("Chest Dupe Window", &window_ms, kDupeWindowMinMs, kDupeWindowMaxMs,
                             "%d ms")) {
          SetChestDupeWindowMs(window_ms);
        }
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(
              "How close together players must press open for a chest to dupe.\n"
              "100 ms (strict) to 500 ms [Default]. Ping is allowed for on top.\n"
              "Host-synced: the host's window applies to the whole party.");
        }
      }

      int boss_sync = BossChestSyncMode();
      if (ImGui::SliderInt("Co-op Boss Chest Sync Bonus", &boss_sync, 0, 2,
                           BossChestSyncLabel(boss_sync))) {
        SetBossChestSyncMode(boss_sync);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Boss Chest (Gold Chest) dupe: when several players open it (RT / R2) within the\n"
            "window, the whole party gets one drop per player who pressed in time,\n"
            "wherever they are on the map. Ping is allowed for on top.\n"
            "  Off (Vanilla): standard 1 Boss Chest drop for whoever opens it.\n"
            "  Classic (500ms Sync) [Default]: open it within half a second of each other.\n"
            "  Generous (1000ms Sync): open it within a second of each other.\n"
            "(2 in time = 2 drops each, 3 = 3 each, up to 6. Solo = normal 1 drop.)");
      }

      int tech_mode = TechFpsMode();
      if (ImGui::SliderInt("High-FPS Tech Consistency", &tech_mode, 0, 2,
                           TechFpsLabel(tech_mode))) {
        SetTechFpsMode(tech_mode);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Keeps Dive Kick Ledge Boosts, Acceleration Glitch, HardLand / Backdash / Slide\n"
            "distances, and Jump Apex height consistent at 90/120/144/240+ FPS:\n"
            "  Off (Vanilla): raw high-FPS physics (narrower ledge-boost windows above 60 FPS).\n"
            "  Classic 60 FPS Feel [Default]: restores exact 60 FPS landing-frame ledge slide,\n"
            "    HardLand/Backdash/Slide Euler distance, and Jump Apex without touching inputs.\n"
            "  30 FPS Glitch Feel: gives full 30-FPS Dive Kick Ledge Boost slide-off windows\n"
            "    while keeping smooth 60-240+ FPS visuals!");
      }

      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
      ImGui::TextDisabled(
          "Tip: Press F7 anytime for console 30 FPS skips (restores your normal FPS on press).");
      ImGui::PopTextWrapPos();

      ImGui::Unindent(6.0f);
      ImGui::Spacing();
    }

    ImGui::PopItemWidth();

    ImGui::Spacing();
    if (ImGui::SmallButton("Reset All QoL Sliders to Expansion Defaults")) {
      ResetQolDefaults();
      harmony::notice::Post("QoL sliders reset to Expansion defaults!", 3.5);
    }

    if (is_guest) ImGui::EndDisabled();
  }
  ImGui::EndChild();

  ImGui::Separator();

  // Local options (always interactive even for Guests)
  if (ImGui::Checkbox("Free Play (Unlock Hard Mode, All Chapters & All Tiers)", &free_play)) {
    SetFreePlayUnlockAll(free_play);
    if (free_play) {
      harmony::notice::Post(
          "Free Play ON: Hard Mode & all chapters unlocked in Stage Select!", 5.0);
    }
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Unlocks Hard Mode + all installed Chapters (1-11) in Stage Select and\n"
                      "lets you pick Hard+ or Legend immediately without modifying your save.\n"
                      "If already on Stage Select, back out and re-enter to switch to Hard.");
  }
  if (free_play) {
    ImGui::TextColored(ImVec4(0.55f, 0.92f, 0.65f, 1.0f),
                       "  In Stage Select, toggle Difficulty from Normal -> Hard to play %s!",
                       TierName(LocalTier()));
  }

  bool show_hud = ShowTierHud();
  if (ImGui::Checkbox("Show HUD Tier Badge (F8)", &show_hud)) {
    SetShowTierHud(show_hud);
    if (toggle_hud_) toggle_hud_(show_hud);
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Patch Notes (F9)")) {
    TogglePatchNotes();
  }

  ImGui::TextDisabled("Build tag: 2.04-ExMod%s (isolated from public vanilla lobbies)",
                      kCurrentModVersion);
}

}  // namespace harmony::mod_tiers

// ---- Guest PPC Function Hooks (TU2 2.04) ---------------------------------------
// ReXGlue emits every guest function with weak symbol `sub_XXXXXXXX` aliasing
// strong `__imp__sub_XXXXXXXX`, allowing clean runtime overrides with fallback.
extern "C" REX_FUNC(__imp__sub_822251E0);
extern "C" REX_FUNC(__imp__sub_82225238);
extern "C" REX_FUNC(__imp__sub_822252D0);
extern "C" REX_FUNC(__imp__sub_822300F0);
extern "C" REX_FUNC(__imp__sub_8225B9F0);
extern "C" REX_FUNC(__imp__sub_823A8F78);
extern "C" REX_FUNC(__imp__sub_823A9A50);
extern "C" REX_FUNC(__imp__sub_823A9B20);
extern "C" REX_FUNC(__imp__sub_823A9C20);
extern "C" REX_FUNC(__imp__sub_823AA6D8);
extern "C" REX_FUNC(__imp__sub_823C9C98);
extern "C" REX_FUNC(__imp__sub_823C9ED8);
extern "C" REX_FUNC(__imp__sub_823CA1E8);
extern "C" REX_FUNC(__imp__sub_823D34E0);
extern "C" REX_FUNC(__imp__sub_82446AD8);
extern "C" REX_FUNC(__imp__sub_8244A250);
extern "C" REX_FUNC(__imp__sub_8244A450);
extern "C" REX_FUNC(__imp__sub_8244BF10);
extern "C" REX_FUNC(__imp__sub_8244DCA0);
extern "C" REX_FUNC(__imp__sub_8244E268);
extern "C" REX_FUNC(__imp__sub_8244E3C8);
extern "C" REX_FUNC(__imp__sub_82451DF8);
extern "C" REX_FUNC(__imp__sub_82452ED0);
extern "C" REX_FUNC(__imp__sub_82459050);
extern "C" REX_FUNC(__imp__sub_8245B008);
extern "C" REX_FUNC(__imp__sub_8245CCE8);
extern "C" REX_FUNC(__imp__sub_8245D008);

// sub_822251E0(savedata, chapter, is_hard, cache) -> IsChapterCleared
// Every external caller queries (ch=6, is_hard=0) to gate Hard Mode selection & launch.
REX_HOOK_RAW(sub_822251E0) {
  if (harmony::mod_tiers::FreePlayUnlockAll() && ctx.r4.u32 >= 1 && ctx.r4.u32 <= 11) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_822251E0(ctx, base);
}

// sub_82225238(savedata, chapter, is_hard, cache) -> IsStagePlayable
// Gates which chapters (1..11) can be picked on Normal and Hard in Stage Select & Co-op.
REX_HOOK_RAW(sub_82225238) {
  if (harmony::mod_tiers::FreePlayUnlockAll() && ctx.r4.u32 >= 1 && ctx.r4.u32 <= 11) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_82225238(ctx, base);
}

// sub_822252D0(savedata) -> (hard_mask << 32) | normal_mask for co-op lobby metadata.
REX_HOOK_RAW(sub_822252D0) {
  __imp__sub_822252D0(ctx, base);
  if (harmony::mod_tiers::FreePlayUnlockAll()) {
    // Low 32 bits already have every installed DLC chapter (Ch7-11) set via sub_825926B0;
    // OR in base chapters 1-6 (0x3F) and mirror to Hard mask (high 32 bits).
    const uint32_t installed = static_cast<uint32_t>(ctx.r3.u64 & 0xFFFFFFFFu) | 0x3Fu;
    ctx.r3.u64 = (static_cast<uint64_t>(installed) << 32) | static_cast<uint64_t>(installed);
  }
}

// sub_8245D008(attacker, skill_type, skill_sub_id) -> AddSubweaponOrSpellMasteryExp
// Central hit-based mastery XP function for Jonathan, Julius, Richter, Simon, Maria,
// Yoko, Shanoa, and Getsu Fuma. Scales XP by EffectiveMasteryExpMultiplier() (5x default).
namespace {

// Use-based mastery level (sub_823CA6D8 for categories 5/9/10/11): 0 when the item is not owned,
// else 1 + the number of the 8 shared XP thresholds (guest table 0x821D4878 +72) reached, max 9.
// XP is a u32 per (character, slot) at SaveManager + 4120 + (2446 + (char-1)*50 + slot)*4.
// -1 when something can't be read.
int ReadUseMasteryLevel(uint32_t category, uint32_t sub_id, int char_id) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem || char_id < 1 || char_id > 16 || sub_id >= 50u || category > 15u) return -1;
  const auto* bp = mem->TranslateVirtual<const uint8_t*>(0x821D4878u + category * 4u);
  if (!bp) return -1;
  const uint32_t gid = rex::memory::load_and_swap<uint32_t>(bp) + sub_id;
  if (gid >= 8331u) return -1;
  const auto* cnt = mem->TranslateVirtual<const uint8_t*>(0x82933588u + 4120u + 1000u + gid);
  if (!cnt) return -1;
  const bool sorins = static_cast<uint32_t>(char_id) == harmony::sorin_skills::kSorin &&
                      harmony::sorin_skills::SkillOfId(category, sub_id) != harmony::sorin_skills::kNone;
  if ((*cnt >> 4) == 0u && !sorins) return 0;  // Sorin's skills are his own, no item he has to find
  const uint32_t idx = 2446u + static_cast<uint32_t>(char_id - 1) * 50u + sub_id;
  const auto* xp_p = mem->TranslateVirtual<const uint8_t*>(0x82933588u + 4120u + idx * 4u);
  if (!xp_p) return -1;
  const uint32_t xp = rex::memory::load_and_swap<uint32_t>(xp_p);
  int level = 1;
  for (uint32_t i = 0; i < 8u; ++i) {
    const auto* tp = mem->TranslateVirtual<const uint8_t*>(0x821D4878u + 72u + i * 4u);
    if (!tp || xp < rex::memory::load_and_swap<uint32_t>(tp)) break;
    ++level;
  }
  if (level >= 9 && harmony::skill_levels::Covers(static_cast<uint32_t>(char_id), category, sub_id)) {
    return harmony::skill_levels::Level(static_cast<uint32_t>(char_id), sub_id);
  }
  return std::min(level, 9);
}

void AddMasteryExpTimes(PPCContext& ctx, uint8_t* base, int times);

}  // namespace

// Level-up popup (level_up.h): compare the level before and after the game adds the XP, so only
// use-based level ups show (duplicates raise levels elsewhere).
REX_HOOK_RAW(sub_8245D008) {
  const int char_id = harmony::extras::ActiveCharId();
  const uint32_t category = harmony::skill_levels::CategoryOfHit(static_cast<uint32_t>(char_id), ctx.r4.u32, ctx.r5.u32);
  const uint32_t sub_id = ctx.r5.u32;
  harmony::achievements::OnSkillHit(ctx.r3.u32, ctx.r4.u32, sub_id);
  const int before = category != 0u ? ReadUseMasteryLevel(category, sub_id, char_id) : -1;
  int mult = harmony::mod_tiers::EffectiveMasteryExpMultiplier();
  const int32_t skill_type = ctx.r4.s32;
  if (skill_type != 1 && skill_type != 3 && skill_type != 6 && skill_type != 7) mult = 1;
  struct Hit {
    PPCContext& ctx;
    uint8_t* base;
    int times;
  } hit{ctx, base, std::max(1, mult)};
  hit.times += harmony::card_rewards::ExtraXp(ctx, base, ctx.r3.u32, ctx.r4.u32, sub_id, hit.times);
  const bool added = category != 0u && harmony::skill_levels::Covers(static_cast<uint32_t>(char_id), category, sub_id) &&
                     harmony::skill_levels::AddXp(static_cast<uint32_t>(char_id), category, sub_id, [](void* arg, uint32_t id) {
                       auto& h = *static_cast<Hit*>(arg);
                       const PPCContext saved = h.ctx;
                       h.ctx.r5.u64 = id;
                       AddMasteryExpTimes(h.ctx, h.base, h.times);
                       h.ctx = saved;
                     }, &hit);
  if (!added) AddMasteryExpTimes(ctx, base, hit.times);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] mastery xp char={} category={} sub={} level={}", char_id, category, sub_id, before);
  }
  if (before >= 1) {
    const int after = ReadUseMasteryLevel(category, sub_id, char_id);
    if (after > before) {
      const auto* bp = REX_KERNEL_MEMORY()->TranslateVirtual<const uint8_t*>(0x821D4878u + category * 4u);
      harmony::level_up::OnMasteryLevelUp(rex::memory::load_and_swap<uint32_t>(bp) + sub_id, after);
    }
  }
}

namespace {
// Runs the original XP add `times` times with the same arguments.
void AddMasteryExpTimes(PPCContext& ctx, uint8_t* base, int times) {
  if (times <= 1) {
    __imp__sub_8245D008(ctx, base);
    return;
  }
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  const uint64_t saved_lr = ctx.lr;
  for (int i = 0; i < times; ++i) {
    ctx.r3.u64 = saved_r3;
    ctx.r4.u64 = saved_r4;
    ctx.r5.u64 = saved_r5;
    ctx.lr = saved_lr;
    __imp__sub_8245D008(ctx, base);
  }
}
}  // namespace

// sub_823CA1E8(global_item_id, rng_val, player_lck) -> RollSpellOrGlyphAbsorb
// Category 8 (1861..2060) is Charlotte's LERN spells (vanilla 1x base rate).
// Category 9 (2061..2160) is Shanoa's GLYP glyphs (vanilla 5x base rate).
// Resolves category directly from the live guest table at 0x821D4878 so bounds
// always match TU2 2.04 exactly, preserving LCK bonus & zero-rate guards.
REX_HOOK_RAW(sub_823CA1E8) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) {
    __imp__sub_823CA1E8(ctx, base);
    return;
  }
  const uint32_t item_id = ctx.r3.u32;
  uint32_t cat = 0u;
  for (uint32_t i = 0u; i < 16u; ++i) {
    const auto* bp = mem->TranslateVirtual<const uint8_t*>(0x821D487Cu + i * 4u);
    if (!bp) {
      __imp__sub_823CA1E8(ctx, base);
      return;
    }
    const uint32_t bound = rex::memory::load_and_swap<uint32_t>(bp);
    if (item_id < bound) {
      cat = i;
      break;
    }
  }

  // Blue card rewards. The caller of a spell's roll (sub_8244B838) keeps the absorbed shot in r27.
  int bonus = 0;
  if (cat == 9u) bonus = harmony::card_rewards::AbsorbPercent(base, 0u);
  else if (cat == 8u && ctx.lr == 0x8244BA3Cu) bonus = harmony::card_rewards::AbsorbPercent(base, ctx.r27.u32);

  bool guaranteed = false;
  uint64_t effective_mult = 1ull;
  if (cat == 8u) {
    guaranteed = harmony::mod_tiers::EffectiveCharlotteAbsorbGuaranteed();
    const int mult = harmony::mod_tiers::EffectiveCharlotteAbsorbMultiplier();
    if (!guaranteed && mult <= 1 && bonus == 0) {
      __imp__sub_823CA1E8(ctx, base);
      return;
    }
    effective_mult = static_cast<uint64_t>(mult);
  } else if (cat == 9u) {
    guaranteed = harmony::mod_tiers::EffectiveShanoaAbsorbGuaranteed();
    const int mult = harmony::mod_tiers::EffectiveShanoaAbsorbMultiplier();
    if (!guaranteed && mult <= 1 && bonus == 0) {
      __imp__sub_823CA1E8(ctx, base);
      return;
    }
    // Vanilla multiplies Shanoa's base rate by 5x; scale cleanly on top of vanilla.
    effective_mult = 5ull * static_cast<uint64_t>(mult);
  } else {
    __imp__sub_823CA1E8(ctx, base);
    return;
  }

  const uint32_t rng_val = ctx.r4.u32;
  const int32_t player_lck = ctx.r5.s32;
  const uint64_t saved_lr = ctx.lr;

  ctx.r3.u64 = item_id;
  __imp__sub_823C9ED8(ctx, base);
  uint32_t rarity = ctx.r3.u32 & 0xFFFFu;
  if (rarity > 5u) rarity = 5u;
  ctx.lr = saved_lr;

  const auto* rate_ptr = mem->TranslateVirtual<const uint8_t*>(0x821D4924u + rarity * 4u);
  if (!rate_ptr) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t base_rate = rex::memory::load_and_swap<uint32_t>(rate_ptr);
  if (base_rate == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  if (guaranteed) {
    ctx.r3.u64 = 1;
    return;
  }
  const uint64_t lck_bonus = static_cast<uint64_t>(std::max<int32_t>(0, player_lck)) * 10ull;
  const uint64_t threshold =
      harmony::card_rewards::AbsorbThreshold(static_cast<uint64_t>(base_rate) * effective_mult + lck_bonus, bonus);
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] reward absorb cat={} percent={} chance={} -> {}", cat, bonus,
                static_cast<uint64_t>(base_rate) * effective_mult + lck_bonus, threshold);
  }
  const uint32_t roll = rng_val % 10000u;
  ctx.r3.u64 = (roll < threshold) ? 1u : 0u;
}

// sub_82459050(inventory, global_item_id, count) -> GrantInventoryItem
// 1. When called directly from Charlotte's spell absorption (sub_8244B838, lr == 0x8244BA5C)
//    for a LERN spell (1861..2060) with count == 1, grants EffectiveCharlotteAbsorbCopies()
//    copies by repeating +1 grants so both runtime inventory and savedata clamp at the most the game holds (sub_823C9800).
// 2. Forwards in-stage item drops (lr == 0x8246112C from sub_82460F40) and spell/glyph absorbs
//    (lr == 0x8244BA5C) to harmony::extras::OnLocalItemObtained for the Live Co-op Loot Feed!
REX_HOOK_RAW(sub_82459050) {
  const uint64_t saved_lr = ctx.lr;
  const uint32_t gid = ctx.r4.u32;
  const uint32_t raw_cnt = ctx.r5.u32;
  const bool is_stage_drop = (saved_lr == 0x8246112Cu);
  const bool is_absorb = (saved_lr == 0x8244BA5Cu);

  const int copies = harmony::mod_tiers::EffectiveCharlotteAbsorbCopies();
  uint32_t granted_count = raw_cnt;
  if (copies > 1 && is_absorb && gid >= 1861u && gid < 2061u && raw_cnt == 1u) {
    const uint64_t saved_r3 = ctx.r3.u64;
    const uint64_t saved_r4 = ctx.r4.u64;
    const uint64_t saved_r5 = ctx.r5.u64;
    for (int i = 0; i < copies; ++i) {
      ctx.r3.u64 = saved_r3;
      ctx.r4.u64 = saved_r4;
      ctx.r5.u64 = saved_r5;
      ctx.lr = saved_lr;
      __imp__sub_82459050(ctx, base);
    }
    granted_count = static_cast<uint32_t>(copies);
  } else {
    __imp__sub_82459050(ctx, base);
  }

  if ((is_stage_drop || is_absorb) && gid > 0u) {
    harmony::extras::OnLocalItemObtained(gid, granted_count, is_absorb);
  }
}

// sub_82452ED0(player, effect_id) -> GetEquipEffectValue (float f1)
// At lr == 0x82243320 (sub_82243248, Soma mob soul drop roll) with effect_id == 10
// (Soul Eater Ring), adds EffectiveSomaSoulBonus() virtual Soul Eater stacks.
REX_HOOK_RAW(sub_82452ED0) {
  const uint32_t effect_id = ctx.r4.u32;
  const uint64_t saved_lr = ctx.lr;
  __imp__sub_82452ED0(ctx, base);
  if (saved_lr == 0x82243320u && effect_id == 10u) {
    const int bonus =
        harmony::mod_tiers::EffectiveSomaSoulBonus() + harmony::mod_tiers::TierSoulBonus();
    if (bonus > 0) {
      ctx.f1.f64 = static_cast<double>(
          static_cast<float>(ctx.f1.f64 + static_cast<double>(bonus)));
    }
    // Blue card rewards: the caller keeps the enemy in r30 and the luck it adds to the soul's rate in f31.
    ctx.f31.f64 += harmony::card_rewards::SoulLuck(base, ctx.r30.u32, static_cast<float>(ctx.f31.f64), static_cast<float>(ctx.f1.f64));
  }
}

// sub_822300F0(player) -> GetPlayerLuck (float f1)
// Adds Host-synced EffectiveBonusLuck() (+0..+50) for ALL 11 characters, smoothly
// boosting chest drops, mob item/soul drops, spell/glyph absorb, and critical rate.
// Gold enemy cards add theirs for the local player's own character only (player +2352 == 1).
REX_HOOK_RAW(sub_822300F0) {
  auto* mem = REX_KERNEL_MEMORY();
  const auto* local_p = mem && ctx.r3.u32 ? mem->TranslateVirtual<const uint8_t*>(ctx.r3.u32 + 2352u) : nullptr;
  const bool own = local_p && rex::memory::load_and_swap<uint32_t>(local_p) == 1u;
  __imp__sub_822300F0(ctx, base);
  const int bonus = harmony::mod_tiers::EffectiveBonusLuck() + harmony::mod_tiers::TierLuckBonus() +
                    (own ? harmony::cards::LuckBonusNow() : 0) +
                    harmony::curses::LuckBonus(harmony::curses::Active(base), harmony::mod_tiers::EffectiveGodMode());
  if (bonus > 0) {
    ctx.f1.f64 = static_cast<double>(
        static_cast<float>(ctx.f1.f64 + static_cast<double>(bonus)));
  }
}

// sub_823C9C98(global_item_id) -> GetItemGoldValue
// At lr == 0x82461020 (pickup HUD popup) and lr == 0x82461140 (in-stage coin/chest
// gold grant) inside sub_82460F40, multiplies positive gold values by EffectiveGoldMultiplier().
// Shop buy/sell prices use different call sites and remain 100% untouched.
REX_HOOK_RAW(sub_823C9C98) {
  const uint64_t saved_lr = ctx.lr;
  __imp__sub_823C9C98(ctx, base);
  if (saved_lr == 0x82461020u || saved_lr == 0x82461140u) {
    const int mult = harmony::mod_tiers::EffectiveGoldMultiplier();
    if (mult > 1 && ctx.r3.s32 > 0) {
      const int64_t scaled =
          std::min<int64_t>(99999999ll, static_cast<int64_t>(ctx.r3.s32) * mult);
      ctx.r3.s64 = scaled;
    }
  }
}

// sub_8245B008(player, effect_array) -> ApplyEquipmentSpecialEffects
// Freshly computed effect_array (stats + 96) from sub_8245AD10 / sub_8245F690:
//   +4  (float): MP Recovery tier sum (Sage Ring = +1, Chaos Ring = +2, Bishamon = +3)
//   +28 (float): Move Speed bonus % (Mercury = 20, Winged = 50, Sonic = 60, Sonic+1 = 68)
// Adds Host-synced Bonus MP Recovery cleanly for ALL 11 characters.
REX_HOOK_RAW(sub_8245B008) {
  const uint32_t eff_ptr = ctx.r4.u32;
  const int bonus_mp = harmony::mod_tiers::EffectiveBonusMpRegen();
  if (eff_ptr != 0u && bonus_mp > 0) {
    if (auto* mem = REX_KERNEL_MEMORY()) {
      if (auto* p = mem->TranslateVirtual<uint8_t*>(eff_ptr + 4u)) {
        uint32_t bits = rex::memory::load_and_swap<uint32_t>(p);
        float cur = 0.0f;
        std::memcpy(&cur, &bits, sizeof(float));
        cur += static_cast<float>(bonus_mp);
        std::memcpy(&bits, &cur, sizeof(float));
        rex::memory::store_and_swap<uint32_t>(p, bits);
      }
    }
  }
  __imp__sub_8245B008(ctx, base);
}

namespace {

using SteadyClock = std::chrono::steady_clock;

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

bool PatchGuestU32(uint8_t* ptr, uint32_t val) {
  if (!ptr) return false;
#if defined(_WIN32)
  DWORD old_prot = 0;
  if (VirtualProtect(ptr, sizeof(uint32_t), PAGE_READWRITE, &old_prot)) {
    rex::memory::store_and_swap<uint32_t>(ptr, val);
    DWORD dummy = 0;
    VirtualProtect(ptr, sizeof(uint32_t), old_prot, &dummy);
    return true;
  }
#endif
  rex::memory::store_and_swap<uint32_t>(ptr, val);
  return true;
}

// ---- Chest sync (uniHoD-style dupe) -------------------------------------------------
// Every chest colour (brown 0/6, green 1, red 2, blue 3, purple 5) and the boss chest (4).
// Vanilla gives every player the roll of every chest except blue (opener only). Dupe rule:
// everyone who presses open within the window adds one drop, and every player gets that many
// drops of the chest. A blue chest is never handed to the whole party and is not multiplied:
// in co-op every blue chest gives Water of Life, so each player who pressed open in time gets
// exactly one (their own open) and a player who missed the window gets none.
//
// A teammate's open message is held back (at most the window) so this player can still press
// the chest themselves; it is always let through at the deadline, and at once when the stage
// is no longer in gameplay, so the vanilla roll is never lost. The host holds a boss clear
// (ShouldHoldBossClear) until the boss chest's window and dupe rolls are done.
// Extra time after the sync window for a teammate's open message to arrive over the network.
constexpr int kChestSyncLatencyMs = 400;
// How long the host keeps the stage going after the boss chest opened, beyond the window plus
// latency, so teammates (whose window starts a ping later) also finish their dupe rolls.
constexpr int kBossClearGuestMarginMs = 900;
constexpr int kBossClearHoldCapMs = 4500;
constexpr int kBonusRollGapMs = 60;

struct BossChestSyncEntry {
  SteadyClock::time_point first_event{};
  SteadyClock::time_point defer_deadline{};
  int window_ms = 500;
  uint32_t chest_type = 0;
  bool has_pending_remote_open = false;
  bool local_opened = false;
  int remote_open_count = 0;
  bool reached_open = false;   // chest finished its own roll (state 6 -> 7)
  bool committed_bonus = false;
  int bonus_rolls_remaining = 0;
  SteadyClock::time_point next_bonus_time{};
  bool weights_snapshotted = false;
  std::vector<std::pair<uint32_t, uint32_t>> saved_orig_weights;  // (entry_guest_ptr, orig_weight)
};

struct BlueDupeRuntime {
  std::mutex mutex;
  std::unordered_map<uint32_t, BossChestSyncEntry> boss_sync;
  // Boss chest state trace (one line per change) and boss-down detection.
  std::unordered_map<uint32_t, uint32_t> boss_chest_state;
  bool boss_down_signalled = false;
  bool test_force_boss_down = false;  // test bed only
};

BlueDupeRuntime& BlueDupe() {
  static BlueDupeRuntime rt;
  return rt;
}

bool IsFieldChestType(uint32_t t) { return t <= 6u && t != 4u; }

const char* ChestColourName(uint32_t t) {
  switch (t) {
    case 0u: case 6u: return "brown chest";
    case 1u: return "green chest";
    case 2u: return "red chest";
    case 3u: return "blue chest";
    case 4u: return "boss chest";
    case 5u: return "purple chest";
    default: return "chest";
  }
}

// Sync window for this chest type under the current host settings, 0 = no dupe sync.
int ChestSyncWindowMs(uint32_t chest_type) {
  if (chest_type == 4u) {
    const int boss_mode = harmony::mod_tiers::EffectiveBossChestSyncMode();
    return boss_mode == 2 ? 1000 : (boss_mode == 1 ? 500 : 0);
  }
  if (IsFieldChestType(chest_type)) {
    const int mode = harmony::mod_tiers::EffectiveChestDupeMode();
    return (mode == 1 || mode == 2) ? harmony::mod_tiers::EffectiveChestDupeWindowMs() : 0;
  }
  return 0;
}

}  // namespace

namespace harmony::mod_tiers {

std::atomic<int> g_test_boss_chest_x{0}, g_test_boss_chest_y{0}, g_test_boss_chest_state{-1};

void ClearTransientChestState() {
  g_test_boss_chest_state.store(-1, std::memory_order_relaxed);
  std::lock_guard lock(BlueDupe().mutex);
  BlueDupe().boss_sync.clear();
  BlueDupe().boss_chest_state.clear();
  BlueDupe().boss_down_signalled = false;
}

bool TestBossChest(int* x, int* y, int* state) {
  const int st = g_test_boss_chest_state.load(std::memory_order_relaxed);
  if (st < 0) return false;
  if (x) *x = g_test_boss_chest_x.load(std::memory_order_relaxed);
  if (y) *y = g_test_boss_chest_y.load(std::memory_order_relaxed);
  if (state) *state = st;
  return true;
}

void TestForceBossDown() {
  std::lock_guard lock(BlueDupe().mutex);
  BlueDupe().test_force_boss_down = true;
}

bool ShouldHoldBossClear() {
  if (EffectiveBossChestSyncMode() <= 0) return false;
  std::lock_guard lock(BlueDupe().mutex);
  const auto now = SteadyClock::now();
  for (const auto& [chest, e] : BlueDupe().boss_sync) {
    if (e.chest_type != 4u || e.first_event == SteadyClock::time_point{}) continue;
    if (now >= e.first_event + std::chrono::milliseconds(kBossClearHoldCapMs)) continue;
    const bool own_done = e.committed_bonus && e.bonus_rolls_remaining <= 0 &&
                          !e.has_pending_remote_open;
    const auto guest_done_at =
        e.first_event + std::chrono::milliseconds(e.window_ms + kChestSyncLatencyMs +
                                                  kBossClearGuestMarginMs);
    if (!own_done || now < guest_done_at) return true;
  }
  return false;
}

}  // namespace harmony::mod_tiers

namespace {

void SnapshotChestWeights(rex::memory::Memory* mem, uint32_t chest,
                          std::vector<std::pair<uint32_t, uint32_t>>* out) {
  if (!mem || !chest || !out) return;
  out->clear();
  const auto* count_p = mem->TranslateVirtual<const uint8_t*>(chest + 260u);
  const auto* arr_p = mem->TranslateVirtual<const uint8_t*>(chest + 268u);
  if (!count_p || !arr_p) return;
  const uint32_t count = std::min<uint32_t>(rex::memory::load_and_swap<uint32_t>(count_p), 256u);
  const uint32_t arr_addr = rex::memory::load_and_swap<uint32_t>(arr_p);
  if (!count || !arr_addr) return;
  out->reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    const auto* slot_p = mem->TranslateVirtual<const uint8_t*>(arr_addr + i * 4u);
    if (!slot_p) continue;
    const uint32_t entry_addr = rex::memory::load_and_swap<uint32_t>(slot_p);
    if (!entry_addr) continue;
    const auto* weight_p = mem->TranslateVirtual<const uint8_t*>(entry_addr + 4u);
    if (!weight_p) continue;
    out->emplace_back(entry_addr, rex::memory::load_and_swap<uint32_t>(weight_p));
  }
}

// Set while an opened chest hands out one item that is already decided.
thread_local uint32_t t_chest_gives = 0;

// sub_823AA6D8(chest) -> RollChestDrop. One line per roll: the chest's own list weights before
// and after the game's LCK/ring scaling (it rewrites them in place), the scaling inputs (+300,
// +304, +308) and the roll range, which is max(10000, sum of scaled weights); a roll past the
// list falls through to the chest's pool.
REX_HOOK_RAW(sub_823AA6D8) {
  if (t_chest_gives != 0u) {  // a Boss Rush exclusive: no roll, no pity, no shuffle
    ctx.r3.u64 = t_chest_gives;
    return;
  }
  if (const uint32_t gid = harmony::mod_tiers::g_test_chest_gives.load(std::memory_order_relaxed)) {
    ctx.r3.u64 = gid;
    return;
  }
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t chest = ctx.r3.u32;
  std::vector<std::pair<uint32_t, uint32_t>> before;
  uint32_t f300 = 0, f304 = 0, f308 = 0, type = 0, list_size = 0;
  if (mem && chest) {
    SnapshotChestWeights(mem, chest, &before);
    auto rd = [&](uint32_t off) {
      const auto* p = mem->TranslateVirtual<const uint8_t*>(chest + off);
      return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
    };
    f300 = rd(300u);
    f304 = rd(304u);
    f308 = rd(308u);
    type = rd(240u);
    const uint32_t b = rd(268u), e = rd(272u);
    list_size = e > b ? (e - b) / 4u : 0u;
  }
  __imp__sub_823AA6D8(ctx, base);
  if (!mem || !chest) {
    ctx.r3.u64 = harmony::rando::RemapGid(ctx.r3.u32, "chest");
    return;
  }
  // Rare-drop pity protection (pity.cpp): may turn a dry roll into one of this chest's 5-star
  // items. The roll is always the local player's (every client rolls for its own player).
  const uint32_t rolled_gid = ctx.r3.u32;
  const uint32_t given_gid = harmony::pity::OnChestRoll(mem, chest, rolled_gid);
  if (given_gid != rolled_gid) ctx.r3.u64 = given_gid;
  // Loot Randomizer, last: the chest's (or pity's) pick goes through the seed's shuffle, so pity
  // still counts streaks on the chest's own items.
  ctx.r3.u64 = harmony::rando::RemapGid(ctx.r3.u32, "chest");
  std::vector<std::pair<uint32_t, uint32_t>> after;
  SnapshotChestWeights(mem, chest, &after);
  std::string bw, aw;
  uint64_t sum = 0;
  for (const auto& [a, w] : before) bw += (bw.empty() ? "" : ",") + std::to_string(w);
  for (const auto& [a, w] : after) {
    aw += (aw.empty() ? "" : ",") + std::to_string(w);
    sum += w;
  }
  REXLOG_INFO("[mod] Chest roll: type {} list [{}] -> [{}] (sum {}, range {}), pool entries {}, "
              "+300={} +304={} +308={}",
              type, bw, aw, sum, std::max<uint64_t>(sum, 10000u),
              list_size > before.size() ? list_size - before.size() : 0u, f300, f304, f308);
  // Test bed only: every entry of the runtime list (the chest's own list, then the pool the
  // game adds for the opener's character), as {global item id, weight}.
  if (harmony::testbot::Active()) {
    auto rd = [&](uint32_t addr) {
      const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
      return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
    };
    const uint32_t b = rd(chest + 268u), e = rd(chest + 272u);
    std::string entries;
    for (uint32_t a = b; b && a < e && a < b + 256u * 4u; a += 4u) {
      const uint32_t entry = rd(a);
      if (!entry) continue;
      const uint32_t gid = rd(entry), w = rd(entry + 4u);
      entries += (entries.empty() ? "" : "; ") + harmony::extras::TestDescribeItem(gid) + " w" +
                 std::to_string(w);
    }
    REXLOG_INFO("[test] chest roll entries type {}: {}", type, entries);
  }
}

void RestoreChestWeights(rex::memory::Memory* mem,
                         const std::vector<std::pair<uint32_t, uint32_t>>& saved) {
  if (!mem) return;
  for (const auto& [entry_addr, orig_weight] : saved) {
    auto* weight_p = mem->TranslateVirtual<uint8_t*>(entry_addr + 4u);
    if (weight_p) {
      rex::memory::store_and_swap<uint32_t>(weight_p, orig_weight);
    }
  }
}

// ---- Charlotte Dive Kick Constants (TU2 2.04 dllCharlotte.dll) -----------------
// CPlayerCharlotte vtable sits at fixed address 0x831B2EA0; slot +600 (0x831B30F8)
// is CanJumpKick(), called ONLY by sub_831CB1C0 (TryEnterJumpKick).
// Native ActionState_JumpKick (State 22), JumpKick::Enter/Update, and GetAnimDamage
// for anim 45/46 + bounce combo scaling are already compiled into dllCharlotte.dll.
constexpr uint32_t kCharlotteVtableAddr = 0x831B2EA0u;
constexpr uint32_t kCharlotteCanJumpKickSlotAddr = kCharlotteVtableAddr + 600u;
constexpr uint32_t kCharlotteReturnTrueFn = 0x831C5118u;   // li r3, 1; blr
constexpr uint32_t kCharlotteReturnFalseFn = 0x831C5560u;  // li r3, 0; blr

struct CharlotteDiveRuntime {
  std::mutex mutex;
  bool seen = false;
  bool anim_logged = false;
  uint32_t orig_fn = kCharlotteReturnFalseFn;
};

CharlotteDiveRuntime& ChaDive() {
  static CharlotteDiveRuntime rt;
  return rt;
}

// ---- v3 Yoko Dive Kick (TU2 2.04 dllYoko.dll) -----------------------------------
// dllYoko is built from the same CPlayer base as dllCharlotte: its TryEnterJumpKick
// (sub_8340D008) is instruction-for-instruction identical to Charlotte's sub_831CB1C0
// (vtable +600 CanJumpKick gate, +598 / +724 air checks, then SetState(22)). Its ctor
// sub_83400000 stores vtable 0x833F2CB0. Leaf helpers: 0x8340B0F8 = li r3,1; blr and
// 0x8340CC28 = li r3,0; blr.
constexpr uint32_t kYokoVtableAddr = 0x833F2CB0u;
constexpr uint32_t kYokoCanJumpKickSlotAddr = kYokoVtableAddr + 600u;
constexpr uint32_t kYokoReturnTrueFn = 0x8340B0F8u;
constexpr uint32_t kYokoReturnFalseFn = 0x8340CC28u;

CharlotteDiveRuntime& YokoDive() {
  static CharlotteDiveRuntime rt;
  return rt;
}

uint32_t PlayerVtable(rex::memory::Memory* mem, uint32_t game_player) {
  if (!mem || !game_player) return 0u;
  const auto* dll_p = mem->TranslateVirtual<const uint8_t*>(game_player + 2340u);
  if (!dll_p) return 0u;
  const uint32_t player_dll = rex::memory::load_and_swap<uint32_t>(dll_p);
  if (!player_dll) return 0u;
  const auto* vt_p = mem->TranslateVirtual<const uint8_t*>(player_dll);
  return vt_p ? rex::memory::load_and_swap<uint32_t>(vt_p) : 0u;
}

// True when this character's dive kick is a mod-enabled one (Charlotte / Yoko) that needs
// the synthetic pose + hitbox substitution below.
bool IsModDiveKickVtable(uint32_t vt) {
  if (vt == kCharlotteVtableAddr) return harmony::mod_tiers::EffectiveCharlotteDiveKick();
  if (vt == kYokoVtableAddr) return harmony::mod_tiers::EffectiveYokoDiveKick();
  return false;
}

void SyncYokoDiveKickVtable(rex::memory::Memory* mem, uint32_t player_dll) {
  if (!mem || !player_dll) return;
  const auto* vt_ptr = mem->TranslateVirtual<const uint8_t*>(player_dll);
  if (!vt_ptr || rex::memory::load_and_swap<uint32_t>(vt_ptr) != kYokoVtableAddr) return;
  auto* slot_ptr = mem->TranslateVirtual<uint8_t*>(kYokoCanJumpKickSlotAddr);
  if (!slot_ptr) return;

  const bool want_enabled = harmony::mod_tiers::EffectiveYokoDiveKick();
  const uint32_t cur_fn = rex::memory::load_and_swap<uint32_t>(slot_ptr);
  uint32_t desired_fn = kYokoReturnTrueFn;
  bool log_first = false;
  {
    std::lock_guard lock(YokoDive().mutex);
    if (!YokoDive().seen) {
      YokoDive().seen = true;
      // Never record our own patch as the "original" (e.g. after a stage reload).
      YokoDive().orig_fn = (cur_fn == kYokoReturnTrueFn) ? kYokoReturnFalseFn : cur_fn;
      log_first = true;
    }
    desired_fn = want_enabled ? kYokoReturnTrueFn : YokoDive().orig_fn;
  }
  if (cur_fn != desired_fn) {
    PatchGuestU32(slot_ptr, desired_fn);
  }
  if (log_first) {
    REXLOG_INFO("[mod] Yoko detected (vtable={:#010x}, CanJumpKick orig={:#010x}, active={:#010x}, "
                "DiveKick={})",
                kYokoVtableAddr, cur_fn, desired_fn, want_enabled ? "ON" : "OFF");
  }
}

// Active Charlotte Dive Kick logical anim ID (45 = straight, 46 = diagonal) while
// inside sub_8244A450 on this thread so sub_8225B9F0 & sub_823D34E0 supply real
// Dive Kick hurtbox + attack hitbox geometry (p_tpf.opd has 0 boxes on anim 29/30).
thread_local uint32_t g_cha_dive_hitbox_anim = 0u;
thread_local bool g_sorin_body_box_only = false;  // Sorin shows one of his own poses
thread_local bool g_sorin_stands = false;  // and waits for a hit in his counter's stance
thread_local int g_rafe_body = 0;  // the same for Rafe in his rush on ice: how high he can be hit, 0 = as he is

void SyncCharlotteDiveKickVtable(rex::memory::Memory* mem, uint32_t game_player,
                                 uint32_t player_dll) {
  if (!mem || !player_dll) return;
  const auto* vt_ptr = mem->TranslateVirtual<const uint8_t*>(player_dll);
  if (!vt_ptr) return;
  if (rex::memory::load_and_swap<uint32_t>(vt_ptr) != kCharlotteVtableAddr) return;

  auto* slot_ptr = mem->TranslateVirtual<uint8_t*>(kCharlotteCanJumpKickSlotAddr);
  if (!slot_ptr) return;

  const bool want_enabled = harmony::mod_tiers::EffectiveCharlotteDiveKick();
  const uint32_t cur_fn = rex::memory::load_and_swap<uint32_t>(slot_ptr);

  uint32_t desired_fn = kCharlotteReturnTrueFn;
  bool log_first = false;
  bool log_anim = false;
  uint32_t orig_logged = 0u;
  {
    std::lock_guard lock(ChaDive().mutex);
    if (!ChaDive().seen) {
      ChaDive().seen = true;
      ChaDive().orig_fn = (cur_fn == kCharlotteReturnTrueFn) ? kCharlotteReturnFalseFn : cur_fn;
      orig_logged = cur_fn;
      log_first = true;
    }
    if (!ChaDive().anim_logged && game_player != 0u) {
      ChaDive().anim_logged = true;
      log_anim = true;
    }
    desired_fn = want_enabled ? kCharlotteReturnTrueFn : ChaDive().orig_fn;
  }

  if (cur_fn != desired_fn) {
    PatchGuestU32(slot_ptr, desired_fn);
  }

  if (log_first) {
    REXLOG_INFO(
        "[mod] Charlotte detected (vtable={:#010x}, CanJumpKick orig={:#010x}, active={:#010x}, "
        "DiveKick={})",
        kCharlotteVtableAddr, orig_logged, desired_fn, want_enabled ? "ON" : "OFF");
  }
  if (log_anim) {
    auto read_anim = [mem, game_player](uint32_t id) -> uint32_t {
      const auto* p = mem->TranslateVirtual<const uint8_t*>(game_player + 116u + id * 8u);
      return p ? rex::memory::load_and_swap<uint32_t>(p) : 0xFFFFFFFFu;
    };
    REXLOG_INFO(
        "[mod] Charlotte anim_map: idle(2)={}, crouch(21)={}, slide(24)={}, land38={}, land39={}, "
        "dive45={}, dive46={}",
        read_anim(2), read_anim(21), read_anim(24), read_anim(38), read_anim(39), read_anim(45),
        read_anim(46));
  }
}

// ---- High-FPS Tech & Ledge-Boost Physics Parity Constants ----------------------
constexpr float kSixtyDt = 1.0f / 60.0f;
constexpr float kThirtyDt = 1.0f / 30.0f;

// ---- Chest presses by name (sideband) ------------------------------------------------
// The native open messages carry no player name, so every local press is also broadcast on
// the extras sideband with the chest's position; the chest-sync toast lists who pressed.
struct ChestPress {
  uint32_t chest_type = 0;
  int x = 0;
  int y = 0;
  std::string name;
  SteadyClock::time_point at{};
};

struct ChestPressLog {
  std::mutex mutex;
  std::vector<ChestPress> presses;
};

ChestPressLog& Presses() {
  static ChestPressLog log;
  return log;
}

void RecordChestPress(uint32_t chest_type, int x, int y, std::string name) {
  std::lock_guard lock(Presses().mutex);
  const auto now = SteadyClock::now();
  auto& v = Presses().presses;
  v.erase(std::remove_if(v.begin(), v.end(),
                         [&](const ChestPress& p) { return now - p.at > std::chrono::seconds(30); }),
          v.end());
  v.push_back(ChestPress{chest_type, x, y, std::move(name), now});
}

bool ReadChestPos(rex::memory::Memory* mem, uint32_t chest, int* x, int* y) {
  const auto* xp = mem->TranslateVirtual<const uint8_t*>(chest + 232u);
  const auto* yp = mem->TranslateVirtual<const uint8_t*>(chest + 236u);
  if (!xp || !yp) return false;
  *x = static_cast<int>(LoadGuestFloat(xp));
  *y = static_cast<int>(LoadGuestFloat(yp));
  return true;
}

// Names (unique, in press order) of everyone who pressed this chest within the sync window.
std::vector<std::string> PressersFor(uint32_t chest_type, int x, int y,
                                     SteadyClock::time_point first_event, int window_ms) {
  std::vector<std::string> out;
  std::lock_guard lock(Presses().mutex);
  const auto from = first_event - std::chrono::milliseconds(kChestSyncLatencyMs + 600);
  const auto to = first_event + std::chrono::milliseconds(window_ms + kChestSyncLatencyMs + 600);
  for (const auto& p : Presses().presses) {
    if (p.chest_type != chest_type || std::abs(p.x - x) > 24 || std::abs(p.y - y) > 24) continue;
    if (p.at < from || p.at > to) continue;
    if (std::find(out.begin(), out.end(), p.name) == out.end()) out.push_back(p.name);
  }
  return out;
}

std::string JoinNames(const std::vector<std::string>& names) {
  std::string s;
  for (size_t i = 0; i < names.size(); ++i) {
    if (i) s += (i + 1 == names.size()) ? " and " : ", ";
    s += names[i];
  }
  return s;
}

}  // namespace

namespace harmony::mod_tiers {

void OnRemoteChestPress(uint32_t chest_type, int x, int y, const std::string& name) {
  if (name.empty()) return;
  RecordChestPress(chest_type, x, y, name);
}

}  // namespace harmony::mod_tiers

namespace {

// Opens one chest the way vanilla handles a teammate's open (loc_823A9BFC).
void CommitRemoteChestOpen(PPCContext& ctx, uint8_t* base) {
  const PPCContext saved_ctx = ctx;
  __imp__sub_8245CCE8(ctx, base);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = saved_ctx.r3.u64;
  __imp__sub_823A9C20(ctx, base);
  ctx = saved_ctx;
}

}  // namespace

// sub_823A9B20(chest, net_msg) -> HandleChestNetworkMessage
// A teammate opened a chest (msg 1). With chest sync on, the open is held back for the window
// so this player can still press it, and every press within the window is counted.
REX_HOOK_RAW(sub_823A9B20) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t chest = ctx.r3.u32;
  const uint32_t msg = ctx.r4.u32;
  if (mem && chest && msg) {
    const auto* msg_id_p = mem->TranslateVirtual<const uint8_t*>(msg + 4u);
    const auto* type_p = mem->TranslateVirtual<const uint8_t*>(chest + 240u);
    const auto* opened_p = mem->TranslateVirtual<const uint8_t*>(chest + 296u);
    if (msg_id_p && type_p && opened_p && rex::memory::load_and_swap<uint32_t>(msg_id_p) == 1u) {
      const uint32_t chest_type = rex::memory::load_and_swap<uint32_t>(type_p);
      const int window_ms = ChestSyncWindowMs(chest_type);
      const uint8_t is_opened = *opened_p;
      if (window_ms > 0) {
        // Only hold the open back while the stage is in gameplay; during the stage-clear
        // sequence nobody can press any more, so the open goes straight through.
        const bool in_gameplay = harmony::stage_flow::CurrentStageState() == 11;
        const auto now = SteadyClock::now();
        std::lock_guard lock(BlueDupe().mutex);
        auto& entry = BlueDupe().boss_sync[chest];
        if (entry.first_event == SteadyClock::time_point{}) {
          entry.first_event = now;
          entry.window_ms = window_ms;
          entry.chest_type = chest_type;
        }
        const auto since_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - entry.first_event).count();
        if (!entry.committed_bonus && since_ms <= window_ms + kChestSyncLatencyMs) {
          entry.remote_open_count = std::min(entry.remote_open_count + 1, 5);
          REXLOG_INFO("[mod] Chest sync: teammate opened a {} (+{} ms after the first press)",
                      ChestColourName(chest_type), since_ms);
        }
        if (is_opened == 0u && in_gameplay) {
          if (!entry.has_pending_remote_open) {
            entry.has_pending_remote_open = true;
            entry.defer_deadline = now + std::chrono::milliseconds(window_ms);
          }
          return;  // held back; UpdateChest lets it through at the deadline
        }
      }
    }
  }
  __imp__sub_823A9B20(ctx, base);
}

// sub_823A9A50(chest, local_msg) -> HandleChestLocalInteract
// This player pressed open (msg 521): count the press, drop any held-back teammate open (the
// local open replaces it) and tell the party who pressed.
REX_HOOK_RAW(sub_823A9A50) {
  const uint32_t chest = ctx.r3.u32;
  const uint32_t msg = ctx.r4.u32;
  auto* mem = REX_KERNEL_MEMORY();
  if (chest && msg && mem) {
    const auto* msg_id_p = mem->TranslateVirtual<const uint8_t*>(msg + 4u);
    if (msg_id_p && (rex::memory::load_and_swap<uint32_t>(msg_id_p) & 0x7FFFFFFFu) == 521u) {
      const auto* type_p = mem->TranslateVirtual<const uint8_t*>(chest + 240u);
      const auto* opened_p = mem->TranslateVirtual<const uint8_t*>(chest + 296u);
      const uint32_t chest_type = type_p ? rex::memory::load_and_swap<uint32_t>(type_p) : 0xFFu;
      const uint8_t is_opened = opened_p ? *opened_p : 1u;
      const int window_ms = ChestSyncWindowMs(chest_type);
      if (window_ms > 0 && is_opened == 0u) {
        int x = 0, y = 0;
        const bool have_pos = ReadChestPos(mem, chest, &x, &y);
        {
          std::lock_guard lock(BlueDupe().mutex);
          auto& entry = BlueDupe().boss_sync[chest];
          if (entry.first_event == SteadyClock::time_point{}) {
            entry.first_event = SteadyClock::now();
            entry.window_ms = window_ms;
            entry.chest_type = chest_type;
          }
          if (entry.has_pending_remote_open) {
            REXLOG_INFO("[mod] Chest sync: you opened the {} inside the window",
                        ChestColourName(chest_type));
          }
          entry.local_opened = true;
          entry.has_pending_remote_open = false;
        }
        if (have_pos) {
          std::string me = harmony::netplay::Gamertag();
          if (me.empty()) me = "You";
          RecordChestPress(chest_type, x, y, me);
          harmony::extras::BroadcastChestPress(chest_type, x, y);
        }
      }
    }
  }
  __imp__sub_823A9A50(ctx, base);
}

// One more item from an opened chest: the game's own State 6 again (roll + Event 260 + broadcast),
// without changing the open lid or the countdown.
void RerunChestRoll(PPCContext& ctx, uint8_t* base, rex::memory::Memory* mem, uint32_t chest, double dt) {
  auto* st_p = mem->TranslateVirtual<uint8_t*>(chest + 228u);
  auto* anim_p = mem->TranslateVirtual<uint8_t*>(chest + 316u);
  auto* timer_p = mem->TranslateVirtual<uint8_t*>(chest + 248u);
  auto* dn_p = mem->TranslateVirtual<uint8_t*>(chest + 320u);
  if (!st_p || !anim_p || !timer_p || !dn_p) return;
  const uint32_t saved_state = rex::memory::load_and_swap<uint32_t>(st_p);
  const uint32_t saved_anim = rex::memory::load_and_swap<uint32_t>(anim_p);
  const uint32_t saved_timer = rex::memory::load_and_swap<uint32_t>(timer_p);
  rex::memory::store_and_swap<uint32_t>(st_p, 6u);
  *dn_p = 1u;

  const PPCContext saved_ctx = ctx;
  ctx.r3.u64 = chest;  // after the game's own update these registers hold something else
  ctx.f1.f64 = dt;
  __imp__sub_823A8F78(ctx, base);
  ctx = saved_ctx;

  rex::memory::store_and_swap<uint32_t>(anim_p, saved_anim);
  rex::memory::store_and_swap<uint32_t>(timer_p, saved_timer);
  rex::memory::store_and_swap<uint32_t>(st_p, saved_state);
}

// sub_823A8F78(chest, dt) -> UpdateChest
// 1. Lets held-back teammate opens through at the deadline (or once gameplay ends).
// 2. Shares blue chests with the party (vanilla rolls them for the opener only).
// 3. Once the window (+ latency) has passed, counts the openers and re-runs the chest's own
//    vanilla roll once per extra opener (base weights restored first so LCK never stacks).
// 4. Boss chest: traces its states and signals "boss down" for the skeleton revive.
REX_HOOK_RAW(sub_823A8F78) {
  auto* mem = REX_KERNEL_MEMORY();
  const uint32_t chest = ctx.r3.u32;
  const double dt = ctx.f1.f64;
  const int blue_mode = harmony::mod_tiers::EffectiveChestDupeMode();

  uint32_t chest_type = 0xFFu;
  uint32_t state_before = 0u;
  uint8_t done_before = 0u;
  bool sync_decided = false;
  int sync_total = 0;
  int sync_bonus = 0;
  int sync_window_ms = 0;
  bool sync_local = false;
  uint32_t sync_type = 0u;
  SteadyClock::time_point sync_first{};
  int chest_x = 0, chest_y = 0;
  bool signal_boss_down = false;
  bool own_roll_done = false;

  if (mem && chest) {
    const auto* type_p = mem->TranslateVirtual<const uint8_t*>(chest + 240u);
    const auto* state_p = mem->TranslateVirtual<const uint8_t*>(chest + 228u);
    const auto* done_p = mem->TranslateVirtual<const uint8_t*>(chest + 320u);
    if (type_p) chest_type = rex::memory::load_and_swap<uint32_t>(type_p);
    if (state_p) state_before = rex::memory::load_and_swap<uint32_t>(state_p);
    if (done_p) done_before = *done_p;
    const bool in_gameplay = harmony::stage_flow::CurrentStageState() == 11;

    bool should_commit_remote = false;
    bool should_snapshot_weights = false;
    bool should_fire_bonus_roll = false;
    std::vector<std::pair<uint32_t, uint32_t>> restore_weights;

    {
      std::lock_guard lock(BlueDupe().mutex);
      const auto now = SteadyClock::now();

      if (chest_type == 4u && state_before == 2u && BlueDupe().test_force_boss_down) {
        BlueDupe().test_force_boss_down = false;
        if (auto* sp = mem->TranslateVirtual<uint8_t*>(chest + 228u)) {
          rex::memory::store_and_swap<uint32_t>(sp, 3u);
          state_before = 3u;
          REXLOG_INFO("[mod] Test: boss chest forced out of idle (boss down)");
        }
      }
      if (chest_type == 4u) {
        int tx = 0, ty = 0;
        if (ReadChestPos(mem, chest, &tx, &ty)) {
          harmony::mod_tiers::g_test_boss_chest_x.store(tx, std::memory_order_relaxed);
          harmony::mod_tiers::g_test_boss_chest_y.store(ty, std::memory_order_relaxed);
          harmony::mod_tiers::g_test_boss_chest_state.store(static_cast<int>(state_before),
                                                           std::memory_order_relaxed);
        }
        auto [it, inserted] = BlueDupe().boss_chest_state.try_emplace(chest, state_before);
        if (inserted || it->second != state_before) {
          int bx = 0, by = 0;
          ReadChestPos(mem, chest, &bx, &by);
          REXLOG_INFO("[mod] Boss chest state {} -> {} at ({}, {})",
                      inserted ? -1 : static_cast<int>(it->second), state_before, bx, by);
          // The boss chest exists from stage load and idles in state 2 (0 -> 1 -> 2 while the
          // stage loads); it leaves state 2 when the boss goes down.
          if (!inserted && it->second == 2u && state_before > 2u &&
              harmony::stage_flow::CurrentStageState() == 11 && !BlueDupe().boss_down_signalled) {
            BlueDupe().boss_down_signalled = true;
            signal_boss_down = true;
          }
          it->second = state_before;
        }
      }

      auto bit = BlueDupe().boss_sync.find(chest);
      if (bit != BlueDupe().boss_sync.end()) {
        auto& be = bit->second;
        if (be.has_pending_remote_open) {
          const auto* opened_p = mem->TranslateVirtual<const uint8_t*>(chest + 296u);
          if (!opened_p || *opened_p != 0u) {
            be.has_pending_remote_open = false;
          } else if (now >= be.defer_deadline || !in_gameplay ||
                     ChestSyncWindowMs(chest_type) == 0) {
            be.has_pending_remote_open = false;
            should_commit_remote = true;
          }
        }
        const bool sync_chest = chest_type == be.chest_type;
        if (sync_chest && state_before == 6u && done_before != 0u && !be.weights_snapshotted) {
          should_snapshot_weights = true;
        }
        // Count openers once the window (+ network latency) after the first press has passed,
        // so a teammate pressing late in the window still counts. An opened chest stays up
        // (state 7) for 3 s and the host holds a boss clear, so the extra rolls still land.
        if (sync_chest && state_before >= 7u && be.reached_open && !be.committed_bonus &&
            now >= be.first_event + std::chrono::milliseconds(be.window_ms + kChestSyncLatencyMs)) {
          be.committed_bonus = true;
          sync_decided = true;
          sync_local = be.local_opened;
          sync_total = (be.local_opened ? 1 : 0) + be.remote_open_count;
          sync_window_ms = be.window_ms;
          sync_type = be.chest_type;
          sync_first = be.first_event;
          sync_bonus = be.chest_type == 3u ? 0 : std::clamp(sync_total - 1, 0, 5);
          if (sync_bonus > 0) {
            be.bonus_rolls_remaining = sync_bonus;
            be.next_bonus_time = now;
          }
        }
        if (sync_chest && state_before >= 7u && be.committed_bonus &&
            be.bonus_rolls_remaining > 0 && now >= be.next_bonus_time) {
          --be.bonus_rolls_remaining;
          be.next_bonus_time = now + std::chrono::milliseconds(kBonusRollGapMs);
          should_fire_bonus_roll = true;
          restore_weights = be.saved_orig_weights;
        }
      }
      for (auto pit = BlueDupe().boss_sync.begin(); pit != BlueDupe().boss_sync.end();) {
        const auto age = now - pit->second.first_event;
        if (age > std::chrono::seconds(20) ||
            (pit->second.committed_bonus && pit->second.bonus_rolls_remaining <= 0 &&
             age > std::chrono::seconds(8))) {
          pit = BlueDupe().boss_sync.erase(pit);
        } else {
          ++pit;
        }
      }
    }

    if (should_commit_remote) {
      if (blue_mode == 1 || blue_mode == 2 || chest_type == 4u) {
        REXLOG_INFO("[mod] Chest sync: a teammate opened the {} and you didn't press in time "
                    "({})", ChestColourName(chest_type),
                    chest_type == 3u ? "a blue chest only drops for who opened it"
                                     : "you still get its drop");
      }
      CommitRemoteChestOpen(ctx, base);
    }

    if (should_snapshot_weights) {
      std::vector<std::pair<uint32_t, uint32_t>> snap;
      SnapshotChestWeights(mem, chest, &snap);
      std::lock_guard lock(BlueDupe().mutex);
      auto bit = BlueDupe().boss_sync.find(chest);
      if (bit != BlueDupe().boss_sync.end()) {
        bit->second.saved_orig_weights = std::move(snap);
        bit->second.weights_snapshotted = true;
      }
    }

    if (should_fire_bonus_roll) {
      // Restore untouched base weights so sub_823AA6D8 computes fresh LCK/Ring weights without
      // compounding, then re-run the vanilla State 6 roll (+ Event 260 + broadcast).
      RestoreChestWeights(mem, restore_weights);
      RerunChestRoll(ctx, base, mem, chest, dt);
    }

    // Blue chests are not shared with the party: vanilla only rolls them for whoever opened
    // the chest, and with Dupe for every player who pressed open in the window.
    if (sync_decided) ReadChestPos(mem, chest, &chest_x, &chest_y);
  }

  __imp__sub_823A8F78(ctx, base);

  // Test bed only: an opened chest linked to a live object (+352) wakes it (a mimic) and goes to
  // state 8 instead of rolling its loot in state 6.
  if (mem && chest && state_before < 8u && harmony::testbot::Active()) {
    auto rd = [&](uint32_t addr) {
      const auto* p = mem->TranslateVirtual<const uint8_t*>(addr);
      return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
    };
    if (rd(chest + 228u) == 8u) {
      // +352 is an object handle: look it up like the game's chest code does (kind 4 = enemy).
      const uint32_t handle = rd(chest + 352u);
      const uint32_t slot = rd(rd(0x8291D9F0u) + 172u) + ((handle << 4) & 0xFFFF0u);
      const uint32_t object = handle && rd(slot) == handle ? rd(slot + 4u) : 0u;
      const uint32_t mimic = object && rd(object + 8u) == 4u ? object : 0u;
      const float hp = mimic ? std::bit_cast<float>(rd(mimic + 152u)) : 0.0f;
      const float hp_max = mimic ? std::bit_cast<float>(rd(mimic + 156u)) : 0.0f;
      REXLOG_INFO("[test] chest is a mimic: type {}, enemy {:08X} hp {}/{}", chest_type, mimic, hp,
                  hp_max);
    }
  }

  // The chest's own roll is done when State 6 becomes State 7; the opener count is decided later
  // (above) once the sync window has passed.
  if (mem && chest && state_before == 6u) {
    const auto* state_after_p = mem->TranslateVirtual<const uint8_t*>(chest + 228u);
    if (state_after_p && rex::memory::load_and_swap<uint32_t>(state_after_p) == 7u) {
      std::lock_guard lock(BlueDupe().mutex);
      auto bit = BlueDupe().boss_sync.find(chest);
      if (bit != BlueDupe().boss_sync.end() && bit->second.chest_type == chest_type) {
        bit->second.reached_open = true;
      }
      own_roll_done = true;
    }
  }

  // Boss Rush exclusives: one roll of their own, whatever the chest gave (extra drops don't add more).
  if (own_roll_done && chest_type == 4u) {
    if (const uint32_t gid = harmony::extras::RollBossRushExclusive()) {
      t_chest_gives = gid;
      RerunChestRoll(ctx, base, mem, chest, dt);
      t_chest_gives = 0u;
    }
    // The curse Hunted: beating the rival gives one more item, for everybody in the stage.
    if (harmony::rival::TakeReward()) {
      std::vector<std::pair<uint32_t, uint32_t>> weights;
      {
        std::lock_guard lock(BlueDupe().mutex);
        const auto it = BlueDupe().boss_sync.find(chest);
        if (it != BlueDupe().boss_sync.end()) weights = it->second.saved_orig_weights;
      }
      RestoreChestWeights(mem, weights);  // else LCK counts twice
      REXLOG_INFO("[mod] Rival: one more item from the boss chest");
      RerunChestRoll(ctx, base, mem, chest, dt);
    }
  }

  if (signal_boss_down) {
    REXLOG_INFO("[mod] Boss down (boss chest appeared): reviving a skeleton player");
    harmony::run_stats::OnBossDown();
    harmony::extras::RequestBossDownRevive();
  }

  if (sync_decided) {
    const std::string what = ChestColourName(sync_type);
    std::string What = what;
    if (!What.empty()) What[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(What[0])));
    auto pressed = PressersFor(sync_type, chest_x, chest_y, sync_first, sync_window_ms);
    sync_total = std::max<int>(sync_total, static_cast<int>(pressed.size()));
    sync_bonus = sync_type == 3u ? 0 : std::clamp(sync_total - 1, 0, 5);
    std::vector<std::string> missed;
    if (harmony::netplay::online::Connected()) {
      std::vector<std::string> roster;
      const std::string me = harmony::netplay::Gamertag();
      roster.push_back(me.empty() ? "You" : me);
      for (const auto& p : harmony::netplay::online::Peers()) {
        if (!p.name.empty()) roster.push_back(p.name);
      }
      for (const auto& n : roster) {
        if (std::find(pressed.begin(), pressed.end(), n) == pressed.end()) missed.push_back(n);
      }
    }
    REXLOG_INFO("[mod] {} opened: {} opener(s) in the {} ms window (+{} ms latency allowance, you {}), "
                "extra drops {}, pressed: [{}], missed: [{}]",
                What, sync_total, sync_window_ms, kChestSyncLatencyMs,
                sync_local ? "pressed" : "did not press", sync_bonus, JoinNames(pressed),
                JoinNames(missed));
    if (harmony::netplay::online::Connected()) {
      const int drops = sync_bonus + 1;
      std::string msg = What + (drops > 1 ? " x" + std::to_string(drops) + "!" : ":") + " ";
      if (!pressed.empty()) {
        msg += JoinNames(pressed) + (pressed.size() == 1 ? " hit it" : " hit it in time");
      } else {
        msg += std::to_string(sync_total) + (sync_total == 1 ? " player hit it" : " players hit it");
      }
      msg += drops > 1 ? " - " + std::to_string(drops) + " drops each." : ".";
      if (!missed.empty()) {
        msg += (sync_type == 3u ? " Missed (no drop): " : " Missed: ") + JoinNames(missed) + ".";
      }
      harmony::notice::Post(msg, drops > 1 ? 6.0 : 5.0);
    }
  }
}

// sub_8244A250(game_player, logical_anim_id) -> GetOpdAnimId
// For Charlotte when Dive Kick is enabled: maps Dive Kick (anim 45/46) to her Slide Kick
// pose (anim 24 -> p_tpf.opd anim 15) since p_tpf.opd's raw anim 29/30 are fall/idle
// placeholders with zero hitboxes, and falls back to Crouch (anim 21) if 38/39 are missing.
REX_HOOK_RAW(sub_8244A250) {
  const uint32_t game_player = ctx.r3.u32;
  const uint32_t anim_id = ctx.r4.u32;
  __imp__sub_8244A250(ctx, base);
  ctx.r3.u64 = harmony::rafe::PoseAnim(game_player, ctx.r3.u32);
  harmony::rafe::OnAnim(game_player, ctx.r3.u32);
  ctx.r3.u64 = harmony::sorin_moves::PoseAnim(game_player, ctx.r3.u32);  // Sorin's own poses

  if (anim_id != 45u && anim_id != 46u && anim_id != 38u && anim_id != 39u) {
    return;
  }
  if (!game_player) {
    return;
  }
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;

  // Charlotte (v2) and Yoko (v3) share the same mod-enabled dive kick pose substitution.
  if (!IsModDiveKickVtable(PlayerVtable(mem, game_player))) {
    return;
  }

  // Only substitute when sub_8244A250 took the normal human anim_map path (not transformed).
  const auto* entry_p = mem->TranslateVirtual<const uint8_t*>(game_player + 116u + anim_id * 8u);
  if (!entry_p) return;
  const uint32_t table_opd = rex::memory::load_and_swap<uint32_t>(entry_p);
  const uint32_t cur_opd = ctx.r3.u32;
  if (cur_opd != table_opd) return;

  if (anim_id == 45u || anim_id == 46u) {
    // p_tpf.opd anim 29 (fall) & 30 (landing/idle) have no kick pose; use Slide Kick (anim 24 -> 15).
    const auto* slide_p = mem->TranslateVirtual<const uint8_t*>(game_player + 116u + 24u * 8u);
    if (slide_p) {
      const uint32_t slide_opd = rex::memory::load_and_swap<uint32_t>(slide_p);
      if (slide_opd < 255u) {
        ctx.r3.u64 = slide_opd;
      }
    }
    return;
  }

  const auto* idle_p = mem->TranslateVirtual<const uint8_t*>(game_player + 116u + 2u * 8u);
  const uint32_t idle_opd = idle_p ? rex::memory::load_and_swap<uint32_t>(idle_p) : 0u;
  const bool missing = (cur_opd >= 255u || cur_opd == 0u || (idle_opd < 255u && cur_opd == idle_opd));
  if (!missing) return;

  const auto* fb_p = mem->TranslateVirtual<const uint8_t*>(game_player + 116u + 21u * 8u);
  if (!fb_p) return;
  const uint32_t fb_opd = rex::memory::load_and_swap<uint32_t>(fb_p);
  if (fb_opd < 255u) {
    ctx.r3.u64 = fb_opd;
  }
}

// sub_8244A450(game_player) -> BuildPlayerHitboxes
// Marks active Charlotte Dive Kick (State 22, anim 45/46) so sub_8225B9F0 & sub_823D34E0
// inject authentic Shanoa-matched upper-torso hurtbox (Box 0) + extended foot attack box (Box 1)
// on 100% of dive-kick frames (enabling clean hits & bounce combos without taking contact damage).
REX_HOOK_RAW(sub_8244A450) {
  uint32_t dive_anim = 0u;
  const uint32_t game_player = ctx.r3.u32;
  if (game_player) {
    if (auto* mem = REX_KERNEL_MEMORY()) {
      const auto* dll_p = mem->TranslateVirtual<const uint8_t*>(game_player + 2340u);
      const auto* anim_p = mem->TranslateVirtual<const uint8_t*>(game_player + 56u);
      if (dll_p && anim_p) {
        const uint32_t player_dll = rex::memory::load_and_swap<uint32_t>(dll_p);
        const uint32_t anim_id = rex::memory::load_and_swap<uint32_t>(anim_p);
        if (player_dll && (anim_id == 45u || anim_id == 46u)) {
          const auto* vt_p = mem->TranslateVirtual<const uint8_t*>(player_dll);
          const auto* st_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 572u);
          if (vt_p && st_p && IsModDiveKickVtable(rex::memory::load_and_swap<uint32_t>(vt_p)) &&
              rex::memory::load_and_swap<uint32_t>(st_p) == 22u) {
            dive_anim = anim_id;
          }
        }
      }
    }
  }
  const uint32_t prev_dive = g_cha_dive_hitbox_anim;
  g_cha_dive_hitbox_anim = dive_anim;
  const bool prev_pose = g_sorin_body_box_only;
  g_sorin_body_box_only = harmony::sorin_moves::OnlyBodyBox(game_player);
  g_sorin_stands = harmony::sorin_moves::StandsToCounter(game_player);
  g_rafe_body = harmony::rafe_cards::BodyHeight(game_player);
  harmony::rafe::BeforeHitboxes(game_player);
  __imp__sub_8244A450(ctx, base);
  g_sorin_body_box_only = prev_pose;
  g_sorin_stands = false;
  g_rafe_body = 0;
  g_cha_dive_hitbox_anim = prev_dive;
  harmony::sorin_moves::AfterHitboxes(ctx, base, game_player);
  harmony::rafe_cards::AfterHitboxes(ctx, base, game_player);
}

// sub_8225B9F0(opd_inst, frame_idx) -> GetOpdFrameHitboxCount
// Ensures Charlotte's Dive Kick always reports exactly 2 boxes (Box 0 hurtbox + Box 1 foot attack).
REX_HOOK_RAW(sub_8225B9F0) {
  if (g_cha_dive_hitbox_anim != 0u) {
    ctx.r3.u64 = 2u;
    return;
  }
  __imp__sub_8225B9F0(ctx, base);
  if (g_sorin_body_box_only && (ctx.r3.u32 & 0xFFFFu) > 1u) ctx.r3.u64 = 1u;
}

// sub_823D34E0(out_rect, opd_inst, frame_idx, box_idx, flip_flags) -> GetOpdHitboxRect
// Supplies Shanoa-proportioned (anchor 0,0) Dive Kick hurtbox (Box 0) and active foot
// attack hitbox (Box 1) during Charlotte's State 22 JumpKick, preserving exact X/Y flip math.
// IMPORTANT: Must NOT call __imp__sub_823D34E0 when g_cha_dive_hitbox_anim != 0 because
// frames with 0 native OPD boxes have hitbox_table[frame] == NULL, and vanilla adds box_idx*8
// (0x00000008) before testing non-zero and dereferencing guest 0x00000008 (crash!).
REX_HOOK_RAW(sub_823D34E0) {
  const uint32_t dive_anim = g_cha_dive_hitbox_anim;
  if (dive_anim == 0u) {
    const uint32_t rect = ctx.r3.u32;
    const bool body = g_sorin_stands && ctx.r6.u32 == 0u;
    const int low = ctx.r6.u32 == 0u ? g_rafe_body : 0;  // Rafe's rush on ice goes under attacks
    __imp__sub_823D34E0(ctx, base);
    if ((body || low) && rect) {  // left, top, right, bottom
      auto* r = REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(rect);
      const auto top = static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(r + 4u));
      const auto bottom = static_cast<int32_t>(rex::memory::load_and_swap<uint32_t>(r + 12u));
      rex::memory::store_and_swap<uint32_t>(r + 4u, static_cast<uint32_t>(low ? std::max(top, bottom - low) : std::min(top, bottom - harmony::sorin_moves::kStandingBody)));
    }
    return;
  }

  const uint32_t out_rect = ctx.r3.u32;
  const uint32_t opd_inst = ctx.r4.u32;
  const uint32_t box_idx = ctx.r6.u32;
  const uint32_t flip_flags = ctx.r7.u32;
  if (!out_rect) return;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return;

  auto* rect_p = mem->TranslateVirtual<uint8_t*>(out_rect);
  if (!rect_p) return;

  int32_t ox = 0;
  int32_t oy = 0;
  if (opd_inst) {
    if (const auto* off_p = mem->TranslateVirtual<const uint8_t*>(opd_inst + 116u)) {
      ox = static_cast<int32_t>(static_cast<int16_t>(
          rex::memory::load_and_swap<uint16_t>(off_p)));
      oy = static_cast<int32_t>(static_cast<int16_t>(
          rex::memory::load_and_swap<uint16_t>(off_p + 2u)));
    }
  }

  int32_t bx = 0, by = 0, bw = 0, bh = 0;
  if (dive_anim == 45u) {
    // Straight-down Dive Kick (matches Shanoa p_rplay.opd anim 49 proportions, anchor 0,0)
    if (box_idx == 0u) {
      bx = -4; by = -38; bw = 10; bh = 16;  // upper torso hurtbox (y: -38..-22)
    } else if (box_idx == 1u) {
      bx = -8; by = -20; bw = 16; bh = 30;  // lower leg & feet attack box (y: -20..+10)
    }
  } else {
    // Diagonal Dive Kick (matches Shanoa p_rplay.opd anim 50 proportions, anchor 0,0)
    if (box_idx == 0u) {
      bx = -4; by = -34; bw = 10; bh = 16;  // upper torso hurtbox (y: -34..-18)
    } else if (box_idx == 1u) {
      bx = -2; by = -16; bw = 26; bh = 26;  // extended kicking foot attack box (x: -2..+24, y: -16..+10)
    }
  }

  const bool flip_x = (flip_flags & 2u) != 0u;
  const bool flip_y = (flip_flags & 1u) != 0u;
  const int32_t left = flip_x ? (ox - bx - bw) : (bx - ox);
  const int32_t right = left + bw;
  const int32_t top = flip_y ? (-oy - by - bh) : (oy + by);
  const int32_t bottom = top + bh;

  rex::memory::store_and_swap<uint32_t>(rect_p + 0u, static_cast<uint32_t>(left));
  rex::memory::store_and_swap<uint32_t>(rect_p + 4u, static_cast<uint32_t>(top));
  rex::memory::store_and_swap<uint32_t>(rect_p + 8u, static_cast<uint32_t>(right));
  rex::memory::store_and_swap<uint32_t>(rect_p + 12u, static_cast<uint32_t>(bottom));
}

// sub_8244BF10(game_player, f1=raw_dmg, f2=status, ...) -> TakeDamage
// When God Mode is enabled, blocks all incoming damage (>= 0.0) with zero knockback/hitstun
// while still allowing negative-damage healing and Charlotte/Shanoa spell/glyph absorption.
REX_HOOK_RAW(sub_8244BF10) {
  {
    const harmony::rival::HitScope rival_hit(ctx, base, ctx.r3.u32, ctx.r9.u32);
    if (rival_hit.refused()) {
      ctx.r3.u64 = 0u;
      return;
    }
    if (harmony::rival::Is(ctx.r3.u32)) {  // nothing below is about it
      __imp__sub_8244BF10(ctx, base);
      return;
    }
  }
  if (harmony::mod_tiers::EffectiveGodMode() && ctx.f1.f64 >= 0.0) {
    ctx.r3.u64 = 0u;
    return;
  }
  if (harmony::sorin_crush::Shielded() && ctx.f1.f64 >= 0.0) {  // his dual crush hides the picture
    ctx.r3.u64 = 0u;
    return;
  }
  if (harmony::sorin_moves::OnTakeDamage(ctx.r3.u32, ctx.f1.f64, ctx.r7.u32, ctx.r9.u32)) {  // dash, counter
    ctx.r3.u64 = 0u;
    return;
  }
  // Endless (v3.1): enemies hit harder every wave (1.0 outside an Endless run).
  if (ctx.f1.f64 > 0.0) {
    const float m = harmony::endless::EnemyAtkMult();
    if (m != 1.0f) ctx.f1.f64 *= static_cast<double>(m);
  }
  // Sorin: the game can turn the hit away inside this call (blinking after a hit, a teammate's swing).
  // Only HP really lost stops his draw and costs a focus pip.
  const uint32_t hit_player = ctx.r3.u32;
  const double hit_damage = ctx.f1.f64;
  if (!harmony::sorin_moves::IsLocalSorin(hit_player)) {
    __imp__sub_8244BF10(ctx, base);
    return;
  }
  const float hp_before = harmony::run_stats::ReadPlayerHp(ctx, base, hit_player);
  __imp__sub_8244BF10(ctx, base);
  const uint32_t result = ctx.r3.u32;
  const float hp_after = harmony::run_stats::ReadPlayerHp(ctx, base, hit_player);
  ctx.r3.u64 = result;
  harmony::sorin_moves::AfterTakeDamage(hit_player, hit_damage, hp_before, hp_after);
}

// sub_8244E268(game_player, f1=delta_hp) -> ModifyHP
// When God Mode is enabled, blocks any direct HP drain (Astral Ring, Berserker, hazards)
// while allowing positive heals cleanly.
// Run stats: for the local player in a stage, reads HP before and after to count the HP really lost.
REX_HOOK_RAW(sub_8244E268) {
  const uint32_t game_player = ctx.r3.u32;
  if (harmony::rival::Is(game_player)) {
    __imp__sub_8244E268(ctx, base);
    return;
  }
  if ((harmony::mod_tiers::EffectiveGodMode() || harmony::sorin_crush::Shielded()) && ctx.f1.f64 < 0.0) {
    return;
  }
  if (harmony::curses::Refuses(ctx, base, game_player, ctx.f1.f64)) return;
  if (ctx.f1.f64 >= 0.0 || !harmony::run_stats::WantsHpChange(game_player)) {
    __imp__sub_8244E268(ctx, base);
    return;
  }
  const float before = harmony::run_stats::ReadPlayerHp(ctx, base, game_player);
  __imp__sub_8244E268(ctx, base);
  harmony::run_stats::OnHpChanged(before, harmony::run_stats::ReadPlayerHp(ctx, base, game_player));
}

// sub_8244E3C8(game_player, f1=delta_mp, r4, r5=show_popup, r6=no_sfx) -> ModifyMP
// When Infinite Mana is enabled, blocks any MP drain (Curse, hazards, etc.).
REX_HOOK_RAW(sub_8244E3C8) {
  if (ctx.f1.f64 < 0.0) {
    if (harmony::mod_tiers::EffectiveInfiniteMana()) {
      return;
    }
  }
  __imp__sub_8244E3C8(ctx, base);
}

// sub_8244DCA0(game_player, r4=status_id, r5=enable, f1=duration) -> SetStatus
// When God Mode is enabled, blocks inflicting Poison / Curse / Stone / Charm (r5 != 0)
// while still permitting status cures (r5 == 0).
REX_HOOK_RAW(sub_8244DCA0) {
  if ((harmony::mod_tiers::EffectiveGodMode() || harmony::sorin_crush::Shielded()) && (ctx.r5.u32 & 0xFFu) != 0u) {
    return;
  }
  __imp__sub_8244DCA0(ctx, base);
}

// sub_82451DF8(game_player) -> IsCrushImmune
// When God Mode is enabled, grants immunity to instant-death crushers (gears, Iron Maidens).
REX_HOOK_RAW(sub_82451DF8) {
  if (harmony::mod_tiers::EffectiveGodMode() || harmony::sorin_crush::Shielded()) {
    ctx.r3.u64 = 1u;
    return;
  }
  __imp__sub_82451DF8(ctx, base);
}

// sub_82446AD8(game_player, dt) -> StepPlayerPhysicsAndState
// 1. Syncs Charlotte's native CanJumpKick() vtable slot (0x831B30F8) to Host setting (solo + co-op).
// 2. Keeps local player MP topped off at MaxMP when Infinite Mana is enabled (silent, clamped),
//    and snaps HP to full + cures statuses when God Mode is toggled on mid-stage.
// 3. Restores exact 60 FPS (Mode 1) or 30 FPS (Mode 2) Dive Kick / High-Fall landing-frame
//    horizontal ledge-slide distance (vx * dt) before swept wall/ground collision runs.
// 4. Restores exact closed-form Explicit-Euler deceleration distance on Frame 1 of HardLand (19/20),
//    Backdash (6), and Slide (10), plus 60 FPS Jump Apex parity on Frame 1 of Jump / DoubleJump (11/12).
// NOTE: Zero synthetic button injection — all jumps, double jumps, and attacks trigger 100% natively.
REX_HOOK_RAW(sub_82446AD8) {
  const uint32_t game_player = ctx.r3.u32;
  const float dt = static_cast<float>(ctx.f1.f64);
  auto* mem = REX_KERNEL_MEMORY();

  uint32_t player_dll = 0u;
  bool is_local = false;
  uint32_t pre_state = 0u;

  if (mem && game_player) {
    if (const auto* dll_p = mem->TranslateVirtual<const uint8_t*>(game_player + 2340u)) {
      player_dll = rex::memory::load_and_swap<uint32_t>(dll_p);
    }
    if (player_dll) {
      // Always sync Charlotte's Dive Kick vtable slot (covers both local & remote Charlottes).
      SyncCharlotteDiveKickVtable(mem, game_player, player_dll);
      SyncYokoDiveKickVtable(mem, player_dll);
      harmony::yamato_wave::Install();
      harmony::weapon_special::Install();

      const auto* local_p = mem->TranslateVirtual<const uint8_t*>(game_player + 2352u);
      const auto* active_p = mem->TranslateVirtual<const uint8_t*>(game_player + 2321u);
      if (local_p && active_p && rex::memory::load_and_swap<uint32_t>(local_p) == 1u &&
          *active_p != 0u) {
        is_local = true;
        if (const auto* st_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 572u)) {
          pre_state = rex::memory::load_and_swap<uint32_t>(st_p);
        }
      }
    }
  }

  const bool inf_mp = is_local && harmony::mod_tiers::EffectiveInfiniteMana();
  const bool god_on = is_local && harmony::mod_tiers::EffectiveGodMode();

  auto refill_local_mp = [&]() {
    const PPCContext saved_ctx = ctx;
    ctx.r3.u64 = game_player;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;  // silent: no floating numbers
    ctx.r6.u64 = 1u;  // silent: no SFX
    ctx.f1.f64 = 9999.0;
    __imp__sub_8244E3C8(ctx, base);
    ctx = saved_ctx;
  };

  if (inf_mp) {
    refill_local_mp();
  }

  static std::atomic<uint32_t> s_last_god_player{0u};
  if (god_on) {
    if (s_last_god_player.exchange(game_player, std::memory_order_acq_rel) != game_player) {
      const PPCContext saved_ctx = ctx;
      ctx.r3.u64 = game_player;
      ctx.f1.f64 = 9999.0;
      __imp__sub_8244E268(ctx, base);
      for (uint32_t sid = 0u; sid < 3u; ++sid) {
        ctx.r3.u64 = game_player;
        ctx.r4.u64 = sid;
        ctx.r5.u64 = 0u;  // cure status
        ctx.f1.f64 = 0.0;
        __imp__sub_8244DCA0(ctx, base);
      }
      ctx = saved_ctx;
    }
  } else if (is_local) {
    s_last_god_player.store(0u, std::memory_order_release);
  }

  if (player_dll) harmony::rafe::BeforePlayerStep(ctx, base, game_player, player_dll, is_local, dt);
  __imp__sub_82446AD8(ctx, base);
  if (player_dll) harmony::rafe::AfterPlayerStep(game_player, player_dll, is_local, dt);

  if (inf_mp) {
    refill_local_mp();
  }

  if (is_local && mem && player_dll) {
    harmony::run_stats::OnLocalPlayerTick(game_player);
    harmony::extras::OnLocalPlayerTick(ctx, base, game_player, player_dll, dt);
  }
  harmony::sorin_moves::AfterPlayerStep(ctx, base, game_player, player_dll, is_local, dt);
  harmony::rafe_cards::AfterPlayerStep(ctx, base, game_player, player_dll, is_local, dt);
  if (mem) harmony::voice_language::OnPlayer(ctx, base, game_player, is_local, harmony::party_scale::SlotOf(base, game_player));

  const int tech_mode = harmony::mod_tiers::EffectiveTechFpsMode();
  if (!is_local || !mem || !player_dll || tech_mode <= 0 || !std::isfinite(dt) || dt <= 0.0002f ||
      dt > 0.25f) {
    return;
  }

  const auto* st_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 572u);
  const auto* pend_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 580u);
  const auto* phys_ptr_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 88u);
  if (!st_p || !pend_p || !phys_ptr_p) return;

  const uint32_t post_state = rex::memory::load_and_swap<uint32_t>(st_p);
  const uint32_t pending_state = rex::memory::load_and_swap<uint32_t>(pend_p);
  const uint32_t phys_obj = rex::memory::load_and_swap<uint32_t>(phys_ptr_p);
  if (!phys_obj) return;

  auto* x_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 328u);
  auto* vx_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 336u);
  auto* vy_p = mem->TranslateVirtual<uint8_t*>(phys_obj + 340u);
  const auto* ax_p = mem->TranslateVirtual<const uint8_t*>(phys_obj + 344u);
  const auto* ay_p = mem->TranslateVirtual<const uint8_t*>(phys_obj + 348u);
  if (!x_p || !vx_p || !vy_p || !ax_p || !ay_p) return;

  const float target_dt = (tech_mode == 2) ? kThirtyDt : kSixtyDt;

  // 1. Dive Kick & High-Fall landing-frame horizontal slide parity:
  //    On the frame JumpKick (22) or Fall (15) detects ground and queues Land/HardLand (17..21),
  //    the engine keeps full horizontal vx and steps x += vx * dt with zero friction. At 144 FPS
  //    that ledge-slide step shrinks 2.4x vs 60 FPS (4.8x vs 30 FPS). Adding vx * (target_dt - dt)
  //    before swept wall collision (sub_82457B80) + ground probe (sub_824553F0) restores the exact
  //    60 FPS (Mode 1) or 30 FPS (Mode 2) Dive Kick Ledge Boost / Acceleration Glitch window!
  const bool is_dive_land = (post_state == 22u && pending_state >= 17u && pending_state <= 21u);
  const bool is_fall_hardland = (post_state == 15u && (pending_state == 19u || pending_state == 20u));
  if ((is_dive_land || is_fall_hardland) && dt < target_dt - 0.0005f) {
    const float x = LoadGuestFloat(x_p);
    const float vx = LoadGuestFloat(vx_p);
    if (std::isfinite(x) && std::isfinite(vx) && std::fabs(vx) > 20.0f) {
      // +592 is facing (0=right, 1=left); +68 is front wall probe, +72 is back wall probe.
      const auto* face_p = mem->TranslateVirtual<const uint8_t*>(player_dll + 592u);
      const bool facing_left = face_p && (rex::memory::load_and_swap<uint32_t>(face_p) == 1u);
      const bool moving_left = (vx < 0.0f);
      const uint32_t wall_off = (moving_left == facing_left) ? 68u : 72u;
      const auto* wall_p = mem->TranslateVirtual<const uint8_t*>(player_dll + wall_off);
      const uint32_t wall_hit = wall_p ? rex::memory::load_and_swap<uint32_t>(wall_p) : 0u;
      if (wall_hit != 1u) {
        const float extra_dx = std::clamp(vx * (target_dt - dt), -24.0f, 24.0f);
        StoreGuestFloat(x_p, x + extra_dx);
      }
    }
  }

  // 2. Closed-form Explicit-Euler deceleration distance parity on Frame 1 of HardLand (19/20),
  //    Backdash (6), and Slide (10): restores the exact +0.5 * v0 * (target_dt - dt) slide distance
  //    that Explicit Euler naturally adds at 60 FPS (Mode 1) or 30 FPS (Mode 2).
  const bool is_slide_state =
      (post_state == 6u || post_state == 10u || post_state == 19u || post_state == 20u);
  if (is_slide_state && pre_state != post_state && pending_state != 15u &&
      dt < target_dt - 0.0005f) {
    const float vx = LoadGuestFloat(vx_p);
    const float ax = LoadGuestFloat(ax_p);
    if (std::isfinite(vx) && std::isfinite(ax) && (vx * ax) < 0.0f && std::fabs(vx) > 10.0f &&
        std::fabs(ax) > 10.0f) {
      StoreGuestFloat(vx_p, vx - 0.5f * ax * (target_dt - dt));
    }
  }

  // 3. 60-FPS Explicit-Euler Jump Apex parity (entry frame of Jump 11 / DoubleJump 12 above 60 FPS).
  if (dt < kSixtyDt - 0.0005f && (post_state == 11u || post_state == 12u) &&
      pre_state != post_state) {
    const float vy = LoadGuestFloat(vy_p);
    const float ay = LoadGuestFloat(ay_p);
    if (vy < -10.0f && ay > 10.0f && std::isfinite(vy) && std::isfinite(ay)) {
      StoreGuestFloat(vy_p, vy - 0.5f * ay * (kSixtyDt - dt));
    }
  }
}

REX_HOOK(__imp__NtCreateFile, harmony::mod_tiers::HookNtCreateFile);
REX_HOOK(__imp__NtOpenFile, harmony::mod_tiers::HookNtOpenFile);
REX_HOOK(__imp__NtQueryFullAttributesFile, harmony::mod_tiers::HookNtQueryFullAttributesFile);
REX_HOOK(__imp__NtReadFile, harmony::mod_tiers::HookNtReadFile);
REX_HOOK(__imp__NtWriteFile, harmony::mod_tiers::HookNtWriteFile);
REX_HOOK(__imp__NtClose, harmony::mod_tiers::HookNtClose);
