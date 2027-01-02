// The jingles of picked up enemy cards: see card_sound.h.

#include "card_sound.h"
#include "level_up.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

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

namespace harmony::card_sound {
namespace {

// Loudness, as the RMS of the loudest 0.6 s in the game's output: over the stage music (0.04 to 0.058), 3 dB under a
// player's own level_up.mp3 (0.131). The game's SE_SYS_LEVELUP is only 0.037, quieter than the music. Gold comes out
// at this, green and blue a little lower.
constexpr float kCardRms = 0.092f;
constexpr float kSixStarRms = 0.116f;  // 2 dB over the gold card

// By cards_core.h Kind: the later, the rarer.
constexpr const char* kFiles[] = {"card_pickup_blue.wav", "card_pickup_green.wav", "card_pickup_gold.wav",
                                   "achievement.wav", "six_star_drop.wav", "countdown/bell.wav", "countdown/tick.wav"};
constexpr size_t kCount = std::size(kFiles);
constexpr size_t kGoldCard = 2, kAchievement = 3, kSixStar = 4, kBell = 5, kTick = 6;

constexpr ma_uint32 kRate = 48000;
constexpr size_t kVoices = 2;  // per clip: one can still fade out
constexpr float kMaxPeak = 0.7f;  // room for the game's own sounds next to it
constexpr float kTickPeak = 0.85f;  // so short that it sounds softer than its peak
constexpr float kSixStarPeak = 0.85f;  // it may stand out more
constexpr float kSilence = 0.01f;  // -40 dB: what is quieter at the start is skipped

constexpr uint32_t kSfxCategory = 5u;  // sub_8259A0D0: the options menu's SFX volume

constexpr ma_uint64 kFadeMs = 120;  // of a jingle that a new one replaces

struct Clip {
  void* pcm = nullptr;  // stereo f32, kRate
  float gain = 1.0f;
  ma_audio_buffer_ref source[kVoices]{};
  ma_sound sound[kVoices]{};
  bool on[kVoices]{};  // started and not fading out
  size_t voices = 0;
  size_t next = 0;
};

struct Request {
  size_t kind = 0;
  float gain = 0.0f;
};

std::filesystem::path g_dirs[2];  // the player's own first
std::array<std::atomic<bool>, kCount> g_ready{};
std::array<std::atomic<int>, kCount> g_length_ms{};
std::atomic<float> g_sfx{1.0f};
std::atomic<bool> g_six_star_on{true};
std::atomic<int64_t> g_six_star_until{0};  // NowMs() when the chime is over

int64_t NowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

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

bool Load(ma_engine* engine, size_t kind, Clip* clip) {
  const char* file = kFiles[kind];
  const auto path = FindFile(file);
  if (path.empty()) {
    REXLOG_INFO("[mod] card sound: {} not found, the game's item sound plays", file);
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
    REXLOG_WARN("[mod] card sound: could not read {} (code {})", file, static_cast<int>(res));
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
  clip->gain = kind == kSixStar ? std::min(kSixStarRms / rms, kSixStarPeak / peak) : std::min(kCardRms / rms, (kind == kTick ? kTickPeak : kMaxPeak) / peak);
  g_length_ms[kind].store(static_cast<int>((count - start) * 1000u / kRate));
  constexpr ma_uint32 kFlags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
  for (; clip->voices < kVoices; ++clip->voices) {
    ma_audio_buffer_ref& source = clip->source[clip->voices];
    ma_audio_buffer_ref_init(ma_format_f32, 2, pcm + 2 * start, count - start, &source);
    source.sampleRate = kRate;
    if (ma_sound_init_from_data_source(engine, &source, kFlags, nullptr, &clip->sound[clip->voices]) != MA_SUCCESS) {
      break;
    }
  }
  REXLOG_INFO("[mod] card sound: {} loaded, {:.2f} s, {:.3f} s silence skipped, level {:.3f} -> x{:.2f}",
              file, static_cast<float>(count - start) / kRate, static_cast<float>(start) / kRate, rms,
              clip->gain);
  return clip->voices > 0;
}

// Silent while a rarer card's jingle is on, or the same one has only just begun. Else the other one fades out.
void Start(std::array<Clip, kCount>& clips, const Request& request) {
  constexpr float kJustBegun = 0.25f;
  for (size_t i = request.kind; i < kCount; ++i) {
    for (size_t v = 0; v < clips[i].voices; ++v) {
      ma_sound& sound = clips[i].sound[v];
      float at = 0.0f;
      if (!clips[i].on[v] || !ma_sound_is_playing(&sound)) continue;
      ma_sound_get_cursor_in_seconds(&sound, &at);
      if (i > request.kind || at < kJustBegun) return;
    }
  }
  for (Clip& clip : clips) {
    for (size_t v = 0; v < clip.voices; ++v) {
      if (std::exchange(clip.on[v], false) && ma_sound_is_playing(&clip.sound[v])) {
        ma_sound_stop_with_fade_in_milliseconds(&clip.sound[v], kFadeMs);
      }
    }
  }
  Clip& clip = clips[request.kind];
  if (clip.voices == 0) return;
  ma_sound& sound = clip.sound[clip.next];
  clip.on[clip.next] = true;
  clip.next = (clip.next + 1) % clip.voices;
  ma_sound_stop(&sound);
  // Take back the fade and the stop time of an earlier use.
  ma_sound_set_fade_in_milliseconds(&sound, 1.0f, 1.0f, 0);
  ma_sound_set_stop_time_in_pcm_frames(&sound, ~ma_uint64{0});
  ma_sound_seek_to_pcm_frame(&sound, 0);
  ma_sound_set_volume(&sound, clip.gain * request.gain);
  ma_sound_start(&sound);
  REXLOG_INFO("[mod] card sound: playing {}", kFiles[request.kind]);
}

void Worker() {
  bool found = false;
  for (const char* file : kFiles) found |= !FindFile(file).empty();
  if (!found) {
    REXLOG_INFO("[mod] card sound: no clip found, the game's item sound plays");
    return;
  }
  ma_engine_config config = ma_engine_config_init();
  config.sampleRate = kRate;
  config.channels = 2;
  ma_engine engine{};
  if (test_audio::InitEngine(&config, &engine, "cards") != MA_SUCCESS) {
    REXLOG_WARN("[mod] card sound: could not open the audio device");
    return;
  }
  std::array<Clip, kCount> clips{};
  for (size_t i = 0; i < kCount; ++i) g_ready[i].store(Load(&engine, i, &clips[i]));
  float card_gain = 1.0f;  // the same for all cards, so none is louder than the level-up jingle
  for (size_t i = 0; i <= kGoldCard; ++i) {
    if (g_ready[i].load()) card_gain = std::min(card_gain, clips[i].gain);
  }
  for (size_t i = 0; i <= kGoldCard; ++i) clips[i].gain = card_gain;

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
    for (size_t i = 0; i < count; ++i) Start(clips, work[i]);
  }

  for (auto& ready : g_ready) ready.store(false);
  for (Clip& clip : clips) {
    for (size_t v = 0; v < clip.voices; ++v) ma_sound_uninit(&clip.sound[v]);
  }
  ma_engine_uninit(&engine);
  for (Clip& clip : clips) ma_free(clip.pcm, nullptr);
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

bool Ready(uint32_t kind) { return kind < kCount && g_ready[kind].load(std::memory_order_relaxed); }

void Play(uint32_t kind) {
  if (kind >= kCount) return;
  {
    std::lock_guard lock(g_mutex);
    if (g_queued == g_queue.size()) return;
    g_queue[g_queued++] = {kind, g_sfx.load(std::memory_order_relaxed)};
  }
  g_cv.notify_one();
}

void PlayAchievement() {
  if (Ready(kAchievement)) Play(kAchievement);
}

void PlayCountdown(bool tick) {
  const size_t kind = tick ? kTick : kBell;
  if (Ready(static_cast<uint32_t>(kind))) Play(static_cast<uint32_t>(kind));
}

bool SixStarEnabled() { return g_six_star_on.load(std::memory_order_relaxed); }
void SetSixStarEnabled(bool on) { g_six_star_on.store(on, std::memory_order_relaxed); }
bool SixStarPlaying() { return NowMs() < g_six_star_until.load(std::memory_order_relaxed); }

void PlaySixStar() {
  if (!SixStarEnabled()) return;
  const size_t kind = Ready(kSixStar) ? kSixStar : kGoldCard;
  if (!Ready(kind)) return;
  g_six_star_until.store(NowMs() + g_length_ms[kind].load(), std::memory_order_relaxed);
  harmony::level_up::HushJingle();
  Play(kind);
}

void OnCategoryVolume(uint32_t category, uint32_t volume) {
  if (category == kSfxCategory) g_sfx.store(std::min(volume, 127u) / 127.0f, std::memory_order_relaxed);
}

}  // namespace harmony::card_sound
