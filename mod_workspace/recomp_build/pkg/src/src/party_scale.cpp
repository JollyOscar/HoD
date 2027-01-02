// Party-size boss scaling: see party_scale.h / party_scale_core.h.

#include "party_scale.h"

#include <atomic>
#include <cstring>

#include <fmt/format.h>

#include <rex/logging.h>

#include "boss_hud.h"
#include "mod_tiers.h"
#include "party_scale_core.h"
#include "rival.h"
#include "stage_flow.h"
#include "testbot.h"

namespace harmony::party_scale {
namespace {

// Same addresses as damage_meter.cpp (sub_8245CD58): *(kPlayerListPtrAddr)+20 holds the 6 player
// slot handles; a handle resolves through the world's handle table (*(kWorldPtrAddr)+172).
constexpr uint32_t kWorldPtrAddr = 0x8291D9F0u;
constexpr uint32_t kPlayerListPtrAddr = 0x8291D968u;

std::atomic<int> g_players{0};
std::atomic<int> g_chapter{0};
std::atomic<float> g_mult{1.0f};

uint32_t LoadU32(const uint8_t* base, uint32_t addr) {
  if (addr == 0 || addr >= 0xA0000000u) return 0;
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}

uint32_t ObjectForHandle(const uint8_t* base, uint32_t handle) {
  if (handle == 0) return 0;
  const uint32_t world = LoadU32(base, kWorldPtrAddr);
  if (!world) return 0;
  const uint32_t table = LoadU32(base, world + 172u);
  if (!table) return 0;
  const uint32_t entry = table + ((handle << 4) & 0xFFFF0u);
  if (LoadU32(base, entry) != handle) return 0;
  return LoadU32(base, entry + 4u);
}

int CountPlayers(const uint8_t* base) {
  const uint32_t players = LoadU32(base, kPlayerListPtrAddr);
  if (!players) return 0;
  const uint32_t slots = LoadU32(base, players + 20u);
  if (!slots) return 0;
  int n = 0;
  for (uint32_t i = 0; i < static_cast<uint32_t>(kMaxPlayers); ++i) {
    const uint32_t player = ObjectForHandle(base, LoadU32(base, slots + 4u * i));
    if (player != 0 && !harmony::rival::Is(player)) ++n;
  }
  return n;
}

}  // namespace

int SlotOf(const uint8_t* base, uint32_t player) {
  const uint32_t players = LoadU32(base, kPlayerListPtrAddr);
  const uint32_t slots = players && player ? LoadU32(base, players + 20u) : 0u;
  if (!slots) return -1;
  for (uint32_t i = 0; i < static_cast<uint32_t>(kMaxPlayers); ++i) {
    if (ObjectForHandle(base, LoadU32(base, slots + 4u * i)) == player) return static_cast<int>(i);
  }
  return -1;
}

Worn WornBy(const uint8_t* base, int slot) {
  const uint32_t players = LoadU32(base, kPlayerListPtrAddr);
  const uint32_t slots = players ? LoadU32(base, players + 20u) : 0u;
  if (!slots || slot < 0 || slot >= kMaxPlayers) return {};
  const uint32_t player = ObjectForHandle(base, LoadU32(base, slots + 4u * static_cast<uint32_t>(slot)));
  if (!player) return {};
  const uint32_t row = LoadU32(base, player + 88u) >> 16;  // palette row of his sprite (u16)
  if (row > 7u) return {};
  return {static_cast<int>(LoadU32(base, player + 2328u)), static_cast<int>(row), LoadU32(base, player + 2352u) == 1u};
}

void OnUpdateLoop(uint8_t* base) {
  const int chapter = harmony::stage_flow::CurrentStageChapter();
  const int players = chapter > 0 ? CountPlayers(base) : 0;
  const int mode = harmony::mod_tiers::EffectivePartyBossScaling();
  const float mult = chapter > 0 ? BossHpMult(mode, players) : 1.0f;
  g_chapter.store(chapter, std::memory_order_relaxed);
  const int old_players = g_players.exchange(players, std::memory_order_relaxed);
  const float old_mult = g_mult.exchange(mult, std::memory_order_relaxed);
  if ((old_players != players || old_mult != mult) && chapter > 0) {
    REXLOG_INFO("[mod] Party boss scaling: {} player(s) in Chapter {}, {} -> boss HP x{:.2f} on top of the game's own",
                players, chapter, ModeLabel(mode), mult);
  }
}

float BossMult() { return g_mult.load(std::memory_order_relaxed); }
int PlayersInStage() { return g_players.load(std::memory_order_relaxed); }

bool IsBoss(const std::string& name) {
  return harmony::boss_hud::IsBossForm(g_chapter.load(std::memory_order_relaxed), name);
}

void TestWear(uint8_t* base, int slot, int outfit) {
  static int own[kMaxPlayers] = {-1, -1, -1, -1, -1, -1};
  const Worn w = WornBy(base, slot);
  if (w.outfit < 0) return;
  if (own[slot] < 0) own[slot] = w.outfit;
  const uint32_t players = LoadU32(base, kPlayerListPtrAddr);
  const uint32_t player = ObjectForHandle(base, LoadU32(base, LoadU32(base, players + 20u) + 4u * static_cast<uint32_t>(slot)));
  base[player + 88u] = 0;
  base[player + 89u] = static_cast<uint8_t>(outfit < 0 ? own[slot] : outfit & 7);
}

std::string DescribeForTest() {
  const int mode = harmony::mod_tiers::EffectivePartyBossScaling();
  return fmt::format("mode={} players={} chapter={} mult={:.3f}", mode, PlayersInStage(),
                     g_chapter.load(std::memory_order_relaxed), BossMult());
}

}  // namespace harmony::party_scale
