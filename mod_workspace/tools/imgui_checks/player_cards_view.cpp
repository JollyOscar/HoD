// The player cards (src/player_cards_view.cpp) drawn by the real Dear ImGui, headless, and the lobby's picture read by
// src/player_cards_core.h. run_player_cards_view.py compiles and runs it: art folder, output folder, [--install folder], [--lobby picture.ppm].
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "player_cards_view.h"
#include "png_core.h"
#include "soft_render.h"

namespace pc = harmony::player_cards;
namespace fs = std::filesystem;

namespace {

int g_failed = 0;
void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
  g_failed += ok ? 0 : 1;
}

std::vector<uint8_t> ReadAll(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

struct Rgbx {
  int w = 0, h = 0;
  std::vector<uint8_t> px;
};
Rgbx ReadPpm(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::string magic;
  Rgbx out;
  int most = 0;
  in >> magic >> out.w >> out.h >> most;
  in.get();
  std::vector<uint8_t> rgb(static_cast<size_t>(out.w * out.h * 3));
  in.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
  for (size_t i = 0; i < rgb.size(); i += 3) out.px.insert(out.px.end(), {rgb[i], rgb[i + 1], rgb[i + 2], 0});
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path art_dir = argv[1], out = argv[2];
  fs::path install, lobby;
  for (int i = 3; i + 1 < argc; i += 2) (std::strcmp(argv[i], "--install") == 0 ? install : lobby) = argv[i + 1];

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasVtxOffset;
  unsigned char* pixels = nullptr;
  int fw = 0, fh = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &fw, &fh);

  std::vector<std::unique_ptr<Sheet>> sheets;
  const auto texture = [&](int w, int h, std::vector<uint8_t> rgba, bool sharp) {
    harmony::game_art::Picture p;
    p.w = w, p.h = h, p.rgba = std::move(rgba);
    sheets.push_back(std::make_unique<Sheet>(Sheet{std::move(p), sharp}));
    return reinterpret_cast<ImTextureID>(sheets.back().get());
  };
  std::map<int, ImTextureID> art[2];
  std::map<int, harmony::png::Picture> pictures;
  int read = 0;
  for (const pc::Card& c : pc::kCards) {
    const auto bytes = ReadAll(art_dir / (std::string(c.file) + ".png"));
    const auto p = harmony::png::Read(bytes.data(), bytes.size());
    if (p.w != 213u || p.h != 84u) continue;
    pictures[c.id] = p;
    for (const int sharp : {0, 1}) art[sharp][c.id] = texture(static_cast<int>(p.w), static_cast<int>(p.h), p.rgba, sharp != 0);
    ++read;
  }
  Check(read == pc::kCardCount, std::to_string(read) + " of " + std::to_string(pc::kCardCount) + " pictures read, 213 x 84 each");

  // The Prestige cards that are drawings: the first of the 4 x 6 pictures on each sheet
  for (const pc::Card& c : pc::kPrestigeCards) {
    const std::string n = (c.level < 10 ? "0" : "") + std::to_string(c.level);
    const auto bytes = ReadAll(art_dir.parent_path() / "prestige" / ("card-" + n + ".png"));
    if (bytes.empty()) continue;  // made from the player's own files in the game
    const auto p = harmony::png::Read(bytes.data(), bytes.size());
    Check(p.w == 852u && p.h == 504u, std::string(c.name) + ": 24 pictures of 213 x 84");
    art[0][c.id] = texture(static_cast<int>(p.w), static_cast<int>(p.h), p.rgba, false);
  }
  const auto card_at = [](int index) { return index == 0 ? 0 : index <= pc::kCardCount ? int{pc::kCards[index - 1].id} : int{pc::kPrestigeCards[index - 1 - pc::kCardCount].id}; };
  constexpr int kAll = 1 + pc::kCardCount + pc::kPrestigeCount;

  harmony::book::Art game;
  game.read = [&](const std::string& path) { return install.empty() ? harmony::game_art::Bytes{} : ReadAll(install / "game/assets/data" / path); };
  game.make = [&](const harmony::game_art::Picture& p, bool sharp) { return texture(p.w, p.h, p.rgba, sharp); };

  // ---- The tab
  pc::Tab tab;
  tab.name = "Player";
  tab.hero = "Getsu Fuma";
  using Id = harmony::achievements::Id;
  tab.has = [](Id id) { return harmony::achievements::Index(id) % 3 != 0; };
  tab.goal = [](Id id) {
    const auto& info = harmony::achievements::Of(id);
    return pc::Tab::Goal{info.name, info.goal, info.unit ? "640,000 of 1,000,000 " + std::string(info.unit) : "", 0.64f};
  };
  tab.art = [&](const pc::Card& c) { return c.level == 0 ? pc::Picture{art[0][c.id]} : pc::Picture{art[0][c.id], {0.0f, 0.0f}, {0.25f, 1.0f / 6.0f}}; };
  tab.prestige = 4;
  int orbs = 0, asked = 0;
  tab.orb = [&](ImDrawList*, int, ImVec2, float) { ++orbs; };
  tab.seals = [&] { ++asked; };
  tab.game = &game;
  std::vector<uint8_t> man(16 * 44 * 4);
  for (int y = 0; y < 44; ++y) {
    for (int x = 8 - (y < 10 ? 4 : 7); x < 8 + (y < 10 ? 4 : 7); ++x) {
      uint8_t* p = &man[static_cast<size_t>((y * 16 + x) * 4)];
      p[0] = 150, p[1] = 24, p[2] = 30, p[3] = 255;
    }
  }
  tab.figure = texture(16, 44, man, true);
  tab.figure_size = {16.0f, 44.0f};
  tab.choice.card = 9;

  float content = 0.0f, scroll = 0.0f;
  const auto frame = [&](ImVec2 size, ImVec2 window, float scale, const std::string& picture) {
    io.DisplaySize = size;
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(window);
    ImGui::Begin("tab", nullptr, ImGuiWindowFlags_NoDecoration & ~ImGuiWindowFlags_NoScrollbar);
    ImGui::SetWindowFontScale(scale);
    if (scroll >= 0.0f) ImGui::SetScrollY(scroll);
    pc::DrawTab(tab);
    content = ImGui::GetCursorPosY();
    ImGui::End();
    ImGui::Render();
    if (picture.empty()) return;
    Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
    p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.1f);
    p.Draw(ImGui::GetDrawData(), io.Fonts->TexData);
    p.Save(out / (picture + ".ppm"));
  };
  struct Size {
    const char* name;
    ImVec2 window;
    float scale;
  };
  // Customization in a 1440p and a 720p window, F6 as it opens and at its smallest
  for (const Size& s : {Size{"big", {1912.0f, 1130.0f}, 3.0f}, Size{"small", {940.0f, 560.0f}, 1.0f}, Size{"f6", {678.0f, 530.0f}, 1.0f}, Size{"tiny", {374.0f, 260.0f}, 1.0f}}) {
    scroll = 0.0f;
    for (int i = 0; i < 3; ++i) frame(s.window, s.window, s.scale, "");
    frame(s.window, s.window, s.scale, std::string("tab_") + s.name);
    // Every triangle inside the window's width: nothing is cut off at the right edge
    float right = 0.0f;
    for (const ImDrawList* l : ImGui::GetDrawData()->CmdLists) {
      for (const ImDrawVert& v : l->VtxBuffer) right = std::max(right, v.pos.x);
    }
    Check(right <= s.window.x + 1.5f, std::string(s.name) + ": nothing reaches past the right edge (" + std::to_string(static_cast<int>(right)) + " of " + std::to_string(static_cast<int>(s.window.x)) + ")");
    scroll = 1.0e6f;
    for (int i = 0; i < 2; ++i) frame(s.window, s.window, s.scale, "");
    frame(s.window, s.window, s.scale, std::string("tab_") + s.name + "_end");
  }

  // ---- Its buttons, by mouse: an unlocked card is put on, a locked one only looked at
  const ImVec2 win{940.0f, 1900.0f};
  scroll = 0.0f;
  const auto click = [&](int index) {
    frame(win, win, 1.0f, "");
    frame(win, win, 1.0f, "");
    ImGuiWindow* w = ImGui::FindWindowByName("tab");
    // As DrawTab lays them out: found by asking Dear ImGui what is under each place
    for (float y = 100.0f; y < win.y; y += 10.0f) {
      for (float x = 10.0f; x < win.x - 20.0f; x += 40.0f) {
        io.AddMousePosEvent(x, y);
        frame(win, win, 1.0f, "");
        const int id = card_at(index);
        const ImGuiID want = ImHashStr("##card", 0, ImHashData(&id, sizeof(id), w->ID));
        if (ImGui::GetCurrentContext()->HoveredId != want) continue;
        io.AddMouseButtonEvent(0, true);
        frame(win, win, 1.0f, "");
        io.AddMouseButtonEvent(0, false);
        frame(win, win, 1.0f, "");
        return true;
      }
    }
    return false;
  };
  tab.choice = {};
  int right_ones = 0;
  for (int i = 0; i < kAll; ++i) {
    const int before = tab.choice.card, id = card_at(i);
    tab.choice.on = false;
    if (!click(i)) continue;
    const bool open = pc::Unlocked(id, tab.has, tab.prestige);
    right_ones += tab.choice.card == (open ? id : before) && tab.choice.on == open;
  }
  Check(right_ones == kAll, std::to_string(right_ones) + " of " + std::to_string(kAll) + " cards answer a click as they should");
  Check(orbs > 0 && asked == 0, "the Prestige cards show their orbs");

  // ---- By controller, from the card that was clicked last: one to the left and up into the last whole row of the others, A puts it on
  io.AddMousePosEvent(-1.0f, -1.0f);
  tab.choice = {};
  tab.has = [](Id) { return true; };
  scroll = -1.0f;
  const auto tap = [&](ImGuiKey key) {
    io.AddKeyEvent(key, true);
    frame(win, win, 1.0f, "");
    io.AddKeyEvent(key, false);
    for (int i = 0; i < 3; ++i) frame(win, win, 1.0f, "");
  };
  for (const ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadFaceDown}) tap(k);
  Check(tab.choice.card == 38, "a card is put on with the controller (card " + std::to_string(tab.choice.card) + ")");

  // ---- The lobby
  if (!lobby.empty()) {
    const Rgbx shot = ReadPpm(lobby);
    const pc::Pixels px{shot.px.data(), shot.w, shot.h, static_cast<size_t>(shot.w) * 4u};
    const pc::Box area{0.0f, 0.0f, static_cast<float>(shot.w), static_cast<float>(shot.h)};
    const pc::Seen seen = pc::Look(px, area, 0);
    Check(seen.up, std::string("the player's card is found in the lobby's picture (") + (seen.online ? "online" : "offline") + (seen.box_empty ? ", empty box)" : ")"));
    for (int row = 1; row < pc::kRows; ++row) Check(!pc::Look(px, area, row).up, "place " + std::to_string(row + 1) + " is empty");
    const float k = static_cast<float>(shot.w) / 1280.0f;
    Picture p{shot.w, shot.h, std::vector<float>(static_cast<size_t>(shot.w * shot.h * 3))};
    for (size_t i = 0; i < p.rgb.size(); ++i) p.rgb[i] = static_cast<float>(shot.px[i / 3 * 4 + i % 3]) / 255.0f;  // each style covers the last one
    for (const pc::Card& c : pc::kCards) {
      if (!seen.up) break;
      io.DisplaySize = {static_cast<float>(shot.w), static_cast<float>(shot.h)};
      ImGui::NewFrame();
      pc::OverGame o;
      o.card = &c;
      o.art = {art[1][c.id]};
      o.letters = texture(seen.w, seen.h, pc::Paint(seen, c, pictures[c.id].rgba.data(), static_cast<int>(pictures[c.id].w), static_cast<int>(pictures[c.id].h)), false);
      o.light = seen.light;
      pc::DrawOverGame(ImGui::GetBackgroundDrawList(), {std::round(pc::kCard.x * k), std::round(pc::CardTop(0) * k)}, {k, k}, o);
      ImGui::Render();
      p.Draw(ImGui::GetDrawData(), io.Fonts->TexData);
      // Only the card
      Picture cut{static_cast<int>(232 * k), static_cast<int>(101 * k), {}};
      const int x0 = static_cast<int>(59 * k), y0 = static_cast<int>(123 * k);
      for (int y = 0; y < cut.h; ++y) {
        const float* from = &p.rgb[static_cast<size_t>(((y0 + y) * p.w + x0) * 3)];
        cut.rgb.insert(cut.rgb.end(), from, from + cut.w * 3);
      }
      cut.Save(out / ("lobby_" + std::string(c.file) + ".ppm"));
    }
  }
  std::printf("%d failed\n", g_failed);
  return g_failed ? 1 : 0;
}
