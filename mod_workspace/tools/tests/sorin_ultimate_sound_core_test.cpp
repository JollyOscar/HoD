// Offline test of the air mixed into Sorin's ultimate (sorin_ultimate_sound_core.h), with made-up clips.
#include "sorin_ultimate_sound_core.h"

#include <array>
#include <cstdio>

namespace u = harmony::sorin::ultimate;
static int fails = 0;
#define CHECK(x) \
  do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++fails; } } while (0)

static float Loud(const std::vector<float>& x, float rate, float from, float to) {
  double sum = 0;
  const auto a = static_cast<size_t>(from * rate), b = static_cast<size_t>(to * rate);
  for (size_t i = 2 * a; i < 2 * b; ++i) sum += double(x[i]) * x[i];
  return static_cast<float>(std::sqrt(sum / static_cast<double>(2 * (b - a))));
}
static std::vector<float> Tone(float hz, float rate, float seconds, bool stereo) {
  std::vector<float> x;
  for (int i = 0; i < static_cast<int>(rate * seconds); ++i) {
    const float v = 0.5f * std::sin(6.2831853f * hz * static_cast<float>(i) / rate);
    x.push_back(v);
    if (stereo) x.push_back(v);
  }
  return x;
}

int main() {
  constexpr float kRate = 48000.0f;
  // The dip: whoosh goes, weight and steel stay.
  for (const auto& [hz, low, high] : {std::array{800.0f, 0.18f, 0.22f}, std::array{60.0f, 0.9f, 1.05f}, std::array{9000.0f, 0.9f, 1.05f}}) {
    auto x = Tone(hz, kRate, 0.5f, true);
    const float before = Loud(x, kRate, 0.2f, 0.5f);
    u::TakeWhoosh(x, kRate);
    const float share = Loud(x, kRate, 0.2f, 0.5f) / before;
    CHECK(share > low && share < high);
  }
  // Without the game's clips the steel stands alone, unharmed.
  std::vector<float> steel(static_cast<size_t>(2 * 3.1f * kRate), 0.1f);
  const u::Mono none[u::kAirs]{};
  u::MixUltimate(steel, kRate, none);
  CHECK(std::abs(steel[1000] - std::tanh(1.15f * 0.1f / u::kSteelScale)) < 1e-5f);
  // With them: air at the first cut and at the last, silence between the flurry and the burst, never above 1.
  u::Mono clips[u::kAirs];
  for (auto& c : clips) c = {Tone(3000.0f, 22050.0f, 0.4f, false), 22050.0f};
  std::vector<float> mix(static_cast<size_t>(2 * 3.1f * kRate), 0.0f);
  u::MixUltimate(mix, kRate, clips);
  CHECK(Loud(mix, kRate, 0.0f, 0.3f) == 0.0f);
  CHECK(Loud(mix, kRate, 0.33f, 0.4f) > 0.02f);
  CHECK(Loud(mix, kRate, 1.6f, 1.74f) < 0.001f);
  CHECK(Loud(mix, kRate, 1.95f, 2.1f) > 0.05f);
  for (const float v : mix) CHECK(std::abs(v) < 1.0f);
  // A sound shorter than the timeline must not be written past its end.
  std::vector<float> brief(2000, 0.0f);
  u::MixUltimate(brief, kRate, clips);
  std::puts(fails ? "FAILED" : "all passed");
  return fails != 0;
}
