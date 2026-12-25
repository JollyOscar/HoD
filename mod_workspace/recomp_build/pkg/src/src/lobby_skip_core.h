// harmonyrecomp - Boss Rush / Endless lobby skip: after a boss clear the party goes from Results straight to
// the next stage's loading page (34), instead of through the preparation screen (40 solo, 12 host, 13 guest).
// No game code in here (tools/tests/lobby_skip_core_test.cpp).
//
// STATUS (2026-12-25, written in the cloud without the recompiled game code): the decisions below are complete
// and tested offline. The step that actually starts the stage without the lobby (stage_flow.cpp, `StartStage`)
// is NOT built: it needs the Start branches of sub_8243CE40 (40), sub_824077B8 (12) and sub_82405AD0 (13), read on
// the PC with tools/re/ppcgrep.py. Until it is, every skip falls back to today's lobby pass. See
// docs/research/lobby_skip.md.

#pragma once

#include <cstdint>

namespace harmony::lobby_skip {

// The game's page numbers (docs/research/native_menus/chapter_difficulty_lobby_screens.md).
constexpr uint32_t kPageHostLobby = 12u, kPageGuestLobby = 13u, kPageLoading = 34u, kPageSoloPrep = 40u;

enum class Role : uint8_t { kSolo = 0, kHost = 1, kGuest = 2 };

// StageFlowPacket.flags bit 2: the host skips the lobby on this Boss Rush advance, and so do its guests.
// Host-synced: a release with it needs a new netplay build tag.
constexpr uint32_t kFlagSkipLobby = 4u;

// The preparation screen a Results screen leaves to for this player.
constexpr uint32_t LobbyPageOf(Role role) {
  return role == Role::kSolo ? kPageSoloPrep : role == Role::kHost ? kPageHostLobby : kPageGuestLobby;
}

// A Results screen is leaving to `next_page`: go to the stage instead? armed = a Boss Rush / Endless advance with
// the skip on (for a guest: the host's packet said so). built = the start step for this role exists (stage_flow.cpp).
// Never anything but this role's own preparation screen: the Ch6 credits (62) and the main menu stay as they are.
constexpr bool ShouldSkip(bool armed, bool built, Role role, uint32_t next_page) {
  return armed && built && next_page == LobbyPageOf(role);
}

// Host only: start the next stage once every guest has finished saving its Results (they send an ack), or after
// kAckWaitSec without them. Starting earlier can send the stage start while a guest is still saving (co-op risk 1 in
// docs/research/lobby_skip.md). expected = guests reachable in the room.
constexpr double kAckWaitSec = 4.0;
constexpr bool HostMayStart(int expected, int acked, double waited_sec) {
  return expected <= 0 || acked >= expected || waited_sec >= kAckWaitSec;
}

// The skip may keep a Results screen that has saved (state 7) waiting at most this long: a host for its guests' acks
// and the start step, a guest for the host's stage start. After it the screen goes to the lobby as it does today,
// where the lobby pass that is still armed underneath (auto-ready and launch, 15 s watchdog) takes over.
// left = the screen has already gone on (to the loading page or the lobby): nothing to give up.
constexpr double kGiveUpSec = 6.0;
constexpr bool GiveUp(double waited_sec, bool left) {
  return !left && waited_sec >= kGiveUpSec;
}

}  // namespace harmony::lobby_skip
