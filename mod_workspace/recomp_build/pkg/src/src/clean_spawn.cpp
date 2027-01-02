// A player always starts a co-op stage fresh, never with what was left of an earlier one.
//
// sub_8247B9D0 makes the player objects of a co-op stage. For this PC's own player it also allocates a 97 byte state
// packet and hands it to the reader of packets (sub_824626F0) without ever writing to it. That memory may have been part
// of an older packet: every state packet, own or a teammate's, comes from the same heap and has the same size, and the
// heap doesn't clear what it gives out. Mostly the first four bytes (the kind of packet) are not those of one and the
// reader does nothing. When they are, the new player gets the place, HP and action of whoever that packet was about. The
// set-up that follows fills the HP up again but leaves the action alone. After a failed stage that can be 31, dying: the
// player finishes dying with full HP while the stage loads and starts it as a skeleton.
// The packet is emptied first, so the reader never knows it. Each client does it for its own player; nothing is sent.

#include "generated/default/harmonyrecomp_init.h"

#include <array>
#include <atomic>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>

#include "clean_spawn.h"
#include "guest_mem.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8247B9D0);
extern "C" REX_FUNC(__imp__sub_824626F0);
extern "C" REX_FUNC(__imp__sub_82461F50);

namespace {

constexpr uint32_t kPacketBytes = 97u;
constexpr uint32_t kPacketHp = 20u;
constexpr uint32_t kPacketFlags = 28u;          // bits 23-30: the action
constexpr uint32_t kPacketKinds = 0x82903C40u;  // the addresses of the 4 byte names, the state packet's first
constexpr uint32_t kOwnPlayer = 2352u;          // player object: 1 = this PC's
constexpr uint32_t kDying = 31u;

thread_local bool t_spawning = false;

// Test driver only.
std::atomic<bool> g_plant{false};
std::atomic<bool> g_fixed{true};
std::array<uint8_t, kPacketBytes> g_dead_packet{};  // the last state packet of our own player while it was dying
std::atomic<bool> g_have_dead{false};

uint32_t Action(uint32_t packet) { return (harmony::guest::U32(packet + kPacketFlags) >> 23) & 0xFFu; }

}  // namespace

namespace harmony::clean_spawn {

void TestPlant(bool plant, bool fixed) {
  if (!testbot::Active()) return;
  g_plant.store(plant);
  g_fixed.store(fixed);
}

}  // namespace harmony::clean_spawn

REX_HOOK_RAW(sub_8247B9D0) {
  t_spawning = true;
  __imp__sub_8247B9D0(ctx, base);
  t_spawning = false;
}

// sub_824626F0(player, packet, r5 = 1: it came from a teammate)
REX_HOOK_RAW(sub_824626F0) {
  using namespace harmony;
  if (t_spawning && ctx.r4.u32) {
    t_spawning = false;
    const uint32_t packet = ctx.r4.u32;
    uint8_t* bytes = guest::At(packet);
    const uint8_t* state_kind = guest::At(guest::U32(kPacketKinds));
    if (bytes && g_plant.load() && g_have_dead.load()) {
      std::memcpy(bytes, g_dead_packet.data(), kPacketBytes);
      REXLOG_INFO("[test] spawn: planted the packet of our dying player");
    }
    if (bytes && state_kind && std::memcmp(bytes, state_kind, 4u) == 0) {
      REXLOG_INFO("[mod] Spawn: an old state packet with {:.0f} HP was left in memory, {} (action {})", guest::F32(packet + kPacketHp),
                  g_fixed.load() ? "not used" : "used", Action(packet));
    } else if (testbot::Active()) {
      REXLOG_INFO("[test] spawn: no old state packet ({:08X})", guest::U32(packet));
    }
    if (bytes && g_fixed.load()) std::memset(bytes, 0, kPacketBytes);
  }
  __imp__sub_824626F0(ctx, base);
}

// sub_82461F50(player, kind, packet, r6) writes a packet about a player. Test driver: keep the one of our own dying player.
REX_HOOK_RAW(sub_82461F50) {
  using namespace harmony;
  const uint32_t player = ctx.r3.u32, kind = ctx.r4.u32, packet = ctx.r5.u32;
  __imp__sub_82461F50(ctx, base);
  if (!testbot::Active() || kind != 0u || guest::U32(player + kOwnPlayer) != 1u || Action(packet) != kDying) return;
  const uint8_t* bytes = guest::At(packet);
  if (!bytes) return;
  std::memcpy(g_dead_packet.data(), bytes, kPacketBytes);
  g_have_dead.store(true);
}
