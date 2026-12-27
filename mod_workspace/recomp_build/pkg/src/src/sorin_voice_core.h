// Turns one of the game's own voice clips into Sorin's voice: lower and a little slower, levelled so that
// it is spoken instead of shouted, close and warm, with some breath in it. Pure math, no game code
// (offline test: tools/tests/sorin_voice_core_test.cpp). The clips are named by the last part of the game's cue name.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace harmony::sorin {

enum class Tone : uint8_t { kCalm, kDeath, kShout, kHmph };

struct VoiceTune {
  float semitones;  // down
  float level;      // 0..1: how far loud and quiet are brought together
  float breath;
  float drive;      // above 0: pushed, close to breaking up
  float seconds;    // longest, faded at the end
  float fall = 0;   // semitones further down by the end
  float hall = 0;   // echo of a large room, which also makes it that much longer
  float nose = 0;   // 0..1: mouth closed, and a puff of air through the nose at the end
};
// Soma speaks about two semitones above Alucard, so everything here stays well below Soma.
inline constexpr VoiceTune TuneOf(Tone tone) {
  switch (tone) {
    case Tone::kDeath: return {0.5f, 0.10f, 0.10f, 0.0f, 2.8f, 2.5f, 0.5f};
    case Tone::kHmph: return {0.5f, 0.02f, 0.0f, 3.2f, 0.6f, 0.0f, 0.12f, 1.0f};
    case Tone::kShout: return {0.5f, 0.05f, 0.0f, 2.2f, 0.95f};
    default: return {0.5f, 0.12f, 0.12f, 0.0f, 4.0f};
  }
}

// What he says for a cue of the game, as clip numbers of the VX_ALUCARD and VXJ_ALUCARD wave banks
// (0..46 are the same lines in both). The last two are ours: attack cries again, one shouted, one through the nose.
inline constexpr int kVoiceLines = 49;
inline constexpr int kLineDeath = 33;    // the long one
inline constexpr int kLineAwaken = 48;   // HMPH
inline constexpr int kLineCrushStart = 6, kLineCrush = 47;  // his dual crush: a low cry, then the shout of the last cut
inline constexpr int BankClip(int line) { return line == kLineCrush ? 4 : line == kLineAwaken ? 5 : line; }
inline constexpr Tone ToneOf(int line) {
  return line == kLineCrush ? Tone::kShout : line == kLineAwaken ? Tone::kHmph : line == kLineDeath ? Tone::kDeath : Tone::kCalm;
}
inline constexpr int kSilent = -1, kNotHis = -2;

inline constexpr std::string_view kLineNames[kVoiceLines] = {
    "ANSWER_WAZA", "ATK1", "ATK2", "ATK3", "ATK4", "ATK5", "ATK6", "CHAR", "CHAT_01", "CHAT_02", "CHAT_03",
    "CHAT_04", "CHAT_05", "CHAT_06", "CHAT_07", "CHAT_08", "CHAT_09", "CIMO", "CONDITION", "DAM1", "DAM2",
    "DAM3", "DAM4", "ETC1", "ETC2", "ETC3", "ETC4", "FINISH1", "FINISH2", "HAMR", "JONA", "JULI", "MARI",
    "OUT1", "OUT2", "PROVOC", "RECOVER", "REVIV_FROM", "REVIV_TO", "RICH", "SHAN", "SOMA", "START_WAZA",
    "SUBTITLE", "TEMP_01", "TEMP_02", "TITLE", "CRUSH", "HMPH"};

// A dual crush with Sorin is his own, but the game has the pair shout the name of the one it borrows: "VX_SHA2_WAZA10"
// becomes that player's battle cry "VX_SHA2_ATK4" (every character who names attacks has it, in both languages).
// Empty = no name of an attack.
struct CrushCry {
  int slot = 0;
  std::string name;
};
inline CrushCry CrushCryFor(std::string_view name) {
  const size_t who = name.starts_with("VXJ_") ? 4 : name.starts_with("VX_") ? 3 : 0;
  const size_t line = who ? name.find('_', who) : std::string_view::npos;
  if (line == std::string_view::npos || line - who < 3 || line - who > 4 || name.size() < line + 6 ||
      name.substr(line, 5) != "_WAZA" || name[line + 5] < '0' || name[line + 5] > '9') {
    return {};
  }
  const char digit = line - who == 4 ? name[line - 1] : '0';
  if (digit < '0' || digit > '6') return {};
  return {digit - '0', std::string(name.substr(0, line)) + "_ATK4"};
}

struct Cue {
  int slot = 0;               // the digit in the name, 0 = none
  std::string_view line;      // "ATK1"
};
// "VX_SOM2_ATK1", "VXJ_SOM_DAM1": a voice line of Soma, whose module Sorin runs on.
inline bool ParseSomaCue(std::string_view name, Cue* out) {
  if (name.starts_with("VXJ_")) name.remove_prefix(4);
  else if (name.starts_with("VX_")) name.remove_prefix(3);
  else return false;
  if (!name.starts_with("SOM")) return false;
  name.remove_prefix(3);
  out->slot = 0;
  if (!name.empty() && name[0] >= '1' && name[0] <= '6') {
    out->slot = name[0] - '0';
    name.remove_prefix(1);
  }
  if (name.empty() || name[0] != '_') return false;
  out->line = name.substr(1);
  return !out->line.empty();
}
// The clip for a line, kSilent = he keeps quiet.
inline int ClipFor(std::string_view line) {
  if (line.starts_with("OUT")) return kLineDeath;
  if (line == "PROVOC") return kSilent;  // his taunt is silent, only his ghost has music
  if (line == "TEMP_01" || line == "TEMP_02") return kSilent;
  if (line.starts_with("WAZA")) line = "START_WAZA";  // no names of attacks
  if (line == "ALCD") line = "ANSWER_WAZA";           // Alucard's clips never call Alucard
  for (int i = 0; i < kVoiceLines; ++i) {
    if (kLineNames[i] == line) return i;
  }
  return kSilent;
}
inline constexpr bool IsAttackLine(int clip) { return clip >= 1 && clip <= 6; }

// Low effort: he is heard on some of his swings only.
struct AttackVoice {
  float wait = 0;  // seconds until he may again
  void Step(float dt) { wait = std::max(0.0f, wait - dt); }
  bool Speak() {
    if (wait > 0.0f) return false;
    wait = 1.6f;
    return true;
  }
};

namespace detail {
struct Biquad {
  double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  static Biquad Make(double hz, double rate, bool high) {
    const double w = 2.0 * 3.14159265358979 * hz / rate, c = std::cos(w), a = std::sin(w) * 0.70710678118655;
    const double k = high ? (1 + c) / 2 : (1 - c) / 2, n = 1 + a;
    return {k / n, (high ? -2 * k : 2 * k) / n, k / n, -2 * c / n, (1 - a) / n};
  }
  double operator()(double x) {
    const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    return y;
  }
};
struct OnePole {
  double k, y = 0;
  OnePole(double hz, double rate) : k(1.0 - std::exp(-2.0 * 3.14159265358979 * hz / rate)) {}
  double operator()(double x) { return y += k * (x - y); }
};
}  // namespace detail

inline constexpr int kVoiceRate = 48000;

// Mono in, mono out at kVoiceRate, peak 0.6. Empty when the clip holds nothing.
inline std::vector<float> MakeVoice(const std::vector<float>& in, uint32_t in_rate, Tone tone, uint32_t seed) {
  const VoiceTune tune = TuneOf(tone);
  std::vector<float> x;
  if (in_rate < 8000 || in.size() < 64) return x;
  // Slower and lower together, so that throat and voice go down as one.
  const double step = in_rate / double(kVoiceRate) * std::pow(2.0, -tune.semitones / 12.0);
  double at = 0;
  for (; at < static_cast<double>(in.size()); at += step * std::pow(2.0, -tune.fall / 12.0 * at / in.size())) {
    const int c = static_cast<int>(at);
    double sum = 0;
    const double frac = at - c, sine = std::sin(3.14159265358979 * frac) / 3.14159265358979;
    if (frac < 1e-9) {
      x.push_back(in[c]);
      continue;
    }
    for (int k = c - 11; k <= c + 12; ++k) {
      if (k < 0 || k >= static_cast<int>(in.size())) continue;
      const double d = at - k, w = 1.0 - d * d / 156.25;  // sinc under a smooth window
      sum += in[k] * ((c - k) & 1 ? -sine : sine) / d * w * w;
    }
    x.push_back(static_cast<float>(sum));
  }
  const size_t n = x.size();
  size_t a = 0, b = n;
  while (a < b && std::fabs(x[a]) <= 0.02f) ++a;
  while (b > a && std::fabs(x[b - 1]) <= 0.02f) --b;
  if (b - a < 480) return {};
  a = a > 200 ? a - 200 : 0;
  b = std::min({n, b + 2000, a + static_cast<size_t>(tune.seconds * kVoiceRate)});
  x = std::vector<float>(x.begin() + static_cast<ptrdiff_t>(a), x.begin() + static_cast<ptrdiff_t>(b));

  auto high = detail::Biquad::Make(75, kVoiceRate, true);
  detail::OnePole follow(18, kVoiceRate);
  std::vector<double> env(x.size());
  double top = 1e-6;
  for (size_t i = 0; i < x.size(); ++i) {
    x[i] = static_cast<float>(high(x[i]));
    env[i] = std::sqrt(follow(double(x[i]) * x[i]));
    top = std::max(top, env[i]);
  }
  auto warm = detail::Biquad::Make(tune.drive > 0 ? 300 : 260, kVoiceRate, false);
  auto edge = detail::Biquad::Make(tune.drive > 0 ? 5000 : 4200, kVoiceRate, true);
  auto air = detail::Biquad::Make(6000, kVoiceRate, false);
  detail::OnePole air_high(5200, kVoiceRate), air_low(900, kVoiceRate);
  uint32_t rng = seed * 2654435761u + 12345u;
  float peak = 1e-6f;
  const size_t fade = std::min<size_t>(x.size(), tone == Tone::kCalm ? 1600 : static_cast<size_t>(0.35 * kVoiceRate));
  for (size_t i = 0; i < x.size(); ++i) {
    const double e = env[i] / top;
    double v = x[i] / (env[i] + tune.level) * 0.25 * std::min(e * 4, 1.0);
    v = v * (tune.drive > 0 ? 1.0 : 0.8) + warm(v) * 0.45 - edge(v) * 0.35;
    if (tune.drive > 0) v = std::tanh(v * tune.drive * 1.2);
    double noise = 0;
    for (int k = 0; k < 4; ++k) {
      rng = rng * 1664525u + 1013904223u;
      noise += static_cast<int32_t>(rng) / 2147483648.0;
    }
    noise = air_high(noise * 0.87);
    noise = air(noise - air_low(noise));
    v += noise * std::min(e * 2, 1.0) * tune.breath * 0.25;
    v *= std::min(double(x.size() - i) / double(fade), 1.0);
    x[i] = static_cast<float>(v);
    peak = std::max(peak, std::fabs(x[i]));
  }
  if (tune.nose > 0) {
    // Lips closed: little is left above 2 kHz. Then the air comes out through the nose.
    auto lips = detail::Biquad::Make(2000, kVoiceRate, false);
    auto puff_low = detail::Biquad::Make(600, kVoiceRate, true), puff_high = detail::Biquad::Make(2600, kVoiceRate, false);
    const size_t voiced = x.size(), from = voiced * 6 / 10;
    x.resize(voiced + static_cast<size_t>(0.12 * kVoiceRate), 0.0f);
    for (size_t i = 0; i < x.size(); ++i) {
      rng = rng * 1664525u + 1013904223u;
      const double t = (static_cast<double>(i) - static_cast<double>(from)) / kVoiceRate;
      const double puff = puff_high(puff_low(static_cast<int32_t>(rng) / 2147483648.0));
      double v = x[i] * (1.0 - tune.nose) + lips(x[i]) * tune.nose * 1.15;
      if (t > 0) v += puff * std::min(t / 0.03, 1.0) * std::exp(-t / 0.05) * tune.nose * peak * 1.1;
      x[i] = static_cast<float>(v);
    }
  }
  if (tune.hall > 0) {
    const size_t dry = x.size();
    x.resize(dry + static_cast<size_t>(tune.hall * 2.0 * kVoiceRate), 0.0f);
    std::vector<double> wet(x.size(), 0.0);
    for (const double ms : {43.7, 53.3, 61.9, 74.3}) {
      const size_t d = static_cast<size_t>(ms * kVoiceRate / 1000.0);
      const double keep = std::pow(10.0, -3.0 * ms / 1000.0 / (0.4 + tune.hall * 2.0));  // 60 dB in that time
      detail::OnePole dull(2600, kVoiceRate);
      std::vector<double> line(d, 0.0);
      for (size_t i = 0; i < x.size(); ++i) {
        const double back = line[i % d];
        wet[i] += back;
        line[i % d] = x[i] + dull(back) * keep;
      }
    }
    for (size_t i = 0; i < x.size(); ++i) {
      const double end = std::min(double(x.size() - i) / (0.1 * kVoiceRate), 1.0);
      x[i] = static_cast<float>((x[i] + wet[i] * tune.hall * 0.35) * end);
    }
  }
  peak = 1e-6f;
  for (const float v : x) peak = std::max(peak, std::fabs(v));
  for (float& v : x) v *= 0.6f / peak;
  return x;
}

}  // namespace harmony::sorin
