// Draws the in-game database (src/database_view.cpp) with the real Dear ImGui and no window, for looking at it without the game,
// and walks through every page like a player with a controller. See run_database_view.py.
//
//   database_view <install folder> <output folder> [<page key> ...]
// Writes one picture (.ppm) per key; without an install folder that has game files there is nothing to see.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "database_view.h"
#include "sorin_sword_icons.h"
#include "yamato_look_core.h"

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
    for (const auto& f : fs::directory_iterator(data / folder)) {
      if (f.is_regular_file()) files.push_back(f.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) p.files.emplace_back(f.filename().string(), ReadFile(f));
  }
  return p;
}

// A picture of the game's; its address is what Dear ImGui knows it by.
struct Sheet {
  harmony::game_art::Picture picture;
  bool sharp;
  void At(float u, float v, float out[4]) const {
    const auto texel = [&](int x, int y, int k) {
      x = std::clamp(x, 0, picture.w - 1), y = std::clamp(y, 0, picture.h - 1);
      return static_cast<float>(picture.rgba[static_cast<size_t>(y * picture.w + x) * 4u + static_cast<size_t>(k)]) / 255.0f;
    };
    const float x = u * static_cast<float>(picture.w), y = v * static_cast<float>(picture.h);
    if (sharp) {
      for (int k = 0; k < 4; ++k) out[k] = texel(static_cast<int>(x), static_cast<int>(y), k);
      return;
    }
    const float fx = std::floor(x - 0.5f), fy = std::floor(y - 0.5f), dx = x - 0.5f - fx, dy = y - 0.5f - fy;
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    for (int k = 0; k < 4; ++k) {
      out[k] = (texel(ix, iy, k) * (1 - dx) + texel(ix + 1, iy, k) * dx) * (1 - dy) + (texel(ix, iy + 1, k) * (1 - dx) + texel(ix + 1, iy + 1, k) * dx) * dy;
    }
  }
};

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
          Triangle(v, cmd.ClipRect, tex, cmd.TexRef._TexData ? nullptr : reinterpret_cast<const Sheet*>(cmd.TexRef._TexID));
        }
      }
    }
  }
  void Triangle(const ImDrawVert* const v[3], const ImVec4& clip, ImTextureData* tex, const Sheet* sheet) {
    const auto side = [](const ImVec2& a, const ImVec2& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
    const float area = side(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
    if (area == 0.0f) return;
    const auto low = [&](float ImVec2::*m, float c) { return std::max(c, std::min({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const auto high = [&](float ImVec2::*m, float c) { return std::min(c, std::max({v[0]->pos.*m, v[1]->pos.*m, v[2]->pos.*m})); };
    const int x0 = std::max(0, static_cast<int>(low(&ImVec2::x, clip.x))), x1 = std::min(w - 1, static_cast<int>(high(&ImVec2::x, clip.z)));
    const int y0 = std::max(0, static_cast<int>(low(&ImVec2::y, clip.y))), y1 = std::min(h - 1, static_cast<int>(high(&ImVec2::y, clip.w)));
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const float px = static_cast<float>(x) + 0.5007f, py = static_cast<float>(y) + 0.5003f;  // never on an edge two triangles share
        if (px < clip.x || px >= clip.z || py < clip.y || py >= clip.w) continue;
        const float k[3] = {side(v[1]->pos, v[2]->pos, px, py) / area, side(v[2]->pos, v[0]->pos, px, py) / area, side(v[0]->pos, v[1]->pos, px, py) / area};
        if (k[0] < 0.0f || k[1] < 0.0f || k[2] < 0.0f) continue;
        float c[4] = {}, uv[2] = {};
        for (int i = 0; i < 3; ++i) {
          for (int j = 0; j < 4; ++j) c[j] += k[i] * static_cast<float>((v[i]->col >> (8 * j)) & 255u) / 255.0f;
          uv[0] += k[i] * v[i]->uv.x;
          uv[1] += k[i] * v[i]->uv.y;
        }
        float t[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        if (sheet) {
          sheet->At(uv[0], uv[1], t);
        } else {
          const int tx = std::clamp(static_cast<int>(uv[0] * static_cast<float>(tex->Width)), 0, tex->Width - 1);
          const int ty = std::clamp(static_cast<int>(uv[1] * static_cast<float>(tex->Height)), 0, tex->Height - 1);
          t[3] = static_cast<float>(static_cast<const unsigned char*>(tex->GetPixelsAt(tx, ty))[tex->BytesPerPixel - 1]) / 255.0f;
        }
        const float a = c[3] * t[3];
        float* out = &rgb[static_cast<size_t>((y * w + x) * 3)];
        for (int j = 0; j < 3; ++j) out[j] = out[j] * (1.0f - a) + c[j] * t[j] * a;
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
  const float high = std::getenv("DB_VIEW_HIGH") ? static_cast<float>(std::atoi(std::getenv("DB_VIEW_HIGH"))) : 720.0f;
  const ImVec2 size(std::floor(high * (std::getenv("DB_VIEW_43") ? 4.0f / 3.0f : 16.0f / 9.0f)), high);
  io.DisplaySize = size;
  harmony::book::Art art;
  std::vector<fs::path> roots = {game};
  for (const auto& f : folders) roots.push_back(f / "data");
  art.read = [&](const std::string& path) {
    for (const char* below : {"", "opd"}) {  // the game's own enemy pictures lie in opd, a DLC's don't
      for (const auto& r : roots) {
        if (!fs::exists(r / below / path)) continue;
        db::Bytes bytes = ReadFile(r / below / path);
        if (path.ends_with("icon00_weapon.dds")) {  // the mod's own icons, as asset_patch.cpp draws them
          std::vector<harmony::icon_sheet::Icon> icons{harmony::yamato_look::SheetIcon()};
          for (uint32_t n = 0; n < harmony::sorin_icons::kCount; ++n) icons.push_back(harmony::sorin_icons::SheetIcon(n));
          harmony::icon_sheet::Patcher(std::move(icons)).OnRead(0, bytes.data(), static_cast<uint32_t>(bytes.size()));
        }
        return bytes;
      }
    }
    return db::Bytes{};
  };
  std::vector<std::unique_ptr<Sheet>> sheets;
  art.make = [&](const harmony::game_art::Picture& p, bool sharp) {
    sheets.push_back(std::make_unique<Sheet>(Sheet{p, sharp}));
    return reinterpret_cast<ImTextureID>(sheets.back().get());
  };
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
    ImGui::Begin("Database", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground);
    viewer.Draw(book, live, art);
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
  // The controller: down through the links of a page, and on to its next pages.
  const auto press = [&](ImGuiKey key) {
    io.AddKeyEvent(key, true);
    frame(nullptr);
    io.AddKeyEvent(key, false);
    frame(nullptr);
  };
  viewer.Open("chapter:1");
  frame(nullptr);
  frame(nullptr);
  const int pages = viewer.pages();
  for (int i = 0; i < 400; ++i) press(ImGuiKey_GamepadDpadDown);
  const int turned = viewer.turned();
  std::printf("%zu pages drawn; the controller went %d times to the next pages (%d in all)\n", book.entries().size(), turned, pages);
  for (int i = 3; i < argc; ++i) {
    std::string key = argv[i];
    const std::string search = key.rfind("search:", 0) == 0 ? key.substr(7) : "";
    if (!search.empty()) key = "topic:damage";
    const bool list = key.rfind("list:", 0) == 0;  // the closed entry, next to the list
    int turns = 0;
    if (const size_t at = key.find('@'); at != std::string::npos) turns = std::atoi(key.c_str() + at + 1), key.erase(at);
    viewer.Open(list ? key.substr(5) : key);
    for (int f = 0; f < 3; ++f) frame(nullptr);
    if (list || !search.empty()) press(ImGuiKey_GamepadFaceRight);
    if (!search.empty()) {
      press(ImGuiKey_GamepadFaceLeft);
      for (int f = 0; f < 3; ++f) frame(nullptr);
      io.AddInputCharactersUTF8(search.c_str());
      for (int f = 0; f < 3; ++f) frame(nullptr);
      if (std::string(viewer.search()) != search) {
        std::printf("FAIL the search box took \"%s\"\n", viewer.search());
        return 1;
      }
      press(ImGuiKey_Enter);
    }
    for (int t = 0; t < turns; ++t) press(ImGuiKey_GamepadDpadRight);
    Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
    p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.05f);
    frame(&p);
    std::string name = argv[i];
    std::replace(name.begin(), name.end(), ':', '_');
    p.Save(out / (name + ".ppm"));
  }
  ImGui::DestroyContext();
  return turned > 0 ? 0 : 1;
}
