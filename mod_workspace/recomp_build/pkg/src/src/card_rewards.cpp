// Rewards for blue enemy cards: see card_rewards.h and card_rewards_core.h.
//
//   Max HP   sub_8245AD10(r3 equipment, r4 totals) hands the player what their gear adds up to; +8 = max HP. The menus
//            show the same total from sub_8245D9A0 (cards.cpp). A skeleton has no totals and gets nothing.
//   Damage   sub_8245F478 finishes every hit on enemies and on players (damage_meter.cpp). The parts of Menace and of one
//            other boss leave it out and stop at the damage formula sub_82227B70 (crush_scale.cpp).
//   Souls, spells, glyphs, experience: hooks in mod_tiers.cpp.

#include "generated/default/harmonyrecomp_init.h"

#include "card_rewards.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <utility>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "card_icons.h"
#include "card_rewards_core.h"
#include "card_sound.h"
#include "damage_meter.h"
#include "prestige.h"
#include "prestige_core.h"
#include "testbot.h"
#include "ui_layout.h"

extern "C" REX_FUNC(__imp__sub_8245AD10);
extern "C" REX_FUNC(sub_8245ABE8);  // (equipment): adds the gear up again
extern "C" REX_FUNC(sub_8245C6E8);  // (character) -> its place in the table
extern "C" REX_FUNC(sub_8245CD58);  // (handle) -> player

namespace harmony::card_rewards {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kWorld = 0x8291D9F0u;  // *(this) + 172: table of world objects
constexpr uint32_t kFlags = 8u, kOwner = 164u;
constexpr uint32_t kEnemyFlag = 0x4u, kEnemyShotFlag = 0x10u;
constexpr uint32_t kEnemyRecord = 192u, kRecordId = 2u, kRecordSoulRate = 44u;
constexpr uint32_t kPlayerDll = 2340u, kPlayerIsLocal = 2352u, kPlayerEquipment = 2504u;
constexpr uint32_t kIsSkeleton = 168u, kGetId = 576u, kGetMaxHp = 696u;  // methods of the character
constexpr uint32_t kEquipmentPlayer = 104u, kTotalsMaxHp = 8u;
constexpr uint32_t kSoulAdd = 0x821D8700u, kSoulMult = 0x821C67C8u;  // sub_82243248: per Soul Eater

std::atomic<int> g_owned{0}, g_test{-1};
std::atomic<int> g_hp_given{0};  // what the player's gear total holds now
int g_hp_asked = -1;             // game thread: refreshed for this much already
XpBonus g_xp;                    // game thread

struct Popup {
  const Step* step = nullptr;
  Clock::time_point at{};
  bool sounded = false;
};
std::mutex g_mutex;
Announcer g_announcer;  // both guarded by g_mutex
Popup g_popup;

bool Testing() { return g_test.load(std::memory_order_relaxed) >= 0 && harmony::testbot::Active(); }

float LoadFloat(uint8_t* base, uint32_t address) {
  PPCRegister r;
  r.u32 = REX_LOAD_U32(address);
  return r.f32;
}
void StoreFloat(uint8_t* base, uint32_t address, float v) {
  PPCRegister r;
  r.f32 = v;
  REX_STORE_U32(address, r.u32);
}

uint32_t ObjectOf(uint8_t* base, uint32_t handle) {
  const uint32_t world = REX_LOAD_U32(kWorld);
  if (handle == 0u || world == 0u) return 0;
  const uint32_t entry = REX_LOAD_U32(world + 172u) + ((handle << 4) & 0xFFFF0u);
  return REX_LOAD_U32(entry) == handle ? REX_LOAD_U32(entry + 4u) : 0u;
}

uint32_t EnemyId(uint8_t* base, uint32_t object) {
  if (object == 0u || (REX_LOAD_U32(object + kFlags) & kEnemyFlag) == 0u) return 0xFFFFu;
  const uint32_t record = REX_LOAD_U32(object + kEnemyRecord);
  return record != 0u ? REX_LOAD_U16(record + kRecordId) : 0xFFFFu;
}

// The enemy behind an attack: itself, or the one whose shot (or shot's shot) it is.
uint32_t EnemyBehind(uint8_t* base, uint32_t object) {
  for (int i = 0; i < 3 && object != 0u; ++i) {
    const uint32_t flags = REX_LOAD_U32(object + kFlags);
    if ((flags & kEnemyFlag) != 0u) return object;
    if ((flags & kEnemyShotFlag) == 0u) return 0;
    object = ObjectOf(base, REX_LOAD_U32(object + kOwner));
  }
  return 0;
}

bool IsLocal(uint8_t* base, uint32_t player) { return player != 0u && REX_LOAD_U32(player + kPlayerIsLocal) == 1u; }

// A method of the player's character that takes nothing else.
PPCContext CallCharacter(PPCContext ctx, uint8_t* base, uint32_t player, uint32_t method) {
  const uint32_t character = REX_LOAD_U32(player + kPlayerDll);
  ctx.r3.u64 = character;
  if (character == 0u) return ctx;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(character) + method));
  return ctx;
}

bool IsSkeleton(const PPCContext& ctx, uint8_t* base, uint32_t player) {
  return (CallCharacter(ctx, base, player, kIsSkeleton).r3.u32 & 0xFFu) != 0u;
}

uint32_t PlaceOf(const PPCContext& ctx, uint8_t* base, uint32_t character) {
  PPCContext call = ctx;
  call.r3.u64 = character;
  sub_8245C6E8(call, base);
  return call.r3.u32;
}

void ShowLocked(const Step* step) {
  g_popup = {step, Clock::now(), false};
  REXLOG_INFO("[cards] {} blue cards: {}", step->cards, step->text);
}

}  // namespace

int OwnedNow() {
  const int test = g_test.load(std::memory_order_relaxed);
  return test >= 0 ? test : g_owned.load(std::memory_order_relaxed);
}
int MaxHpNow() { return MaxHp(OwnedNow()); }

void SetOwned(int blue, bool at_start) {
  g_owned.store(blue, std::memory_order_relaxed);
  if (!at_start) return;
  std::lock_guard lock(g_mutex);
  g_announcer.Start(blue);
}

void OnCardsShown(int blue) {
  std::lock_guard lock(g_mutex);
  if (const Step* step = g_announcer.Reached(blue)) ShowLocked(step);
}

double Dealt(uint8_t* base, double damage, uint32_t target, uint32_t attack_handle) {
  const int blue = OwnedNow();
  if ((StepsReached(blue) == 0 && !Testing()) || !IsLocal(base, harmony::damage_meter::AttackOwner(base, attack_handle))) return damage;
  const uint32_t id = EnemyId(base, target);
  const double out = static_cast<float>(damage * DealtMult(blue, TargetOf(id)));
  if (Testing()) REXLOG_INFO("[test] reward dealt blue={} enemy={} {:.2f} -> {:.2f}", blue, id, damage, out);
  return out;
}

double Taken(uint8_t* base, double damage, uint32_t player, uint32_t attack_handle) {
  const int blue = OwnedNow();
  if ((StepsReached(blue) == 0 && !Testing()) || !IsLocal(base, player)) return damage;
  const uint32_t id = EnemyId(base, EnemyBehind(base, ObjectOf(base, attack_handle)));
  const double out = static_cast<float>(damage * TakenMult(blue, TargetOf(id)));
  if (Testing()) REXLOG_INFO("[test] reward taken blue={} enemy={} {:.2f} -> {:.2f}", blue, id, damage, out);
  return out;
}

int ExtraXp(PPCContext& ctx, uint8_t* base, uint32_t attacker_handle, uint32_t kind, uint32_t id, int times) {
  const int percent = SkillXpPercent(OwnedNow()) + prestige::SkillXpPercent(prestige::Level());
  if (percent == 0) return 0;
  PPCContext call = ctx;
  call.r3.u64 = attacker_handle;
  sub_8245CD58(call, base);
  if (!IsLocal(base, call.r3.u32)) return 0;
  const int extra = g_xp.Extra(kind, id, times, percent);
  if (Testing()) REXLOG_INFO("[test] reward xp kind={} id={} times={} extra={}", kind, id, times, extra);
  return extra;
}

int SoulLuck(uint8_t* base, uint32_t enemy, float luck, float rings) {
  const int percent = (TargetOf(EnemyId(base, enemy)) == Target::kRegular ? SoulPercent(OwnedNow()) : 0) + prestige::SoulPercent(prestige::Level());
  if (percent == 0) return 0;
  const int rate = REX_LOAD_U16(REX_LOAD_U32(enemy + kEnemyRecord) + kRecordSoulRate);
  if (rate == 0) return 0;  // no soul
  const int chance = rate + static_cast<int>(luck), n = std::clamp(static_cast<int>(rings), 0, 16);
  const float add = LoadFloat(base, kSoulAdd), mult = LoadFloat(base, kSoulMult);
  const int extra = SoulExtra(chance, n, add, mult, percent);
  if (Testing()) {
    REXLOG_INFO("[test] reward soul enemy={} rate={} chance={} -> {}", EnemyId(base, enemy), rate, SoulChance(chance, n, add, mult),
                SoulChance(chance + extra, n, add, mult));
  }
  return extra;
}

int AbsorbPercent(uint8_t* base, uint32_t shot) {
  const int percent = SoulPercent(OwnedNow()), more = prestige::AbsorbPercent(prestige::Level());
  if (percent == 0 || shot == 0u) return percent + more;  // only regular enemies leave glyphs (Aliorumnas, Nova Skeleton)
  const uint32_t id = EnemyId(base, EnemyBehind(base, shot));
  const int got = TargetOf(id) == Target::kRegular ? percent + more : more;
  if (Testing()) REXLOG_INFO("[test] reward spell enemy={} percent={}", id, got);
  return got;
}

void OnLocalPlayerTick(PPCContext& ctx, uint8_t* base, uint32_t player, bool skeleton) {
  const int want = MaxHpNow();
  if (skeleton || want == g_hp_given.load(std::memory_order_relaxed)) {
    g_hp_asked = -1;
    return;
  }
  if (g_hp_asked == want) return;
  g_hp_asked = want;
  const uint32_t equipment = REX_LOAD_U32(player + kPlayerEquipment);
  if (equipment == 0u) return;
  PPCContext call = ctx;
  call.r3.u64 = equipment;
  sub_8245ABE8(call, base);
}

void Draw() {
  constexpr float kDelay = 1.0f, kShow = 5.0f, kFade = 0.5f;  // the card's own jingle and bubble go first
  const Step* step = nullptr;
  float age = 0.0f;
  {
    std::lock_guard lock(g_mutex);
    if (!g_popup.step) return;
    age = std::chrono::duration<float>(Clock::now() - g_popup.at).count() - kDelay;
    if (age < 0.0f) return;
    if (!std::exchange(g_popup.sounded, true)) card_sound::PlayAchievement();
    if (age > kShow) {
      g_popup = {};
      return;
    }
    step = g_popup.step;
  }
  const float alpha = std::clamp(std::min(age / 0.2f, (kShow - age) / kFade), 0.0f, 1.0f);
  constexpr const char* kOverlay = "##hrmod_card_reward";
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowBgAlpha(0.82f * alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
  constexpr ImGuiWindowFlags kWindow = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                                       ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs |
                                       ImGuiWindowFlags_AlwaysAutoResize;
  if (ui_layout::Begin(kOverlay, {screen.x * 0.5f, screen.y * 0.6f}, {0.5f, 1.0f}, kWindow)) {
    // Twice as large from 1080p on, like the achievement message.
    const float scale = ui_layout::Scale(kOverlay) * std::clamp(std::round(screen.y / 540.0f), 1.0f, 4.0f);
    ImGui::SetWindowFontScale(scale);
    const float px = std::max(1.0f, std::round(2.5f * scale));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    card_icons::DrawCard(ImGui::GetWindowDrawList(), at.x, at.y, px, cards::Kind::kRegular, true, alpha);
    ImGui::Dummy({px * 12.0f, px * 12.0f});
    ImGui::SameLine(0.0f, 12.0f * scale);
    ImGui::BeginGroup();
    if (step->cards == kAllBlue) ImGui::TextColored({0.55f, 0.75f, 1.0f, 1.0f}, "All %d blue cards", step->cards);
    else ImGui::TextColored({0.55f, 0.75f, 1.0f, 1.0f}, "%d blue cards", step->cards);
    ImGui::Text("%s", step->text);
    ImGui::EndGroup();
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

void TestSetBlue(int blue) {
  if (harmony::testbot::Active()) g_test.store(blue, std::memory_order_relaxed);
}

void TestShow(int blue) {
  if (!harmony::testbot::Active() || StepsReached(blue) == 0) return;
  std::lock_guard lock(g_mutex);
  ShowLocked(&kSteps[StepsReached(blue) - 1]);
}

}  // namespace harmony::card_rewards

namespace rewards = harmony::card_rewards;

REX_HOOK_RAW(sub_8245AD10) {
  const uint32_t totals = ctx.r4.u32;
  const uint32_t player = rewards::ObjectOf(base, REX_LOAD_U32(ctx.r3.u32 + rewards::kEquipmentPlayer));
  const bool own = rewards::IsLocal(base, player);
  if (own && !rewards::IsSkeleton(ctx, base, player)) {
    const uint32_t character = rewards::CallCharacter(ctx, base, player, rewards::kGetId).r3.u32;
    harmony::prestige::RaiseGear(ctx, base, rewards::PlaceOf(ctx, base, character), totals);
    const int hp = rewards::MaxHpNow();
    rewards::g_hp_given.store(hp, std::memory_order_relaxed);
    if (hp > 0) {
      rewards::StoreFloat(base, totals + rewards::kTotalsMaxHp,
                          rewards::LoadFloat(base, totals + rewards::kTotalsMaxHp) + static_cast<float>(hp));
    }
  }
  __imp__sub_8245AD10(ctx, base);
  if (own && rewards::Testing()) {
    REXLOG_INFO("[test] reward hp blue={} max={:.0f}", rewards::OwnedNow(),
                rewards::CallCharacter(ctx, base, player, rewards::kGetMaxHp).f1.f64);
  }
}
