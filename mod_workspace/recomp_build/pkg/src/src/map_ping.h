// Co-op map pings (v3.1): press G (rebindable, F6 settings > Keybinds) or click both sticks
// (L3 + R3) to mark where you stand. Every teammate in the same chapter sees an arrow at the edge
// of the screen pointing at the spot, with your name and the distance, for 8 seconds; pinging as
// a skeleton marks the arrow HELP. Carried on the extras sideband (port 47662, packet type 9)
// like the loot feed; older builds ignore the packet type. Only drawing changes, nothing in the
// game, so this is not host-synced.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct ImGuiIO;

namespace harmony::map_ping {

// Settings (persisted by mod_extras in its extras TOML).
bool Enabled();  // show teammates' pings and allow sending
void SetEnabled(bool on);
bool PadCombo();  // L3 + R3 sends a ping
void SetPadCombo(bool on);

// Game thread, every local player tick: where the local player stands.
void SetLocalState(float x, float y, bool skeleton);

// Keyboard bind, pad combo or test driver: ping the local player's position.
// False when nothing was sent (pings off, not in a stage, or rate limited).
bool SendPing();

// Input thread (controller filter): raw pad buttons of user 0, for the L3 + R3 combo.
void OnPadButtons(uint16_t buttons);

// Extras sideband: a type-8 packet arrived (full packet, header included).
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

// ImGui thread: the arrows.
void Draw(ImGuiIO& io);

// Test bed: "name x y chapter" of each ping currently shown, "; "-separated.
std::string DescribeForTest();

}  // namespace harmony::map_ping
