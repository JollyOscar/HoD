// Offline unit test for the Boss Rush / Endless lobby skip decisions (src/lobby_skip_core.h). No game files needed.
//   g++ -std=c++17 -O2 -I mod_workspace/recomp_build/pkg/src/src
//       mod_workspace/tools/tests/lobby_skip_core_test.cpp -o lobby_skip_core_test   (one line)
//   ./lobby_skip_core_test

#include "lobby_skip_core.h"

#include <cstdio>
#include <initializer_list>

using namespace harmony::lobby_skip;

static int g_fail = 0;
#define CHECK(cond, msg)                                         \
  do {                                                           \
    if (!(cond)) {                                               \
      ++g_fail;                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
    }                                                            \
  } while (0)

int main() {
  CHECK(LobbyPageOf(Role::kSolo) == 40u && LobbyPageOf(Role::kHost) == 12u && LobbyPageOf(Role::kGuest) == 13u,
        "each role's preparation screen");

  for (Role role : {Role::kSolo, Role::kHost, Role::kGuest}) {
    const uint32_t own = LobbyPageOf(role);
    CHECK(ShouldSkip(true, true, role, own), "armed and built: skip the own preparation screen");
    CHECK(!ShouldSkip(false, true, role, own), "not armed: the lobby");
    CHECK(!ShouldSkip(true, false, role, own), "start step not built: the lobby");
    CHECK(!ShouldSkip(true, true, role, 62u), "Ch6 credits stay");
    CHECK(!ShouldSkip(true, true, role, 39u), "main menu stays");
    CHECK(!ShouldSkip(true, true, role, kPageLoading), "already loading: nothing to do");
  }
  CHECK(!ShouldSkip(true, true, Role::kHost, 13u), "a host never takes the guest page");
  CHECK(!ShouldSkip(true, true, Role::kGuest, 12u), "a guest never takes the host page");
  CHECK(!ShouldSkip(true, true, Role::kSolo, 12u), "solo never takes a lobby page");

  CHECK(!HostMayStart(0, true, 0), "no session yet: wait");
  CHECK(HostMayStart(1, true, 0), "alone in a private room: at once");
  CHECK(!HostMayStart(1, false, 0), "alone in a public room: the game doesn't start there either");
  CHECK(!HostMayStart(3, true, 1), "one guest still saving: wait");
  CHECK(!HostMayStart(3, true, 0), "nobody has saved: wait, however long (GiveUp ends it)");
  CHECK(HostMayStart(3, false, 2), "every guest saved: go");
  CHECK(HostMayStart(2, true, 2), "an extra ack (left and came back) still counts");
  CHECK(HostMayStart(2, false, 1), "the guest that didn't ack has left the room: go");

  for (Role role : {Role::kSolo, Role::kHost, Role::kGuest}) {
    CHECK(!GiveUp(role, 0.0), "Results has just saved");
    CHECK(!GiveUp(role, kHostGiveUpSec - 0.01), "still in time");
    CHECK(GiveUp(role, kGuestGiveUpSec), "too long: the lobby takes over");
  }
  CHECK(GiveUp(Role::kHost, kHostGiveUpSec) && !GiveUp(Role::kGuest, kHostGiveUpSec), "the host gives up first");
  CHECK(kGuestGiveUpSec < 15.0, "gives up well before the lobby's own 15 s watchdog");

  CHECK(kFlagSkipLobby == 4u, "flags bit 2 (bits 0 and 1 are taken: save pickups, Boss Rush override)");

  if (g_fail == 0) std::printf("lobby_skip_core_test: all passed\n");
  return g_fail == 0 ? 0 : 1;
}
