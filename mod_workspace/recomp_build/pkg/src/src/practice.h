// The practice room: a row on chapter select (menu_modes) that starts an ordinary solo stage, right at its boss, who can't be beaten.
// Its options page: X on that row (curses_page). Solo only, so nothing of it is sent.
//
// Nothing of a practice fight is kept: the game's save data is copied when the stage begins to load and put back when it ends,
// before the game writes it; the mod's own records (cards, achievements, stage log, pity, loot history) ask Active().
#pragma once

#include <cstdint>
#include <string>

#include "practice_core.h"

struct ImGuiIO;

namespace harmony::practice {

// Any thread
Options Get();
void Set(const Options& options);
void SetPicked(int chapter);  // picked on chapter select (the options' switches count from here on), 0 = no longer
bool Picked();
bool Active();  // from the loading of a practice stage until the player is back in the menus

// Game thread. The scene of a stage: before and after each of its steps; `running` = the stage is being played, `over` = it ended.
void OnSceneStep(uint8_t* base, int chapter, bool running, bool over);
void OnSceneStepped(uint8_t* base, bool over);
void OnResults(uint8_t* base);  // before each step of the results page, which writes the save
void OnMenus(uint8_t* base);    // the solo preparation screen or the main menu is there: practice is over

bool KeepsHp(bool last_form);  // this form of the boss gets its HP back
float EnemyClock();
void OnBossDamage(float damage);  // the player's own

void Draw(ImGuiIO& io);

// Test driver: the save data as it is now is remembered (mark), or how many bytes of it are different since then.
std::string TestSave(uint8_t* base, bool mark);
std::string TestDescribe();

}  // namespace harmony::practice
