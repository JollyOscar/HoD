// harmonyrecomp - experimental aspect ratios (src/widescreen.cpp): where the game's picture and its
// HUD sit in the window, for the mod's own overlays.
#pragma once

#include <cstdint>

#include "widescreen_core.h"

namespace harmony::widescreen {

// The back buffer once the aspect_ratio setting changed it; 0 x 0 when it is the game's own (16:9).
void PictureSize(uint32_t* width, uint32_t* height);

// The window (io.DisplaySize), the game's picture in it and its HUD / menu area. At 16:9 in a
// 16:9 window all three are the whole window.
core::Frame FrameFor(float window_w, float window_h);

// Logs the game's world view size and zoom once per change, with the picture's size, so a PC
// session can see whether the game widens its view with the picture ("[widescreen] world view").
void NoteWorldView(float view_w, float view_h, float zoom);

}  // namespace harmony::widescreen
