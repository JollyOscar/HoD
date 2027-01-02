// The Prestige pages (src/prestige_view.cpp) drawn by the real Dear ImGui, headless, and their buttons pressed. run_prestige_view.py compiles
// and runs it: folder of our pictures, output folder, data folders of the game...
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "prestige_core.h"
#include "prestige_view.h"
#include "soft_render.h"

namespace pp = harmony::prestige_page;
namespace pa = harmony::prestige_art;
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
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path art_dir = argv[1], out = argv[2];
  std::vector<fs::path> roots(argv + 3, argv + argc);
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasVtxOffset;
  unsigned char* pixels = nullptr;
  int fw = 0, fh = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &fw, &fh);

  std::vector<std::unique_ptr<Sheet>> sheets;
  const auto texture = [&](const harmony::game_art::Picture& p, bool sharp) {
    sheets.push_back(std::make_unique<Sheet>(Sheet{p, sharp}));
    return reinterpret_cast<ImTextureID>(sheets.back().get());
  };
  const auto read = [&](const std::string& path) {
    for (const auto& r : roots) {
      std::error_code ec;
      if (fs::is_regular_file(r / path, ec)) return ReadAll(r / path);
    }
    return std::vector<uint8_t>{};
  };
  harmony::book::Art game;
  game.read = read;
  game.make = texture;

  pp::Source from;
  from.game = &game;
  std::map<std::string, harmony::game_art::Picture> files;
  std::map<std::string, harmony::book::Texture> textures;
  from.pixels = [&](const std::string& name) -> const harmony::game_art::Picture& {
    const auto [it, fresh] = files.try_emplace(name);
    if (fresh) {
      const auto bytes = ReadAll(art_dir / (name + ".png"));
      const auto p = harmony::png::Read(bytes.data(), bytes.size());
      it->second = {static_cast<int>(p.w), static_cast<int>(p.h), p.rgba};
      if (p.w == 0u) Check(false, "picture " + name);
    }
    return it->second;
  };
  from.picture = [&](const std::string& name) {
    auto& t = textures[name];
    if (!t) {
      const auto& p = from.pixels(name);
      t.id = texture(p, true), t.w = static_cast<float>(p.w), t.h = static_cast<float>(p.h);
    }
    return t;
  };
  std::unique_ptr<Sheet> moving[2];
  from.moving = [&](int place, int w, int h, const std::vector<uint8_t>& rgba, bool sharp) {
    moving[place] = std::make_unique<Sheet>(Sheet{{w, h, rgba}, sharp});
    return reinterpret_cast<ImTextureID>(moving[place].get());
  };
  std::map<int, pa::Figure> figures;
  from.figure = [&](pa::Who who, int n) -> const pa::Figure& {
    const auto [it, fresh] = figures.try_emplace(static_cast<int>(who) * 1000 + n);
    if (fresh) {
      const auto& f = pa::kFiles[static_cast<size_t>(who)];
      const std::string opd = f.pictures, folder = opd.substr(0, opd.rfind('/') + 1);
      it->second.picture = harmony::game_art::ReadFigure(read(opd), n, pa::Colours(read(f.colours)), [&](const std::string& s) { return read(folder + s); }, &it->second.x, &it->second.y);
    }
    return it->second;
  };

  pp::Pages pages;
  pp::Live live;
  std::vector<pp::Sound> sounds;
  const auto frame = [&](ImVec2 size, float dt, const std::string& picture = "", bool message = false) {
    io.DisplaySize = size;
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("page", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
    const pp::Wish wish = pages.Draw(live, from, ImGui::GetWindowDrawList(), size, dt);
    if (message) pp::DrawMessage(ImGui::GetWindowDrawList(), from, size, "Frank", 3, 1.0f, 7.0f);
    ImGui::End();
    ImGui::Render();
    sounds.insert(sounds.end(), wish.sounds.begin(), wish.sounds.end());
    if (!picture.empty()) {
      Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
      p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.0f);
      p.Draw(ImGui::GetDrawData(), io.Fonts->TexData);
      p.Save(out / (picture + ".ppm"));
    }
    return wish;
  };
  const ImVec2 hd{1600.0f, 900.0f}, tiny{64.0f, 36.0f};

  // ---- What it looks like
  live.level = 2, live.seals = 0b00101101111u;
  frame(hd, 0.0f, "seals", true);
  live.level = 0, live.seals = 0u, live.look_only = true;
  frame(hd, 0.0f, "seals_none");
  live.level = 9, live.seals = harmony::prestige::kAllSeals, live.look_only = false;
  frame({1600.0f, 1000.0f}, 0.0f, "seals_all");
  live.level = 10, live.seals = 0u;
  frame({1720.0f, 720.0f}, 0.0f, "seals_last");
  live.level = 2, live.seals = harmony::prestige::kAllSeals;
  pages.TestJump(1, 0.0f);
  frame(hd, 0.0f, "confirm");
  pages.TestJump(2, 1.86f);
  frame(hd, 0.0f, "death");
  for (const auto& [name, at] : {std::pair{"new_burst", 0.05f}, std::pair{"new_mid", 0.8f}, std::pair{"new_end", 3.0f}}) {
    pages.TestJump(3, at);
    frame(hd, 0.0f, name);
  }
  pages.TestJump(3, 3.0f);
  frame({1720.0f, 720.0f}, 0.0f, "new_wide");

  // ---- The buttons
  const auto tap = [&](ImGuiKey key) {
    io.AddKeyEvent(key, true);
    const pp::Wish w = frame(tiny, 0.02f);
    io.AddKeyEvent(key, false);
    frame(tiny, 0.02f);
    return w;
  };
  live = {};
  live.level = 2, live.seals = 1023u;
  pages.Open();
  tap(ImGuiKey_GamepadFaceDown);
  Check(tap(ImGuiKey_GamepadFaceRight).leave, "with ten seals A does nothing and B leaves");
  live.seals = harmony::prestige::kAllSeals, live.look_only = true;
  pages.Open();
  tap(ImGuiKey_GamepadFaceDown);
  Check(tap(ImGuiKey_GamepadFaceRight).leave, "to look only: A does nothing");
  live.look_only = false;
  pages.Open();
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, true);  // and kept down
  bool reset = false;
  for (int i = 0; i < 700; ++i) reset |= frame(tiny, 0.01f).reset;
  Check(!reset, "the press that opened the page doesn't count as holding");
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
  frame(tiny, 0.01f);
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, true);
  for (int i = 0; i < 480; ++i) reset |= frame(tiny, 0.01f).reset;
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
  frame(tiny, 0.01f);
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, true);
  for (int i = 0; i < 480; ++i) reset |= frame(tiny, 0.01f).reset;
  Check(!reset, "twice 4.8 seconds is not five");
  int asks = 0;
  for (int i = 0; i < 100; ++i) asks += frame(tiny, 0.01f).reset;
  Check(asks == 1, "after five seconds it asks once");
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
  live.reset = pp::Live::Reset::kFailed, live.failed = "No backup could be made";
  frame(tiny, 0.01f);
  Check(!pages.Playing() && !tap(ImGuiKey_GamepadFaceRight).leave && tap(ImGuiKey_GamepadFaceRight).leave, "failed: still there, B goes back page by page");
  live.reset = pp::Live::Reset::kNone;
  pages.Open();
  tap(ImGuiKey_GamepadFaceDown);
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, true);
  for (int i = 0; i < 520; ++i) reset |= frame(tiny, 0.01f).reset;
  live.reset = pp::Live::Reset::kDone, live.level = 3, live.seals = 0u;
  sounds.clear();
  bool left = false;
  for (int i = 0; i < 560; ++i) left |= frame(tiny, 0.01f).leave;
  Check(reset && pages.Playing() && !left, "Death comes, and the finger still on A doesn't end it");
  Check(sounds == std::vector<pp::Sound>{pp::Sound::kDeath, pp::Sound::kRaise, pp::Sound::kCut, pp::Sound::kBurst, pp::Sound::kWords}, "each sound once, in order");
  io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
  frame(tiny, 0.4f);
  Check(tap(ImGuiKey_GamepadFaceDown).leave, "then A closes it");
  return g_failed != 0;
}
