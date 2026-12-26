// g++ -std=c++20 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/voice_language_core_test.cpp
#include "voice_language_core.h"

#include <cstdio>

using namespace harmony::voice_language;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  CHECK(SlotOfCue("VX_SOM1_ATK1") == 0 && SlotOfCue("VXJ_ALC6_CHAT_01") == 5 && SlotOfCue("VX_CIM3_DAM1") == 2);
  CHECK(SlotOfCue("VX_SOM_SELECT") == -1 && SlotOfCue("VXJ_SUCB_ATK1") == -1 && SlotOfCue("VX_SOM7_ATK1") == -1);
  CHECK(SlotOfCue("VX_") == -1 && SlotOfCue("VX") == -1 && SlotOfCue("") == -1 && SlotOfCue("BGM_1_1") == -1);
  CHECK(!IsVoiceCue("SE_PL_ATK_SWORD") && !IsVoiceCue("VX") && IsVoiceCue("VXJ_DRA_OUT"));
  CHECK(CueIn("VX_SOM2_ATK1", 1) == "VXJ_SOM2_ATK1" && CueIn("VXJ_SOM2_ATK1", 1) == "VXJ_SOM2_ATK1");
  CHECK(CueIn("VXJ_SOM2_ATK1", 0) == "VX_SOM2_ATK1" && CueIn("VX_SOM2_ATK1", 0) == "VX_SOM2_ATK1");

  CHECK(AfterPick(0, true) == 1 && AfterPick(1, true) == 0 && AfterPick(1, false) == 1 && AfterPick(0, false) == 0);

  Loaded p;
  p.Begin(0, 0);  // nobody known: this PC's language
  CHECK(p.asked == Bit(0) && p.heard == 0);
  CHECK(p.Step(1, false) && p.heard == 0);    // ask for the other one, keep the old voice
  CHECK(!p.Step(1, true) && p.heard == 0);    // still loading
  CHECK(!p.Step(1, false) && p.heard == 1);
  CHECK(!p.Step(0, false) && p.heard == 0);   // both are there now
  p.Begin(Bit(1), 0);  // a friend who speaks Japanese
  CHECK(p.asked == Bit(1) && p.heard == 1 && !p.Step(1, false) && p.heard == 1);
  p.Begin(Bit(0) | Bit(1), 1);  // two friends on one character
  CHECK(p.asked == 3u && p.heard == 1 && !p.Step(0, false) && p.heard == 0);
  std::printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
