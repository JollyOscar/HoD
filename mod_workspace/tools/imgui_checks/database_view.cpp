// Draws the in-game database (src/database_view.cpp) with the real Dear ImGui and no window, for looking at it without the game,
// and walks through every page like a player with a controller. See run_database_view.py.
//
//   database_view <install folder> <output folder> [<page key> ...]
// Writes one picture (.ppm) per key; without an install folder that has game files there is nothing to see.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "database_view.h"

namespace fs = std::filesystem;
namespace db = harmony::database;

namespace {

db::Bytes ReadFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return db::Bytes(std::istreambuf_iterator<char>(in), {});
}

db::Package ReadPackage(const fs::path& data) {
  db::Package p;
  for (const char* folder : {"text", "item", "player", "enemy", "stage"}) {
    if (!fs::is_directory(data / folder)) continue;
    std::vector<fs::path> files;
    for (const auto& f : fs::directory_iterator(data / folder)) files.push_back(f.path());
    std::sort(files.begin(), files.end());
    for (const auto& f : files) p.files.emplace_back(f.filename().string(), ReadFile(f));
  }
  return p;
}

struct Picture {
  int w, h;
  std::vector<float> rgb;
  // What a graphics card does with Dear ImGui's triangles, slowly.
  void Draw(const ImDrawData* data, ImTextureData* tex) {
    for (const ImDrawList* list : data->CmdLists) {
      for (const ImDrawCmd& cmd : list->CmdBuffer) {
        for (unsigned i = 0; i < cmd.ElemCount; i += 3) {
          const ImDrawVert* v[3];
          for (int k = 0; k < 3; ++k) v[k] = &list->VtxBuffer[static_cast<int>(cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i) + k])];
          Triangle(v, cmd.ClipRect, tex);
        }
      }
    }
  }
  void Triangle(const ImDrawVert* const v[3], const ImVec4& clip, ImTextureData* tex) {
    const auto side = [](const ImVec2& a, const ImVec2& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
    const float area = side(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
    if (area == 0.0f) return;
    const auto low = [&](float ImVec2::*m, float c) { return std::max(c, std::min({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const auto high = [&](float ImVec2::*m, float c) { return std::min(c, std::max({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const int x0 = std::max(0, static_cast<int>(low(&ImVec2::x, clip.x))), x1 = std::min(w - 1, static_cast<int>(high(&ImVec2::x, clip.z)));
    const int y0 = std::max(0, static_cast<int>(low(&ImVec2::y, clip.y))), y1 = std::min(h - 1, static_cast<int>(high(&ImVec2::y, clip.w)));
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
        if (px < clip.x || px >= clip.z || py < clip.y || py >= clip.w) continue;
        const float k[3] = {side(v[1]->pos, v[2]->pos, px, py) / area, side(v[2]->pos, v[0]->pos, px, py) / area, side(v[0]->pos, v[1]->pos, px, py) / area};
        if (k[0] < 0.0f || k[1] < 0.0f || k[2] < 0.0f) continue;
        float c[4] = {}, uv[2] = {};
        for (int i = 0; i < 3; ++i) {
          for (int j = 0; j < 4; ++j) c[j] += k[i] * static_cast<float>((v[i]->col >> (8 * j)) & 255u) / 255.0f;
          uv[0] += k[i] * v[i]->uv.x;
          uv[1] += k[i] * v[i]->uv.y;
        }
        const int tx = std::clamp(static_cast<int>(uv[0] * static_cast<float>(tex->Width)), 0, tex->Width - 1);
        const int ty = std::clamp(static_cast<int>(uv[1] * static_cast<float>(tex->Height)), 0, tex->Height - 1);
        const auto* texel = static_cast<const unsigned char*>(tex->GetPixelsAt(tx, ty));
        const float a = c[3] * static_cast<float>(texel[tex->BytesPerPixel - 1]) / 255.0f;
        float* out = &rgb[static_cast<size_t>((y * w + x) * 3)];
        for (int j = 0; j < 3; ++j) out[j] = out[j] * (1.0f - a) + c[j] * a;
      }
    }
  }
  void Save(const fs::path& path) const {
    std::ofstream out(path, std::ios::binary);
    out << "P6 " << w << " " << h << " 255\n";
    for (const float v : rgb) out.put(static_cast<char>(std::clamp(v, 0.0f, 1.0f) * 255.0f));
  }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path root = argv[1], out = argv[2], game = root / "game/assets/data", dlc = root / "user_data/0000000000000000/58410A7A/00000002";
  std::vector<db::Package> packages = {ReadPackage(game)};
  std::vector<fs::path> folders;
  if (fs::is_directory(dlc)) {
    for (const auto& f : fs::directory_iterator(dlc)) folders.push_back(f.path());
  }
  std::sort(folders.begin(), folders.end());
  for (const auto& f : folders) packages.push_back(ReadPackage(f / "data"));
  const db::Bytes loot = ReadFile(game / "hrmod/loot_catalog.tsv");
  const db::Book book(db::Read(packages, std::string(loot.begin(), loot.end())));

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  const bool small = std::getenv("DB_VIEW_SMALL") != nullptr;
  const float scale = small ? 1.0f : 2.0f;
  const ImVec2 size = small ? ImVec2(695.0f, 625.0f) : ImVec2(1800.0f, 930.0f);
  io.DisplaySize = size;
  db::Viewer viewer;
  db::Live live;
  live.playing = 1;
  live.owned = [](uint32_t gid) { return static_cast<int>(gid % 3u); };
  live.wished = [](int, int id) { return id % 2 == 0; };
  live.set_wished = [](int, int, bool) {};
  live.options = {{"Mastery XP", "5x"}, {"Gold", "2x"}};
  const auto frame = [&](Picture* into) {
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("Database", nullptr, small ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoDecoration);
    ImGui::SetWindowFontScale(scale);
    viewer.Draw(book, live);
    ImGui::End();
    ImGui::Render();
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures) {
      if (t->Status != ImTextureStatus_Destroyed) t->SetStatus(ImTextureStatus_OK);
    }
    if (into) into->Draw(ImGui::GetDrawData(), ImGui::GetPlatformIO().Textures[0]);
  };
  frame(nullptr);
  for (const db::Entry& e : book.entries()) {  // every page draws
    viewer.Open(e.key);
    frame(nullptr);
    frame(nullptr);
  }
  // The controller: down through the page, and on past its first screen.
  viewer.Open("chapter:1");
  frame(nullptr);
  frame(nullptr);
  for (int i = 0; i < 600; ++i) {
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, i % 2 == 0);
    if (i == 60) io.AddKeyEvent(ImGuiKey_GamepadDpadRight, true);
    if (i == 61) io.AddKeyEvent(ImGuiKey_GamepadDpadRight, false);
    frame(nullptr);
  }
  io.AddKeyEvent(ImGuiKey_GamepadDpadDown, false);
  float scrolled = 0.0f;
  for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
    if (std::string(w->Name).find("##page") != std::string::npos) scrolled = w->Scroll.y;
  }
  std::printf("%zu pages drawn; the controller scrolled a page by %.0f pixels\n", book.entries().size(), static_cast<double>(scrolled));
  for (int i = 3; i < argc; ++i) {
    viewer.Open(argv[i]);
    for (int f = 0; f < 3; ++f) frame(nullptr);
    Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
    p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.05f);
    frame(&p);
    std::string name = argv[i];
    std::replace(name.begin(), name.end(), ':', '_');
    p.Save(out / (name + ".ppm"));
  }
  ImGui::DestroyContext();
  return scrolled > 0.0f ? 0 : 1;
}
