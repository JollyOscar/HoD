// harmonyrecomp - Expansion v3.0.0 Extras
//
// Implements all 6 squad-selected Expansion v3 systems:
//   #1  In-Game Drop Table Viewer + Live Co-op Loot Feed (P2P synced)
//   #3  Per-Character Loadout Presets (SaveManager 15-slot + slot 14 count, TOML persisted)
//   #5  Custom Character Color Palettes (NtReadFile .COL live patching + P2P synced)
//   #7  Yoko Dive Kick (in mod_tiers.cpp, host-synced)
//   #9  Skeleton Self-Revive / Death Rework (kill counter + timer)
//   #13 11-Boss Rush Gauntlet & Boss Practice Warp (P2P synced party warp & chapter chain)

#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace harmony::achievements {
struct Rush;
}

struct PPCContext;

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace harmony::extras {

// Extras sideband (port 47662) for other modules: header constants and a send to every reachable
// peer. Receivers dispatch on the type byte; types they don't know are ignored.
uint32_t ExtrasNetMagic();
uint8_t ExtrasNetWireVersion();
void BroadcastExtrasPacket(const void* data, size_t len);
void ClearLoadouts();  // Prestige: the gear of the saved loadouts is gone

// Loads persisted v3 preferences (<user_data_root>/mod_extras.toml), loadout presets
// (<user_data_root>/mod_loadouts.toml), and the build-time loot catalog
// (<game_data_root>/data/hrmod/loot_catalog.tsv).
void Init(const std::filesystem::path& user_data_root,
          const std::filesystem::path& game_data_root);
void LogStatus();

// Starts the v3 P2P virtual UDP sideband channel (port 47662: Loot Feed, Palettes, Boss Warp/Rush).
void StartNetSync();

// Initializes non-interactive floating HUD overlays (Live Loot Feed, Skeleton Revive, Boss Rush).
void InitUi(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext* app_context);
void Shutdown();

// Optional developer aid: when HRMOD_DUMP_IMAGE=<dir> is set, dumps guest memory image.
void MaybeStartImageDump();

// ---- Hooks forwarded from mod_tiers.cpp / jukebox.cpp / stage_flow.cpp ---------

// Called from HookNtReadFile whenever a playable character .COL file (char_id 1..11) is read.
// Patches pal[0..7] in-place for local player & any synced co-op peers before GPU upload.
void OnPlayerColRead(int char_id, uint64_t file_offset, uint8_t* buf, uint32_t bytes_read);

// Player sprite sheets (.CSR in data/opd/player/<char>/): the char id (1..11) of a sheet path, or
// 0. OnPlayerCsrRead retouches the pixels in place when a palette skin with a sheet fx is in use
// for that character (yours, or a co-op peer's synced one); see skin_fx.h.
int IdentifyPlayerCsrCharId(const std::string& path);
void OnPlayerCsrRead(int char_id, uint64_t file_offset, uint8_t* buf, uint32_t bytes_read);

// Called from sub_82459050 when the local player receives an in-stage item drop (lr == 0x8246112C)
// or absorbs a spell/glyph (lr == 0x8244BA5C).
// Chest sync: tell the party this player pressed open on a chest (type, position).
void BroadcastChestPress(uint32_t chest_type, int x, int y);
// The boss went down: a skeleton (dead) local player is revived so they get the boss chest.
void RequestBossDownRevive();
void OnLocalItemObtained(uint32_t global_item_id, uint32_t count, bool is_absorb);

// Called from sub_82446AD8 on the game thread every frame for the local active player.
// Drives Skeleton Self-Revive and Boss Practice Warp / Boss Rush auto-warp.
void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t game_player, uint32_t player_dll,
                       float dt);

// Called every frame from sub_825994D0 (UpdateBGM) in BOTH menus and stages.
// Drives queued Loadout Preset validation (sub_82224DD0), Boss Rush chapter timer/splits,
// and periodic P2P palette/rush heartbeats.
void OnMainLoopTick(PPCContext& ctx, uint8_t* base);
// Palette texture built for a palette object (hook on sub_82615BE8 inside sub_823CBD10).
void OnPaletteTextureCreated(uint32_t palobj, uint32_t handle);

// Called by stage_flow when a new stage begins or ends so transient per-stage counters reset.
void OnStageLifecycleEvent(int event_type, int chapter, bool is_hard, int end_reason);

// ---- Modular F6 Menu Tabs ------------------------------------------------------

class LootTab {
 public:
  void Draw();          // drop tables, wishlist, loot history
  void DrawBossRush();  // what only a Boss Rush gives
};

class BuildsTab {
 public:
  void Draw();
};

// F6 > Gameplay (mod_tiers.cpp): the insides of two of its sections.
void DrawBossRushSection();  // route, difficulty, start / stop, Endless, bests
void DrawBossWarpSection();  // under Practice

// The colour palettes of every character: a tab of BuildsTab and of the main menu's Customization page.
void DrawPaletteEditor();

// Quick hotkey actions
void WarpToBossHotkey();

// Game thread, once a boss chest has given its own item: the local player's roll for this chapter's
// Boss Rush exclusive (rush_loot_core.h). Global item id to give on top, 0 = nothing.
uint32_t RollBossRushExclusive();
bool BossRushRunning();  // or Endless, the host's included

// For the Boss Rush and Endless rows of chapter select (menu_modes.cpp). Tiers 0 Normal .. 3 Legend.
std::pair<int, int> RushRoute();  // first and last chapter set in F6
struct RushBest {
  uint32_t boss_rush_ms = 0;  // 0 = none, or not one of the routes a best is kept for
  int endless_bosses = 0;
};
RushBest BestRun(int start_ch, int end_ch, int tier);
harmony::achievements::Rush RushNow();  // the run this player is in, their own or the host's
std::vector<uint32_t> PlusItems();      // global ids of every +1 and +2 weapon and armour
bool HasSorin();                        // this install has Sorin (the game's roster lists character 12)
bool HasRafe();                         // the same for Rafe, 13
// The game is loading `first_ch` on `tier`, as the player picked in its menus: a run begins with it.
void BeginRushFromMenu(bool endless, int first_ch, int start_ch, int end_ch, int tier);

// Dev test driver (testbot.cpp, only while HRMOD_TEST_SCRIPT is set). Same code paths as the
// F6 buttons: a local warp to (x, y), the party boss warp, and the Boss Rush start button.
void TestAdjustHp(float delta);
void TestEat(uint32_t gid);  // the effect of a consumable (global item id) on the local player, through the game's own call
void TestSetStatus(int id, float secs);  // the game's own status effect (poison, curse, stone, ...) on the local player
// The wishlist of F6 > Collection > Loot (catalog type, id). Setting saves mod_extras.toml and returns how many are on the list.
size_t SetWished(int item_type, int item_id, bool on);
bool IsWished(int item_type, int item_id);
void TestRoster(int select_id);  // dev: log the game's roster; select_id > 0 also picks that character
bool OutfitHasCustomColours(int char_id, int outfit);  // someone in the room recoloured this outfit (0..7)
void TestOutfit(int char_id, int slot);  // dev: the outfit colour (0..7) this bot plays a character in
void TestPaletteScan(int char_id);  // dev: log where guest memory holds that character's palettes
void TestRequestWarp(float x, float y, const std::string& label);
void WarpToBoss(int chapter);  // this player only (practice)
bool TestBossWarp(int chapter, bool outside_door, float sink_px = 0.0f);
bool TestStartBossRush(int start_ch, int end_ch, int tier_mode, bool endless = false, int start_wave = 1);
// F6 "Stop" (an Endless run ends with its scoreboard); returns the toast.
std::string TestStopBossRush();
// One line: the Boss Rush / Endless state and the scoreboard so far.
std::string TestDescribeRush();
// Last local player position; false when not in a stage (or older than 1 s).
bool TestLocalPlayerPos(float* x, float* y);
// Owned count of an inventory item (global item id), -1 when unreadable.
int TestOwnedCount(uint32_t global_item_id);
// Queues a Sell Extras run (keep >= 2 of each; seed = first give 9 of a few test items and,
// when gold >= 0, set gold to it).
// Returns the done counter before the run; TestSellDoneSeq() moves past it when finished.
uint32_t TestSellExtras(int keep, bool seed, int64_t gold = -1);
// Adds `count` of global item ids first..last to the save on the next preparations-screen frame.
void TestGiveItems(uint32_t first_gid, uint32_t last_gid, int count);
uint32_t TestSellDoneSeq();
// True while a Make preparations screen (Single Player prep, co-op lobby) is up.
bool TestSellMenuOpen();
// Guest address of this client's own player object (0 before the first stage tick).
uint32_t TestLocalPlayer();
// "type:id name" of a global item id (type 1 = gold).
std::string TestDescribeItem(uint32_t global_item_id);
// Global item id of (item type, local id), 0 if out of range; and back ({0, 0} for 0).
uint32_t ItemGlobalId(int item_type, int local_id);
std::pair<int, int> ItemFromGlobalId(uint32_t global_item_id);
// Cycles the loot feed / lobby Party Loot panel between all players and each player.
void CycleLootFeedPlayerHotkey();
// Sell Extras (F12 by default; F4 is the SDK settings overlay): on the Make preparations screen (Single Player / co-op lobby), first press arms, second press within 5 s sells.
void SellExtrasHotkey();
// Called from the prep screens' update on the game thread: page 40 Single Player, 12/13 co-op host/guest lobby.
void OnSellMenuTick(PPCContext& ctx, uint8_t* base, int page);

// Item facts for pity protection (pity.cpp), any thread: global item category (1 gold,
// 3 weapon ... 13 consumable), rarity stars from the loot catalog (0 = not in it), copies the
// local save owns (-1 unreadable), the active character (1..11, 0 unknown) and display name.
int ItemCategory(uint32_t global_item_id);
int ItemStars(uint32_t global_item_id);
int OwnedCount(uint32_t global_item_id);
int ActiveCharId();
// The played character's standing sprite in the colours they wear, for previews. `rgb` = w x h pixels, 0 = empty.
// False when that character's files are missing. Any thread.
struct StandingPicture {
  int w = 0, h = 0;
  std::vector<uint32_t> rgb;
};
bool GetStandingPicture(double seconds, StandingPicture* out);
std::string ItemName(uint32_t global_item_id);

// The loadout presets of F6 > Character for book_loadouts.cpp.
struct SavedLoadout {
  std::string name;
  std::array<uint32_t, 15> slots{};  // global item ids
  int slot14_qty = 0;
  std::array<std::string, 15> items;  // their names
};
std::vector<SavedLoadout> SavedLoadouts(int char_id);
const char* CharacterName(int char_id);

// F6 > HUD tab: on/off checkboxes for the extras overlays (boss HP bar, MVP card, loot feed,
// lobby loot panel, Boss Rush timer, skeleton revive, Quick Farm banner). UI thread.
void DrawHudToggles();
// Writes mod_extras.toml after another file of the mod changed one of its settings. Not while E() is locked.
void SaveSettings();

}  // namespace harmony::extras
