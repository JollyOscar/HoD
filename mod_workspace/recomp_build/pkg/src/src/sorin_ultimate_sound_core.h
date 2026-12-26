// The air of Sorin's ultimate: the game's own blade swings, mixed at startup into his steel (sorin_ultimate.wav,
// tools/gen_sorin_ultimate.py) from the player's own sound banks, because game audio is never shipped. Only a thread
// of it is kept: what makes a whoosh (300 to 2000 Hz) is taken down by 14 dB. No game headers: offline test
// tools/tests/sorin_ultimate_sound_core_test.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <vector>

#include "sorin_ultimate_core.h"

namespace harmony::sorin::ultimate {

enum Air { kKnife, kSword, kScythe, kAirs };
struct AirClip {
  const char* bank;
  int index;  // in the bank
};
inline constexpr AirClip kAirClips[kAirs] = {
    {"SE_Player_Preset.xwb", 43}, {"SE_Player_Preset.xwb", 27}, {"SE_Enemy_Preset.xwb", 221}};
inline constexpr float kSteelScale = 0.4f;  // the file holds this much of the mix (STEEL_SCALE in the tool)

// One per cut: how high it is played and which side it comes from (NOTE and PAN in the tool).
inline constexpr float kAirNote[] = {0.92f, 1.06f, 0.88f, 1.10f, 0.96f, 1.14f, 1.0f, 1.18f, 0.95f, 1.2f, 1.04f, 1.24f, 1.1f, 0.9f};
inline constexpr float kAirPan[] = {0.5f, -0.5f, 0.3f, -0.6f, 0.6f, -0.3f, 0.6f, -0.6f, 0.4f, -0.6f, 0.5f, -0.4f, 0.6f, 0.0f};
static_assert(std::size(kAirNote) == kCutCount && std::size(kAirPan) == kCutCount);

struct Mono {
  std::vector<float> pcm;
  float rate = 0.0f;
};

inline void AddAir(std::vector<float>& out, float rate, const Mono& clip, float at, float note, float gain, float pan) {
  if (clip.pcm.size() < 2 || clip.rate <= 0.0f) return;
  const float left = gain * std::sqrt(1.0f - pan), right = gain * std::sqrt(1.0f + pan);
  const double step = static_cast<double>(note) * clip.rate / rate;
  double from = 0.0;
  for (size_t i = static_cast<size_t>(at * rate); 2 * i + 1 < out.size() && from < static_cast<double>(clip.pcm.size() - 1); ++i, from += step) {
    const auto k = static_cast<size_t>(from);
    const float x = std::lerp(clip.pcm[k], clip.pcm[k + 1], static_cast<float>(from - static_cast<double>(k)));
    out[2 * i] += left * x;
    out[2 * i + 1] += right * x;
  }
}

// A wide dip of 14 dB round 800 Hz (a peaking filter, both channels).
inline void TakeWhoosh(std::vector<float>& x, float rate) {
  const double a = std::pow(10.0, -14.0 / 40.0), w = 2.0 * 3.14159265358979 * 800.0 / rate, alpha = std::sin(w) / (2.0 * 0.55), c = std::cos(w);
  const double a0 = 1 + alpha / a, b0 = (1 + alpha * a) / a0, b1 = -2 * c / a0, b2 = (1 - alpha * a) / a0, a2 = (1 - alpha / a) / a0;
  for (size_t ch = 0; ch < 2; ++ch) {
    double z1 = 0, z2 = 0;
    for (size_t i = ch; i < x.size(); i += 2) {
      const double in = x[i], y = b0 * in + z1;
      z1 = b1 * in - b1 * y + z2;
      z2 = b2 * in - a2 * y;
      x[i] = static_cast<float>(y);
    }
  }
}

// `steel` is his file, stereo. A clip that could not be read is left out: the steel stands on its own.
inline void MixUltimate(std::vector<float>& steel, float rate, const Mono (&clips)[kAirs]) {
  std::vector<float> air(steel.size(), 0.0f);
  for (int i = 0; i < kCutCount; ++i) {
    const float big = i == 0 || i == 2 || i == 5 || i == 13 ? 1.0f : 0.78f;
    AddAir(air, rate, clips[kKnife], kCuts[i], kAirNote[i], 0.36f * big, kAirPan[i]);
    AddAir(air, rate, clips[kSword], kCuts[i], kAirNote[i] * 0.95f, 0.10f * big, -kAirPan[i] * 0.5f);
  }
  const size_t hush = static_cast<size_t>(kTune.hush * rate);  // the silence before the lines open
  for (size_t i = hush; 2 * i + 1 < air.size(); ++i) {
    const float left = std::exp(-30.0f * static_cast<float>(i - hush) / rate);
    air[2 * i] *= left;
    air[2 * i + 1] *= left;
  }
  constexpr float kFan[4][3] = {{0.0f, 0.80f, -0.6f}, {0.045f, 0.90f, 0.6f}, {0.09f, 0.72f, -0.2f}, {0.135f, 0.84f, 0.3f}};
  for (const auto& f : kFan) AddAir(air, rate, clips[kKnife], kTune.burst + f[0], f[1], 0.25f, f[2]);
  const float last = kBeats[std::size(kBeats) - 1].at;
  AddAir(air, rate, clips[kScythe], last - 0.10f, 1.05f, 0.35f, 0.0f);
  AddAir(air, rate, clips[kKnife], last, 0.55f, 0.45f, 0.0f);
  TakeWhoosh(air, rate);
  for (size_t i = 0; i < steel.size(); ++i) steel[i] = std::tanh(1.15f * (steel[i] / kSteelScale + air[i]));
}

}  // namespace harmony::sorin::ultimate
