// Party damage meter + MVP card (v3 extras).
//
// Each client counts only its OWN player's damage, so nothing is counted twice and no remote
// player has to be identified locally:
//   * the enemy hit handlers (sub_82246DF0 generic, sub_8229CEB8, sub_822BB528, sub_824F97A8) are
//     wrapped so we know which enemy is being hit; inside them the game calls
//     sub_8245F3C8(f1 dmg, r4 attack handle), and the attack handle is turned into the
//     responsible player(s) the way sub_8245F328 does (player, shot owner at +164, dual crush
//     owners at +164/+168);
//   * the boss HP bar's per-frame HP read (boss_hud.cpp) then attributes every HP drop of that
//     enemy to its last attacker(s); damage some enemies apply later in their own update (the
//     +576 pending-damage pattern) is covered the same way.
// Totals go to the party on the extras sideband (port 47662, packet type 7) every 2 s and when
// the boss goes down; old builds ignore the packet type. Nothing gameplay-related changes, so
// this is not host-synced.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct ImGuiIO;

namespace harmony::damage_meter {

// Settings (persisted by mod_extras in its extras TOML).
bool CardEnabled();
void SetCardEnabled(bool on);
bool ShareEnabled();
void SetShareEnabled(bool on);
bool Wanted();  // enemy HP reads needed for the meter (in a stage, meter on or test driver)

// Game thread: the local player's world object (OnLocalPlayerTick's game_player).
void SetLocalPlayer(uint32_t game_player);

// Game thread, from boss_hud's per-frame enemy HP read.
void OnStageReset(int chapter);
// max_hp: the enemy's max HP now (a jump back to full = a new enemy or boss form, counted afresh).
void OnEnemyHp(uint32_t obj, float prev_hp, float hp, bool is_boss, float max_hp);
void OnBossDown(int chapter, const std::string& boss_name, float boss_max_hp);

// Game thread or UI: periodic broadcast (call often; it rate-limits itself).
void Tick();

// Extras sideband: a type-7 packet arrived (full packet, header included).
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);  // from_vip: the sender (rows are keyed by it)

// ImGui thread: the MVP card after a boss goes down.
void Draw(ImGuiIO& io);

// Damage dealt this stage by one player (vip 0 = this client), for run_stats' log and card.
struct DealtTotals {
  float boss_damage = 0.0f, total_damage = 0.0f;
  int kills = 0;
};
bool LookupDealt(uint32_t vip, DealtTotals* out);
// First boss hit -> boss down of the last boss kill (0 = none this stage).
uint32_t FightMs();
// The boss went down this stage (the MVP card was shown, or would have been with the card on).
bool BossDownSeen();

// The player behind an attack (their shot's owner, the one who started a dual crush), or 0.
uint32_t AttackOwner(uint8_t* base, uint32_t attack_handle);
// The same, but 0 for a dual crush.
uint32_t SoloAttackOwner(uint8_t* base, uint32_t attack_handle);

// Test bed.
std::string DescribeForTest();
bool TestIsLocalAttack(uint8_t* base, uint32_t attack_handle);  // the local player, or a shot of theirs
// dev only: the same for another player's attack, as this machine plays it.
bool TestIsPeerAttack(uint8_t* base, uint32_t attack_handle);

}  // namespace harmony::damage_meter
