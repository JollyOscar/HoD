// The game's twelve achievements and the mod's own (list and rules: achievements_core.h). Nothing goes to Xbox Live:
// what is unlocked is kept in <user_data>/mod_achievements.toml, for this player only, and nothing is host-synced.
//
// The game's own are caught where it unlocks them (sub_82227480). Its names, texts and pictures are read from the
// player's own game files while it runs. The mod's are worked out once a second from the save, the cards and a small
// record of cleared chapters, per character too. Runs with God Mode on don't add to that record.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include <imgui.h>

#include "achievements_core.h"

struct PPCContext;
namespace rex::ui {
class ImmediateDrawer;
}

namespace harmony::achievements {

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root);
void InitUi(rex::ui::ImmediateDrawer* drawer);  // for the game's pictures; without it ours are drawn
void Shutdown();

bool Has(Id id);  // any thread
// This aura's own achievement is done (all cards unlock every aura too: card_aura.cpp).
bool UnlocksAura(int aura);

// ---- Game thread
void OnMainLoopTick(PPCContext& ctx, uint8_t* base);
void OnStageStarted(int tier);  // 0 Normal .. 3 Legend
struct StageEnd {
  int chapter = 0;  // 0 = Survival
  int tier = 0, character = 0, deaths = 0, heals = 0;
  uint32_t ms = 0;
  bool cleared = false, ended_by_mod = false;
};
void OnStageEnded(const StageEnd& end);
void OnBossWarp();                   // the mod moves the player to a boss
void OnBossDownAmongSkeletons();     // a boss has died while the rest of the party were skeletons
void OnBossDown(uint32_t enemy);     // the game has counted a boss as beaten (cards.cpp's kill count hook)
// Each character's own (hero_achievements_core.h). All but OnAttack tell of the local player only, or sort that out.
void OnCast(uint32_t request_kind, uint32_t id);                  // the local player asked for a skill (sub_8244CA98)
void OnSkillHit(uint32_t attacker, uint32_t kind, uint32_t id);   // a hit gives a skill experience (sub_8245D008)
void OnAttack(uint32_t enemy, bool mine);                         // an enemy is being hit by a player
void OnHurt();                                                    // the local player lost HP
void OnKill(uint32_t enemy, bool boss);                           // the game has counted an enemy as beaten
// Sorin's own (sorin_moves.cpp, only for the local Sorin and his own moves)
void OnSorinDraw(bool perfect);      // a quickdraw was let go
void OnSorinPerfectHit(uint32_t enemy);  // every cut of a perfect draw that lands, also the one that kills a boss
void OnSorinPerfectLanded();         // a cut of that perfect draw went into an enemy: once per draw
void OnSorinHurt();                  // a hit hurt him
void OnSorinSwing();                 // the game's own sword swing began

// ---- UI thread
struct Row {  // one line of the lists
  const Info* info = nullptr;
  std::string name, goal, date, progress;  // date empty = locked
  float part = 0.0f;                       // of the progress, 0..1
};
Row RowOf(Id id);
bool Listed(Id id);  // Sorin's rows only where this install has him, or once earned
void DrawIcon(ImDrawList* draw, Id id, ImVec2 at, float size, bool locked);
void DrawPanel();  // the whole list: F6 tab and the main menu's page
void Draw();       // the pop-up

bool PopupEnabled();
void SetPopupEnabled(bool on);
bool SoundEnabled();
void SetSoundEnabled(bool on);
void ShowTestPopup();

// Test driver only.
void TestUnlock(const std::string& key);
std::string TestDescribe();

}  // namespace harmony::achievements
