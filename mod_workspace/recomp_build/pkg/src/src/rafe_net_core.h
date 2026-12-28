// What a friend's game is told about Rafe's cards (extras sideband, type 18): his state four times a second and when it changes,
// and each effect as it happens. Only for the eyes, and for how fast his lash plays: hits are worked out on his own PC and reach
// the others the way every player's do. Without the game; offline test: tools/tests/rafe_cards_core_test.cpp.
#pragma once

#include <cmath>
#include <cstdint>

#include "rafe_moves_core.h"

namespace harmony::rafe {

// On the wire: only add at the end.
enum class Fx : uint8_t { kState = 0, kCast, kBlast, kSlam, kRush, kFlame, kCount };

#pragma pack(push, 1)
struct Packet {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t kind;  // Fx
  uint64_t session_id;
  uint32_t seq;
  uint8_t slot;  // his place in the game's player list, the same on every PC
  int8_t dir;
  uint8_t suit;  // kState: in hand; else the effect's
  uint8_t mode;  // kState: the changed whip's Suit + 1, 0 = the usual whip
  uint8_t rush;  // kState: the rush he is in, its Suit + 1
  uint8_t reserved[3];
  float x0, y0, x1, y1;  // kState: x0 = seconds left of the changed whip
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 44, "it is on the wire: its size must not change");

// Everything a packet says is in range; whose room and chapter it is, the caller checks.
inline bool Sane(const Packet& p) {
  if (p.kind >= static_cast<uint8_t>(Fx::kCount) || p.slot >= 6u || p.suit >= kSuits || p.mode > kSuits || p.rush > kSuits) return false;
  for (const float v : {p.x0, p.y0, p.x1, p.y1}) {
    if (!std::isfinite(v) || std::fabs(v) > 1.0e6f) return false;
  }
  return true;
}

// A newer state than the one we have. Numbers start over when his game is started again, so an old one counts for 3 seconds only.
constexpr bool Newer(uint32_t seq, uint32_t last, float last_age) { return last_age > 3.0f || static_cast<int32_t>(seq - last) > 0; }

}  // namespace harmony::rafe
