// See database.h. The tables are read once, in the background, when the database is first opened; a picture when it is first shown.

#include "database.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "asset_patch.h"
#include "database_view.h"
#include "menu_pages.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "osk.h"
#include "party_scale_core.h"
#include "pity_core.h"
#include "sorin_counter.h"

// After the mod's headers: it brings in windows.h, whose macros (near, far) break names in them.
#include <rex/ui/immediate_drawer.h>

namespace harmony::database {
namespace {

std::filesystem::path g_game, g_dlc;
// UI thread
std::future<std::unique_ptr<Book>> g_reading;
std::unique_ptr<Book> g_book;
bool g_asked = false;
Viewer g_viewer;
rex::ui::ImmediateDrawer* g_drawer = nullptr;
std::vector<std::unique_ptr<rex::ui::ImmediateTexture>> g_textures;
std::vector<std::filesystem::path> g_roots;  // where pictures are looked for
book::Art g_art;
std::mutex g_test_mutex;
std::string g_test_page;

Bytes ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

// The tables of one "data" folder: the game's or a DLC package's.
Package ReadPackage(const std::filesystem::path& data) {
  Package p;
  for (const char* folder : {"text", "item", "player", "enemy", "stage"}) {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(data / folder, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = it->path().filename().string();
      const bool wanted = EndsWith(name, "_en.txrc") || EndsWith(name, ".def") || (EndsWith(name, ".dat") && (std::string_view(folder) != "stage" || name.find("_set") != std::string::npos));
      if (wanted) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) p.files.emplace_back(f.filename().string(), ReadFile(f));
  }
  return p;
}

std::vector<std::filesystem::path> DlcFolders(const std::filesystem::path& dlc) {
  std::vector<std::filesystem::path> folders;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(dlc, ec), end; !ec && it != end; it.increment(ec)) {
    if (it->is_directory(ec)) folders.push_back(it->path() / "data");
  }
  std::sort(folders.begin(), folders.end());
  return folders;
}

void FindRoots() {
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  if (!g_roots.empty()) return;
  const std::vector<std::filesystem::path> dlc = DlcFolders(g_dlc);
  std::vector<std::filesystem::path> roots = {g_game, g_game / "opd"};  // the game's own enemy pictures lie in opd, a DLC's don't
  roots.insert(roots.end(), dlc.begin(), dlc.end());
  g_roots = std::move(roots);
}

// A picture as the game sees it: with the icons the mod draws into the game's sheets as they are read.
Bytes ReadPicture(const std::string& path) {
  for (const auto& root : g_roots) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(root / path, ec)) continue;
    Bytes bytes = ReadFile(root / path);
    const asset_patch::File file = asset_patch::Identify("/" + path);
    if (file == asset_patch::File::kIconSheet || file == asset_patch::File::kSubIconSheet) {
      asset_patch::OnRead(file, 0, bytes.data(), static_cast<uint32_t>(bytes.size()));
    }
    return bytes;
  }
  REXLOG_WARN("[mod] database: no picture {}", path);
  return {};
}

ImTextureID MakeTexture(const game_art::Picture& p, bool sharp) {
  auto texture = g_drawer->CreateTexture(static_cast<uint32_t>(p.w), static_cast<uint32_t>(p.h),
                                         sharp ? rex::ui::ImmediateTextureFilter::kNearest : rex::ui::ImmediateTextureFilter::kLinear, false, p.rgba.data());
  if (!texture) return ImTextureID{};
  g_textures.push_back(std::move(texture));
  return reinterpret_cast<ImTextureID>(g_textures.back().get());
}

std::unique_ptr<Book> ReadBook(const std::filesystem::path& game, const std::filesystem::path& dlc) {
  try {
    const auto start = std::chrono::steady_clock::now();
    std::vector<Package> packages = {ReadPackage(game)};
    for (const auto& f : DlcFolders(dlc)) packages.push_back(ReadPackage(f));
    const Bytes loot = ReadFile(game / "hrmod" / "loot_catalog.tsv");
    auto book = std::make_unique<Book>(Read(packages, std::string_view(reinterpret_cast<const char*>(loot.data()), loot.size())));
    const Data& d = book->data();
    REXLOG_INFO("[mod] database: {} pages, {} items, {} enemies, {} chest chances from {} packages in {} ms", book->entries().size(), d.items.size(),
                d.enemies.size(), d.chests.size(), packages.size(),
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    if (const std::string gone = book->Missing(); !gone.empty()) {
      REXLOG_ERROR("[mod] database: could not read {} (game files {}, DLC {})", gone, game.string(), dlc.string());
    }
    return book;
  } catch (const std::exception& e) {
    REXLOG_ERROR("[mod] database: could not read the game's files: {}", e.what());
    return nullptr;
  }
}

std::vector<std::pair<std::string, std::string>> Options() {
  const mod_tiers::ModSettings s = mod_tiers::EffectiveSettings();
  const auto times = [](int v) { return std::to_string(v) + "x"; };
  const auto plus = [](int v) { return v == 0 ? std::string("Off") : "+" + std::to_string(v); };
  const auto on = [](bool v) { return std::string(v ? "On" : "Off"); };
  constexpr std::array<const char*, 4> kRevive = {"Off", "After kills", "After some time", "After kills or some time"};
  constexpr std::array<const char*, 3> kRando = {"Off", "Balanced", "Chaos"};
  return {
      {"Difficulty", mod_tiers::TierName(mod_tiers::EffectiveTier())},
      {"Mastery XP", times(mod_tiers::kMasteryExpMult)},
      {"Gold", times(s.gold_mult)},
      {"Bonus luck", plus(s.bonus_luck)},
      {"Charlotte absorbs", s.charlotte_absorb_guaranteed ? "Always" : times(s.charlotte_absorb_mult)},
      {"Copies per absorb", std::to_string(s.charlotte_absorb_copies)},
      {"Shanoa absorbs", s.shanoa_absorb_guaranteed ? "Always" : times(s.shanoa_absorb_mult)},
      {"Soma's soul bonus", plus(s.soma_soul_bonus)},
      {"Bonus MP recovery", plus(s.bonus_mp_regen)},
      {"Infinite mana", on(s.infinite_mana)},
      {"God mode", on(s.god_mode)},
      {"Skeletons revive", kRevive[static_cast<size_t>(std::clamp(s.skeleton_revive_mode, 0, 3))]},
      {"Party-size boss HP", party_scale::ModeLabel(s.party_boss_scaling)},
      {"Pity", pity::ModeLabel(s.pity_mode)},
      {"Randomizer", kRando[static_cast<size_t>(std::clamp(s.rando_mode, 0, 2))]},
  };
}

}  // namespace

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  g_game = game_data_root / "data";
  g_dlc = user_data_root / "0000000000000000" / "58410A7A" / "00000002";
}

void InitUi(rex::ui::ImmediateDrawer* drawer) {
  g_drawer = drawer;
  g_art.read = ReadPicture;
  g_art.make = MakeTexture;
  g_art.ms_per_frame = 4.0;
}

void Shutdown() {
  g_art.Clear();
  g_textures.clear();
  g_drawer = nullptr;
}

void TestOpen(const std::string& key) {
  {
    std::lock_guard lock(g_test_mutex);
    g_test_page = key;
  }
  menu_pages::Open(menu_pages::Page::kDatabase);
}

void DrawPanel() {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted("Every character, item, skill, enemy and chapter, and how the game works.");
  ImGui::Spacing();
  if (ImGui::Button("Open the book")) menu_pages::Open(menu_pages::Page::kDatabase);
  ImGui::PopTextWrapPos();
}

book::Art* GameArt() {
  if (!g_drawer) return nullptr;
  FindRoots();
  return &g_art;
}

Bytes GameFile(const std::string& path) {
  FindRoots();
  return ReadPicture(path);
}

bool DrawBook() {
  if (!g_drawer) return true;
  if (!g_asked) {
    g_asked = true;
    FindRoots();
    g_reading = std::async(std::launch::async, ReadBook, g_game, g_dlc);
  }
  if (g_reading.valid() && g_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) g_book = g_reading.get();
  if (!g_book) {
    book::Canvas c(g_art, ImGui::GetWindowDrawList(), ImGui::GetIO().DisplaySize);
    c.Book();
    const bool reading = g_reading.valid();
    c.Text(book::Face::kText, 24.0f, book::kLeftText.x, 300.0f, reading ? "Reading the game's files..." : "The game's files could not be read.");
    if (!reading) c.Text(book::Face::kText, 24.0f, book::kLeftText.x, 330.0f, "See the newest file in the logs folder.");
    c.Finish();
    return ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  }
  {
    std::lock_guard lock(g_test_mutex);
    if (!g_test_page.empty()) g_viewer.Open(std::exchange(g_test_page, {}));
  }
  Live live;
  live.playing = extras::ActiveCharId();
  live.owned = [](uint32_t gid) { return extras::OwnedCount(gid); };
  live.wished = [](int type, int id) { return extras::IsWished(type, id); };
  live.set_wished = [](int type, int id, bool on) { extras::SetWished(type, id, on); };
  live.options = Options();
  live.counter = sorin_counter::On();
  live.typing = HideOnScreenKeyboardHint;
  return g_viewer.Draw(*g_book, live, g_art);
}

}  // namespace harmony::database
