// The controller for the mod's pages (F6 and every other page that takes the mouse), without the freeze of the SDK's own way.
//
// The whole program could freeze for good (window dead, game stopped, partner drops out) while such a page was open:
//   UI thread    SDL looks for new controllers (it holds SDL's joystick lock) and peeks for window messages. Windows uses that peek to
//                deliver messages SENT by others: a repaint forced by another program or thread (window pictures, overlays). The page is
//                painted in the middle of SDL's work and asks for the controller: waits for the input driver's lock.
//   game thread  sets the rumble, about 60 times a second, always: holds the input driver's lock, waits for SDL's joystick lock.
// Each waits for the other. The SDK's locks are not ours to change; the reading is: a paint that comes from a sent message gets the
// last reading and takes no lock.
#pragma once

#include <cstdint>
#include <string>

namespace rex {
class Runtime;
namespace ui {
class ImGuiDrawer;
}
}  // namespace rex

namespace harmony::ui_pad {

// Replaces the SDK's controller reading for the pages. From OnPostSetup: the SDK has set its own by then.
void Install(rex::ui::ImGuiDrawer* drawer, rex::Runtime* runtime);

// Test bed: opens F6, then for `ms` rumbles without a break (far too weak to feel) and forces repaints from other threads: the freeze
// above within seconds, if it is possible. Returns one line for the log.
std::string TestStorm(uint32_t ms);

}  // namespace harmony::ui_pad
