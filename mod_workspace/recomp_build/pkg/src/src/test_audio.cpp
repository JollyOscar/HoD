// harmonyrecomp - records the game's own sound for test copies (see test_audio.h).
//
// The game hands every finished 256-sample frame (5.1, big-endian) to XAudioSubmitRenderDriverFrame. With
// HRMOD_TEST_AUDIO=record a stereo copy goes to HRMOD_TEST_AUDIO_DIR/game.wav; the runtime's --audio_mute silences
// it later, on its way to the speakers. For everyone else the call goes straight on.

#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "test_audio.h"

#include <array>

#include <rex/audio/conversion.h>
#include <rex/hook.h>
#include <rex/types.h>

namespace rex::kernel::xboxkrnl {
u32 XAudioSubmitRenderDriverFrame_entry(mapped_void driver_ptr, mapped_void samples_ptr);
}  // namespace rex::kernel::xboxkrnl

namespace harmony::test_audio {

u32 HookSubmitFrame(mapped_void driver_ptr, mapped_void samples_ptr) {
  if (CurrentMode() == Mode::kRecord && samples_ptr) {
    constexpr size_t kFrames = 256;
    static WavFile file("game", 48000, 2);  // only the game's sound thread comes here
    std::array<float, kFrames * 2> stereo;
    rex::audio::conversion::sequential_6_BE_to_interleaved_2_LE(
        stereo.data(), reinterpret_cast<const float*>(samples_ptr.host_address()), kFrames);
    file.Write(stereo.data(), kFrames);
  }
  return rex::kernel::xboxkrnl::XAudioSubmitRenderDriverFrame_entry(driver_ptr, samples_ptr);
}

}  // namespace harmony::test_audio

REX_HOOK(__imp__XAudioSubmitRenderDriverFrame, harmony::test_audio::HookSubmitFrame);
