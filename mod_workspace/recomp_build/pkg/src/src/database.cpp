// See database.h. The files are read once, in the background, when the database is first opened.

#include "database.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/logging.h>

#include "database_view.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "party_scale_core.h"
#include "pity_core.h"
#include "sorin_counter.h"

namespace harmony::database {
namespace {

std::filesystem::path g_game, g_dlc;
// UI thread
std::future<std::unique_ptr<Book>> g_reading;
std::unique_ptr<Book> g_book;
bool g_asked = false;
Viewer g_viewer;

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

std::unique_ptr<Book> ReadBook(const std::filesystem::path& game, const std::filesystem::path& dlc) {
  try {
    const auto start = std::chrono::steady_clock::now();
    std::vector<Package> packages = {ReadPackage(game)};
    std::vector<std::filesystem::path> folders;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dlc, ec), end; !ec && it != end; it.increment(ec)) {
      if (it->is_directory(ec)) folders.push_back(it->path());
    }
    std::sort(folders.begin(), folders.end());
    for (const auto& f : folders) packages.push_back(ReadPackage(f / "data"));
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
      {"Mastery XP", times(s.mastery_exp_mult)},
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

void DrawPanel() {
  if (!g_asked) {
    g_asked = true;
    g_reading = std::async(std::launch::async, ReadBook, g_game, g_dlc);
  }
  if (g_reading.valid() && g_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) g_book = g_reading.get();
  if (!g_book) {
    ImGui::TextDisabled("%s", g_reading.valid() ? "Reading the game's files..." : "The game's files could not be read. See the newest file in the logs folder.");
    return;
  }
  Live live;
  live.playing = extras::ActiveCharId();
  live.owned = [](uint32_t gid) { return extras::OwnedCount(gid); };
  live.wished = [](int type, int id) { return extras::IsWished(type, id); };
  live.set_wished = [](int type, int id, bool on) { extras::SetWished(type, id, on); };
  live.options = Options();
  live.counter = sorin_counter::On();
  g_viewer.Draw(*g_book, live);
}

}  // namespace harmony::database
