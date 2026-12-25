#pragma once

// The time the update loop (sub_825BEF78, hooked in enemy_speed.cpp) hands the object it is
// updating right now, for the frame-rate hooks in framerate_fixes.cpp that have no dt register at
// their place. 0 outside an object's update (then those hooks change nothing). Game thread only.

namespace harmony::frame_step {

void SetLoopDt(double dt);
double LoopDt();

}  // namespace harmony::frame_step
