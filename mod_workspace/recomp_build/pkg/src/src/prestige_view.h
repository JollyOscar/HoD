// Draws the Prestige pages: the Legend seals, what you lose and keep with the five seconds, Death cutting the orb, and the new level. In the
// game's own book and letters. Dear ImGui only, no engine: the caller says how far the player is and does what is asked, so the pages can
// be looked at without the game (tools/imgui_checks/run_prestige_view.py).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "book_canvas.h"
#include "prestige_art_core.h"

namespace harmony::prestige_page {

inline constexpr uint32_t kColours[11] = {0x808080, 0xEBF0FF, 0x46E15A, 0x1EE1CD, 0x3282FF, 0x8246FF, 0xF03CE6, 0xFFD646, 0xFF8214, 0xFF281E, 0xFF1E14};  // by level

struct Source {
  book::Art* game = nullptr;
  std::function<const game_art::Picture&(const std::string& name)> pixels;                                            // "orb-03", of mod_assets/prestige
  std::function<book::Texture(const std::string& name)> picture;                                                       // the same on the graphics card
  std::function<ImTextureID(int place, int w, int h, const std::vector<uint8_t>& rgba, bool sharp)> moving;  // a new picture in that place (0 or 1)
  prestige_art::FigureFn figure;
};

struct Live {
  int level = 0;
  uint32_t seals = 0;
  bool look_only = false;  // opened where nobody can prestige, like F6 or a stage
  enum class Reset { kNone, kAsked, kDone, kFailed } reset = Reset::kNone;
  std::string failed;  // why
};

enum class Sound { kNone, kAccept, kBack, kDenied, kHold, kDeath, kRaise, kCut, kBurst, kWords };
struct Wish {
  bool leave = false;   // close the page
  bool reset = false;   // the five seconds are over
  std::vector<Sound> sounds;
};

class Pages {
 public:
  void Open() { *this = Pages(); }
  bool Playing() const { return page_ == Page::kDeath || page_ == Page::kNew; }
  Wish Draw(const Live& live, const Source& from, ImDrawList* draw, ImVec2 screen, float dt);
  void TestJump(int page, float at) { page_ = static_cast<Page>(page), at_ = at, held_ = at, heard_ = -1, to_ = 3; }  // 0 seals 1 confirm 2 Death 3 the new level

 private:
  enum class Page { kSeals, kConfirm, kDeath, kNew };
  void Seals(book::Canvas& c, const Live& live, const Source& from, Wish& wish);
  void Confirm(book::Canvas& c, ImDrawList* draw, const Live& live, const Source& from, float dt, Wish& wish);
  void Death(ImDrawList* draw, const Source& from, ImVec2 screen, Wish& wish);
  void New(ImDrawList* draw, const Source& from, ImVec2 screen, Wish& wish);
  void Behind(ImDrawList* draw, const Source& from, ImVec2 screen, const std::vector<uint8_t>& light);
  prestige_art::Light& LightFor(ImVec2 screen);

  Page page_ = Page::kSeals;
  float at_ = 0.0f, held_ = 0.0f;  // seconds
  bool asked_ = false, let_go_ = false;
  int to_ = 0, frame_ = -1, heard_ = -1;
  std::shared_ptr<prestige_art::Light> light_;
  float light_wide_ = 0.0f;
  ImTextureID scene_{}, behind_{};
};

// An orb with its glow, its middle at `at`; high = of the orb without the glow, in pixels of the screen.
void DrawOrb(ImDrawList* draw, const Source& from, int level, ImVec2 at, float high, float alpha);
// "Frank reached Prestige 3" over the right page of the lobby's book. age and until in seconds.
void DrawMessage(ImDrawList* draw, const Source& from, ImVec2 screen, const std::string& name, int level, float age, float until);

}  // namespace harmony::prestige_page
