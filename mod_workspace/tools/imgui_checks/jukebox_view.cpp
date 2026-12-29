// Draws the music player and the Jukebox tab (src/jukebox_view.cpp) with the real Dear ImGui and no window, in every look, and presses
// their buttons with a mouse and a controller. See run_jukebox_view.py.
//
//   jukebox_view <install folder, or -> <output folder> [<serif.ttf> <plain.ttf> <plain bold.ttf>]
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "jukebox_view.h"
#include "soft_render.h"

namespace fs = std::filesystem;
namespace jv = harmony::jukebox_view;

namespace {

int g_failed = 0;
void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  g_failed += ok ? 0 : 1;
}

jv::Tab Example() {
  static const std::vector<std::string> kMine = {"Bloody Tears (arranged)", "Clockwork piano", "Moonlit hall, a song with a very long name that does not fit in the list at all, not even nearly",
                                                 "\xE6\x82\xAA\xE9\xAD\x94\xE5\x9F\x8E", "Crème brûlée waltz", "Дракула"};
  static const std::vector<std::string> kTags = {"a.mp3", "b.mp3", "c.mp3", "d.mp3", "e.mp3", "f.mp3"};
  static const std::vector<std::string> kHod = [] {
    std::vector<std::string> v;
    for (int i = 0; i < 44; ++i) v.push_back("Soundtrack " + std::to_string(i + 1) + " (Ch." + std::to_string(i % 11 + 1) + ")");
    return v;
  }();
  jv::Tab t;
  t.now.title = kMine[0];
  t.now.note = "You are the DJ";
  t.now.pos = 84, t.now.len = 186, t.now.playing = t.now.ours = t.now.shuffle = true;
  t.now.volume = 60, t.now.source = 2;
  t.where = "Chapter 1, stage. The game's own music is muted, sounds and voices stay on.";
  t.lobby_sync = t.online = true;
  t.room = "Room AB12, you are the DJ, 2 friends";
  t.cached = 4;
  t.play_modes = {"Game Default + Stage/Boss Overrides", "Lock Selected Track (Everywhere)", "Shuffle All (Custom + Built-in)"};
  t.folder = "music";
  for (size_t i = 0; i < kMine.size(); ++i) t.songs[jv::kMine].push_back({kMine[i], kTags[i], i != 2, i == 0});
  for (const auto& name : kHod) t.songs[jv::kHod].push_back({name, "BGM_X", true, false});
  t.slots = {{"", "Menus and lobby", ""}, {"", "Every boss", kMine[1]}, {"Ch.1", "Stage", ""}, {"", "Boss", kHod[3]}, {"Ch.2", "Stage", ""}, {"", "Boss", ""}};
  t.lobby = {{"Friend", "Night walk", 4.2f, jv::Got::kNo}, {"Friend", "Day walk", 3.1f, jv::Got::kOwned}, {"Other friend", "Tower", 7.7f, jv::Got::kSaving}, {"Other friend", "Cellar", 1.4f, jv::Got::kQueued}};
  t.missing = 1;
  return t;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const fs::path game = fs::path(argv[1]) / "game/assets/data", out = argv[2];
  if (argc > 5) jv::SetTypefaces(argv[3], argv[4], argv[5]);
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasVtxOffset;  // like the SDK: the font's picture is made once
  unsigned char* pixels = nullptr;
  int fw = 0, fh = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &fw, &fh);

  harmony::book::Art art;
  art.read = [&](const std::string& path) {
    std::ifstream in(game / path, std::ios::binary);
    return in ? harmony::game_art::Bytes(std::istreambuf_iterator<char>(in), {}) : harmony::game_art::Bytes{};
  };
  std::vector<std::unique_ptr<Sheet>> sheets;
  art.make = [&](const harmony::game_art::Picture& p, bool sharp) {
    sheets.push_back(std::make_unique<Sheet>(Sheet{p, sharp}));
    return reinterpret_cast<ImTextureID>(sheets.back().get());
  };
  jv::Prepare(&art);

  using Body = std::function<void()>;
  const auto frame = [&](ImVec2 size, const Body& body, const std::string& picture) {
    io.DisplaySize = size;
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    body();
    ImGui::Render();
    if (picture.empty()) return;
    Picture p{static_cast<int>(size.x), static_cast<int>(size.y), {}};
    p.rgb.assign(static_cast<size_t>(p.w * p.h * 3), 0.24f);
    p.Draw(ImGui::GetDrawData(), io.Fonts->TexData);
    p.Save(out / (picture + ".ppm"));
  };

  // ---- The small player
  jv::Press got;
  const auto player = [&](const jv::Player& p, jv::Look look, bool all, float scale, ImVec2 at) {
    ImGui::SetNextWindowPos(at);
    ImGui::SetNextWindowSize(jv::PlayerSize(all, p.mouse_hint, scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {1.0f, 1.0f});
    ImGui::PushID(static_cast<int>(at.x * 7.0f + at.y));
    ImGui::Begin(("##p" + std::to_string(static_cast<int>(at.x)) + "_" + std::to_string(static_cast<int>(at.y))).c_str(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground);
    bool held = false;
    const jv::Press press = jv::DrawPlayer(p, look, all, scale, 1.0f, true, &held);
    if (press.what != jv::Do::kNothing) got = press;
    ImGui::End();
    ImGui::PopID();
    ImGui::PopStyleVar(3);
  };
  const jv::Tab example = Example();
  jv::Player song = example.now, hod = song, off = song, hint = song;
  hod.title = "Soundtrack 7 (Ch.7)", hod.len = 0.0f, hod.sub = "HoD soundtrack, next song in 1:40", hod.note = "From Friend", hod.playing = false;
  off.title = "Menu / Lobby Theme", off.len = 0.0f, off.sub = "Game music. Numpad 5 starts the jukebox.", off.note = "", off.ours = off.playing = off.shuffle = false;
  hint.mouse_hint = hint.paused = hint.pinned = true, hint.playing = false, hint.note = "", hint.title = "A song with a name that is much too long for this place";
  for (const float scale : {1.0f, 2.0f}) {
    const auto all = [&] {
      for (int l = 0; l < 3; ++l) {
        const auto look = static_cast<jv::Look>(l);
        const float x = (10.0f + 304.0f * static_cast<float>(l)) * scale;
        float y = 10.0f * scale;
        for (const jv::Player* p : {&song, &hod, &off, &hint}) {
          player(*p, look, false, scale, {x, y}), y += 54.0f * scale;
          player(*p, look, true, scale, {x, y}), y += (p->mouse_hint ? 145.0f : 127.0f) * scale;
        }
      }
    };
    frame({922.0f * scale, 760.0f * scale}, all, "");
    frame({922.0f * scale, 760.0f * scale}, all, scale == 1.0f ? "player" : "player_large");
  }

  // Its buttons with the mouse.
  const ImVec2 screen(400.0f, 200.0f), at(20.0f, 30.0f);
  const auto click = [&](float x, float y) {
    const Body body = [&] { player(song, jv::Look::kBrass, true, 1.0f, at); };
    got = {};
    io.AddMousePosEvent(at.x + x, at.y + y);
    frame(screen, body, ""), frame(screen, body, "");
    io.AddMouseButtonEvent(0, true);
    frame(screen, body, "");
    io.AddMouseButtonEvent(0, false);
    frame(screen, body, ""), frame(screen, body, "");
    return got;
  };
  Check(click(23, 67).what == jv::Do::kPrev, "previous");
  Check(click(54, 67).what == jv::Do::kPlayPause, "play / pause");
  Check(click(85, 67).what == jv::Do::kNext, "next");
  Check(click(124, 67).what == jv::Do::kShuffle, "shuffle");
  Check(click(153, 67).what == jv::Do::kRepeat, "repeat");
  Check(click(30, 98).what == jv::Do::kSource && got.value == 0.0f, "source: custom");
  Check(click(250, 98).what == jv::Do::kGameMusic, "game music");
  const jv::Press loud = click(225, 67);
  Check(loud.what == jv::Do::kVolume && loud.value > 20.0f && loud.value < 90.0f && loud.value != 60.0f, "volume bar (" + std::to_string(loud.value) + ")");
  const jv::Press seek = click(200, 40);
  Check(seek.what == jv::Do::kSeek && seek.value > 100.0f && seek.value < 150.0f, "time bar, when it is let go (" + std::to_string(seek.value) + ")");
  io.AddMousePosEvent(-1000.0f, -1000.0f);

  // ---- The tab
  jv::Tab tab = example;
  jv::TabState state;
  std::vector<jv::Press> presses;
  ImVec2 size(695.0f, 625.0f);
  const Body draw_tab = [&] {
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    for (const jv::Press& p : jv::DrawTab(tab, state)) presses.push_back(p);
    ImGui::End();
  };
  for (int l = 0; l < 3; ++l) {
    tab.look = static_cast<jv::Look>(l);
    const std::string look = jv::kLookNames[l];
    for (int page = 0; page < 5; ++page) {
      state.page = static_cast<jv::Page>(page);
      for (int i = 0; i < 3; ++i) frame(size, draw_tab, "");
      frame(size, draw_tab, "tab_" + look + "_" + std::to_string(page + 1));
    }
  }
  // Everything that shows only now and then, in a narrow window.
  jv::Tab busy = example;
  busy.look = jv::Look::kBrass, busy.can_save = true, busy.play_mode = 1;
  busy.sync = {true, 0.4f, "Getting Night walk from Friend, 1.7 of 4.2 MB"}, busy.save = {true, 0.7f, "Saving Tower, 5.4 of 7.7 MB, 2 more waiting"};
  tab = busy, size = {410.0f, 640.0f}, state.page = jv::Page::kMine;
  for (int i = 0; i < 3; ++i) frame(size, draw_tab, "");
  frame(size, draw_tab, "tab_narrow");

  // The controller reaches every button of the tab, and none of it was pressed by drawing alone.
  Check(presses.empty(), "nothing is pressed by itself");
  size = {695.0f, 625.0f};
  std::set<jv::Do> done;
  const auto press = [&](ImGuiKey key) {
    presses.clear();
    io.AddKeyEvent(key, true);
    frame(size, draw_tab, "");
    io.AddKeyEvent(key, false);
    frame(size, draw_tab, ""), frame(size, draw_tab, "");
    for (const jv::Press& p : presses) done.insert(p.what);
  };
  for (int page = 0; page < 5; ++page) {
    tab = example;
    tab.can_save = tab.save.on = true;
    for (const ImGuiKey way : {ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadLeft}) {
      state = {}, state.page = static_cast<jv::Page>(page);
      ImGui::SetWindowFocus("Settings");
      frame(size, draw_tab, ""), frame(size, draw_tab, "");
      for (int row = 0; row < 16; ++row) {
        for (int i = 0; i < 6 && way == ImGuiKey_GamepadDpadRight; ++i) press(ImGuiKey_GamepadDpadLeft);  // from the first of the row
        for (int i = 0; i < 6; ++i) {
          press(ImGuiKey_GamepadFaceDown);
          if (ImGui::GetCurrentContext()->OpenPopupStack.Size > 0) press(ImGuiKey_GamepadDpadDown), press(ImGuiKey_GamepadFaceDown);
          if (ImGui::GetCurrentContext()->OpenPopupStack.Size > 0) press(ImGuiKey_GamepadFaceRight);
          state.page = static_cast<jv::Page>(page);
          press(way);
        }
        press(ImGuiKey_GamepadDpadDown);
      }
    }
  }
  const std::pair<jv::Do, const char*> kAll[] = {
      {jv::Do::kPrev, "previous"}, {jv::Do::kPlayPause, "play"}, {jv::Do::kNext, "next"}, {jv::Do::kShuffle, "shuffle"}, {jv::Do::kRepeat, "repeat"},
      {jv::Do::kGameMusic, "game music"}, {jv::Do::kSource, "source"}, {jv::Do::kSaveSong, "save song"}, {jv::Do::kCancelSave, "cancel"}, {jv::Do::kLobbySync, "sync"},
      {jv::Do::kLobbyShare, "share"}, {jv::Do::kClearCache, "clear cache"}, {jv::Do::kPlayMode, "playback mode"}, {jv::Do::kOpenFolder, "open folder"}, {jv::Do::kRescan, "rescan"},
      {jv::Do::kAllOn, "all on"}, {jv::Do::kAllOff, "all off"}, {jv::Do::kTick, "shuffle tick"}, {jv::Do::kPlaySong, "play a song"}, {jv::Do::kOverride, "stage song"},
      {jv::Do::kClearOverrides, "clear all"}, {jv::Do::kRefreshLobby, "refresh"}, {jv::Do::kFetchAll, "download all"}, {jv::Do::kFetchLobby, "download one"}, {jv::Do::kLook, "look"},
      {jv::Do::kMiniMode, "small player mode"}};
  for (const auto& [what, name] : kAll) Check(done.contains(what), std::string("controller: ") + name);
  std::printf("%s\n", g_failed == 0 ? "PASS" : "FAILED");
  ImGui::DestroyContext();
  return g_failed == 0 ? 0 : 1;
}
