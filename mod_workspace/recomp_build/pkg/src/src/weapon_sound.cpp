// Own sounds for a weapon's command special: see weapon_sound.h.

#include "weapon_sound.h"
#include "yamato_id.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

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

#include <rex/logging.h>

namespace harmony::weapon_sound {
namespace {

struct Entry {
  uint32_t weapon;
  const char* file;
  float loud = 1.0f;  // next to the others
};
constexpr Entry kEntries[] = {
    {harmony::kYamatoWeaponId, "yamato_special.mp3"},  // Yamato
    {kSorinPerfect, "sorin_perfect.wav"},
    {kSorinShatter, "sorin_shatter.wav", 1.5f},
    {kSorinCuts, "sorin_crush_cuts.wav"},
};
constexpr size_t kEntryCount = std::size(kEntries);

constexpr ma_uint32 kRate = 48000;
constexpr size_t kVoices = 4;  // per clip; a new one takes over the oldest
// Loudness of the sounds a clip replaces (the Muramasa family's special), measured in the game's
// output as the RMS of 0.6 s, full sound effect volume, nearest distance. Clips are brought to it.
constexpr float kTargetRms = 0.092f;
constexpr float kMaxPeak = 0.7f;           // room for the game's own sounds next to it
constexpr float kSilence = 0.01f;          // -40 dB: what is quieter at the start is skipped

constexpr uint32_t kSfxCategory = 5u;           // sub_8259A0D0: the options menu's SFX volume
constexpr uint32_t kCameraMode = 0x8291CB80u;   // u32, 7..11: how much of the map is on screen
constexpr uint32_t kCameraPos = 0x82930B14u;    // f32 x, y

// Per camera mode, from sub_82591D70 and the volume curves of DHD_Sound.xgs.
struct Mode {
  float height;                  // the listener's distance from the map's plane
  float full_pan;                // a sound nearer than this is panned less
  std::array<float, 3> dist;     // volume curve: distance ...
  std::array<float, 3> decibel;  // ... and volume
};
constexpr Mode kModes[5] = {
    {100.0f, 250.0f, {220.0f, 400.0f, 900.0f}, {-0.13f, -6.0f, -96.0f}},
    {500.0f, 1250.0f, {360.0f, 650.0f, 1600.0f}, {0.0f, -6.0f, -96.0f}},
    {1000.0f, 2000.0f, {1000.0f, 1650.0f, 2500.0f}, {0.0f, -7.14f, -96.0f}},
    {2000.0f, 0.0f, {2100.0f, 3600.0f, 4500.0f}, {0.0f, -4.0f, -96.0f}},
    {2000.0f, 0.0f, {0.0f, 2000.0f, 3000.0f}, {-4.0f, -5.0f, -8.0f}},
};

constexpr ma_uint64 kFadeMs = 120;  // of a clip whose player starts the next one

struct Clip {
  void* pcm = nullptr;  // stereo f32, kRate
  float gain = 1.0f;
  ma_audio_buffer_ref source[kVoices]{};
  ma_sound sound[kVoices]{};
  uint32_t player[kVoices]{};  // who started it last
  size_t voices = 0;
  size_t next = 0;
};

struct Request {
  size_t entry = 0;
  uint32_t player = 0;
  float gain = 0.0f;
  float pan = 0.0f;
};

std::filesystem::path g_dirs[2];  // the player's own first
std::array<std::atomic<bool>, kEntryCount> g_ready{};
std::atomic<float> g_sfx{1.0f};

std::mutex g_mutex;
std::condition_variable g_cv;
std::array<Request, 8> g_queue{};  // guarded by g_mutex, as the two below
size_t g_queued = 0;
bool g_stop = false;
std::thread g_thread;

std::filesystem::path FindFile(const char* name) {
  std::error_code ec;
  for (const auto& dir : g_dirs) {
    if (!dir.empty() && std::filesystem::is_regular_file(dir / name, ec)) return dir / name;
  }
  return {};
}

bool Load(ma_engine* engine, const Entry& entry, Clip* clip) {
  const auto path = FindFile(entry.file);
  if (path.empty()) {
    REXLOG_INFO("[mod] weapon sound: {} not found, the game's own sounds play", entry.file);
    return false;
  }
  ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 2, kRate);
  ma_decoder decoder{};
#if defined(_WIN32)
  ma_result res = ma_decoder_init_file_w(path.wstring().c_str(), &config, &decoder);
#else
  ma_result res = ma_decoder_init_file(path.string().c_str(), &config, &decoder);
#endif
  constexpr ma_uint64 kMaxFrames = kRate * 10u;
  ma_uint64 frames = 0;
  if (res == MA_SUCCESS) {
    clip->pcm = ma_malloc(static_cast<size_t>(kMaxFrames) * 2u * sizeof(float), nullptr);
    if (clip->pcm) ma_decoder_read_pcm_frames(&decoder, clip->pcm, kMaxFrames, &frames);
    ma_decoder_uninit(&decoder);
  }
  const auto* pcm = static_cast<const float*>(clip->pcm);
  size_t start = 0;
  const size_t count = static_cast<size_t>(frames);
  while (start < count && std::max(std::abs(pcm[2 * start]), std::abs(pcm[2 * start + 1])) < kSilence) ++start;
  if (start == count) {
    REXLOG_WARN("[mod] weapon sound: could not read {} (code {})", entry.file, static_cast<int>(res));
    return false;
  }
  // The loudest 0.6 s decides the level.
  const size_t window = std::min<size_t>(count - start, kRate * 6u / 10u);
  double sum = 0.0, loudest = 0.0;
  float peak = 0.0f;
  auto square = [&](size_t i) { return double(pcm[2 * i]) * pcm[2 * i] + double(pcm[2 * i + 1]) * pcm[2 * i + 1]; };
  for (size_t i = start; i < count; ++i) {
    sum += square(i);
    if (i >= start + window) sum -= square(i - window);
    loudest = std::max(loudest, sum);
    peak = std::max({peak, std::abs(pcm[2 * i]), std::abs(pcm[2 * i + 1])});
  }
  const float rms = static_cast<float>(std::sqrt(loudest / (2.0 * static_cast<double>(window))));
  clip->gain = std::min(entry.loud * kTargetRms / rms, kMaxPeak / peak);
  constexpr ma_uint32 kFlags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
  for (; clip->voices < kVoices; ++clip->voices) {
    ma_audio_buffer_ref& source = clip->source[clip->voices];
    ma_audio_buffer_ref_init(ma_format_f32, 2, pcm + 2 * start, count - start, &source);
    source.sampleRate = kRate;
    if (ma_sound_init_from_data_source(engine, &source, kFlags, nullptr, &clip->sound[clip->voices]) != MA_SUCCESS) {
      break;
    }
  }
  REXLOG_INFO("[mod] weapon sound: {} loaded, {:.2f} s, {:.3f} s silence skipped, level {:.3f} -> x{:.2f}",
              entry.file, static_cast<float>(count - start) / kRate, static_cast<float>(start) / kRate, rms,
              clip->gain);
  return clip->voices > 0;
}

void Start(Clip& clip, const Request& request) {
  for (size_t v = 0; v < clip.voices; ++v) {
    if (v == clip.next || clip.player[v] != request.player) continue;
    clip.player[v] = 0;
    if (ma_sound_is_playing(&clip.sound[v])) ma_sound_stop_with_fade_in_milliseconds(&clip.sound[v], kFadeMs);
  }
  ma_sound& sound = clip.sound[clip.next];
  clip.player[clip.next] = request.player;
  clip.next = (clip.next + 1) % clip.voices;
  ma_sound_stop(&sound);
  // Take back the fade and the stop time of an earlier use.
  ma_sound_set_fade_in_milliseconds(&sound, 1.0f, 1.0f, 0);
  ma_sound_set_stop_time_in_pcm_frames(&sound, ~ma_uint64{0});
  ma_sound_seek_to_pcm_frame(&sound, 0);
  ma_sound_set_volume(&sound, clip.gain * request.gain);
  ma_sound_set_pan(&sound, request.pan);
  ma_sound_start(&sound);
}

void Worker() {
  bool found = false;
  for (const Entry& entry : kEntries) found |= !FindFile(entry.file).empty();
  if (!found) {
    REXLOG_INFO("[mod] weapon sound: no clip found, the game's own sounds play");
    return;
  }
  ma_engine_config config = ma_engine_config_init();
  config.sampleRate = kRate;
  config.channels = 2;
  ma_engine engine{};
  if (ma_engine_init(&config, &engine) != MA_SUCCESS) {
    REXLOG_WARN("[mod] weapon sound: could not open the audio device");
    return;
  }
  std::array<Clip, kEntryCount> clips{};
  for (size_t i = 0; i < kEntryCount; ++i) g_ready[i].store(Load(&engine, kEntries[i], &clips[i]));

  std::array<Request, 8> work{};
  for (;;) {
    size_t count = 0;
    {
      std::unique_lock lock(g_mutex);
      g_cv.wait(lock, [] { return g_stop || g_queued > 0; });
      if (g_stop) break;
      count = std::exchange(g_queued, 0);
      std::copy_n(g_queue.begin(), count, work.begin());
    }
    for (size_t i = 0; i < count; ++i) Start(clips[work[i].entry], work[i]);
  }

  for (auto& ready : g_ready) ready.store(false);
  for (Clip& clip : clips) {
    for (size_t v = 0; v < clip.voices; ++v) ma_sound_uninit(&clip.sound[v]);
  }
  ma_engine_uninit(&engine);
  for (Clip& clip : clips) ma_free(clip.pcm, nullptr);
}

float LoadF(rex::memory::Memory* mem, uint32_t addr) {
  return rex::memory::load_and_swap<float>(mem->TranslateVirtual<const uint8_t*>(addr));
}

float CurveDecibel(const Mode& mode, float distance) {
  if (distance <= mode.dist[0]) return mode.decibel[0];
  for (size_t i = 1; i < mode.dist.size(); ++i) {
    if (distance < mode.dist[i]) {
      const float t = (distance - mode.dist[i - 1]) / (mode.dist[i] - mode.dist[i - 1]);
      return mode.decibel[i - 1] + t * (mode.decibel[i] - mode.decibel[i - 1]);
    }
  }
  return mode.decibel.back();
}

size_t IndexOf(uint32_t weapon) {
  size_t i = 0;
  while (i < kEntryCount && kEntries[i].weapon != weapon) ++i;
  return i;
}

}  // namespace

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  if (g_thread.joinable()) return;
  g_dirs[0] = user_data_root / "hrmod";
  g_dirs[1] = !game_data_root.empty() ? game_data_root / "data" / "hrmod"
                                      : user_data_root.parent_path() / "game" / "assets" / "data" / "hrmod";
  g_thread = std::thread(Worker);
}

void Shutdown() {
  {
    std::lock_guard lock(g_mutex);
    g_stop = true;
  }
  g_cv.notify_one();
  if (g_thread.joinable()) g_thread.join();
}

bool Ready(uint32_t weapon) {
  const size_t i = IndexOf(weapon);
  return i < kEntryCount && g_ready[i].load(std::memory_order_relaxed);
}

void PlayAt(uint32_t weapon, uint32_t player, float x, float y) {
  auto* mem = REX_KERNEL_MEMORY();
  const size_t entry = IndexOf(weapon);
  if (!mem || entry == kEntryCount || !g_ready[entry].load()) return;  // a clip that isn't there has no voices
  const uint32_t mode_index =
      rex::memory::load_and_swap<uint32_t>(mem->TranslateVirtual<const uint8_t*>(kCameraMode)) - 7u;
  const Mode& mode = kModes[std::min<uint32_t>(mode_index, 4u)];
  const float dx = x - LoadF(mem, kCameraPos), dy = y - LoadF(mem, kCameraPos + 4u);
  const float distance = std::sqrt(dx * dx + dy * dy + mode.height * mode.height);
  const float decibel = CurveDecibel(mode, distance);
  Request request;
  request.entry = entry;
  request.player = player;
  request.gain = g_sfx.load(std::memory_order_relaxed) * std::pow(10.0f, decibel / 20.0f);
  request.pan = std::clamp(dx / distance, -1.0f, 1.0f);
  if (distance < mode.full_pan) request.pan *= distance / mode.full_pan;
  {
    std::lock_guard lock(g_mutex);
    if (g_queued == g_queue.size()) return;
    g_queue[g_queued++] = request;
  }
  g_cv.notify_one();
}

void OnCategoryVolume(uint32_t category, uint32_t volume) {
  if (category == kSfxCategory) g_sfx.store(std::min(volume, 127u) / 127.0f, std::memory_order_relaxed);
}

}  // namespace harmony::weapon_sound
