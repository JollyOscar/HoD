// Offline test for the silent / recorded sound of test copies (src/test_audio.h). No game files, no sound card needed.
//   g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/test_audio_test.cpp
//       -o test_audio_test -ldl -lpthread -lm && ./test_audio_test   (one line)
#define MA_NO_ENCODING
#define MINIAUDIO_IMPLEMENTATION
#include "test_audio.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

namespace ta = harmony::test_audio;

static int g_fail = 0;
#define CHECK(cond)                                         \
  do {                                                      \
    if (!(cond)) {                                          \
      ++g_fail;                                             \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond);   \
    }                                                       \
  } while (0)

int main() {
  const auto dir = std::filesystem::temp_directory_path() / "hod_test_audio";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
#if defined(_WIN32)
  _putenv_s("HRMOD_TEST_AUDIO", "record");
  _putenv_s("HRMOD_TEST_AUDIO_DIR", dir.string().c_str());
#else
  setenv("HRMOD_TEST_AUDIO", "record", 1);
  setenv("HRMOD_TEST_AUDIO_DIR", dir.string().c_str(), 1);
#endif
  CHECK(ta::CurrentMode() == ta::Mode::kRecord);
  ma_engine_config config = ma_engine_config_init();
  ma_engine engine{};
  CHECK(ta::InitEngine(&config, &engine, "test") == MA_SUCCESS);
  CHECK(ma_engine_get_device(&engine)->pContext->backend == ma_backend_null);  // nothing reaches the speakers

  ma_waveform_config wc = ma_waveform_config_init(ma_format_f32, 2, 48000, ma_waveform_type_sine, 0.5, 440.0);
  ma_waveform wave{};
  ma_waveform_init(&wc, &wave);
  ma_sound sound{};
  CHECK(ma_sound_init_from_data_source(&engine, &wave, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &sound) == MA_SUCCESS);
  ma_sound_start(&sound);
  std::this_thread::sleep_for(std::chrono::milliseconds(700));
  ma_sound_uninit(&sound);
  ma_engine_uninit(&engine);

  // The file is whole without ever being closed, and the tone is in it.
  std::FILE* f = std::fopen((dir / "mod_test.wav").string().c_str(), "rb");
  CHECK(f != nullptr);
  if (f) {
    uint32_t head[11]{};
    CHECK(std::fread(head, 4, 11, f) == 11);
    std::vector<float> pcm(head[10] / 4);
    CHECK(std::fread(pcm.data(), 4, pcm.size(), f) == pcm.size());
    std::fclose(f);
    float peak = 0;
    for (float s : pcm) peak = std::max(peak, std::fabs(s));
    CHECK(peak > 0.45f && peak < 0.55f);
    CHECK(pcm.size() / 2 > 48000 * 4 / 10 && pcm.size() / 2 < 48000 * 12 / 10);  // plays at its normal pace
    CHECK(head[6] == 48000u && (head[5] >> 16) == 2u && head[1] == 36u + head[10]);
  }
  CHECK(std::filesystem::exists(dir / "mod_test.wav.start"));
  std::printf(g_fail ? "%d check(s) failed\n" : "all checks passed\n", g_fail);
  return g_fail ? 1 : 0;
}
