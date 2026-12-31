// harmonyrecomp - dev-only attack probe for the balance harness (bot_test.py scenario "balance").
//
// Inert unless the test driver is active and a script armed it. While armed it records every
// attack collider the local player (or their shots) creates: the damage the game put on it, its
// re-hit time, how many frames it lived and the area it covered around the player, plus the
// player's MP and distance moved. One line per attack is logged when the probe stops, so swing
// speed, reach and damage are the game's own numbers. Reads only; nothing here changes the game
// except TestSetChar / TestSetEquip, which edit the bot's own save in memory.

#pragma once

#include <cstdint>
#include <string>

struct PPCContext;

namespace harmony::balance_probe {

// Game thread, once per step of the local player.
void OnPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t game_player, float x, float y, float dt);
// Game thread: a hit of the local player took `hp_drop` off an enemy.
void OnLocalHit(uint32_t enemy, float hp_drop, bool lethal);

// peers: record the other players' attacks instead, as this machine plays them (no damage needed).
void Start(const std::string& label, bool peers = false);
// Logs "[probe] <label> ..." lines and disarms.
void Stop();

// Character for the next stage load (1..12, if the roster has it), and one of its 15 equipment slots (global item id).
bool TestSetChar(int char_id);
bool TestSetEquip(int char_id, int slot, uint32_t gid);
uint32_t TestEquipped(int char_id, int slot);  // global item id in a slot of the bot's own save
bool TestClearChapter(int chapter, bool hard);  // marks a chapter as beaten in this bot's save
// Logs "[gear-stats] ..." = the game's own stat block for that character wearing only `gid` in `slot`
// (0 = nothing), worked out on the game thread in a stage; the save's equipment is put back at once.
bool TestGearStats(int char_id, int slot, uint32_t gid, bool shown = false);  // shown = with what the mod adds, as a menu shows it
// In a stage, on the game thread: the local player changes one slot the way the game's own book menu does
// (gid 0 = take it off), so one stage can go through many weapons, armour sets and skills. Logs "[equip-now]".
bool TestEquipNow(int slot, uint32_t gid);
// In a stage, on the game thread: opens the grimoire's menu the way the book does once it is open, wherever the player is.
void TestOpenBook();
// Logs "[gear-now] <label> player=N ..." = the 15 items every player in the stage has on, as this machine knows them.
void TestGearNow(const std::string& label);
// While on, logs ten times a second where the player is and every collider that is not a player's: the enemies'
// bodies and attacks. Fights against any character are then worked out from it offline (balance_lab.py).
void TestArena(bool on);
// How many body boxes the enemy at that place has right now (-1 = not counted yet). Counting goes on until Off.
int TestBodyBoxes(float x, float y);
void TestLogBodies(float x, float y, int lines);  // the next so many body boxes near that spot go to the log
void TestBodyBoxesOff();
// Seconds of game time the local player has lived through: a busy PC runs the game slower than the clock on the wall.
double TestGameTime();
// Own a use-levelled skill (category 5/9/10/11, sub id) at `level` (0 = not owned, 1..9).
bool TestSetMastery(int char_id, uint32_t category, uint32_t sub_id, int level);
// The bot's gold, in its own save (0..99,999,999).
bool TestSetGold(uint32_t gold);

}  // namespace harmony::balance_probe
