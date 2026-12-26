// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/sorin_voice_core_test.cpp
#include "sorin_sound_core.h"
#include "sorin_voice_core.h"

#include <cstdio>

using namespace harmony::sorin;
static int fails = 0;
static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  fails += !ok;
}

int main() {
  Cue c;
  Check(ParseSomaCue("VX_SOM_ATK1", &c) && c.slot == 0 && c.line == "ATK1", "solo cue");
  Check(ParseSomaCue("VXJ_SOM3_DAM2", &c) && c.slot == 3 && c.line == "DAM2", "cue with a player number");
  Check(!ParseSomaCue("VX_ALC_ATK1", &c) && !ParseSomaCue("SE_PL_ATK_SWORD", &c) && !ParseSomaCue("VX_SOM", &c) &&
            !ParseSomaCue("", &c) && !ParseSomaCue("VX_SOM7_ATK1", &c),
        "other cues are left alone");
  Check(ClipFor("ATK1") == 1 && ClipFor("TITLE") == 46 && ClipFor("CHAT_09") == 16, "clip numbers");
  Check(ClipFor("OUT1") == kLineDeath && ClipFor("WAZA17") == 42 && ClipFor("PROVOC") == kSilent && ClipFor("?") == kSilent,
        "death, attack names, taunt");
  Check(CrushCryFor("VX_SHA2_WAZA10").name == "VX_SHA2_ATK4" && CrushCryFor("VX_SHA2_WAZA10").slot == 2 &&
            CrushCryFor("VXJ_ALC_WAZA08").name == "VXJ_ALC_ATK4" && CrushCryFor("VXJ_ALC_WAZA08").slot == 0,
        "a crush's name becomes a battle cry");
  bool none = true;
  for (const char* n : {"VX_SHA2_START_WAZA", "VX_SHA2_ANSWER_WAZA", "VX_ASH_WAZA_A", "SE_WAZA_KO1", "VX_SHA2_WAZA", "VX_SHA9_WAZA1", "VX_", ""}) {
    none &= CrushCryFor(n).name.empty();
  }
  Check(none, "calls, bosses and effects keep their cue");
  Check(ToneOf(kLineCrush) == Tone::kShout && BankClip(kLineCrush) == 4 && BankClip(12) == 12 && kLineNames[kLineCrush] == "CRUSH" &&
            ToneOf(kLineAwaken) == Tone::kHmph && BankClip(kLineAwaken) == 5 && kLineNames[kLineAwaken] == "HMPH" &&
            ToneOf(kLineDeath) == Tone::kDeath && ClipFor("HMPH") == kLineAwaken,
        "the crush's shout, the hmph, the death cry");
  bool below = true;  // Soma's voice is about two semitones above the clips
  for (Tone t : {Tone::kCalm, Tone::kDeath, Tone::kShout}) below &= TuneOf(t).semitones >= 0.5f && TuneOf(t).semitones < 3.0f;
  Check(below, "higher than in v3.2.14, lower than Soma");
  bool all = true;
  for (uint32_t id = kFirstWeaponId; id < kFirstWeaponId + kWeaponCount; ++id) all &= SlashOf(id, 0) < kSlashSounds;
  for (uint32_t look = 0; look < 64; ++look) all &= SlashOf(20, look) < kSlashSounds;
  Check(all && SlashOf(165, 0) == 0 && SlashOf(189, 14) == 24 && SlashOf(190, 0) == 25 && SlashOf(192, 15) == 26 &&
            SlashOf(194, 15) == 28 && SlashOf(harmony::kYamatoWeaponId, 16) == 29 && SlashOf(6, 4) == 4 && SlashOf(60, 15) == 26,
        "every sword has a slash");
  bool falls = FriendDecibel(0) == 0 && FriendDecibel(360) == 0 && FriendDecibel(1600) == -96 && FriendDecibel(9000) == -96;
  for (float d = 0; d < 2000; d += 10) falls &= FriendDecibel(d + 10) <= FriendDecibel(d) && FriendDecibel(d) - FriendDecibel(d + 10) < 1.0f;
  Check(falls && std::fabs(FriendDecibel(650) + 6) < 0.01f, "a teammate's Sorin fades with the distance");
  AttackVoice v;
  int said = 0;
  for (int i = 0; i < 20; ++i) said += v.Speak(), v.Step(0.5f);
  Check(said == 5, "he is heard on one swing in four when he keeps swinging");

  std::vector<float> in(22050);
  for (size_t i = 0; i < in.size(); ++i) in[i] = 0.7f * std::sin(6.2831853f * 200 * i / 22050) * (i < 11025 ? 1.0f : 0.3f);
  for (Tone t : {Tone::kCalm, Tone::kDeath, Tone::kShout, Tone::kHmph}) {
    const auto out = MakeVoice(in, 22050, t, 1);
    float peak = 0;
    int crossings = 0;
    detail::OnePole lp(400, kVoiceRate);
    double last = 0;
    const size_t from = 9600, to = 28800;
    for (size_t i = 0; i < out.size(); ++i) {
      peak = std::max(peak, std::fabs(out[i]));
      const double y = lp(out[i]);
      if (i >= from && i < to && last < 0 && y >= 0) ++crossings;
      last = y;
    }
    const float hz = crossings / 0.4f, want = 200 * std::pow(2.0f, -(TuneOf(t).semitones + 0.35f * TuneOf(t).fall) / 12);
    std::printf("     tone %d: %zu samples, peak %.2f, %.0f Hz (want %.0f)\n", int(t), out.size(), peak, hz, want);
    Check(std::fabs(peak - 0.6f) < 0.01f && std::fabs(hz - want) < 8, "pitch and peak");
    Check(std::fabs(out.back()) < 0.01f, "ends quietly");
  }
  Check(MakeVoice({}, 22050, Tone::kCalm, 1).empty() && MakeVoice(std::vector<float>(9999), 22050, Tone::kCalm, 1).empty(),
        "nothing in, nothing out");
  std::printf(fails ? "%d FAILED\n" : "all ok\n", fails);
  return fails != 0;
}
