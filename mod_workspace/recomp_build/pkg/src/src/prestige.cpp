// See prestige.h.
//
// The reset, in the order that can be cut short anywhere without losing anything:
//   1. a backup of the save and of the mod's own progress files
//   2. the new save next to the old one (savedata.dat.prestige)
//   3. mod_prestige.toml: the new level, pending = true. From here on the reset counts, and Init finishes it if the game dies
//   4. the new save takes the old one's place, and the copy the game holds is replaced
//   5. the mod's own chapter progress, the saved loadouts and the levels of Rafe's cards
//   6. pending = false

#include "generated/default/harmonyrecomp_init.h"

#include "prestige.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <system_error>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "card_sound.h"
#include "extras_packet.h"
#include "guest_mem.h"
#include "menu_tiers.h"
#include "mod_extras.h"
#include "mod_tiers.h"
#include "netplay/netplay.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "practice.h"
#include "prestige_core.h"
#include "rafe_cards.h"
#include "safe_file.h"
#include "saves.h"
#include "stage_flow.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_8245CE90);
extern "C" REX_FUNC(sub_82224608);  // (save): writes the save of a new player
extern "C" REX_FUNC(sub_82224DD0);  // (save, character): starter gear, if the character never had it
extern "C" REX_FUNC(sub_8247D6C8);  // (host, colour or -1): tells the room what this player has and, from the host, the chapter
extern "C" REX_FUNC(sub_82408DC0);  // (host's lobby, stage): writes the chapter on the page
extern "C" REX_FUNC(sub_82441B00);  // -> this player's number in the room
extern "C" REX_FUNC(sub_824021F8);  // (room, number) -> what is known of that player
extern "C" REX_FUNC(sub_825926B0);  // (chapter) -> stage

namespace harmony::prestige {
namespace {

using Clock = std::chrono::steady_clock;
using namespace harmony::guest;
uint32_t U8(uint32_t address) { return *At(address); }

constexpr uint32_t kManager = 0x82933588u, kSaveInMemory = kManager + 4120u, kPickedStage = 4035u, kPickedHard = 4036u, kLastChapter = 18196u;
constexpr uint32_t kRoom = 19228u;  // of kManager: the lobby
constexpr uint32_t kRoomCoop = 4u, kRoomTable = 72u, kRoomStage = 200u, kRoomHard = 208u, kRoomMembers = 284u, kRoomMembersEnd = 288u;
constexpr uint32_t kRoomDifficulty = 2353u, kRoomChapter = 2356u;  // 1 Normal, 2 Hard; 1..11
constexpr uint32_t kMemberSize = 40u, kMemberMask = 16u;
constexpr uint32_t kCharacterTable = 0x8291D968u, kCharacterSize = 808u;
constexpr double kResend = 2.0, kNewsFor = 15.0, kNarrowFor = 6.0;  // seconds

struct Shared {
  std::mutex mutex;
  std::filesystem::path file;
  Saved saved;
  Reset reset = Reset::kNone;
  std::string why;

  bool cheated = false, infinite = false, free_play = false, warped = false;  // at any time in this stage
  bool test_no_warp = false;

  uint64_t session = 0;
  News news;
  Message message;
  Clock::time_point message_at{}, reached_at{}, narrow_until{};
  bool own_reset = false;  // this player's own chapters are gone, the room doesn't know yet
};
Shared& S() {
  static Shared s;
  return s;
}
std::atomic<int> g_level{0};  // for the hooks
std::atomic<int> g_stamped{0};

double Since(Clock::time_point t) { return t == Clock::time_point{} ? 1e9 : std::chrono::duration<double>(Clock::now() - t).count(); }

bool SaveLocked(Shared& s) {
  g_level.store(s.saved.level, std::memory_order_relaxed);
  if (s.file.empty() || safe_file::Write(s.file, ToText(s.saved))) return true;
  REXLOG_ERROR("[prestige] could not write {}", s.file.string());
  return false;
}

std::filesystem::path SaveFile() { return saves::SaveFolder() / "dchd_savedata" / "savedata.dat"; }
std::filesystem::path NewSaveFile() {
  auto path = SaveFile();
  path += ".prestige";
  return path;
}

template <class... Args>
uint32_t Call(const PPCContext& ctx, uint8_t* base, PPCFunc* function, Args... args) {
  PPCContext call = ctx;
  const uint32_t values[] = {static_cast<uint32_t>(args)..., 0u};
  if constexpr (sizeof...(args) > 0) call.r3.u64 = values[0];
  if constexpr (sizeof...(args) > 1) call.r4.s64 = static_cast<int32_t>(values[1]);
  function(call, base);
  return call.r3.u32;
}

std::vector<uint8_t> Read(uint32_t address) {
  const uint8_t* p = At(address);
  return {p, p + kSaveSize};
}

// What is left once the new save is in place. Safe to do twice.
void ResetRest() {
  mod_tiers::ResetProgress();
  extras::ClearLoadouts();
  rafe_cards::OnPrestige();
}

bool Rename(const std::filesystem::path& from, const std::filesystem::path& to) {
  std::error_code ec;
  std::filesystem::rename(from, to, ec);
  if (ec) REXLOG_ERROR("[prestige] could not replace {}: {}", to.string(), ec.message());
  return !ec;
}

// Returns why it could not be done, "" = done.
std::string DoReset(PPCContext& ctx, uint8_t* base) {
  Shared& s = S();
  Saved before;
  {
    std::lock_guard lock(s.mutex);
    before = s.saved;
  }
  if (!CanPrestige(before.level, before.seals)) return "Not every Legend seal is there.";
  if (!stage_flow::IsInMenusOrLobby() || stage_flow::LobbyStarting()) return "A stage is starting.";
  std::error_code ec;
  if (!std::filesystem::exists(SaveFile(), ec)) return "The save file was not found.";

  // The new save, made beside the game's own
  static const uint32_t scratch = REX_KERNEL_MEMORY()->SystemHeapAlloc(kSaveSize);
  if (!scratch) return "There was not enough memory.";
  const std::vector<uint8_t> old = Read(kSaveInMemory);
  std::memset(At(scratch), 0, kSaveSize);
  Call(ctx, base, sub_82224608, scratch);
  std::vector<uint8_t> now = Cleared(old, Read(scratch));
  if (now.empty()) return "The save could not be read.";
  std::memcpy(At(scratch), now.data(), kSaveSize);
  const uint32_t table = U32(kCharacterTable);
  if (!IsGuestPtr(table)) return "The characters were not found.";
  for (uint32_t at = U32(table + 4u); at + kCharacterSize <= U32(table + 8u); at += kCharacterSize) Call(ctx, base, sub_82224DD0, scratch, U32(at));
  now = Read(scratch);
  Finish(old, &now);

  std::string text;
  const auto root = s.file.parent_path();
  if (!saves::Backup({root / "mod_prestige.toml", root / "mod_progress.toml", root / "mod_loadouts.toml", root / "mod_rafe.toml"}, &text)) return "No backup could be made: " + text;
  {
    std::ofstream out(NewSaveFile(), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(now.data()), static_cast<std::streamsize>(now.size()));
    out.flush();
    if (!out.good()) {
      out.close();
      std::filesystem::remove(NewSaveFile(), ec);
      return "The new save could not be written.";
    }
  }
  {
    std::lock_guard lock(s.mutex);
    s.saved = {before.level + 1, 0u, true};
    if (!SaveLocked(s)) {
      s.saved = before;
      SaveLocked(s);
      std::filesystem::remove(NewSaveFile(), ec);
      return "The new level could not be written.";
    }
  }
  if (!Rename(NewSaveFile(), SaveFile())) {
    std::lock_guard lock(s.mutex);
    s.saved = before;
    SaveLocked(s);
    std::filesystem::remove(NewSaveFile(), ec);
    return "The save file could not be replaced.";
  }
  std::memcpy(At(kSaveInMemory), now.data(), kSaveSize);
  *At(kManager + kPickedStage) = static_cast<uint8_t>(Call(ctx, base, sub_825926B0, 1u));
  *At(kManager + kPickedHard) = 0u;
  ResetRest();
  std::lock_guard lock(s.mutex);
  s.saved.pending = false;
  SaveLocked(s);
  s.reached_at = Clock::now();
  s.own_reset = true;
  REXLOG_INFO("[prestige] level {} reached; the save starts over ({})", s.saved.level, text);
  return {};
}

// This player's chapters are gone: tell the room, as the game does after a stage.
void TellRoom(PPCContext& ctx, uint8_t* base) {
  const uint32_t room = U32(kManager + kRoom);
  if (!IsGuestPtr(room) || netplay::sessions::CurrentSessionId() == 0u) return;
  const uint32_t own = Call(ctx, base, sub_82441B00) & 0xFFu;
  const uint32_t member = Call(ctx, base, sub_824021F8, room, own);
  if (!IsGuestPtr(member)) return;
  PPCContext call = ctx;
  call.r3.u64 = kSaveInMemory;
  sub_822252D0(call, base);
  REX_STORE_U64(member + kMemberMask, call.r3.u64);
  Call(ctx, base, sub_8247D6C8, 0u, -1);
}

}  // namespace

void Init(const std::filesystem::path& user_data_root) {
  Shared& s = S();
  bool finish = false;
  {
    std::lock_guard lock(s.mutex);
    s.file = user_data_root / "mod_prestige.toml";
    std::error_code ec;
    if (std::filesystem::exists(s.file, ec)) {
      std::ifstream in(s.file, std::ios::binary);
      s.saved = FromText(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
    } else {
      s.saved.seals = mod_tiers::LegendClearedMask() & kAllSeals;  // chapters from before there was Prestige count
      SaveLocked(s);
    }
    finish = s.saved.pending;
    g_level.store(s.saved.level, std::memory_order_relaxed);
  }
  std::error_code ec;
  if (!finish) {
    std::filesystem::remove(NewSaveFile(), ec);  // of a reset that never counted
  } else {
    if (std::filesystem::exists(NewSaveFile(), ec) && !Rename(NewSaveFile(), SaveFile())) return;  // at the next start, then
    ResetRest();
    std::lock_guard lock(s.mutex);
    s.saved.pending = false;
    SaveLocked(s);
    REXLOG_INFO("[prestige] finished a reset that was cut short");
  }
  REXLOG_INFO("[prestige] level {}, {} of {} seals", Level(), Count(Seals()), kChapters);
}

int Level() { return g_level.load(std::memory_order_relaxed); }
uint32_t Seals() {
  std::lock_guard lock(S().mutex);
  return S().saved.seals;
}
int StampedNow() { return g_stamped.load(std::memory_order_relaxed); }
int LuckNow() { return Luck(Level()); }

void OnStageStarted() {
  g_stamped = 0;
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  s.cheated = s.infinite = s.free_play = s.warped = false;
}
void OnBossWarp() {
  std::lock_guard lock(S().mutex);
  S().warped = !S().test_no_warp;
}

// Under the lock: this stage's clear, with what kept it from counting.
Clear ClearLocked(const Shared& s, int chapter, const mod_tiers::ModSettings& now, bool god) {
  return {chapter, true, s.free_play || now.free_play, s.cheated || god, s.infinite || now.infinite_mana, s.warped};
}

void OnStageEnded(int chapter, bool legend_clear) {
  if (!legend_clear || practice::Active() || menu_tiers::SpecialStage(REX_KERNEL_MEMORY()->virtual_membase())) return;
  const mod_tiers::ModSettings now = mod_tiers::EffectiveSettings();
  const bool god = mod_tiers::GodModeSetting();
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  Saved after = s.saved;  // written only when the game saves, OnLegendClear
  if (Counts(ClearLocked(s, chapter, now, god)) && AddSeal(&after, chapter)) g_stamped = chapter;
}

void OnLegendClear(int chapter) {
  const mod_tiers::ModSettings now = mod_tiers::EffectiveSettings();
  const bool god = mod_tiers::GodModeSetting();
  std::string text;
  {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    const Clear clear = ClearLocked(s, chapter, now, god);
    if (s.saved.level >= kMaxLevel || !OnLegend(clear)) return;
    if (const char* why = WhyNot(clear)) {
      text = std::string("No Legend seal: ") + why + ".";
    } else if (AddSeal(&s.saved, chapter)) {
      SaveLocked(s);
      g_stamped = chapter;
      const int count = Count(s.saved.seals);
      text = count == kChapters ? "All 11 Legend seals! You can Prestige now." : "Legend seal for Chapter " + std::to_string(chapter) + "! " + std::to_string(count) + " of 11.";
    }
    REXLOG_INFO("[prestige] chapter {} beaten on Legend: {}", chapter, text.empty() ? "has its seal already" : text);
  }
  if (!text.empty()) notice::Post(std::move(text), 8.0);
}

void Ask() {
  std::lock_guard lock(S().mutex);
  if (S().reset != Reset::kAsked) S().reset = Reset::kAsked, S().why.clear();
}
Reset State() {
  std::lock_guard lock(S().mutex);
  return S().reset;
}
std::string WhyFailed() {
  std::lock_guard lock(S().mutex);
  return S().why;
}
void Forget() {
  std::lock_guard lock(S().mutex);
  if (S().reset != Reset::kAsked) S().reset = Reset::kNone;
}

void OnMainLoopTick(PPCContext& ctx, uint8_t* base) {
  Shared& s = S();
  if (State() == Reset::kAsked) {
    const std::string why = DoReset(ctx, base);
    if (!why.empty()) REXLOG_WARN("[prestige] not done: {}", why);
    std::lock_guard lock(s.mutex);
    s.reset = why.empty() ? Reset::kDone : Reset::kFailed;
    s.why = why;
  }
  if (stage_flow::IsInStage()) {
    const mod_tiers::ModSettings now = mod_tiers::EffectiveSettings();
    const bool god = mod_tiers::GodModeSetting();
    std::lock_guard lock(s.mutex);
    s.cheated |= god;
    s.infinite |= now.infinite_mana;
    s.free_play |= now.free_play;
    return;
  }

  const uint64_t session = netplay::sessions::CurrentSessionId();
  static Clock::time_point sent_at{};
  static int sent_level = -1;
  Packet pkt;
  bool tell = false;
  {
    std::lock_guard lock(s.mutex);
    if (s.session != session) {
      s.session = session;
      s.news.Clear();
      s.message = {};
    }
    tell = std::exchange(s.own_reset, false);
    if (tell) s.narrow_until = Clock::now() + std::chrono::milliseconds(static_cast<int>(kNarrowFor * 1000));
    if (session == 0u || !stage_flow::IsInMenusOrLobby() || !netplay::online::Connected()) return;
    if (Since(sent_at) < (sent_level == s.saved.level ? kResend : 0.0)) {
      if (!tell) return;
    } else {
      sent_at = Clock::now();
      sent_level = s.saved.level;
      pkt = MakePacket(session, s.saved.level, Since(s.reached_at) < kNewsFor, netplay::Gamertag());
    }
  }
  if (tell) TellRoom(ctx, base);
  if (pkt.type == 0) return;
  extras_packet::Stamp(pkt, extras_packet::kPktPrestige);
  extras::BroadcastExtrasPacket(&pkt, sizeof(pkt));
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  Packet pkt;
  if (!Parse(data, len, netplay::sessions::CurrentSessionId(), &pkt)) return;
  {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    if (s.session != pkt.session_id) return;  // the next tick is there first
    if (!s.news.Heard(from_vip, pkt.level, pkt.just != 0)) return;
    s.message = {pkt.name[0] ? pkt.name : "A friend", pkt.level, 0.0};
    s.message_at = Clock::now();
    s.narrow_until = Clock::now() + std::chrono::milliseconds(static_cast<int>(kNarrowFor * 1000));
  }
  REXLOG_INFO("[prestige] {} reached Prestige {}", pkt.name, pkt.level);
  card_sound::PlayAchievement();
}

int LevelOf(uint32_t vip) {
  std::lock_guard lock(S().mutex);
  return S().news.Level(vip);
}

Message FriendMessage() {
  Shared& s = S();
  std::lock_guard lock(s.mutex);
  Message m = s.message;
  const double age = Since(s.message_at);
  m.age = m.level > 0 && age < kMessageFor ? age : -1.0;
  return m;
}

void OnHostLobby(PPCContext& ctx, uint8_t* base, uint32_t lobby) {
  Shared& s = S();
  static Clock::time_point looked{};
  {
    std::lock_guard lock(s.mutex);
    if (Clock::now() >= s.narrow_until || Since(looked) < 0.25) return;
  }
  looked = Clock::now();
  const uint32_t room = U32(kManager + kRoom);
  if (!IsGuestPtr(room)) return;
  // As the game does when it opens this page (sub_824073A0): who hasn't beaten a chapter takes it from everybody.
  for (uint32_t m = U32(room + kRoomMembers), end = U32(room + kRoomMembersEnd), n = 0; IsGuestPtr(m) && m < end && n < 8; m += kMemberSize, ++n) {
    const uint32_t hard = U32(m + kMemberMask), normal = U32(m + kMemberMask + 4u);
    for (uint32_t i = 0; i < 32u; ++i) {
      uint8_t* cell = At(U32(room + kRoomTable + 4u * i));
      if (!cell) continue;
      if ((normal >> i & 1u) == 0u) cell[0] = 0u;
      if ((hard >> i & 1u) == 0u) cell[1] = 0u;
    }
  }
  const auto cell = [&](uint32_t i, uint32_t hard) { return *At(U32(room + kRoomTable + 4u * i) + hard) != 0u; };
  if (U8(room + kRoomCoop) == 0u) return;
  uint32_t chapter = U8(room + kRoomChapter), hard = U8(room + kRoomDifficulty) == 2u ? 1u : 0u;
  if (chapter < 1u || chapter > 11u) return;
  // A chapter opens with the one before it, a DLC's when it is there, and Hard with Chapter 6
  const auto open = [&](uint32_t c, uint32_t h) { return (h == 0u || cell(5u, 0u)) && (c == 1u || cell(c <= 6u ? c - 2u : c - 1u, h)); };
  const uint32_t had_chapter = chapter, had_hard = hard;
  if (!open(chapter, hard)) {
    while (chapter > 1u && !open(chapter, hard)) --chapter;
    if (!open(chapter, hard)) chapter = 1u, hard = 0u;
  }
  if (chapter == had_chapter && hard == had_hard) return;
  const uint32_t stage = Call(ctx, base, sub_825926B0, chapter);
  *At(room + kRoomChapter) = static_cast<uint8_t>(chapter);
  *At(room + kRoomDifficulty) = static_cast<uint8_t>(1u + hard);
  SetU32(room + kRoomStage, stage);
  *At(room + kRoomHard) = static_cast<uint8_t>(hard);
  *At(kManager + kPickedStage) = static_cast<uint8_t>(stage);
  *At(kManager + kPickedHard) = static_cast<uint8_t>(hard);
  *At(kManager + kLastChapter) = static_cast<uint8_t>(chapter);
  Call(ctx, base, sub_8247D6C8, 1u, -1);
  Call(ctx, base, sub_82408DC0, lobby, stage);
  REXLOG_INFO("[prestige] the room steps down to Chapter {} {}", chapter, hard ? "Hard" : "Normal");
}

void TestSet(int level, uint32_t seals) {
  if (!testbot::Active()) return;
  std::lock_guard lock(S().mutex);
  S().saved = {Sane(level), seals & kAllSeals, false};
  SaveLocked(S());
}

void TestForgetWarp() {
  std::lock_guard lock(S().mutex);
  if (testbot::Active()) S().warped = false, S().test_no_warp = true;
}

std::string TestDescribe() {
  const Message m = FriendMessage();
  std::string out = "level " + std::to_string(Level()) + " seals " + std::to_string(Seals()) + " reset " + std::to_string(static_cast<int>(State()));
  const uint32_t room = U32(kManager + kRoom);
  if (IsGuestPtr(room)) out += " room chapter " + std::to_string(U8(room + kRoomChapter)) + " difficulty " + std::to_string(U8(room + kRoomDifficulty));
  return out + " message '" + (m.age >= 0.0 ? m.name + " " + std::to_string(m.level) : "") + "'";
}

// ---- STR, INT, CON and MND ----------------------------------------------------------------
//
// sub_8245CE90(character, out) reads a character's own stats: out +8 STR, +12 INT, +16 CON, +20 MND (+0 HP, +4 MP, +24 LCK).
//   In a stage  sub_8245AD10(r3 equipment, r4 totals) hands the player what the gear adds up to (card_rewards.cpp hooks it).
//   In menus    sub_8245D9A0 adds the two up and works out ATK and DEF from them (cards.cpp hooks it): it runs twice for this,
//               the second time with the difference on the character's own stats, so that ATK and DEF follow.

namespace {
constexpr std::array<uint32_t, 4> kOwnStats{8u, 12u, 16u, 20u}, kTotalStats{28u, 32u, 36u, 40u};
thread_local std::array<float, 4> t_more{};
thread_local bool t_add = false;
void SetF32(uint32_t address, float v) { SetU32(address, AsBits(v)); }
}  // namespace

void RaiseGear(const PPCContext& ctx, uint8_t* base, uint32_t character_index, uint32_t totals) {
  const int level = Level();
  if (level == 0) return;
  static const uint32_t own = REX_KERNEL_MEMORY()->SystemHeapAlloc(32u);
  if (!own) return;
  std::memset(At(own), 0, 32u);
  PPCContext call = ctx;
  call.r3.u64 = character_index;
  call.r4.u64 = own;
  __imp__sub_8245CE90(call, base);
  if (testbot::Active()) {
    const float sum = F32(own + kOwnStats[0]) + F32(totals + kTotalStats[0]);
    REXLOG_INFO("[test] prestige: STR in the stage {} -> {}", sum, RaisedStat(sum, level));
  }
  for (size_t i = 0; i < kOwnStats.size(); ++i) {
    const float gear = F32(totals + kTotalStats[i]), sum = F32(own + kOwnStats[i]) + gear;
    SetF32(totals + kTotalStats[i], gear + RaisedStat(sum, level) - sum);
  }
}

bool MenuStats(uint32_t out) {
  const int level = Level();
  if (level == 0 || !out) return false;
  for (size_t i = 0; i < kTotalStats.size(); ++i) {
    const float sum = F32(out + kTotalStats[i]);
    t_more[i] = RaisedStat(sum, level) - sum;
  }
  t_add = true;
  return true;
}
void MenuStatsDone() { t_add = false; }

}  // namespace harmony::prestige

REX_HOOK_RAW(sub_8245CE90) {
  const uint32_t out = ctx.r4.u32;
  __imp__sub_8245CE90(ctx, base);
  namespace p = harmony::prestige;
  if (!p::t_add) return;
  for (size_t i = 0; i < p::kOwnStats.size(); ++i) p::SetF32(out + p::kOwnStats[i], harmony::guest::F32(out + p::kOwnStats[i]) + p::t_more[i]);
}
