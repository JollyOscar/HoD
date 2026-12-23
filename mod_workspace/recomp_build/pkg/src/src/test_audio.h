// harmonyrecomp - silent (or recorded) sound for test copies of the game.
//
// The mod plays its own clips and music through miniaudio engines of their own, next to the game's sound. A test
// must never be heard, so with HRMOD_TEST_AUDIO set (only bot_test.py and smoke_test.ps1 set it) those engines run
// on miniaudio's null device: everything plays at its normal pace, nothing reaches the speakers and no volume of
// Windows or of another game is touched. The game's own sound is silenced by the runtime's --audio_mute.
//   HRMOD_TEST_AUDIO=mute     silent
//   HRMOD_TEST_AUDIO=record   silent, and each engine's sound goes to HRMOD_TEST_AUDIO_DIR/mod_<name>.wav
// Without the variable (every player) InitEngine is ma_engine_init.

#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include "../third_party/miniaudio.h"

namespace harmony::test_audio {

enum class Mode { kPlay, kMute, kRecord };

inline Mode CurrentMode() {
  static const Mode mode = [] {
    const char* v = std::getenv("HRMOD_TEST_AUDIO");
    if (!v || !*v || std::strcmp(v, "play") == 0) return Mode::kPlay;
    return std::strcmp(v, "record") == 0 ? Mode::kRecord : Mode::kMute;
  }();
  return mode;
}

inline int64_t WallMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// 32-bit float WAV that is complete after every Write: tests end by stopping the process. One writing thread.
// The first sound's wall clock time stands in <file>.start, so bot_test.py can lay several files over each other.
class WavFile {
 public:
  WavFile(const std::string& name, uint32_t rate, uint32_t channels) : rate_(rate), channels_(channels) {
    const char* dir = std::getenv("HRMOD_TEST_AUDIO_DIR");
    path_ = std::filesystem::path(dir && *dir ? dir : ".") / (name + ".wav");
  }
  ~WavFile() {
    if (file_) std::fclose(file_);
  }
  WavFile(const WavFile&) = delete;
  WavFile& operator=(const WavFile&) = delete;

  void Write(const float* samples, uint64_t frames) {
    if (failed_ || frames == 0) return;
    if (!file_ && !Open()) return;
    std::fseek(file_, 0, SEEK_END);
    bytes_ += static_cast<uint32_t>(std::fwrite(samples, 1, frames * channels_ * 4u, file_));
    std::fseek(file_, 0, SEEK_SET);
    Header();
    std::fflush(file_);
  }

 private:
  bool Open() {
    file_ = std::fopen(path_.string().c_str(), "wb+");
    failed_ = file_ == nullptr;
    if (failed_) return false;
    if (std::FILE* f = std::fopen((path_.string() + ".start").c_str(), "wb")) {
      std::fprintf(f, "%lld\n", static_cast<long long>(WallMs()));
      std::fclose(f);
    }
    Header();
    return true;
  }
  void Header() {
    const uint32_t head[11] = {0x46464952u, 36u + bytes_, 0x45564157u, 0x20746D66u, 16u, 3u | (channels_ << 16),
                               rate_, rate_ * channels_ * 4u, (channels_ * 4u) | (32u << 16), 0x61746164u, bytes_};
    std::fwrite(head, 4, 11, file_);
  }

  std::filesystem::path path_;
  uint32_t rate_, channels_;
  std::FILE* file_ = nullptr;
  uint32_t bytes_ = 0;
  bool failed_ = false;
};

// ma_engine_init for the mod's engines. What a test needs besides the engine lives as long as the process.
inline ma_result InitEngine(ma_engine_config* config, ma_engine* engine, const char* name) {
  if (CurrentMode() == Mode::kPlay) return ma_engine_init(config, engine);
  const ma_backend null_device = ma_backend_null;
  auto* context = new ma_context{};
  if (const ma_result r = ma_context_init(&null_device, 1, nullptr, context); r != MA_SUCCESS) {
    delete context;
    return r;
  }
  config->pContext = context;
  if (config->sampleRate == 0) config->sampleRate = 48000;
  if (config->channels == 0) config->channels = 2;
  if (CurrentMode() == Mode::kRecord) {
    struct Tap {
      WavFile file;
    };
    config->pProcessUserData = new Tap{{std::string("mod_") + name, config->sampleRate, config->channels}};
    config->onProcess = [](void* tap, float* out, ma_uint64 frames) { static_cast<Tap*>(tap)->file.Write(out, frames); };
  }
  return ma_engine_init(config, engine);
}

}  // namespace harmony::test_audio
