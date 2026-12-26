// See voice_language.h. The game has one global for the voice language (1 = Japanese). It is set from the game's
// language at boot, on character select (RT held with A = the other one) and again as every stage ends, which is why
// a pick lasted one stage. OnMainLoopTick puts the player's choice back.
//
// Every player's voice bank is loaded by sub_824537B8 as the player is made, all in this PC's language, and every
// voice cue goes through sub_825919B0, which writes its name in this PC's language. The names of the players' lines
// carry the speaker's place in the player list (VX_SOM2_ATK1), the same on every PC. So each bank is loaded in its
// player's language and each cue is named in it. Replays keep what the game does.

#include "generated/default/harmonyrecomp_init.h"

#include "voice_language.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include <rex/hook.h>
#include <rex/logging.h>

#include "mod_extras.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "stage_flow.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82411980);  // Character select: Update(page)
extern "C" REX_FUNC(__imp__sub_824451B0);  // ButtonHeld(button, pad)
extern "C" REX_FUNC(__imp__sub_824537B8);  // LoadVoice(player)
extern "C" REX_FUNC(__imp__sub_825919B0);  // PlayVoiceCue(name) -> handle, -1 = none
extern "C" REX_FUNC(__imp__sub_82591728);  // SoundIsLoading() -> bool

namespace harmony::voice_language {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kVoice = 0x8291CB84u;     // 0 = English, 1 = Japanese
constexpr uint32_t kSave = 0x82933588u, kSavePad = 4u, kSaveChar = 4033u, kSaveReplay = 4040u;
constexpr uint32_t kPlayerChar = 2328u, kPlayerControl = 2352u;  // control: 1 = this PC's player
constexpr uint32_t kSelectStep = 348u, kStepColour = 1u;
constexpr uint32_t kButtonRt = 10u;
constexpr uint8_t kNoSlot = 0xFFu;
constexpr auto kResend = std::chrono::seconds(2);
constexpr auto kForget = std::chrono::seconds(60);  // a stage that loads can keep a friend silent for long

#pragma pack(push, 1)
struct VoicePacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t voice;   // 0 English, 1 Japanese
  uint8_t char_id;
  uint8_t slot;    // place in the game's player list, kNoSlot = not in a stage
  uint8_t reserved[3];
  uint64_t session_id;  // other parties' packets are dropped
};
#pragma pack(pop)

struct Mate {
  int voice = 0, char_id = 0, slot = kNoSlot;
  Clock::time_point at{};
};

std::atomic<int> g_choice{static_cast<int>(Voice::kGame)};
std::atomic<int> g_own{-1};                          // what this PC's player speaks, -1 = no frame yet
std::array<std::atomic<int>, kSlots> g_heard{-1, -1, -1, -1, -1, -1};  // per place, -1 = as g_own
std::atomic<int> g_slot{kNoSlot};                    // this PC's player

std::mutex g_mutex;  // the two below
std::unordered_map<uint32_t, Mate> g_mates;          // by virtual IP
std::unordered_map<uint32_t, Loaded> g_loaded;       // by player object

std::mutex g_load_mutex;  // the game's global while a bank is asked for in another language

uint32_t U32(const uint8_t* base, uint32_t addr) {
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}
void SetU32(uint8_t* base, uint32_t addr, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + addr, &v, 4);
}
int Own(const uint8_t* base) {
  const int own = g_own.load(std::memory_order_relaxed);
  return own >= 0 ? own : static_cast<int>(U32(base, kVoice) & 1u);
}
bool Replay(const uint8_t* base) { return base[kSave + kSaveReplay] != 0u; }

void Load(PPCContext& ctx, uint8_t* base, uint32_t player, int voice) {
  std::lock_guard lock(g_load_mutex);
  const uint32_t was = U32(base, kVoice);
  const PPCContext saved = ctx;
  SetU32(base, kVoice, static_cast<uint32_t>(voice));
  ctx.r3.u64 = player;
  __imp__sub_824537B8(ctx, base);
  ctx = saved;
  SetU32(base, kVoice, was);
}

}  // namespace

Voice Choice() { return static_cast<Voice>(g_choice.load(std::memory_order_relaxed)); }
void SetChoice(Voice voice) { g_choice.store(static_cast<int>(voice), std::memory_order_relaxed); }

void OnMainLoopTick(uint8_t* base) {
  static int sent_voice = -1, sent_slot = -1, sent_char = -1;
  static Clock::time_point sent_at{};
  if (!Replay(base)) {
    std::lock_guard lock(g_load_mutex);
    const int choice = g_choice.load(std::memory_order_relaxed), game = static_cast<int>(U32(base, kVoice) & 1u);
    if (choice >= 0 && choice != game) {
      SetU32(base, kVoice, static_cast<uint32_t>(choice));
      if (testbot::Active()) REXLOG_INFO("[test] voice language put back to {}", choice ? "Japanese" : "English");
    }
    g_own.store(choice >= 0 ? choice : game, std::memory_order_relaxed);
  }
  const bool in_stage = stage_flow::IsInStage();
  if (!in_stage) {
    for (auto& h : g_heard) h.store(-1, std::memory_order_relaxed);
    g_slot.store(kNoSlot, std::memory_order_relaxed);
  }
  const uint64_t session = netplay::sessions::CurrentSessionId();
  if (session == 0u || !netplay::online::Connected()) {
    std::lock_guard lock(g_mutex);
    g_mates.clear();
    return;
  }
  const auto now = Clock::now();
  const int voice = Own(base), slot = g_slot.load(std::memory_order_relaxed);
  const int char_id = base[kSave + kSaveChar];
  if (voice == sent_voice && slot == sent_slot && char_id == sent_char && now - sent_at < kResend) return;
  sent_voice = voice, sent_slot = slot, sent_char = char_id, sent_at = now;
  VoicePacket pkt{};
  pkt.magic = extras::ExtrasNetMagic();
  pkt.version = extras::ExtrasNetWireVersion();
  pkt.type = kPktVoice;
  pkt.voice = static_cast<uint8_t>(voice);
  pkt.char_id = static_cast<uint8_t>(char_id);
  pkt.slot = static_cast<uint8_t>(slot);
  pkt.session_id = session;
  extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  VoicePacket pkt{};
  if (!data || len < sizeof(pkt)) return;
  std::memcpy(&pkt, data, sizeof(pkt));
  const uint64_t session = netplay::sessions::CurrentSessionId();
  if (session == 0u || pkt.session_id != session || pkt.voice > 1u) return;
  std::lock_guard lock(g_mutex);
  g_mates[from_vip] = {pkt.voice, pkt.char_id, pkt.slot, Clock::now()};
}

void OnPlayer(PPCContext& ctx, uint8_t* base, uint32_t player, bool local, int slot) {
  if (slot < 0 || slot >= kSlots || Replay(base)) return;
  if (local) g_slot.store(slot, std::memory_order_relaxed);
  int voice = local ? Own(base) : -1;
  bool load = false;
  {
    std::lock_guard lock(g_mutex);
    const auto it = g_loaded.find(player);
    if (it == g_loaded.end()) return;
    Loaded& mine = it->second;
    for (const auto& [vip, m] : g_mates) {
      if (!local && m.slot == slot && Clock::now() - m.at < kForget) voice = m.voice;
    }
    if (voice >= 0 && (voice != mine.heard || !(mine.asked & Bit(voice)))) {
      const PPCContext saved = ctx;
      __imp__sub_82591728(ctx, base);
      const bool loading = (ctx.r3.u32 & 0xFFu) != 0u;
      ctx = saved;
      load = mine.Step(voice, loading);
    }
    g_heard[static_cast<size_t>(slot)].store(mine.heard, std::memory_order_relaxed);
  }
  if (!load) return;
  Load(ctx, base, player, voice);
  REXLOG_INFO("[mod] Voice of player {}: {} loaded in the stage", slot + 1, voice ? "Japanese" : "English");
}

}  // namespace harmony::voice_language

// The step "pick a colour": A leaves it and stores the character and the voice language.
REX_HOOK_RAW(sub_82411980) {
  using namespace harmony::voice_language;
  const uint32_t page = ctx.r3.u32;
  const uint32_t before = U32(base, page + kSelectStep);
  bool rt = false;
  if (before == kStepColour) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = kButtonRt;
    ctx.r4.u64 = U32(base, kSave + kSavePad);
    __imp__sub_824451B0(ctx, base);
    rt = (ctx.r3.u32 & 0xFFu) != 0u;
    ctx = saved;
  }
  __imp__sub_82411980(ctx, base);
  const uint32_t after = U32(base, page + kSelectStep);
  if (before != kStepColour || after == kStepColour || after == 0u) return;  // 0 = back with B
  const int now = AfterPick(Own(base), rt);
  if (rt) {
    SetChoice(static_cast<Voice>(now));
    harmony::extras::SaveSettings();
  }
  g_own.store(now, std::memory_order_relaxed);
  SetU32(base, kVoice, static_cast<uint32_t>(now));
  REXLOG_INFO("[mod] Voice language on character select: {}{}", now ? "Japanese" : "English", rt ? " (changed)" : "");
}

// LoadVoice(player): in the language of whoever plays it. Before the first step a friend is only known by the
// character: with two friends on one character in two languages both are loaded, and OnPlayer sorts them out.
REX_HOOK_RAW(sub_824537B8) {
  using namespace harmony::voice_language;
  const uint32_t player = ctx.r3.u32;
  if (Replay(base)) {
    __imp__sub_824537B8(ctx, base);
    return;
  }
  const bool local = U32(base, player + kPlayerControl) == 1u;
  const int own = Own(base), char_id = static_cast<int>(U32(base, player + kPlayerChar));
  Loaded loaded;
  {
    std::lock_guard lock(g_mutex);
    uint32_t wanted = 0;
    for (const auto& [vip, m] : g_mates) {
      if (!local && m.char_id == char_id && Clock::now() - m.at < kForget) wanted |= Bit(m.voice);
    }
    loaded.Begin(wanted, own);
    if (g_loaded.size() > 32u) g_loaded.clear();  // players of earlier stages
    g_loaded[player] = loaded;
  }
  for (int voice = 0; voice < 2; ++voice) {
    if (loaded.asked & Bit(voice)) Load(ctx, base, player, voice);
  }
  REXLOG_INFO("[mod] Voice of {} (character {}): {}", local ? "our player" : "a teammate", char_id,
              loaded.asked == 3u ? "both languages" : loaded.heard ? "Japanese" : "English");
}

REX_HOOK_RAW(sub_825919B0) {
  using namespace harmony::voice_language;
  constexpr uint32_t kFrame = 224u, kText = 80u, kMax = 128u;
  const uint32_t at = ctx.r3.u32;
  const std::string_view name =
      at >= 0x10000u ? std::string_view(reinterpret_cast<const char*>(base + at), strnlen(reinterpret_cast<const char*>(base + at), kMax))
                     : std::string_view();
  const int slot = SlotOfCue(name);
  const int heard = slot >= 0 ? g_heard[static_cast<size_t>(slot)].load(std::memory_order_relaxed) : -1;
  const int voice = heard >= 0 ? heard : Own(base);
  if (!IsVoiceCue(name) || name.size() + 2u > kMax || Replay(base)) {
    __imp__sub_825919B0(ctx, base);
    return;
  }
  const std::string cue = CueIn(name, voice);
  const uint32_t sp = ctx.r1.u32;
  ctx.r1.u32 = sp - kFrame;
  SetU32(base, ctx.r1.u32, sp);
  std::memcpy(base + ctx.r1.u32 + kText, cue.c_str(), cue.size() + 1u);
  ctx.r3.u64 = ctx.r1.u32 + kText;
  ctx.r4.u64 = 0;
  sub_82591818(ctx, base);
  ctx.r1.u32 = sp;
  if (harmony::testbot::Active()) REXLOG_INFO("[test] voice cue {} -> {}", cue, ctx.r3.s32 == -1 ? "none" : "played");
}
