// Teammate locator arrows (v3.2): in a co-op stage, every client sends where its own player
// stands 4 times a second (extras sideband, port 47662, packet type 10), and each teammate who
// is far away in the same chapter gets a small arrow at the edge of the screen with their name
// and distance; a teammate who is down (skeleton) gets a red DOWN arrow so someone comes to
// revive them. Older builds ignore the packet type. Only drawing changes, nothing in the game,
// so this is not host-synced. Toggle: F6 > HUD (persisted by mod_extras as teammate_arrows).

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct ImGuiIO;

namespace harmony::teammates {

bool Enabled();  // draw the arrows (positions are always sent, so teammates keep theirs)
void SetEnabled(bool on);

// Game thread, every local player tick: where the local player stands. Sends the position to
// the party at most every kSendSeconds while in a stage and online.
void SetLocalState(float x, float y, bool skeleton);

// Extras sideband: a type-10 packet arrived (full packet, header included).
void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len);

// The F6 menu opened / closed: arrows and labels are hidden while it is open, so they never
// draw over the settings window.
void SetMenuOpen(bool open);

// ImGui thread: the arrows.
void Draw(ImGuiIO& io);

// Test bed: "name x y chN [down] [arrow]" per fresh teammate, "; "-separated.
std::string DescribeForTest();

}  // namespace harmony::teammates
