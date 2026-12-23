// Mastery level-up popup: see level_up.h.

#include "level_up.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <cstring>
#include <string>
#include <thread>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/types.h>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
// Header only: the implementation is compiled in jukebox.cpp with the same options.
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "../third_party/miniaudio.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

#include "test_audio.h"  // after miniaudio.h and its options

#include <rex/logging.h>

#include "mod_extras.h"
#include "ui_layout.h"
#include "card_sound.h"

// PlayCue(guest_cstr_cue_name, r4 = 0) -> cue handle or -1: plays any sound by name through the
// game's global sound manager (the jukebox uses it for BGM; sub_82599310 uses it for every SE).
extern "C" REX_FUNC(__imp__sub_82591818);

namespace harmony::level_up {
namespace {

using Clock = std::chrono::steady_clock;

constexpr const char* kOverlayId = "##hrmod_level_up";
constexpr float kShowSec = 3.5f;   // fully visible
constexpr float kFadeSec = 0.6f;   // then fades out
constexpr size_t kMaxShown = 3;    // newest ones; older ones drop off

struct Entry {
  uint32_t gid = 0;
  int level = 0;
  std::string name;  // filled on the ImGui thread (the name lookup takes the extras mutex)
  Clock::time_point at{};
};

std::atomic<bool> g_enabled{true};
std::atomic<bool> g_sound{true};
std::atomic<bool> g_what{true};
std::atomic<int> g_volume{80};
std::filesystem::path g_hrmod_dir;       // user_data/hrmod: the player's own level_up.* file
std::filesystem::path g_game_hrmod_dir;  // <game data>/data/hrmod: the bundled "What!?" clip

// Custom jingle: a small worker owns its own miniaudio engine (the jukebox's lives on the
// jukebox thread), so the game thread never waits on audio.
struct Player {
  std::mutex mutex;
  std::condition_variable cv;
  int pending = 0;
  bool hush = false;
  bool stop = false;
  std::thread thread;
};
Player g_player;

constexpr const char* kSoundNames[] = {"level_up.wav", "level_up.ogg", "level_up.mp3", "level_up.flac"};

constexpr const char* kWhatName = "level_up_what.mp3";

std::filesystem::path FindOwnSound() {
  if (g_hrmod_dir.empty()) return {};
  std::error_code ec;
  for (const char* n : kSoundNames) {
    auto p = g_hrmod_dir / n;
    if (std::filesystem::is_regular_file(p, ec)) return p;
  }
  return {};
}

std::filesystem::path FindWhatSound() {
  if (g_game_hrmod_dir.empty()) return {};
  std::error_code ec;
  auto p = g_game_hrmod_dir / kWhatName;
  if (std::filesystem::is_regular_file(p, ec)) return p;
  return {};
}

// The file the jingle plays: the player's own first, then the bundled clip (if on), else none
// (= the game's own sound).
std::filesystem::path FindCustomSound() {
  if (auto p = FindOwnSound(); !p.empty()) return p;
  if (g_what.load(std::memory_order_relaxed)) return FindWhatSound();
  return {};
}

void PlayerLoop() {
  ma_engine eng{};
  ma_sound snd{};
  bool snd_ok = false;
  bool eng_ok = false;
  bool eng_failed = false;
  for (;;) {
    {
      std::unique_lock lock(g_player.mutex);
      g_player.cv.wait(lock, [] { return g_player.stop || g_player.hush || g_player.pending > 0; });
      if (g_player.stop) break;
      if (g_player.hush) {
        g_player.hush = false;
        g_player.pending = 0;
        if (snd_ok) ma_sound_stop_with_fade_in_milliseconds(&snd, 120);
        continue;
      }
      g_player.pending = 0;
    }
    const auto path = FindCustomSound();
    if (path.empty()) continue;
    if (!eng_ok && !eng_failed) {
      ma_engine_config cfg = ma_engine_config_init();
      if (test_audio::InitEngine(&cfg, &eng, "level_up") == MA_SUCCESS) {
        eng_ok = true;
      } else {
        eng_failed = true;
        REXLOG_WARN("[mod] level-up jingle: could not open the audio device");
      }
    }
    if (!eng_ok) continue;
    ma_engine_set_volume(&eng, std::clamp(g_volume.load(), 0, 100) / 100.0f);
    if (snd_ok) {
      ma_sound_uninit(&snd);
      snd_ok = false;
    }
    constexpr ma_uint32 kFlags = MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_NO_SPATIALIZATION;
#if defined(_WIN32)
    const ma_result res =
        ma_sound_init_from_file_w(&eng, path.wstring().c_str(), kFlags, nullptr, nullptr, &snd);
#else
    const ma_result res = ma_sound_init_from_file(&eng, path.string().c_str(), kFlags, nullptr, nullptr, &snd);
#endif
    if (res == MA_SUCCESS) {
      snd_ok = true;
      ma_sound_start(&snd);
      REXLOG_INFO("[mod] level-up jingle: playing {}", path.filename().string());
    } else {
      REXLOG_WARN("[mod] level-up jingle: could not play {} (code {})", path.filename().string(),
                  static_cast<int>(res));
    }
  }
  if (snd_ok) ma_sound_uninit(&snd);
  if (eng_ok) ma_engine_uninit(&eng);
}

void QueueCustomSound();

// The game's sound name table: 5763 names of 128 bytes (sub_82599310 looks SE ids up in it).
constexpr uint32_t kSoundNameTable = 0x820E9C40u;
constexpr uint32_t kSoundNameCount = 5763u;
constexpr uint32_t kSoundNameSize = 128u;
constexpr const char* kGameSoundName = "SE_SYS_LEVELUP";

std::atomic<bool> g_game_sound_pending{false};
uint32_t g_game_sound_addr = 0;  // game thread only; 0 = not looked up yet
bool g_game_sound_missing = false;

uint32_t FindGameSoundName() {
  if (g_game_sound_addr != 0u || g_game_sound_missing) return g_game_sound_addr;
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) return 0u;
  const size_t want = std::strlen(kGameSoundName);
  for (uint32_t i = 0; i < kSoundNameCount; ++i) {
    const uint32_t addr = kSoundNameTable + i * kSoundNameSize;
    const auto* p = mem->TranslateVirtual<const char*>(addr);
    if (!p) break;
    if (std::strncmp(p, kGameSoundName, want) == 0 && p[want] == '\0') {
      g_game_sound_addr = addr;
      REXLOG_INFO("[mod] level-up jingle: {} is sound #{}", kGameSoundName, i);
      return addr;
    }
  }
  g_game_sound_missing = true;
  REXLOG_WARN("[mod] level-up jingle: {} not found in the sound table, no game jingle", kGameSoundName);
  return 0u;
}

void QueueJingle() {
  if (FindCustomSound().empty()) {
    g_game_sound_pending.store(true, std::memory_order_relaxed);
  } else {
    QueueCustomSound();
  }
}

void QueueCustomSound() {
  std::lock_guard lock(g_player.mutex);
  if (!g_player.thread.joinable()) return;
  ++g_player.pending;
  g_player.cv.notify_one();
}
std::atomic<int> g_count{0};
std::mutex g_mutex;
std::deque<Entry> g_entries;

}  // namespace

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  g_hrmod_dir = user_data_root / "hrmod";
  if (!game_data_root.empty()) {
    g_game_hrmod_dir = game_data_root / "data" / "hrmod";
  } else if (!user_data_root.empty()) {
    g_game_hrmod_dir = user_data_root.parent_path() / "game" / "assets" / "data" / "hrmod";
  }
  {
    const auto what = FindWhatSound();
    REXLOG_INFO("[mod] level-up jingle: bundled {} {}", kWhatName, what.empty() ? "not found" : "found");
  }
  std::lock_guard lock(g_player.mutex);
  if (!g_player.thread.joinable()) g_player.thread = std::thread(PlayerLoop);
}

void Shutdown() {
  {
    std::lock_guard lock(g_player.mutex);
    g_player.stop = true;
    g_player.cv.notify_one();
  }
  if (g_player.thread.joinable()) g_player.thread.join();
}

void OnMasteryLevelUp(uint32_t gid, int level) {
  g_count.fetch_add(1, std::memory_order_relaxed);
  REXLOG_INFO("[mod] Mastery level up: item {} -> Lv {}", gid, level);
  if (SoundEnabled() && !harmony::card_sound::SixStarPlaying()) QueueJingle();
  if (!Enabled()) return;
  std::lock_guard lock(g_mutex);
  // Same item again while its popup is still up (a fast multi-hit at a low level): update it.
  for (auto& e : g_entries) {
    if (e.gid == gid) {
      e.level = std::max(e.level, level);
      e.at = Clock::now();
      return;
    }
  }
  g_entries.push_back(Entry{gid, level, {}, Clock::now()});
  while (g_entries.size() > kMaxShown) g_entries.pop_front();
}

void OnMainLoopTick(PPCContext& ctx, uint8_t* base) {
  if (!g_game_sound_pending.exchange(false, std::memory_order_relaxed)) return;
  const uint32_t name = FindGameSoundName();
  if (name == 0u) return;
  const PPCContext saved_ctx = ctx;
  ctx.r3.u64 = name;
  ctx.r4.u64 = 0u;
  __imp__sub_82591818(ctx, base);
  const int32_t handle = ctx.r3.s32;
  ctx = saved_ctx;
  if (handle == -1) REXLOG_WARN("[mod] level-up jingle: the game did not play {}", kGameSoundName);
}

bool Enabled() { return g_enabled.load(std::memory_order_relaxed); }
void SetEnabled(bool on) {
  g_enabled.store(on, std::memory_order_relaxed);
  if (!on) {
    std::lock_guard lock(g_mutex);
    g_entries.clear();
  }
}

bool SoundEnabled() { return g_sound.load(std::memory_order_relaxed); }
void HushJingle() {
  g_game_sound_pending.store(false, std::memory_order_relaxed);
  std::lock_guard lock(g_player.mutex);
  g_player.hush = true;
  g_player.cv.notify_one();
}
void SetSoundEnabled(bool on) { g_sound.store(on, std::memory_order_relaxed); }
bool WhatEnabled() { return g_what.load(std::memory_order_relaxed); }
void SetWhatEnabled(bool on) { g_what.store(on, std::memory_order_relaxed); }
int SoundVolume() { return g_volume.load(std::memory_order_relaxed); }
void SetSoundVolume(int pct) { g_volume.store(std::clamp(pct, 0, 100), std::memory_order_relaxed); }

bool DrawSettings() {
  bool changed = false;
  auto tip = [](const char* text) {
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
  };
  bool on = Enabled();
  if (ImGui::Checkbox("Level-up pop-ups for subweapons and spells##hud", &on)) {
    SetEnabled(on);
    changed = true;
  }
  tip("Upper middle, when one of your subweapons, glyphs, spirits or beasts levels up from use.\n"
      "Level ups from a duplicate copy don't show. Only your own, not your teammates'.");
  bool sound = SoundEnabled();
  if (ImGui::Checkbox("Level-up jingle##hud", &sound)) {
    SetSoundEnabled(sound);
    changed = true;
  }
  tip("Plays when the pop-up would (also when the pop-up is hidden).\n"
      "Put your own sound in user_data/hrmod/ as level_up.wav, .ogg, .mp3 or .flac to use it;\n"
      "otherwise the \"What!?\" clip plays (if ticked below), else the game's own level-up sound\n"
      "at your game SFX volume.");
  const bool have_what = !FindWhatSound().empty();
  if (have_what) {
    ImGui::BeginDisabled(!sound);
    bool what = WhatEnabled();
    if (ImGui::Checkbox("\"What!?\" jingle##hud", &what)) {
      SetWhatEnabled(what);
      changed = true;
    }
    tip("Alucard's \"What!?\" from Symphony of the Night as the level-up jingle.\n"
        "Untick for the game's own level-up sound. Your own level_up file wins over both.");
    ImGui::EndDisabled();
  }
  const auto custom = FindCustomSound();
  if (!custom.empty()) {
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", custom.filename().string().c_str());
    ImGui::BeginDisabled(!sound);
    int vol = SoundVolume();
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::SliderInt("Jingle volume##hud", &vol, 0, 100, "%d%%")) {
      SetSoundVolume(vol);
      changed = true;
    }
    ImGui::SameLine();
    ImGui::EndDisabled();
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!sound);
  if (ImGui::SmallButton("Test##hud_jingle")) QueueJingle();
  ImGui::EndDisabled();
  return changed;
}

int TestCount() { return g_count.load(std::memory_order_relaxed); }

void Draw(ImGuiIO& io) {
  const auto now = Clock::now();
  std::deque<Entry> shown;
  {
    std::lock_guard lock(g_mutex);
    while (!g_entries.empty() &&
           std::chrono::duration<float>(now - g_entries.front().at).count() > kShowSec + kFadeSec) {
      g_entries.pop_front();
    }
    if (g_entries.empty()) return;
    shown = g_entries;
  }
  // Names are looked up outside g_mutex: ItemName takes the extras mutex, and the extras code
  // calls SetEnabled (which takes g_mutex) while holding it (F6 > HUD, loading its TOML).
  bool named = false;
  for (auto& e : shown) {
    if (e.name.empty()) {
      e.name = harmony::extras::ItemName(e.gid);
      named = true;
    }
  }
  if (named) {
    std::lock_guard lock(g_mutex);
    for (auto& e : g_entries) {
      if (!e.name.empty()) continue;
      for (const auto& n : shown) {
        if (n.gid == e.gid) e.name = n.name;
      }
    }
  }

  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_AlwaysAutoResize;
  // The window fades with its newest line, so a lone popup disappears smoothly.
  float window_alpha = 0.0f;
  for (const auto& e : shown) {
    const float age = std::chrono::duration<float>(now - e.at).count();
    window_alpha = std::max(window_alpha, std::clamp(1.0f - (age - kShowSec) / kFadeSec, 0.0f, 1.0f));
  }
  ImGui::SetNextWindowBgAlpha(0.6f * window_alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, window_alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
  // Default: upper middle of the screen, under the stage flow banner. Movable/resizable
  // through F6 > HUD > Unlock layout like every other overlay.
  if (harmony::ui_layout::Begin(kOverlayId, ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.14f),
                                ImVec2(0.5f, 0.0f), kFlags)) {
    for (const auto& e : shown) {
      const float age = std::chrono::duration<float>(now - e.at).count();
      const float a = std::clamp(1.0f - (age - kShowSec) / kFadeSec, 0.0f, 1.0f);
      ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.35f, a), "LEVEL UP!");
      ImGui::SameLine();
      ImGui::TextColored(ImVec4(0.95f, 0.95f, 0.97f, a), "%s", e.name.c_str());
      ImGui::SameLine();
      ImGui::TextColored(ImVec4(0.55f, 1.0f, 0.6f, a), "Lv %d", e.level);
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(4);
}

}  // namespace harmony::level_up
