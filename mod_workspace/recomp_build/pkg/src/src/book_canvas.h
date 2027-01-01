// Draws an open book like the game's own menus: its paper, letters, pen, buttons and pictures, all read from the player's
// game files (game_art_core.h). Dear ImGui only, no engine: the caller says how to read a file and how to make a texture.
//
// Everything is placed in the game's 1280 x 720 units. The pages of the game's book lie a little bent; Finish() bends what
// was drawn since Begin() in the same way.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "game_art_core.h"

namespace harmony::book {

struct Texture {
  ImTextureID id{};
  float w = 0.0f, h = 0.0f;
  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;  // the part that isn't empty, in pixels
  explicit operator bool() const { return w > 0.0f; }
};

enum class Face { kTitle, kText, kSmall, kButtons, kCount };

// The game's pictures, each read once, when it is first shown.
class Art {
 public:
  std::function<game_art::Bytes(const std::string& path)> read;  // "menu/book00.dds": below the game's or a DLC's data folder
  std::function<ImTextureID(const game_art::Picture&, bool sharp)> make;

  // Or one picture of an animation file: "boss/X/P_X.OPD#5|boss/X/C_X.COL" (its sheets lie beside it).
  const Texture& Get(const std::string& path, bool sharp = false);
  // For lists: null while the picture has to wait for one of the next frames, so that many new ones at once don't hold up the game.
  const Texture* Soon(const std::string& path, bool sharp = false);
  double ms_per_frame = 0.0;  // how long Soon may read in one frame; 0 = no limit
  void NextFrame() { spent_ms_ = 0.0; }
  const Texture& Sprite(const std::string& csr, const std::string& col, int row, int x, int y, int w, int h);
  struct Letters {
    game_art::Font font;
    Texture texture;
  };
  // crisp = for letters drawn larger than the game's own: their picture that many times as fine, with firm edges.
  const Letters& Font(Face face, int crisp = 1);
  void Clear() { textures_.clear(), fonts_.clear(), arc_.clear(), arc_read_ = false; }

 private:
  Texture Make(const game_art::Picture& picture, bool sharp);
  std::map<std::string, Texture> textures_;
  std::map<std::pair<Face, int>, Letters> fonts_;
  game_art::Bytes arc_;
  bool arc_read_ = false;
  double spent_ms_ = 0.0;
};

struct Box {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
  bool Has(ImVec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
};
constexpr float kWide = 1280.0f, kHigh = 720.0f;
constexpr float kSpine = 640.0f, kPageW = 556.0f, kPageTop = 8.0f, kPageH = 704.0f;
constexpr Box kLeftPage{kSpine - kPageW, kPageTop, kPageW, kPageH}, kRightPage{kSpine, kPageTop, kPageW, kPageH};
// Where text goes on them.
constexpr Box kLeftText{124.0f, 46.0f, 474.0f, 606.0f}, kRightText{686.0f, 46.0f, 474.0f, 606.0f};

constexpr ImU32 kInk = IM_COL32(26, 16, 10, 255), kPale = IM_COL32(84, 54, 34, 255), kRed = IM_COL32(214, 16, 16, 255), kFaint = IM_COL32(60, 38, 24, 120);

// Where the open book lies. The database fills the screen with it; the game's own menus have it smaller, right of the players' cards.
struct Place {
  float spine = kSpine, width = kPageW, top = kPageTop, high = kPageH;  // width = of one page
  float bend = 0.03f;  // how much taller its middle is
  float (*shift)(float x) = nullptr;  // how far what is printed on it lies from where a flat page has it
};

class Canvas {
 public:
  Canvas(Art& art, ImDrawList* draw, ImVec2 screen, const Place& place = {});
  void Finish();
  void Skip() { first_ = draw_->VtxBuffer.Size; }  // what was drawn since by others is in place already
  void Book();   // the table and the two empty pages
  void Pages();  // the pages alone

  float Width(Face face, float size, std::string_view text) const;
  // As the game's smaller book has them: closer together (pixels of the font), and without the light edge.
  void Tight(float closer) { closer_ = closer, edge_ = false; }
  void LightEdge(bool on) { edge_ = on; }
  // Sharp letters without the light edge, and the game's own coloured buttons.
  void Crisp();
  // size = height of a line. Returns the width.
  float Text(Face face, float size, float x, float y, std::string_view text, ImU32 colour = kInk, float align = 0.0f);
  // Narrower letters if it doesn't fit, never cut off.
  void Fitted(Face face, float size, float x, float y, float width, std::string_view text, ImU32 colour = kInk, float align = 0.0f);
  std::vector<std::string> Wrap(Face face, float size, float width, std::string_view text) const;

  // from = the part of the picture in pixels; w = 0: all of it.
  void Image(const Texture& texture, Box at, Box from = {}, ImU32 colour = IM_COL32_WHITE);
  void Icon(const std::string& sheet, int cell, float x, float y, float size);
  void Line(float x0, float y0, float x1, float y1, float thick = 1.2f, ImU32 colour = kInk);
  void Fill(Box at, ImU32 colour);
  void Frame(Box at);  // a thick line and a thin one inside it
  void Star(float x, float y, float r, ImU32 colour);
  // The pen the game points with; its tip is at x, y.
  void Pen(float x, float y);
  // A button as the game shows it (A, B, X, Y, or L / R for the bumpers, + for the directional pad). Returns the width.
  float Button(char button, float x, float y, float size, bool on = true);
  float Bar(Box at, float from, float to);  // the scroll bar of bone; returns the middle of the skull

  ImVec2 Mouse() const;  // in units, on the bent page
  Art& art() { return art_; }

 private:
  float Bend(float x) const;
  Art& art_;
  ImDrawList* draw_;
  Place place_;
  float closer_ = 0.0f;
  bool edge_ = true;
  int crisp_ = 0;  // how many times as fine, 0 = the game's own letters
  float scale_, left_, top_;
  int first_;
};

}  // namespace harmony::book
