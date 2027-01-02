// Draws the in-game database (src/database_view.cpp) with the real Dear ImGui and no window, for looking at it without the game,
// and walks through every page like a player with a controller. See run_database_view.py.
//
//   database_view <install folder> <output folder> [<page key> ...]
//   database_view <install folder> <output folder> curses:<set>:<row> practice:<row> [...]   (the pages of chapter select; "curses" alone: the button)
//   database_view <install folder> <output folder> --audit
// lists every page that lacks a picture, a number the game's files have, an explanation or a source, and what can't be filled.
// Writes one picture (.ppm) per key; without an install folder that has game files there is nothing to see.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "curses_page_view.h"
#include "database_view.h"
#include "soft_render.h"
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

// ---- --audit
// What a page has to have, worked out from the tables and not from the page's own code.
class Audit {
 public:
  Audit(const db::Book& book, harmony::book::Art& art, const std::vector<db::Package>& packages) : book_(book), art_(art) {
    for (const auto& p : packages) {
      for (const auto& [name, b] : p.files) {
        if (db::Name(b, 0, 4) != "WEPN" || db::U32(b, 8) == 0u) continue;
        const uint32_t count = db::U32(b, 8), first = db::U32(b, 12);
        const size_t size = (b.size() - 20u) / count;
        for (uint32_t i = 0; i < count; ++i) special_[static_cast<int>(first + i)] = db::S16(b, 20u + i * size + 42u) - 1;
      }
    }
  }
  void Run() {
    for (const db::Entry& e : book_.entries()) Check(e);
    std::map<std::string, std::array<int, 5>> sections;
    for (const db::Entry& e : book_.entries()) ++sections[db::kSectionNames[static_cast<size_t>(e.section)]][4];
    for (const auto& [what, lines] : missing_) {
      for (const auto& [key, line] : lines) ++sections[db::kSectionNames[static_cast<size_t>(book_.Find(key)->section)]][Column(what)];
    }
    std::printf("%-18s%8s%12s%10s%13s%10s\n", "section", "pages", "no picture", "no stats", "no breakdown", "no source");
    for (const auto& [name, n] : sections) std::printf("%-18s%8d%12d%10d%13d%10d\n", name.c_str(), n[4], n[0], n[1], n[2], n[3]);
    for (const auto& [what, lines] : missing_) {
      std::printf("\n%s: %zu\n", what.c_str(), lines.size());
      for (const auto& [key, line] : lines) std::printf("  %-22s %s\n", key.c_str(), line.c_str());
    }
    std::printf("\nmarked \"Not confirmed\" on their page: %zu\n", unsure_.size());
    for (const auto& [text, keys] : unsure_) std::printf("  %3zu  %s\n", keys.size(), text.c_str());
  }

 private:
  static size_t Column(const std::string& what) { return what == "picture" ? 0u : what == "stats" ? 1u : what == "breakdown" ? 2u : 3u; }
  void Miss(const char* what, const db::Entry& e, const std::string& why) {
    std::string& line = missing_[what][e.key];
    line += (line.empty() ? e.name + ": " : ", ") + why;
  }
  static bool Blank(const harmony::book::Texture& t, int x, int y, int w, int h) {
    const auto& p = reinterpret_cast<const Sheet*>(t.id)->picture;
    for (int j = y; j < std::min(y + h, p.h); ++j) {
      for (int i = x; i < std::min(x + w, p.w); ++i) {
        if (p.rgba[static_cast<size_t>(j * p.w + i) * 4u + 3u] > 32u) return false;
      }
    }
    return true;
  }
  void CheckPicture(const db::Entry& e) {
    const std::string key = book_.PictureOf(e.key);
    if (key.rfind("button:", 0) == 0) return;
    if (const db::Item* x = book_.ItemOf(key)) {
      const char* sheet = x->type == db::kWeapon ? "icon00_weapon" : x->type == db::kArmour ? "icon00_armor" : x->type == db::kConsumable ? "icon00_item" : "icon00_sub";
      const auto& t = art_.Get(std::string("gimmick/icon/") + sheet + ".dds");
      constexpr int kCell = 16;
      const int across = std::max(1, static_cast<int>(t.w) / kCell);
      if (!t) Miss("picture", e, "icon sheet not found");
      else if (x->icon < 0 || Blank(t, x->icon % across * kCell, x->icon / across * kCell, kCell, kCell)) Miss("picture", e, "empty icon cell " + std::to_string(x->icon));
      return;
    }
    const std::string file = db::PictureFile(book_, key);
    if (file.empty()) Miss("picture", e, "none");
    else if (const auto& t = art_.Get(file, key[0] == 'e'); !t || Blank(t, 0, 0, static_cast<int>(t.w), static_cast<int>(t.h))) Miss("picture", e, "not in the files: " + file);
  }
  void Check(const db::Entry& e) {
    CheckPicture(e);
    const db::Page page = book_.Make(e.key, {});
    std::set<std::string> facts, rows;
    int words = 0, sources = 0;
    bool where = false;
    for (const db::Block& b : page) {
      using Kind = db::Block::Kind;
      if (b.kind == Kind::kUnsure) unsure_[b.text].insert(e.key);
      if (b.kind == Kind::kHead) where = b.text == "Where to get it";
      if (b.kind == Kind::kFact) facts.insert(b.text);
      if (b.kind == Kind::kTable) {
        for (const auto& row : b.rows) rows.insert(row[0].text);
      }
      if (!where && (b.kind == Kind::kText || b.kind == Kind::kBullet) && !b.text.empty()) ++words;
      if (where && (b.kind == Kind::kTable || (b.kind == Kind::kBullet && b.text.find("book (RB)") == std::string::npos))) ++sources;
    }
    const auto need = [&](bool has_one, std::initializer_list<const char*> labels) {
      if (!has_one) return;
      for (const char* l : labels) {
        if (facts.count(l) != 0u || std::any_of(rows.begin(), rows.end(), [&](const std::string& r) { return r.find(l) != std::string::npos; })) return;
      }
      Miss("stats", e, *labels.begin());
    };
    if (words == 0) Miss("breakdown", e, "no words");
    if (const db::Item* x = book_.ItemOf(e.key)) {
      if (x->desc.empty()) Miss("breakdown", e, "no description");
      const bool any_stat = std::any_of(x->stats.begin(), x->stats.end(), [](int v) { return v != 0; });
      const bool skill = x->type >= db::kSubweapon && x->type <= db::kMartialArt;
      if (x->type == db::kWeapon) {
        need(true, {"Attack"});
        need((x->elements & 0xFFu) != 0u, {"Damage kind"});
        if (const uint32_t who = db::SpecialUsers(special_[x->id]) & x->mask; who != 0u) need(true, {"Hits", "Who can do it"});
      }
      need(!skill && x->type != db::kConsumable && x->def != 0, {"Defense"});
      need(!skill && x->type != db::kConsumable && (any_stat || x->hp != 0 || x->mp != 0), {"Bonuses"});
      need(x->type == db::kArmour && std::any_of(x->resists.begin(), x->resists.end(), [](int v) { return v != 0; }), {"Protects from", "You take more from"});
      need(!skill, {"Price"});
      need(x->type == db::kConsumable, {"Gives", "Takes", "Cures", "Revives", "Buff"});
      need(skill && x->power_top > 0, {"Power", "Gives", "HP for each hit", "Gold for a hit you take", "MP recovery", "HP recovery"});
      need(skill && x->cost > 0, {"MP"});
      need(skill && (x->elements & 0xFFu) != 0u, {"Damage kind"});
      if (sources == 0) Miss("source", e, "nothing in the files gives it");
      if (x->type == db::kSpell && facts.count("Learn it from") == 0u) {
        const bool learn = std::any_of(page.begin(), page.end(), [](const db::Block& b) { return !b.head.empty() && b.head[0] == "Learn it from"; });
        if (!learn) Miss("source", e, "which enemy teaches it");
      }
    } else if (e.key.rfind("enemy:", 0) == 0) {
      const db::Enemy* x = book_.data().FindEnemy(e.key.substr(6));
      if (x->desc.empty()) Miss("breakdown", e, "no description");
      need(x->score > 0, {"Points"});
      need(true, {"HP", "Before the chapter"});
      const bool mind = std::any_of(page.begin(), page.end(), [](const db::Block& b) { return b.text.rfind("MND ", 0) == 0; });
      if (x->mnd > 0 && !mind) Miss("stats", e, "MND");
    } else if (e.key.rfind("crush:", 0) == 0) {
      need(true, {"One of these", "Who can do it"});
      need(true, {"Power of each hit"}), need(true, {"MP"}), need(true, {"Damage kind"});
    } else if (e.key.rfind("char:", 0) == 0) {
      need(true, {"Stats"}), need(true, {"Health and magic"});
    } else if (e.key.rfind("chapter:", 0) == 0) {
      need(true, {"Boss: HP"});
    }
  }

  const db::Book& book_;
  harmony::book::Art& art_;
  std::map<int, int> special_;
  std::map<std::string, std::map<std::string, std::string>> missing_;
  std::map<std::string, std::set<std::string>> unsure_;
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
  if (argc > 3 && std::string(argv[3]) == "--audit") {
    Audit(book, art, packages).Run();
    return 0;
  }
  if (argc > 3 && (std::string(argv[3]).rfind("curses", 0) == 0 || std::string(argv[3]).rfind("practice", 0) == 0)) {  // these need no tables
    for (int i = 3; i < argc; ++i) {
      harmony::curses_page::View view;
      const bool page = std::sscanf(argv[i], "curses:%hhu:%d", &view.set, &view.row) == 2;
      Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
      p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.05f);
      io.DeltaTime = 1.0f / 60.0f;
      ImGui::NewFrame();
      int row = 0;
      if (std::sscanf(argv[i], "practice:%d", &row) == 1) harmony::curses_page::DrawPractice(art, ImGui::GetBackgroundDrawList(), size, {.chapter = 2}, row, "Puppet Master");
      else if (page) harmony::curses_page::DrawPage(art, ImGui::GetBackgroundDrawList(), size, view);
      else harmony::curses_page::DrawButton(art, ImGui::GetBackgroundDrawList(), size, "Curses (2)");
      ImGui::Render();
      for (ImTextureData* t : ImGui::GetPlatformIO().Textures) t->SetStatus(ImTextureStatus_OK);
      p.Draw(ImGui::GetDrawData(), ImGui::GetPlatformIO().Textures[0]);
      std::string name = argv[i];
      std::replace(name.begin(), name.end(), ':', '_');
      p.Save(out / (name + ".ppm"));
    }
    return 0;
  }
  db::Viewer viewer;
  db::Live live;
  live.playing = 1;
  live.owned = [](uint32_t gid) { return static_cast<int>(gid % 3u); };
  live.wished = [](int, int id) { return id % 2 == 0; };
  live.set_wished = [](int, int, bool) {};
  live.options = {{"Mastery XP", "10x"}, {"Gold", "2x"}};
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
