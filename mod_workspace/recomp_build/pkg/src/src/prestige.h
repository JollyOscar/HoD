// Prestige in the game: the level and the Legend seals, the reset of the save, what the others in the room are told, and the bonuses.
// The rules and numbers are in prestige_core.h, the pages in prestige_page.h, the menu rows in prestige_rows.h.
//
// Everything counts for the local player's own characters only. Every client works out its own player's stats and drops.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct PPCContext;

namespace harmony::prestige {

// After mod_tiers, extras and the save folder are set up. Finishes a reset that was cut short.
void Init(const std::filesystem::path& user_data_root);

// Any thread
int Level();
uint32_t Seals();
int LuckNow();

// ---- Stages (game thread) ----
void OnStageStarted();
void OnBossWarp();
// The boss is down: shows the seal on the results if this clear earns one.
void OnStageEnded(int chapter, bool legend_clear);
// The game saves after a chapter that was beaten on Legend: writes the seal.
void OnLegendClear(int chapter);
int StampedNow();  // any thread: the chapter that got its seal in this stage, 0 = none

// ---- The reset ----
enum class Reset { kNone, kAsked, kDone, kFailed };
void Ask();              // any thread; the game thread does it within a frame or two
Reset State();           // kDone and kFailed stay until the next Ask or Forget
std::string WhyFailed();
void Forget();
void OnMainLoopTick(PPCContext& ctx, uint8_t* base);

// ---- The room ----
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);
int LevelOf(uint32_t vip);  // of a player in the room, 0 = none or not known
inline constexpr double kMessageFor = 7.0;  // seconds
struct Message {
  std::string name;
  int level = 0;
  double age = -1.0;  // seconds, less than 0 = there is none
};
Message FriendMessage();
// Host's lobby page, every step: somebody lost their chapters, so the room may only pick what everybody has.
void OnHostLobby(PPCContext& ctx, uint8_t* base, uint32_t lobby);

// ---- Stats (game thread) ----
// What the gear of a character in a stage adds up to, before the player gets it.
void RaiseGear(const PPCContext& ctx, uint8_t* base, uint32_t character_index, uint32_t totals);
// A character's stats in a menu were worked out into `out`. True: work them out again, then call MenuStatsDone.
bool MenuStats(uint32_t out);
void MenuStatsDone();

// ---- Test bed ----
void TestSet(int level, uint32_t seals);
void TestForgetWarp();  // the bots only get to a boss by warping
std::string TestDescribe();

}  // namespace harmony::prestige
