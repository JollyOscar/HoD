// The extras sideband (P2P UDP port 47662): the header every packet starts with, and every packet type.
// The numbers below are on the wire: never change or reuse one. A new packet type takes the next free number here.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace harmony::extras_packet {

inline constexpr uint16_t kPort = 47662u;
inline constexpr uint32_t kMagic = 0x48525833u;  // 'HRX3'
inline constexpr uint8_t kWireVer = 2u;          // v2: palette packets carry picked/locked colors

enum PacketType : uint8_t {
  kPktLootPull = 1,             // mod_extras.cpp
  kPktPaletteSync = 2,          // mod_extras.cpp
  kPktBossWarp = 3,             // mod_extras.cpp
  kPktBossRushState = 4,        // mod_extras.cpp
  kPktSkeletonReviveToast = 5,  // mod_extras.cpp
  kPktChestPress = 6,           // mod_extras.cpp
  kPktDamageStats = 7,          // damage_meter.cpp
  kPktRunStats = 8,             // run_stats.cpp (stage results)
  kPktMapPing = 9,              // map_ping.cpp
  kPktTeammatePos = 10,         // teammates.cpp (locator arrows)
  kPktSorin = 11,               // sorin_moves.h kPktSorin
  kPktCardPickup = 12,          // cards.cpp (a teammate's card bubble)
  kPktAura = 13,                // card_aura.h kPktAura
  kPktMenuMode = 14,            // menu_modes.h kPktMenuMode
  kPktVoice = 15,               // voice_language.h kPktVoice
  kPktRival = 16,               // rival.cpp
  kPktCast = 17,                // rival.cpp (which characters a guest's game has)
  // 18 is spoken for: the Rafe Harrow pull requests (kPktRafe)
  kPktPlayerCard = 19,          // player_cards_core.h kPktPlayerCard
  kPktPrestige = 20,            // prestige_core.h kPktPrestige
};

// Every packet struct starts with uint32_t magic, uint8_t version, uint8_t type: fill those three.
template <typename Packet>
void Stamp(Packet& pkt, PacketType type) {
  pkt.magic = kMagic;
  pkt.version = kWireVer;
  pkt.type = type;
}

// A player name into a fixed char field, cut to fit and always ended.
template <std::size_t N>
void CopyName(char (&dst)[N], const std::string& name) {
  std::snprintf(dst, N, "%s", name.c_str());
}

}  // namespace harmony::extras_packet
