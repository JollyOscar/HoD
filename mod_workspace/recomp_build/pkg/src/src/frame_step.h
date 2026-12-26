#pragma once

// The time of the current frame for the frame-rate hooks in framerate_fixes.cpp. The update loop
// (sub_825BEF78, hooked in enemy_speed.cpp) passes on the frame's real time once a frame, before any
// object moves: the game's second loop (sub_825BF068, which runs the enemies' and shots' own
// logic) follows it with the same time. Not the time a single enemy gets: Hard+, Legend and Endless speed that
// up, and what counts frames never followed it. Game thread only.

namespace harmony::frame_step {

void OnFrame(double dt);

}  // namespace harmony::frame_step
