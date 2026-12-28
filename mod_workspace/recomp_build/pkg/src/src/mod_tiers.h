// harmonyrecomp - Unified 4-Tier Difficulty Progression & Expansion Manager
//
// Provides natural progression across Normal -> Hard -> Hard+ -> Legend inside
// a single HarmonyRecomp build:
//   - Intercepts Hard stage file opens (*_set_hard.dat) and transparently
//     redirects to *_set_hard.dat (Hard), *_set_hardplus.dat (Hard+), or
//     *_set_legend.dat (Legend) without restarting.
//   - Tracks natural unlocks in <user_data>/mod_progress.toml and reads
//     existing Hard Ch6 clears directly from savedata.dat.
//   - Syncs automatically to the host's active tier & QoL sliders during P2P
//     co-op so guests always load matching stage files & rules with zero desyncs.

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <rex/ui/imgui_dialog.h>

namespace rex::ui {
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::mod_tiers {

enum class HardTier : uint8_t {
  kHard = 0,
  kHardPlus = 1,
  kLegend = 2,
};

constexpr uint32_t kPropertyModTier = 0x54494552u;  // 'TIER' (stripped before guest sees properties)

struct ModSettings {
  HardTier tier = HardTier::kHard;

  // Progression & Economy (Host-synced)
  int mastery_exp_mult = 5;              // 1..10x (default 5x)
  int gold_mult = 2;                     // 1..10x in-stage gold drops (default 2x)
  int bonus_luck = 0;                    // 0..50 global LCK bonus (default +0)

  // Spell, Glyph & Soul Farming (Host-synced)
  int charlotte_absorb_mult = 5;         // 1..10x (default 5x, matches Shanoa)
  bool charlotte_absorb_guaranteed = false;
  int charlotte_absorb_copies = 1;       // 1..9 copies per absorb (default +1)
  int shanoa_absorb_mult = 2;            // 1..5x on top of vanilla 5x (default 2x)
  bool shanoa_absorb_guaranteed = false;
  int soma_soul_bonus = 0;               // 0..3 virtual Soul Eater Ring stacks (default +0)

  // Combat & Mobility QoL (Host-synced)
  int bonus_mp_regen = 0;                // 0..5 virtual MP regen tiers (default +0 = vanilla)
  bool charlotte_dive_kick = true;       // Always on since v3.0.11 (kept for the wire format)
  bool yoko_dive_kick = true;            // Always on since v3.0.11 (kept for the wire format)
  bool infinite_mana = false;            // Host-synced Infinite MP for all 11 characters (default OFF)
  bool god_mode = false;                 // Host-synced Invincibility + status/crush immunity (default OFF)

  // Skeleton Self-Revive / Death Rework (v3, Host-synced)
  int skeleton_revive_mode = 1;          // 0=Off (Vanilla), 1=Kill X Enemies, 2=Auto Timer, 3=Kill X or Timer
  int skeleton_revive_kills = 5;         // 1..20 kills as Skeleton to self-revive (default 5)
  int skeleton_revive_seconds = 45;      // 10..180 seconds auto-revive timer (default 45s)

  // Tech & Glitch Consistency (Host-synced)
  int chest_dupe_mode = 1;               // 0=Off (Vanilla), 1=Dupe, 2=(old Generous 1000ms, read as 1), 3=(old Always Share, read as 0)
  int chest_dupe_window_ms = 500;        // Dupe window: 100..500 ms (wire v11 byte [27] = ms / 10)
  int boss_chest_sync_mode = 1;          // 0=Off (Vanilla 1 drop), 1=Classic (500ms), 2=Generous (1000ms)
  int tech_fps_mode = 1;                 // 0=Off (Vanilla), 1=Classic 60 FPS Feel, 2=30 FPS Glitch Feel

  // Free Play (v8, Host-synced): the host's Free Play also unlocks every chapter / Hard mode
  // for guests, so co-op isn't held back by one player's save.
  bool free_play = false;

  // Loot Randomizer (v10, Host-synced): 0 = off, 1 = Balanced, 2 = Chaos, and its seed.
  // randomizer.cpp remaps every chest / enemy / soul drop through one seeded permutation.
  int rando_mode = 0;
  uint32_t rando_seed = 0;
  // Rare-drop pity protection (v9, Host-synced): 0=Off, 1=Gentle, 2=Strong (pity_core.h).
  int pity_mode = 1;
  // Party-size boss scaling (v12, Host-synced): 0=Off, 1=Light, 2=Standard (party_scale_core.h).
  int party_boss_scaling = 0;
  // Curses of the coming stage (v13, Host-synced): a set of curses_core.h bits. Never saved.
  uint8_t curses = 0;
  // Which characters everybody in the room has (v13, bit n - 1 = character n): the rival of the curse Hunted is one of them.
  uint16_t shared_cast = 0;
};

// Initialize persistence from <user_data_root>/mod_progress.toml and scan
// existing savedata.dat for prior Chapter 6 Hard clears.
// game_data_root (optional) is where build_mod.py ships hrmod/patch_notes.txt for the F9 card.
void Init(const std::filesystem::path& user_data_root,
          const std::filesystem::path& game_data_root = {});
void LogStatus();

// Human-readable names for UI, logs, and HUD.
const char* TierName(HardTier tier);
const char* TierTag(HardTier tier);
// The mod version this exe was built for (e.g. "3.0.11").
const char* ModVersion();

// Local player's selected tier & QoL settings (clamped to unlocked unless Free Play is on).
HardTier LocalTier();
ModSettings LocalSettings();
// Wire payload for netplay::lobby ('TIER' property, v10: [21] pity, [22] randomizer mode, [23..26] seed BE).
// v6 adds flag 0x20 (Yoko Dive Kick). Bytes [11], [15], [19] and flags 0x40 / 0x80 carried options
// removed in v3.2.2 (move speed, Underdog Kit, bonus Water of Life): sent as 0, ignored on receive.
std::vector<uint8_t> EncodeLocalModSettings();

// Effective settings actually used in-game (Host override in co-op, otherwise local).
HardTier EffectiveTier();
// The tier the stage of that chapter was loaded with (a guest's = the host's); kHard if another one was loaded last.
HardTier LoadedTier(int chapter);
ModSettings EffectiveSettings();

// Unlock queries & controls.
bool IsHardUnlockedInSave();
bool IsHardPlusUnlocked();
bool IsLegendUnlocked();
bool IsTierSelectable(HardTier tier);
bool FreePlayUnlockAll();
void SetFreePlayUnlockAll(bool enabled);
void SetSelectedTier(HardTier tier);

// Local QoL slider controls (broadcast to guests when hosting; persisted in mod_progress.toml).
int MasteryExpMultiplier();
void SetMasteryExpMultiplier(int mult);
int GoldMultiplier();
void SetGoldMultiplier(int mult);
int BonusLuck();
void SetBonusLuck(int luck);

int CharlotteAbsorbMultiplier();
void SetCharlotteAbsorbMultiplier(int mult);
bool CharlotteAbsorbGuaranteed();
void SetCharlotteAbsorbGuaranteed(bool guaranteed);
int CharlotteAbsorbCopies();
void SetCharlotteAbsorbCopies(int copies);

int ShanoaAbsorbMultiplier();
void SetShanoaAbsorbMultiplier(int mult);
bool ShanoaAbsorbGuaranteed();
void SetShanoaAbsorbGuaranteed(bool guaranteed);

int SomaSoulBonus();
void SetSomaSoulBonus(int stacks);

int BonusMpRegen();
void SetBonusMpRegen(int tiers);
int SkeletonReviveMode();
void SetSkeletonReviveMode(int mode);
int SkeletonReviveKills();
void SetSkeletonReviveKills(int kills);
int SkeletonReviveSeconds();
void SetSkeletonReviveSeconds(int seconds);
bool InfiniteMana();
void SetInfiniteMana(bool enabled);
bool GodMode();
void SetGodMode(bool enabled);
void TestChestGives(uint32_t gid);  // test bed: every chest this player opens gives this item, 0 = its own again
bool GodModeSetting();         // the host's setting alone, without the test bed's
void TestGodMode(bool on);  // test bed: this game's own player only, on top of the host's setting

int ChestDupeMode();
void SetChestDupeMode(int mode);
int RandoMode();
uint32_t RandoSeed();
void SetRando(int mode, uint32_t seed);
int BossChestSyncMode();
void SetBossChestSyncMode(int mode);
int TechFpsMode();
void SetTechFpsMode(int mode);
int PityMode();
void SetPityMode(int mode);
int PartyBossScaling();
void SetPartyBossScaling(int mode);

void ResetQolDefaults();

// Effective runtime QoL values (use host settings when guest in co-op).
int EffectiveMasteryExpMultiplier();
int EffectiveGoldMultiplier();
int EffectiveBonusLuck();
// 0 outside a Hard+/Legend stage, 1 in Hard+, 2 in Legend (the tier the current stage loaded).
int ActiveHardTierLevel();
int TierLuckBonus();   // +15 Hard+, +30 Legend
int TierSoulBonus();   // virtual Soul Eater stacks: +1 Hard+, +2 Legend
float TierEnemySpeed(); // enemy update speed: 1.15x Hard+, 1.30x Legend (enemy_speed.cpp)
int EffectiveCharlotteAbsorbMultiplier();
bool EffectiveCharlotteAbsorbGuaranteed();
int EffectiveCharlotteAbsorbCopies();
int EffectiveShanoaAbsorbMultiplier();
bool EffectiveShanoaAbsorbGuaranteed();
int EffectiveSomaSoulBonus();
int EffectiveBonusMpRegen();
bool EffectiveCharlotteDiveKick();
bool EffectiveYokoDiveKick();
int EffectiveSkeletonReviveMode();
int EffectiveSkeletonReviveKills();
int EffectiveSkeletonReviveSeconds();
bool EffectiveInfiniteMana();
bool EffectiveGodMode();
int EffectiveChestDupeMode();
// Co-op Chest Dupe window (host-synced): 100..500 ms in 10 ms steps, default 500.
constexpr int kDupeWindowMinMs = 100;
constexpr int kDupeWindowMaxMs = 500;
inline int ClampDupeWindowMs(int ms) {
  const int c = ms < kDupeWindowMinMs ? kDupeWindowMinMs : (ms > kDupeWindowMaxMs ? kDupeWindowMaxMs : ms);
  return (c + 5) / 10 * 10;
}
// Stored / received chest_dupe_mode -> 0 Off or 1 Dupe. Old 2 (Generous 1000 ms) is Dupe; old 3
// (Always Share: blue chests for the whole party, no dupe) is Off, since blue chests are no
// longer shared.
inline int NormalizeChestDupeMode(int mode) { return mode == 1 || mode == 2 ? 1 : 0; }
int ChestDupeWindowMs();
void SetChestDupeWindowMs(int ms);
int EffectiveChestDupeWindowMs();
// Loot Randomizer mode (0 off, 1 Balanced, 2 Chaos) and seed: the host's in co-op.
void EffectiveRando(int* mode, uint32_t* seed);
int EffectiveBossChestSyncMode();
int EffectiveTechFpsMode();
int EffectivePityMode();
int EffectivePartyBossScaling();
// Curses (curses_core.h): the host's in co-op. Setting them is refused in a stage, so a stage keeps the set it began with.
bool SetCurses(uint8_t set);
uint8_t EffectiveCurses();
uint16_t EffectiveSharedCast();  // see ModSettings::shared_cast
uint8_t OwnCurses();  // the ones this player has put on, also while the daily challenge has its own
// The daily challenge (menu_modes): while set, the host's (or solo player's) rules are these curses, no God Mode, no infinite MP, no
// extra MP regen, the usual revive and no party boss HP. The player's own settings stay as they are.
void SetDailyRules(std::optional<uint8_t> curses);

// HUD Tier Badge visibility preference (persisted in mod_progress.toml).
bool ShowTierHud();
void SetShowTierHud(bool show);
// Show the patch notes card once after an update (persisted in mod_progress.toml; F9 always works).
bool AutoPatchNotes();
void SetAutoPatchNotes(bool show);

// Unintrusive bottom-right "What's New" patch notes card (auto-shown once after an update,
// toggleable/dismissible anytime with F9 or from F6 > Expansion; never steals input).
void InitPatchNotesUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
void ShutdownPatchNotesUi();
void MaybeShowStartupPatchNotes();
void TogglePatchNotes();

// P2P co-op host override (applied when joining a host, cleared when leaving).
bool DecodeModSettings(const std::vector<uint8_t>& payload, ModSettings* out);
void SetHostOverride(const ModSettings& settings, std::string host_name);
void ClearHostOverride();
std::optional<HardTier> HostOverrideTier();
std::optional<ModSettings> HostOverrideSettings();
std::string HostOverrideHostName();

// Progress summary counts for F6 > Expansion tab.
int HardPlusClearedCount();
int LegendClearedCount();
uint32_t HardPlusClearedMask();
uint32_t LegendClearedMask();

// Currently loaded chapter (1..11, or 0 if none loaded yet) and in-game Hard flag.
int ActiveChapter();
bool InGameIsHard();

// Clears transient in-stage Blue Chest dupe / Boss Chest sync pointer maps between runs.
void ClearTransientChestState();
// Host: true while a boss clear must wait for the boss chest's sync window and dupe rolls.
bool ShouldHoldBossClear();
// Test bed only: makes the boss chest leave its idle state as if the boss died.
void TestForceBossDown();
// Test bed only: the boss chest's live position and state (false before it was seen this stage).
bool TestBossChest(int* x, int* y, int* state);
// A teammate pressed open on a chest (extras sideband): used to name who pressed in time.
void OnRemoteChestPress(uint32_t chest_type, int x, int y, const std::string& name);

// Compact non-interactive HUD badge (top-right corner) showing active tier.
class TierHudDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit TierHudDialog(rex::ui::ImGuiDrawer* drawer);
  bool WantsMouse() const override { return false; }

 protected:
  void OnDraw(ImGuiIO& io) override;
};

// "Expansion" tab inside the F6 Settings menu.
class ModTierTab {
 public:
  using ToggleHud = std::function<void(bool)>;
  explicit ModTierTab(ToggleHud toggle_hud = {});
  void Draw();

 private:
  ToggleHud toggle_hud_;
};

}  // namespace harmony::mod_tiers
