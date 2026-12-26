// harmonyrecomp - Boss Rush / Endless lobby skip: after a boss clear the party goes from Results straight to
// the next stage's loading page (34), instead of through the preparation screen (40 solo, 12 host, 13 guest).
// No game code in here (tools/tests/lobby_skip_core_test.cpp).
//
// The decisions only; the start steps are in stage_flow.cpp (`StartStage`). What the game does on Start, and why the
// skip is safe, is in docs/research/lobby_skip.md.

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

// Host only: start the next stage once every guest in the room is past its Results (they send an ack). There is no
// "start anyway": the constructor of the guest's own lobby page (13) clears the flag that the host's stage start sets,
// so a guest that gets there late would wait for its seed forever. A guest that never acks means the lobby (GiveUp).
// members = players in the hosted session, the host too. alone_ok = the room may start with one player (private rooms;
// the game's own Start has the same rule).
constexpr bool HostMayStart(int members, bool alone_ok, int acked) {
  return members <= 1 ? (members == 1 && alone_ok) : acked >= members - 1;
}

// How long a Results screen that has saved (state 7) may wait: a host for its guests' acks and the session start, a
// guest for the host's. After it the screen goes to the lobby as it does without the skip, where the lobby pass that is
// still armed underneath (auto-ready and launch, 15 s watchdog) takes over. The host gives up first and says so in its
// repeated packet, so its guests don't have to wait for their own limit.
constexpr double kHostGiveUpSec = 6.0, kGuestGiveUpSec = 8.0;
constexpr bool GiveUp(Role role, double waited_sec) {
  return waited_sec >= (role == Role::kGuest ? kGuestGiveUpSec : kHostGiveUpSec);
}

}  // namespace harmony::lobby_skip
