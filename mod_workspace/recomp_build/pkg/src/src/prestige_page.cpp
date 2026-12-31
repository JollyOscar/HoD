// See prestige_page.h.

#include "generated/default/harmonyrecomp_init.h"

#include "prestige_page.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "database.h"
#include "menu_pages.h"
#include "png_core.h"
#include "prestige.h"
#include "prestige_core.h"
#include "prestige_view.h"
#include "stage_flow.h"
#include "testbot.h"
#include "widescreen.h"

// After the mod's headers: they bring in windows.h.
#include <rex/ui/immediate_drawer.h>

extern "C" REX_FUNC(__imp__sub_82591818);  // (name of a sound, 0) -> handle, -1 = none

namespace harmony::prestige_page {
namespace {

using game_art::Bytes;
using game_art::Picture;
using RexTexture = std::unique_ptr<rex::ui::ImmediateTexture>;

std::filesystem::path g_dir;
rex::ui::ImmediateDrawer* g_drawer = nullptr;
std::atomic<bool> g_look_only{true}, g_fresh{false}, g_playing{false};
std::atomic<int> g_jump{-1}, g_hold_a{-1};
std::atomic<float> g_jump_at{0.0f};

ImTextureID IdOf(const RexTexture& t) { return reinterpret_cast<ImTextureID>(t.get()); }

// ---- Our pictures (any thread) and the game's sprites

Picture ReadPicture(const std::string& name) {
  std::ifstream in(g_dir / (name + ".png"), std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  png::Picture p = png::Read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
  if (p.w == 0u) REXLOG_WARN("[prestige] no picture {} in {}", name, g_dir.string());
  return {static_cast<int>(p.w), static_cast<int>(p.h), std::move(p.rgba)};
}

class Figures {
 public:
  const prestige_art::Figure& Get(prestige_art::Who who, int picture) {
    std::lock_guard lock(mutex_);
    const auto [it, fresh] = figures_.try_emplace(static_cast<int>(who) * 1000 + picture);
    if (fresh) {
      const prestige_art::Files& files = prestige_art::kFiles[static_cast<size_t>(who)];
      const std::string opd = files.pictures, folder = opd.substr(0, opd.rfind('/') + 1);
      Bytes& colours = files_[files.colours];
      if (colours.empty()) colours = prestige_art::Colours(database::GameFile(files.colours));
      it->second.picture = game_art::ReadFigure(File(opd), picture, colours, [&](const std::string& name) -> const Bytes& { return File(folder + name); }, &it->second.x, &it->second.y);
    }
    return it->second;
  }
  void Done() {  // the files themselves are not needed any more
    std::lock_guard lock(mutex_);
    files_.clear();
  }

 private:
  const Bytes& File(const std::string& path) {
    const auto [it, fresh] = files_.try_emplace(path);
    if (fresh) it->second = database::GameFile(path);
    return it->second;
  }
  std::mutex mutex_;
  std::map<int, prestige_art::Figure> figures_;
  std::map<std::string, Bytes> files_;
};
Figures g_figures;
const prestige_art::Figure& FigureOf(prestige_art::Who who, int picture) { return g_figures.Get(who, picture); }

std::shared_ptr<const CardSheet> MakeCard(int level) {
  constexpr int kW = prestige_art::kCardW, kH = prestige_art::kCardH;
  const std::string number = (level < 10 ? "0" : "") + std::to_string(level);
  auto sheet = std::make_shared<CardSheet>();
  if (level == 6 || level == 7 || level == 8 || level == 10) {
    const auto start = std::chrono::steady_clock::now();
    const auto frames = prestige_art::CardFrames(level, ReadPicture("card-" + number + "-back"), FigureOf);
    g_figures.Done();
    if (frames.empty()) return sheet;
    sheet->columns = 8, sheet->frames = static_cast<int>(frames.size());
    Picture& p = sheet->picture;
    p.w = kW * sheet->columns, p.h = kH * ((sheet->frames + sheet->columns - 1) / sheet->columns);
    p.rgba.resize(static_cast<size_t>(p.w * p.h) * 4u);
    for (int i = 0; i < sheet->frames; ++i) {
      for (int y = 0; y < kH; ++y) {
        std::memcpy(&p.rgba[static_cast<size_t>(((i / sheet->columns * kH + y) * p.w + i % sheet->columns * kW) * 4)], &frames[static_cast<size_t>(i)].rgba[static_cast<size_t>(y * kW * 4)], static_cast<size_t>(kW * 4));
      }
    }
    REXLOG_INFO("[prestige] card {} put together in {} ms", level, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
  } else {
    sheet->picture = ReadPicture("card-" + number);
    sheet->columns = 4, sheet->frames = 24;
    if (sheet->picture.w != kW * 4 || sheet->picture.h != kH * 6) sheet->frames = 0;
  }
  return sheet;
}

// ---- UI thread

struct Ui {
  std::map<std::string, Picture> pictures;
  std::map<std::string, std::pair<RexTexture, book::Texture>> textures;
  RexTexture moving[2], before[2];  // the one before may still be in this frame's list
  Pages pages;
  std::future<void> sprites;
};
Ui g_ui;

std::mutex g_cards_mutex;
std::map<int, std::shared_future<std::shared_ptr<const CardSheet>>> g_cards;

Source TheSource() {
  Source from;
  from.game = database::GameArt();
  from.pixels = [](const std::string& name) -> const Picture& {
    const auto [it, fresh] = g_ui.pictures.try_emplace(name);
    if (fresh) it->second = ReadPicture(name);
    return it->second;
  };
  from.picture = [pixels = from.pixels](const std::string& name) {
    auto& [texture, seen] = g_ui.textures[name];
    if (texture || !g_drawer) return seen;
    const Picture& p = pixels(name);
    if (p.w == 0) return seen;
    texture = g_drawer->CreateTexture(static_cast<uint32_t>(p.w), static_cast<uint32_t>(p.h), rex::ui::ImmediateTextureFilter::kNearest, false, p.rgba.data());
    if (texture) seen.id = IdOf(texture), seen.w = static_cast<float>(p.w), seen.h = static_cast<float>(p.h);
    return seen;
  };
  from.moving = [](int place, int w, int h, const std::vector<uint8_t>& rgba, bool sharp) {
    g_ui.before[place] = std::move(g_ui.moving[place]);
    g_ui.moving[place] = g_drawer->CreateTexture(static_cast<uint32_t>(w), static_cast<uint32_t>(h), sharp ? rex::ui::ImmediateTextureFilter::kNearest : rex::ui::ImmediateTextureFilter::kLinear, false, rgba.data());
    return IdOf(g_ui.moving[place]);
  };
  from.figure = FigureOf;
  return from;
}

// ---- The sounds: the game's own. The first of each that this version of the game has.

constexpr uint32_t kNames = 0x820E9C40u, kNameCount = 5763u, kNameSize = 128u;  // the game's list of sounds (level_up.cpp)
constexpr std::array<std::pair<Sound, const char*>, 12> kSounds{{
    {Sound::kAccept, "SE_SYS_OK1"},
    {Sound::kBack, "SE_SYS_CANSEL"},
    {Sound::kDenied, "SE_SYS_NG"},
    {Sound::kHold, "SE_SW_CLOCK1"},
    {Sound::kDeath, "SE_BS_DRA_WARP"},
    {Sound::kDeath, "SE_BS_DRA_DARK"},
    {Sound::kRaise, "SE_BS_DEATH_KAMA_DERU"},
    {Sound::kCut, "SE_BS_DEATH_KAMA_SWING"},
    {Sound::kCut, "SE_HIT_BIG"},
    {Sound::kBurst, "SE_BS_DRA_GLASS"},
    {Sound::kBurst, "SE_UNI_BOMB_L"},
    {Sound::kWords, "SE_SYS_UNLOCK"},
}};
std::mutex g_sound_mutex;
std::vector<Sound> g_sounds;

uint32_t NameOf(size_t index) {  // game thread
  static std::array<uint32_t, kSounds.size()> found{};
  static bool looked = false;
  if (!looked) {
    looked = true;
    for (uint32_t i = 0; i < kNameCount; ++i) {
      const uint32_t address = kNames + i * kNameSize;
      const char* name = REX_KERNEL_MEMORY()->TranslateVirtual<const char*>(address);
      for (size_t k = 0; k < kSounds.size(); ++k) {
        if (found[k] == 0u && std::strncmp(name, kSounds[k].second, kNameSize) == 0) found[k] = address;
      }
    }
    for (size_t k = 0; k < kSounds.size(); ++k) {
      if (found[k] == 0u) REXLOG_WARN("[prestige] the game has no sound {}", kSounds[k].second);
    }
  }
  return found[index];
}

}  // namespace

void Init(const std::filesystem::path& game_data_root) { g_dir = game_data_root / "data" / "hrmod" / "prestige"; }
void InitUi(rex::ui::ImmediateDrawer* drawer) { g_drawer = drawer; }
void Shutdown() {
  if (g_ui.sprites.valid()) g_ui.sprites.wait();
  {
    std::lock_guard lock(g_cards_mutex);
    for (auto& [level, card] : g_cards) card.wait();
  }
  g_ui = {};
  g_drawer = nullptr;
}

void Reset() {
  prestige::Forget();
  g_look_only = false;
  g_fresh = true;
}
void OpenToLook() {
  if (menu_pages::IsOpen()) return;
  g_look_only = true;
  g_fresh = true;
  menu_pages::Open(menu_pages::Page::kPrestige);
}

bool DrawBook() {
  if (!g_drawer || !database::GameArt()) return true;
  if (g_fresh.exchange(false)) {
    g_ui.pages.Open();
    if (!g_ui.sprites.valid()) {
      g_ui.sprites = std::async(std::launch::async, [] {
        for (int i = 29; i <= 32; ++i) FigureOf(prestige_art::Who::kDeath, i);
        for (int i = 56; i <= 65; ++i) FigureOf(prestige_art::Who::kDeath, i);
        g_figures.Done();
      });
    }
  }
  if (const int page = g_jump.exchange(-1); page >= 0) g_ui.pages.TestJump(page, g_jump_at);
  if (const int down = g_hold_a.exchange(-1); down >= 0) ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, down != 0);  // not the pad, whose real state comes in every frame
  Live live;
  live.level = prestige::Level();
  live.seals = prestige::Seals();
  live.look_only = g_look_only || !stage_flow::IsInMenusOrLobby() || stage_flow::LobbyStarting();
  live.reset = static_cast<Live::Reset>(prestige::State());
  live.failed = prestige::WhyFailed();
  const ImGuiIO& io = ImGui::GetIO();
  const Wish wish = g_ui.pages.Draw(live, TheSource(), ImGui::GetWindowDrawList(), io.DisplaySize, std::min(io.DeltaTime, 0.1f));
  g_playing = g_ui.pages.Playing();
  if (wish.reset) prestige::Ask();
  if (!wish.sounds.empty()) {
    std::lock_guard lock(g_sound_mutex);
    g_sounds.insert(g_sounds.end(), wish.sounds.begin(), wish.sounds.end());
  }
  if (wish.leave) g_playing = false;
  return wish.leave;
}

void DrawOrb(ImDrawList* draw, int level, ImVec2 at, float high, float alpha) {
  if (g_drawer) prestige_page::DrawOrb(draw, TheSource(), level, at, high, alpha);
}

void DrawFriendMessage(ImGuiIO& io) {
  const prestige::Message m = prestige::FriendMessage();
  if (m.age < 0.0 || !g_drawer || !database::GameArt()) return;
  DrawMessage(ImGui::GetForegroundDrawList(), TheSource(), io.DisplaySize, m.name, m.level, static_cast<float>(m.age), static_cast<float>(prestige::kMessageFor));
}

namespace {
std::atomic<int> g_select_chapter{0};
std::atomic<int64_t> g_select_at{0};
int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Stamp {  // UI thread
  int chapter = 0;
  float at = 0.0f;  // seconds
};
// Comes down like a stamp. middle and high in units of 1280 x 720.
void DrawStamp(ImGuiIO& io, Stamp& s, int chapter, ImVec2 middle, float high) {
  if (chapter < 1 || chapter > prestige::kChapters) {
    s = {};
    return;
  }
  if (s.chapter != chapter) s = {chapter, 0.0f};
  s.at += std::min(io.DeltaTime, 0.1f);
  const widescreen::core::Frame frame = widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y);
  const book::Texture t = TheSource().picture((chapter < 10 ? "seal-0" : "seal-") + std::to_string(chapter));
  if (!t || !frame.ui.Valid()) return;
  constexpr float kFalls = 0.16f;
  const float left = 1.0f - std::min(1.0f, s.at / kFalls), half = high * (1.0f + 1.4f * left * left) * 0.5f * frame.ui.h / 720.0f;
  const ImVec2 at(frame.ui.x + middle.x * frame.ui.w / 1280.0f, frame.ui.y + middle.y * frame.ui.h / 720.0f);
  ImDrawList* draw = ImGui::GetBackgroundDrawList();
  const float deep = half * 0.08f;
  draw->AddImage(t.id, {at.x - half + deep, at.y - half + deep}, {at.x + half + deep, at.y + half + deep}, {0, 0}, {1, 1}, IM_COL32(0, 0, 0, static_cast<int>(110.0f * (1.0f - left))));
  draw->AddImage(t.id, {at.x - half, at.y - half}, {at.x + half, at.y + half}, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, static_cast<int>(255.0f * (1.0f - left))));
}
}  // namespace

void OnSelect(int chapter) {
  g_select_chapter = chapter;
  g_select_at = Now();
}

void DrawStamps(ImGuiIO& io) {
  static Stamp select, results;
  const int chapter = Now() - g_select_at < 120 ? g_select_chapter.load() : 0;
  const bool there = chapter >= 1 && chapter <= prestige::kChapters && (prestige::Seals() >> (chapter - 1) & 1u) != 0u && !menu_pages::IsOpen();
  const int stamped = stage_flow::IsOnResultsScreen() ? prestige::StampedNow() : 0;
  if (!g_drawer) return;
  DrawStamp(io, select, there ? chapter : 0, {1150.0f, 512.0f}, 76.0f);
  DrawStamp(io, results, stamped, {1130.0f, 150.0f}, 128.0f);
}

void OnMainLoopTick(PPCContext& ctx, uint8_t* base) {
  std::vector<Sound> sounds;
  {
    std::lock_guard lock(g_sound_mutex);
    if (g_sounds.empty()) return;
    sounds.swap(g_sounds);
  }
  for (const Sound sound : sounds) {
    for (size_t i = 0; i < kSounds.size(); ++i) {
      if (kSounds[i].first != sound) continue;
      const uint32_t name = NameOf(i);
      if (name == 0u) continue;
      PPCContext call = ctx;
      call.r3.u64 = name;
      call.r4.u64 = 0u;
      __imp__sub_82591818(call, base);
      if (testbot::Active()) REXLOG_INFO("[test] prestige sound {} -> {}", kSounds[i].second, call.r3.s32);
    }
  }
}

std::shared_ptr<const CardSheet> Card(int level) {
  if (level < 1 || level > prestige::kMaxLevel) return nullptr;
  std::lock_guard lock(g_cards_mutex);
  auto& card = g_cards[level];
  if (!card.valid()) card = std::async(std::launch::async, MakeCard, level).share();
  return card.wait_for(std::chrono::seconds(0)) == std::future_status::ready ? card.get() : nullptr;
}

void TestJump(int page, double at) {
  g_jump_at = static_cast<float>(at);
  g_jump = page;
}
void TestHoldA(bool down) { g_hold_a = down ? 1 : 0; }
std::string TestDescribe() { return std::string(menu_pages::IsOpen() ? "open" : "closed") + (g_playing ? " playing" : "") + (g_look_only ? " to look" : "") +
         (prestige::StampedNow() ? " stamped " + std::to_string(prestige::StampedNow()) : ""); }

}  // namespace harmony::prestige_page
