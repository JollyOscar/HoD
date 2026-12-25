#pragma once

// Test bed only (bot action fps_probe, scenario fps_probe, tools/fps_probe.py): finds game logic
// that counts frames instead of time.
//
// While it runs, the update loop (sub_825BEF78, enemy_speed.cpp) copies the first kBytes of every
// object before its update and compares them after. Per class (vtable) and 4-byte offset it keeps
// the first changes (old and new value). Run once at 60 FPS and once at 144: a field that moves by
// the same amount per update at both rates counts frames (the bug), one that moves 60/144 as much
// counts time. tools/fps_probe.py compares the two logs.
//
// Nothing runs unless the test driver starts it; the loop then pays one atomic load per object.

#include <cstdint>
#include <string>

namespace harmony::fps_probe {

// Bytes compared per object. Enemies can be big: the Amalaric Sniper keeps its counter at +0xF7F8,
// so the enemy named `name` (its codename, "" = none) gets enemy_bytes.
constexpr uint32_t kBytes = 0x1000;
constexpr uint32_t kEnemyBytes = 0x10000;

// Starts a probe of `seconds` (wall clock). Logs "[test] fps_probe <label> ..." lines when it ends
// (or at Stop).
void Start(const std::string& label, double seconds, const std::string& name = "",
           uint32_t bytes = kBytes, uint32_t enemy_bytes = kEnemyBytes);
// Ends it early if it still runs; returns a one-line summary either way.
std::string Stop();
bool Running();

// From the update loop, around obj->vtable[4](obj, dt). Cheap when not running.
void Before(uint8_t* base, uint32_t obj, uint32_t vt, double dt);
void After(uint8_t* base);

}  // namespace harmony::fps_probe
