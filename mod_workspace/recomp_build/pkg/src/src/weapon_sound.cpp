// Own sounds for a weapon's command special: see weapon_sound.h.

#include "weapon_sound.h"
#include "game_voice.h"
#include "sorin_sound_core.h"
#include "sorin_ultimate_sound_core.h"
#include "sorin_voice_core.h"
#include "testbot.h"
#include "yamato_id.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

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

namespace harmony::weapon_sound {
namespace {

enum class Kind : uint8_t {
  kClip,   // `loud` next to the others, by its loudest 0.6 s
  kTouch,  // short, over or instead of one of the game's: its loudest 0.1 s next to the game's sword sound
  kLoop,   // SetLoop
  kVoice,  // Sorin's: made from the game's own clip number `line`; a new line of his cuts the last one
};
struct Entry {
  uint32_t weapon;
  const char* file;
  float loud = 1.0f;
  Kind kind = Kind::kClip;
  int line = 0;
};
constexpr Entry kFiles[] = {
    {harmony::kYamatoWeaponId, "yamato_special.mp3"},  // Yamato
    {kSorinPerfect, "sorin_perfect.wav", 0.7f},
    {kSorinCutHit + 0, "sorin_cut_hit1.wav", 1.7f, Kind::kTouch},
    {kSorinCutHit + 1, "sorin_cut_hit2.wav", 1.7f, Kind::kTouch},
    {kSorinCutHit + 2, "sorin_cut_hit3.wav", 2.0f, Kind::kTouch},
    {kSorinCutMiss, "sorin_cut_miss.wav", 0.55f, Kind::kTouch},
    {kSorinShatter, "sorin_shatter.wav", 1.5f},
    {kSorinCuts, "sorin_crush_cuts.wav"},
    // The touch of each sword, in the order of SlashOf (sorin_sound_core.h).
    {kSorinSlash + 0, "sorin_slash_threadbare.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 1, "sorin_slash_ashen.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 2, "sorin_slash_widow.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 3, "sorin_slash_courtesy.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 4, "sorin_slash_argument.wav", 0.65f, Kind::kTouch},
    {kSorinSlash + 5, "sorin_slash_valcrest.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 6, "sorin_slash_courtesy1.wav", 0.65f, Kind::kTouch},
    {kSorinSlash + 7, "sorin_slash_argument1.wav", 0.7f, Kind::kTouch},
    {kSorinSlash + 8, "sorin_slash_valcrest1.wav", 0.63f, Kind::kTouch},
    {kSorinSlash + 9, "sorin_slash_valcrest2.wav", 0.66f, Kind::kTouch},
    {kSorinSlash + 10, "sorin_slash_murasame.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 11, "sorin_slash_onimaru.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 12, "sorin_slash_dojigiri.wav", 0.75f, Kind::kTouch},
    {kSorinSlash + 13, "sorin_slash_kusanagi.wav", 0.6f, Kind::kTouch},
    {kSorinSlash + 14, "sorin_slash_starless.wav", 0.7f, Kind::kTouch},
    {kSorinSlash + 15, "sorin_slash_murasame1.wav", 0.63f, Kind::kTouch},
    {kSorinSlash + 16, "sorin_slash_onimaru1.wav", 0.63f, Kind::kTouch},
    {kSorinSlash + 17, "sorin_slash_dojigiri1.wav", 0.78f, Kind::kTouch},
    {kSorinSlash + 18, "sorin_slash_kusanagi1.wav", 0.63f, Kind::kTouch},
    {kSorinSlash + 19, "sorin_slash_starless1.wav", 0.73f, Kind::kTouch},
    {kSorinSlash + 20, "sorin_slash_murasame2.wav", 0.66f, Kind::kTouch},
    {kSorinSlash + 21, "sorin_slash_onimaru2.wav", 0.66f, Kind::kTouch},
    {kSorinSlash + 22, "sorin_slash_dojigiri2.wav", 0.81f, Kind::kTouch},
    {kSorinSlash + 23, "sorin_slash_kusanagi2.wav", 0.66f, Kind::kTouch},
    {kSorinSlash + 24, "sorin_slash_starless2.wav", 0.76f, Kind::kTouch},
    {kSorinSlash + 25, "sorin_slash_bokken.wav", 0.7f, Kind::kTouch},
    {kSorinSlash + 26, "sorin_slash_iron.wav", 0.75f, Kind::kTouch},
    {kSorinSlash + 27, "sorin_slash_iron1.wav", 0.78f, Kind::kTouch},
    {kSorinSlash + 28, "sorin_slash_iron2.wav", 0.81f, Kind::kTouch},
    {kSorinSlash + 29, "sorin_slash_yamato.wav", 0.6f, Kind::kTouch},
    {kSorinReady, "sorin_ready.wav", 0.45f, Kind::kTouch},
    {kSorinSheathe, "sorin_sheathe.wav", 0.45f, Kind::kTouch},
    {kSorinDash, "sorin_dash.wav", 1.0f, Kind::kTouch},
    {kSorinFar, "sorin_far.wav", 1.0f, Kind::kTouch},
    {kSorinBlades, "sorin_blades.wav", 0.8f, Kind::kTouch},
    {kSorinShot, "sorin_shot.wav", 0.7f, Kind::kTouch},
    {kSorinAwaken, "sorin_awaken.wav", 1.3f, Kind::kTouch},
    {kSorinAwakenEnd, "sorin_awaken_end.wav", 0.9f, Kind::kTouch},
    {kSorinSigh, "sorin_sigh.wav", 0.5f, Kind::kTouch},
    {kSorinUltimate, "sorin_ultimate.wav", 1.0f},
    {kSorinUltReady, "sorin_ult_ready.wav", 0.6f, Kind::kTouch},
    {kSorinAura, "sorin_aura_loop.wav", 0.42f, Kind::kLoop},
    {kSorinClub, "sorin_club_loop.wav", 0.5f, Kind::kLoop},
};
constexpr size_t kFileCount = std::size(kFiles), kEntryCount = kFileCount + harmony::sorin::kVoiceLines;
constexpr auto kEntries = [] {
  std::array<Entry, kEntryCount> all{};
  for (size_t i = 0; i < kFileCount; ++i) all[i] = kFiles[i];
  for (int i = 0; i < harmony::sorin::kVoiceLines; ++i) {
    const float loud = i == harmony::sorin::kLineAwaken ? 3.8f : harmony::sorin::ToneOf(i) != harmony::sorin::Tone::kCalm ? 1.5f : harmony::sorin::IsAttackLine(i) ? 0.75f : 0.95f;
    all[kFileCount + static_cast<size_t>(i)] = {kSorinVoice + static_cast<uint32_t>(i), nullptr, loud, Kind::kVoice, i};
  }
  return all;
}();

constexpr ma_uint32 kRate = 48000;
constexpr size_t kVoices = 4;  // per clip; a new one takes over the oldest
// The game's sword sound the same way, as the RMS of its loudest 0.1 s.
constexpr float kSwordRms = 0.114f;
// Loudness of the sounds a clip replaces (the Muramasa family's special), measured in the game's
// output as the RMS of 0.6 s, full sound effect volume, nearest distance. Clips are brought to it.
constexpr float kTargetRms = 0.092f;
constexpr float kMaxPeak = 0.7f;           // room for the game's own sounds next to it
constexpr float kHmphPeak = 0.95f;         // Sorin's hmph has to be heard over his awakening
constexpr float kSofter = 0.7f;            // Sorin's slashes, skills and fire: -3 dB
constexpr float kSilence = 0.01f;          // -40 dB: what is quieter at the start is skipped

constexpr uint32_t kSfxCategory = 5u;           // sub_8259A0D0: the options menu's SFX volume
constexpr uint32_t kVoiceCategory = 17u;        // sub_82591818: what VX_ and VXJ_ cues play in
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
constexpr float kLoopIn = 1.1f, kLoopOut = 0.3f;  // seconds

struct Clip {
  std::vector<float> pcm;  // stereo, kRate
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
  float delay = 0.0f;  // seconds
};

// A loop somebody keeps asking for. Guarded by g_mutex, except what the worker alone uses.
struct Loop {
  size_t entry = 0;
  uint32_t player = 0;
  float gain = 0.0f, pan = 0.0f, seconds = 0.0f;
  std::chrono::steady_clock::time_point asked{};  // last time
  bool on = false;
  int voice = -1;  // worker: its ma_sound
  float level = 0.0f;
};

std::filesystem::path g_dirs[2];  // the player's own first
std::filesystem::path g_sounds;   // the game's sound banks
std::array<std::atomic<bool>, kEntryCount> g_ready{};
std::atomic<float> g_sfx{1.0f}, g_voice{1.0f};

std::mutex g_mutex;
std::condition_variable g_cv;
std::array<Request, 24> g_queue{};  // guarded by g_mutex, as those below
size_t g_queued = 0;
std::array<Loop, 8> g_loops{};
bool g_looping = false;  // one of them is on or fading
bool g_stop = false;
std::thread g_thread;

std::filesystem::path FindFile(const char* name) {
  std::error_code ec;
  for (const auto& dir : g_dirs) {
    if (!dir.empty() && std::filesystem::is_regular_file(dir / name, ec)) return dir / name;
  }
  return {};
}

bool Decode(const Entry& entry, std::vector<float>* pcm) {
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
  constexpr size_t kMaxFrames = kRate * 10u, kStep = kRate / 2u;
  if (res == MA_SUCCESS) {
    ma_uint64 got = kStep;
    for (size_t at = 0; got == kStep && at < kMaxFrames; at += kStep) {
      pcm->resize(2 * (at + kStep));
      got = 0;
      ma_decoder_read_pcm_frames(&decoder, pcm->data() + 2 * at, kStep, &got);
      pcm->resize(2 * (at + static_cast<size_t>(got)));
    }
    pcm->shrink_to_fit();
    ma_decoder_uninit(&decoder);
  }
  if (pcm->empty()) REXLOG_WARN("[mod] weapon sound: could not read {} (code {})", entry.file, static_cast<int>(res));
  return !pcm->empty();
}

// The effects of his sword and skills. His awakening has its own level, the taunt and the dual crush keep theirs.
bool Effect(const Entry& entry) {
  if (entry.weapon == kSorinAwaken || entry.weapon == kSorinSigh || entry.weapon == kSorinClub) return false;
  return entry.kind == Kind::kTouch || entry.kind == Kind::kLoop || entry.weapon == kSorinPerfect;
}
// His dual crush breaks everybody's screen, so everybody hears it, wherever they are.
bool Everywhere(uint32_t weapon) {
  return weapon == kSorinShatter || weapon == kSorinCuts || weapon == kSorinVoice + harmony::sorin::kLineCrush;
}

bool Load(ma_engine* engine, const Entry& entry, std::vector<float> samples, Clip* clip) {
  clip->pcm = std::move(samples);
  const float* pcm = clip->pcm.data();
  const size_t count = clip->pcm.size() / 2;
  size_t start = 0;
  while (start < count && std::max(std::abs(pcm[2 * start]), std::abs(pcm[2 * start + 1])) < kSilence) ++start;
  if (start == count) return false;
  if (entry.kind != Kind::kClip || entry.weapon == kSorinUltimate) start = 0;  // ours: their start is timed
  // Its loudest part decides the level.
  const bool brief = entry.kind != Kind::kClip;
  const size_t window = std::min<size_t>(count - start, brief ? kRate / 10u : kRate * 6u / 10u);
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
  const bool hmph = entry.kind == Kind::kVoice && entry.line == harmony::sorin::kLineAwaken;
  clip->gain = std::min(entry.loud * (brief ? kSwordRms : kTargetRms) / rms, (hmph ? kHmphPeak : kMaxPeak) / peak);
  if (Effect(entry)) clip->gain *= kSofter;
  constexpr ma_uint32 kFlags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
  for (; clip->voices < kVoices; ++clip->voices) {
    ma_audio_buffer_ref& source = clip->source[clip->voices];
    ma_audio_buffer_ref_init(ma_format_f32, 2, pcm + 2 * start, count - start, &source);
    source.sampleRate = kRate;
    if (ma_sound_init_from_data_source(engine, &source, kFlags, nullptr, &clip->sound[clip->voices]) != MA_SUCCESS) {
      break;
    }
    if (entry.kind == Kind::kLoop) ma_sound_set_looping(&clip->sound[clip->voices], MA_TRUE);
  }
  if (entry.kind == Kind::kClip) {
    REXLOG_INFO("[mod] weapon sound: {} loaded, {:.2f} s, {:.3f} s silence skipped, level {:.3f} -> x{:.2f}", entry.file,
                static_cast<float>(count - start) / kRate, static_cast<float>(start) / kRate, rms, clip->gain);
  }
  return clip->voices > 0;
}

// The air in the ultimate's sound, from the game's own blade swings (sorin_ultimate_sound_core.h). Memory only.
void AddAir(std::vector<float>& steel) {
  namespace ult = harmony::sorin::ultimate;
  ult::Mono clips[ult::kAirs];
  int read = 0;
  for (int i = 0; i < ult::kAirs; ++i) {
    harmony::game_voice::Bank bank;
    harmony::game_voice::Wave wave;
    if (!bank.Open(g_sounds / ult::kAirClips[i].bank) || !bank.Decode(static_cast<size_t>(ult::kAirClips[i].index), &wave)) continue;
    clips[i] = {std::move(wave.pcm), static_cast<float>(wave.rate)};
    ++read;
  }
  ult::MixUltimate(steel, static_cast<float>(kRate), clips);
  REXLOG_INFO("[mod] Sorin's ultimate: {} of {} of the game's blade swings mixed in", read, static_cast<int>(ult::kAirs));
}

// Sorin's voice, from the wave bank of the game's own Alucard: Japanese, else English. Memory only.
void LoadVoice(ma_engine* engine, std::array<Clip, kEntryCount>& clips) {
  namespace sorin = harmony::sorin;
  const auto t0 = std::chrono::steady_clock::now();
  for (const char* name : {"VXJ_ALUCARD.xwb", "VX_ALUCARD.xwb"}) {
    harmony::game_voice::Bank bank;
    if (!bank.Open(g_sounds / name)) continue;
    size_t made = 0;
    for (size_t i = kFileCount; i < kEntryCount; ++i) {
      const int line = kEntries[i].line;
      harmony::game_voice::Wave wave;
      if (!bank.Decode(static_cast<size_t>(sorin::BankClip(line)), &wave)) continue;
      const std::vector<float> mono = sorin::MakeVoice(wave.pcm, wave.rate, sorin::ToneOf(line), static_cast<uint32_t>(line) + 1u);
      std::vector<float> both(mono.size() * 2);
      for (size_t k = 0; k < mono.size(); ++k) both[2 * k] = both[2 * k + 1] = mono[k];
      const bool ok = !both.empty() && Load(engine, kEntries[i], std::move(both), &clips[i]);
      g_ready[i].store(ok);
      made += ok;
    }
    REXLOG_INFO("[mod] Sorin's voice: {} of {} lines made from {} in {} ms", made, sorin::kVoiceLines, name,
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    if (made > 0) return;
  }
  REXLOG_INFO("[mod] Sorin's voice: no Alucard voice bank could be read, he keeps the game's voice");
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
  ma_sound_set_start_time_in_pcm_frames(
      &sound, request.delay > 0.0f ? ma_engine_get_time_in_pcm_frames(ma_sound_get_engine(&sound)) +
                                         static_cast<ma_uint64>(request.delay * kRate)
                                   : 0u);
  ma_sound_start(&sound);
}

// A new line of his ends the one he is on.
void HushVoice(std::array<Clip, kEntryCount>& clips, uint32_t player) {
  for (size_t i = kFileCount; i < kEntryCount; ++i) {
    for (size_t v = 0; v < clips[i].voices; ++v) {
      if (clips[i].player[v] != player) continue;
      clips[i].player[v] = 0;
      if (ma_sound_is_playing(&clips[i].sound[v])) ma_sound_stop_with_fade_in_milliseconds(&clips[i].sound[v], 50);
    }
  }
}

// Every few milliseconds while one is on: starts, fades and ends the loops. g_mutex is held.
void StepLoops(std::array<Clip, kEntryCount>& clips, float dt) {
  const auto now = std::chrono::steady_clock::now();
  g_looping = false;
  for (Loop& l : g_loops) {
    if (!l.on) continue;
    Clip& clip = clips[l.entry];
    const bool wanted = now - l.asked < std::chrono::milliseconds(200);
    if (l.voice < 0) {
      for (size_t v = 0; v < clip.voices && l.voice < 0; ++v) {
        if (!ma_sound_is_playing(&clip.sound[v])) l.voice = static_cast<int>(v);
      }
      if (l.voice < 0 || !wanted) {
        l = {};
        continue;
      }
      ma_sound& sound = clip.sound[l.voice];
      const size_t frames = clip.pcm.size() / 2;
      ma_sound_seek_to_pcm_frame(&sound, static_cast<ma_uint64>(std::max(l.seconds, 0.0f) * kRate) % frames);
      ma_sound_set_volume(&sound, 0.0f);
      ma_sound_start(&sound);
      l.level = 0.0f;
    }
    ma_sound& sound = clip.sound[l.voice];
    l.level = std::clamp(l.level + dt * (wanted ? 1.0f / kLoopIn : -1.0f / kLoopOut), 0.0f, 1.0f);
    ma_sound_set_volume(&sound, clip.gain * l.gain * l.level * l.level);
    ma_sound_set_pan(&sound, l.pan);
    if (!wanted && l.level <= 0.0f) {
      ma_sound_stop(&sound);
      l = {};
      continue;
    }
    g_looping = true;
  }
}

void Worker() {
  std::error_code ec;
  bool found = std::filesystem::is_regular_file(g_sounds / "VXJ_ALUCARD.xwb", ec) ||
               std::filesystem::is_regular_file(g_sounds / "VX_ALUCARD.xwb", ec);
  for (const Entry& entry : kFiles) found |= !FindFile(entry.file).empty();
  if (!found) {
    REXLOG_INFO("[mod] weapon sound: no clip found, the game's own sounds play");
    return;
  }
  ma_engine_config config = ma_engine_config_init();
  config.sampleRate = kRate;
  config.channels = 2;
  ma_engine engine{};
  if (test_audio::InitEngine(&config, &engine, "weapons") != MA_SUCCESS) {
    REXLOG_WARN("[mod] weapon sound: could not open the audio device");
    return;
  }
  const auto held = std::make_unique<std::array<Clip, kEntryCount>>();
  auto& clips = *held;
  const auto t0 = std::chrono::steady_clock::now();
  size_t loaded = 0;
  for (size_t i = 0; i < kFileCount; ++i) {
    std::vector<float> pcm;
    bool ok = Decode(kEntries[i], &pcm);
    if (ok && kEntries[i].weapon == kSorinUltimate) AddAir(pcm);
    ok = ok && Load(&engine, kEntries[i], std::move(pcm), &clips[i]);
    g_ready[i].store(ok);
    loaded += ok;
  }
  REXLOG_INFO("[mod] weapon sound: {} of {} clips loaded in {} ms", loaded, kFileCount,
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
  LoadVoice(&engine, clips);

  std::array<Request, 24> work{};
  auto last = std::chrono::steady_clock::now();
  for (;;) {
    size_t count = 0;
    {
      std::unique_lock lock(g_mutex);
      const auto due = [] { return g_stop || g_queued > 0; };
      if (g_looping) g_cv.wait_for(lock, std::chrono::milliseconds(10), due);
      else g_cv.wait(lock, [&] { return due() || g_looping; });
      if (g_stop) break;
      const auto now = std::chrono::steady_clock::now();
      const float dt = std::chrono::duration<float>(now - last).count();
      last = now;
      if (g_looping) StepLoops(clips, std::min(dt, 0.05f));
      count = std::exchange(g_queued, 0);
      std::copy_n(g_queue.begin(), count, work.begin());
    }
    for (size_t i = 0; i < count; ++i) {
      if (kEntries[work[i].entry].kind == Kind::kVoice) HushVoice(clips, work[i].player);
      Start(clips[work[i].entry], work[i]);
    }
  }

  for (auto& ready : g_ready) ready.store(false);
  for (Clip& clip : clips) {
    for (size_t v = 0; v < clip.voices; ++v) ma_sound_uninit(&clip.sound[v]);
  }
  ma_engine_uninit(&engine);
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
  g_sounds = g_dirs[1].parent_path() / "sound";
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

static std::mutex g_ear_mutex;
static struct Ear {
  uint32_t player = 0;
  float x = 0, y = 0;
  std::chrono::steady_clock::time_point at{};
} g_ear;

void Listener(uint32_t player, float x, float y) {
  std::lock_guard lock(g_ear_mutex);
  g_ear = {player, x, y, std::chrono::steady_clock::now()};
}

// Volume and side of a sound at (x, y), as the game would set them; less for a Sorin far from this PC's player.
// While our own player is down (no steps), only the game's rule is left.
static void Place(rex::memory::Memory* mem, const Entry& entry, uint32_t player, float x, float y, float* gain, float* pan) {
  const uint32_t mode_index =
      rex::memory::load_and_swap<uint32_t>(mem->TranslateVirtual<const uint8_t*>(kCameraMode)) - 7u;
  const Mode& mode = kModes[std::min<uint32_t>(mode_index, 4u)];
  const float dx = x - LoadF(mem, kCameraPos), dy = y - LoadF(mem, kCameraPos + 4u);
  const float distance = std::sqrt(dx * dx + dy * dy + mode.height * mode.height);
  float decibel = CurveDecibel(mode, distance);
  if (Everywhere(entry.weapon)) {
    decibel = 0.0f;
  } else if (entry.weapon >= kSorinPerfect) {
    std::lock_guard lock(g_ear_mutex);
    if (g_ear.player && g_ear.player != player && std::chrono::steady_clock::now() - g_ear.at < std::chrono::milliseconds(500)) {
      const float away = std::hypot(x - g_ear.x, y - g_ear.y);
      decibel = std::min(decibel, harmony::sorin::FriendDecibel(away));
      if (harmony::testbot::Active() && entry.kind != Kind::kLoop) {
        REXLOG_INFO("[test] sorin of a friend, sound {:#x}: {:.0f} away, {:.1f} dB", entry.weapon, away, decibel);
      }
    }
  }
  *gain = (entry.kind == Kind::kVoice ? g_voice : g_sfx).load(std::memory_order_relaxed) * std::pow(10.0f, decibel / 20.0f);
  *pan = std::clamp(dx / distance, -1.0f, 1.0f);
  if (distance < mode.full_pan) *pan *= distance / mode.full_pan;
}

void PlayAt(uint32_t weapon, uint32_t player, float x, float y, float volume, float delay) {
  auto* mem = REX_KERNEL_MEMORY();
  const size_t entry = IndexOf(weapon);
  if (!mem || entry == kEntryCount || !g_ready[entry].load()) return;  // a clip that isn't there has no voices
  Request request;
  request.entry = entry;
  request.player = player;
  Place(mem, kEntries[entry], player, x, y, &request.gain, &request.pan);
  request.gain *= volume;
  request.delay = delay;
  {
    std::lock_guard lock(g_mutex);
    if (g_queued == g_queue.size()) return;
    g_queue[g_queued++] = request;
  }
  g_cv.notify_one();
}

void KeepLoop(uint32_t weapon, uint32_t player, float x, float y, float volume, float seconds) {
  auto* mem = REX_KERNEL_MEMORY();
  const size_t entry = IndexOf(weapon);
  if (!mem || entry == kEntryCount || kEntries[entry].kind != Kind::kLoop || !g_ready[entry].load()) return;
  float gain = 0.0f, pan = 0.0f;
  Place(mem, kEntries[entry], player, x, y, &gain, &pan);
  bool wake = false;
  {
    std::lock_guard lock(g_mutex);
    Loop* mine = nullptr;
    for (Loop& l : g_loops) {
      if (l.on && l.entry == entry && l.player == player) mine = &l;
    }
    for (Loop& l : g_loops) {
      if (!mine && !l.on) {
        mine = &l;
        l = {};
        l.on = true;
        l.entry = entry;
        l.player = player;
        l.seconds = seconds;
      }
    }
    if (!mine) return;
    mine->gain = gain * volume;
    mine->pan = pan;
    mine->asked = std::chrono::steady_clock::now();
    wake = !std::exchange(g_looping, true);
  }
  if (wake) g_cv.notify_one();
}

void OnCategoryVolume(uint32_t category, uint32_t volume) {
  if (category == kSfxCategory) g_sfx.store(std::min(volume, 127u) / 127.0f, std::memory_order_relaxed);
  if (category == kVoiceCategory) g_voice.store(std::min(volume, 127u) / 127.0f, std::memory_order_relaxed);
}

}  // namespace harmony::weapon_sound
