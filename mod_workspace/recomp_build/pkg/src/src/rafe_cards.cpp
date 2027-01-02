// See rafe_cards.h.

#include "generated/default/harmonyrecomp_init.h"

#include "rafe_cards.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <random>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "card_aura.h"
#include "extras_packet.h"
#include "guest_mem.h"
#include "mod_extras.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "notice.h"
#include "player_moves.h"
#include "practice.h"
#include "rafe_found_core.h"
#include "rafe_net_core.h"
#include "safe_file.h"
#include "stage_flow.h"
#include "testbot.h"
#include "widescreen.h"

extern "C" REX_FUNC(__imp__sub_824495E8);  // ReadPlayerInput(player, dt)
extern "C" REX_FUNC(__imp__sub_824451B0);  // ButtonHeld(button, pad)
extern "C" REX_FUNC(__imp__sub_82445228);  // ButtonPressed(button, pad)

namespace harmony::rafe_cards {
namespace {

using namespace harmony::rafe;
using Clock = std::chrono::steady_clock;
using guest::IsGuestPtr;
using guest::kPlayerSlots;
using guest::PlayerInSlot;
using namespace guest::raw;

// Player object
constexpr uint32_t kOpd = 44u, kFeet = 2260u, kCentre = 2284u, kActive = 2321u, kId = 2328u, kDll = 2340u, kLocal = 2352u, kPad = 2356u,
                   kScripted = 2364u, kReadsPad = 2380u, kFrozen = 2932u, kLoadout = 2504u;
// Character object. The states are Soma's; that Jonathan's module uses the same numbers is not checked yet.
constexpr uint32_t kPhysics = 88u, kGround = 556u, kState = 572u, kNextState = 580u, kFacingLeft = 592u;
constexpr uint32_t kStateDive = 22u, kHurtFirst = 26u, kHurtLast = 31u;
constexpr uint32_t kVx = 336u, kVy = 340u;
constexpr uint32_t kEnemyX = 88u, kEnemyY = 92u;

// Buttons as the game numbers them, and where the save keeps the remapping (sub_824495E8)
constexpr uint32_t kRemap = 4120u;
constexpr uint32_t kPhysical[9] = {13, 14, 15, 16, 7, 8, 9, 10, 6};
constexpr uint32_t kActAttack = 0u, kActSub = 1u, kActRb = 2u, kActSkill = 3u;
constexpr uint32_t kDefaultAttack = 15u, kDefaultSub = 16u, kDefaultRb = 8u, kDefaultSkill = 14u;

// The game's own sounds, until he has some of his own.
constexpr uint32_t kSeRush = 3u, kSeSlam = 45u, kSeBlast = 172u, kSeTurn = 217u, kSeNo = 220u, kSeCast = 376u;

constexpr float kCastTime = 0.30f;       // he holds the cards up
constexpr float kStateEvery = 0.25f;     // seconds between two state packets
constexpr float kStateCounts = 1.5f;     // a friend's state older than this is forgotten

// ---- What he owns ----------------------------------------------------------------

std::mutex g_mutex;  // everything here
Found g_found = Fresh();
std::filesystem::path g_path;
bool g_unsaved = false, g_test_cards = false;
std::mt19937_64 g_rng{std::random_device{}()};

Found FoundNow() {
  std::lock_guard lock(g_mutex);
  return g_found;
}

void SaveLocked() {
  g_unsaved = true;
  if (g_path.empty() || g_test_cards || practice::Active()) return;
  if (safe_file::Write(g_path, ToText(g_found))) g_unsaved = false;
  else REXLOG_ERROR("[rafe] could not save mod_rafe.toml; trying again at the next stage");
}

// ---- This PC's Rafe: game thread only --------------------------------------------

struct Hit {
  Rect box;
  float left = 0;
  int damage = 1;
  uint32_t attack_id = 0;
  Arcana arcana = kMagician;
  Suit suit = kFlame;
};
struct Flame {
  float x = 0, feet = 0, age = 0;
  uint32_t attack_id = 0;  // its trail's: a new rush leaves the old flames theirs
};
struct Local {
  uint32_t player = 0;
  float x = 0, y = 0, feet = 0, dt = 1.0f / 60.0f, power = 1.0f;
  SkillPress skill;
  Throw sub;
  int turn = 0;  // Suits to go on (+) or back (-)
  bool skill_pressed = false, up = false, down = false;
  int side = 0;
  Waits waits;
  Mode mode;
  Lash lash;
  Rush rush;
  bool rushed = false;  // in the air: once until he stands again
  Trail trail;
  std::vector<Flame> flames;
  uint32_t rush_id = 0, trail_id = 0;
  float cast = 0;  // seconds left of holding the cards up
  Suit cast_suit = kNoSuit;
  std::vector<Hit> hits;
  struct Live {
    Rect box;
    Arcana arcana;
    Suit suit;
  };
  std::vector<Live> live;  // the boxes of this frame
  float state_send = 0;
  uint32_t told = 0;  // the last state sent, packed
};
Local L;
uint32_t g_next_id = 0;
std::atomic<bool> g_plays{false};
// His buttons while the game reads the pad, 0 = the game's own answer. skill: B, which the game may see for his subweapon only.
struct Hidden {
  uint32_t sub = 0, rb = 0, skill = 0, attack = 0;
};
thread_local Hidden t_hidden{};

// 0x7100..0x7FFF: Sorin's are 0x6000..0x6FFF, those of his dual crush 0x7000 and a few more (sorin_crush.cpp).
uint32_t NewAttackId() { return 0x7100u + g_next_id++ % 0xF00u; }

// ---- Shared with the drawing and network threads -----------------------------------

struct Item {
  Fx kind = Fx::kCast;
  Suit suit = kFlame;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int dir = 1;
  bool other = false;
  float age = 0;
  Clock::time_point at = Clock::now();
};
struct Remote {
  uint32_t seq = 0;
  Suit suit = kFlame, mode = kNoSuit, rush = kNoSuit;
  Clock::time_point at{}, rush_at{}, cast_at{};
  Suit cast = kNoSuit;
};
struct Shared {
  std::mutex mutex;
  std::vector<Item> fx, sounds;
  std::array<Remote, kPlayerSlots> remotes;
  struct {
    bool on = false;
    float x = 0, feet = 0, mode = 0;  // mode: share of the changed whip's time that is left
    Suit suit = kFlame, whip = kNoSuit;
    uint32_t owned = 0;  // bit per Suit
    Clock::time_point at{};
  } own;
  int n_thrown = 0, n_turns = 0, n_cast = 0, n_refused = 0, n_blast = 0, n_slam = 0, n_rush = 0, n_flames = 0, n_boxes = 0, n_hits = 0;
  int n_hits_of[kArcanas][kSuits] = {};
  float rush_way = 0, hp_taken = 0;
};
Shared& S() {
  static Shared s;
  return s;
}
std::atomic<uint32_t> g_seq{0};

float Age(Clock::time_point at) { return std::chrono::duration<float>(Clock::now() - at).count(); }

bool IsRafe(uint32_t player) { return U32(player + kId) == kCharId; }
bool IsLocal(uint32_t player) { return U32(player + kLocal) == 1u && *At(player + kActive) != 0u; }
int SlotOf(uint32_t player) {
  for (uint32_t i = 0; i < kPlayerSlots; ++i) {
    if (PlayerInSlot(i) == player) return static_cast<int>(i);
  }
  return -1;
}

void Send(Fx kind, Suit suit, float x0, float y0, float x1, float y1, int dir, Suit mode = kNoSuit, Suit rush = kNoSuit) {
  if (!netplay::online::Connected()) return;
  const uint64_t session = netplay::sessions::CurrentSessionId();
  const int slot = SlotOf(L.player);
  if (session == 0u || slot < 0) return;
  Packet p{};
  extras_packet::Stamp(p, extras_packet::kPktRafe);
  p.chapter = static_cast<uint8_t>(std::clamp(stage_flow::CurrentStageChapter(), 0, 255));
  p.kind = static_cast<uint8_t>(kind);
  p.session_id = session;
  p.seq = ++g_seq;
  p.slot = static_cast<uint8_t>(slot);
  p.dir = static_cast<int8_t>(dir);
  p.suit = static_cast<uint8_t>(suit);
  p.mode = static_cast<uint8_t>(mode + 1);
  p.rush = static_cast<uint8_t>(rush + 1);
  p.x0 = x0, p.y0 = y0, p.x1 = x1, p.y1 = y1;
  extras::BroadcastExtrasPacket(&p, sizeof(p));
}

uint32_t SoundOf(Fx kind) {
  switch (kind) {
    case Fx::kCast: return kSeCast;
    case Fx::kBlast: return kSeBlast;
    case Fx::kSlam: return kSeSlam;
    case Fx::kRush: return kSeRush;
    default: return 0u;
  }
}

// An effect of this PC's player: drawn and heard here, and on his friends' PCs.
void Show(PPCContext& ctx, uint8_t* base, Fx kind, Suit suit, float x0, float y0, float x1, float y1, int dir) {
  if (const uint32_t se = SoundOf(kind)) player_moves::PlaySound(ctx, base, se, x0, y0);
  Send(kind, suit, x0, y0, x1, y1, dir);
  std::lock_guard lock(S().mutex);
  if (S().fx.size() < 96) S().fx.push_back({kind, suit, x0, y0, x1, y1, dir});
}

void ResetLocal(uint32_t player) {
  L = Local{};
  L.player = player;
}

// Every step of this PC's player, whoever he plays: effects age with the game's time, and friends' ones are heard.
void AgeAndHear(PPCContext& ctx, uint8_t* base, float dt) {
  std::vector<Item> sounds;
  {
    std::lock_guard lock(S().mutex);
    if (std::isfinite(dt) && dt > 0.0f && dt < 0.25f) {
      for (Item& f : S().fx) f.age += dt;
    }
    sounds.swap(S().sounds);
  }
  for (const Item& f : sounds) {
    if (const uint32_t se = SoundOf(f.kind)) player_moves::PlaySound(ctx, base, se, f.x0, f.y0);
  }
}

const char* NameOf(Arcana a) { return Is(a) ? kInfo[CardOf(a)].key : "none"; }
const char* NameOf(Suit s) { return Is(s) ? kInfo[CardOf(s)].key : "none"; }

void PlayPair(PPCContext& ctx, uint8_t* base, Arcana a, Suit s, uint32_t dll, int dir, bool grounded) {
  L.waits.left[static_cast<size_t>(a)] = kPairs[a][s].wait;
  if (a == kMagician) {
    L.mode.Start(s);
    L.cast = kCastTime;
    L.cast_suit = s;
    Show(ctx, base, Fx::kCast, s, L.x, L.y, L.x, L.y, dir);
  } else if (a == kChariot) {
    PutU32(dll + kFacingLeft, dir < 0 ? 1u : 0u);
    L.rush.Start(s, dir, grounded);
    L.rushed = !grounded;
    L.trail = {};
    L.rush_id = NewAttackId();
    L.trail_id = NewAttackId();
    L.waits.left[static_cast<size_t>(a)] += L.rush.Length();
    Show(ctx, base, Fx::kRush, s, L.x, L.feet, L.x + static_cast<float>(dir) * L.rush.Speed() * L.rush.Length(), L.feet, dir);
  }
  {
    std::lock_guard lock(S().mutex);
    if (a == kMagician) ++S().n_cast;
    if (a == kChariot) ++S().n_rush, S().rush_way = 0;
  }
  if (testbot::Active()) REXLOG_INFO("[test] rafe plays {} with {} {}", NameOf(a), NameOf(s), grounded ? "on the ground" : "in the air");
  if (g_on_pair) g_on_pair(a, s);
}

// B: the pair of its direction and the Suit in hand.
void StepSkill(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, const Found& found, int facing, bool grounded, bool can_play) {
  if (std::exchange(L.skill_pressed, false)) L.skill.Press(L.up, L.side, L.down, !grounded);
  L.skill.See(L.up, L.side, L.down);
  if (L.skill.Waits() && can_play) {
    if (const Arcana a = ArcanaOf(L.skill.Which()); a != kNoArcana) {
      const float mp = player_moves::Mp(ctx, base, dll);
      const Play may = a == kChariot && L.rushed && !grounded ? Play::kWaits : MayPlay(a, found.hand, found.copies, L.waits, mp);
      if (may == Play::kYes) {
        L.skill.Use();
        player_moves::AddMp(ctx, base, player, -MpOf(a, found.hand));
        if (testbot::Active()) REXLOG_INFO("[test] rafe pays {:.1f} MP", mp - player_moves::Mp(ctx, base, dll));
        PlayPair(ctx, base, a, found.hand, dll, a == kChariot && L.skill.side ? L.skill.side : facing, grounded);
      } else if (may != Play::kWaits || L.skill.left <= L.dt) {  // pressed a little early it still counts
        L.skill.Use();
        player_moves::PlaySound(ctx, base, kSeNo, L.x, L.y);
        if (testbot::Active()) REXLOG_INFO("[test] rafe can't play {} with {}: {}", NameOf(a), NameOf(found.hand), static_cast<int>(may));
        std::lock_guard lock(S().mutex);
        ++S().n_refused;
      }
    }
  }
  L.skill.Step(L.dt);
}

void StepRush(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool grounded, bool still, bool broken) {
  const uint32_t physics = U32(dll + kPhysics);
  if (!IsGuestPtr(physics)) return;
  const bool was = L.rush.on, carried = L.rush.carries;
  const float want = L.rush.Step(L.dt, L.side, grounded, still, broken);
  if (want > 0.0f) {
    if (was && L.rush.from_air) PutF32(physics + kVy, 0.0f);  // he hangs until it is over
    const float own = std::max(0.0f, F32(physics + kVx) * static_cast<float>(L.rush.dir));
    if (const float more = (want - own) * L.dt; more > 0.0f) {
      const float moved = player_moves::Shove(ctx, base, player, more * static_cast<float>(L.rush.dir));
      if (more > 0.5f && moved < 0.05f) L.rush.Stop();  // a wall
      std::lock_guard lock(S().mutex);
      S().rush_way += moved + own * L.dt;
    }
  }
  L.trail.Step(L.x, was && L.rush.suit == kFlame && grounded, [&](float x) {
    if (L.flames.size() >= 32) return;
    L.flames.push_back({x, L.feet, 0, L.trail_id});
    Show(ctx, base, Fx::kFlame, kFlame, x, L.feet, x, L.feet, L.rush.dir);
    std::lock_guard lock(S().mutex);
    ++S().n_flames;
  });
  if (testbot::Active() && (was != L.rush.on || carried != L.rush.carries)) {
    REXLOG_INFO("[test] rafe rush {} t {:.2f} carries {} held {} ground {} broken {}", L.rush.on ? "on" : "over", L.rush.t, L.rush.carries, L.side, grounded, broken);
  }
}

void SendState(const Found& found, int dir) {
  const Suit rush = L.rush.on ? L.rush.suit : kNoSuit;
  const uint32_t now = 1u | static_cast<uint32_t>(found.hand) << 4 | static_cast<uint32_t>(L.mode.suit + 1) << 8 | static_cast<uint32_t>(rush + 1) << 12;
  L.state_send -= L.dt;
  if (L.state_send > 0.0f && now == L.told) return;
  L.state_send = kStateEvery;
  L.told = now;
  Send(Fx::kState, found.hand, L.mode.left, 0, 0, 0, dir, L.mode.suit, rush);
}

const Remote* FreshLocked(int slot) {
  if (slot < 0) return nullptr;
  const Remote& r = S().remotes[static_cast<size_t>(slot)];
  return Age(r.at) < kStateCounts ? &r : nullptr;
}

}  // namespace

// ---- Files and menus ---------------------------------------------------------------

void Init(const std::filesystem::path& user_data_root) {
  std::lock_guard lock(g_mutex);
  g_path = user_data_root / "mod_rafe.toml";
  const Loaded loaded = Load(g_path);
  g_found = loaded.found;
  if (loaded.bad) {
    safe_file::KeepUnreadable(g_path);
    REXLOG_WARN("[rafe] mod_rafe.toml can't be read: kept as mod_rafe.toml.bad, he starts with his first cards");
  }
}

void OnPrestige() {
  std::lock_guard lock(g_mutex);
  const Found after = AfterPrestige(g_found);
  if (after == g_found) return;
  g_found = after;
  SaveLocked();
}

void OnStageChange() {
  std::lock_guard lock(g_mutex);
  if (g_unsaved) SaveLocked();
}

bool Owned(int card) { return Level(card) > 0; }
int Level(int card) { return card >= 0 && card < kCards ? FoundNow().copies[static_cast<size_t>(card)] : 0; }
Suit SuitInHand() { return FoundNow().hand; }
bool SetSuit(Suit suit) {
  std::lock_guard lock(g_mutex);
  if (!Is(suit) || !Has(g_found.copies, CardOf(suit))) return false;
  if (g_found.hand != suit) {
    g_found.hand = suit;
    g_unsaved = true;
  }
  return true;
}

void OnKill(uint32_t enemy_id) {
  if (practice::Active()) return;
  bool his = false;
  for (uint32_t i = 0; i < kPlayerSlots && !his; ++i) {
    const uint32_t p = PlayerInSlot(i);
    his = IsGuestPtr(p) && U32(p + kLocal) == 1u && IsRafe(p);
  }
  if (!his) return;
  int card = -1, copies = 0;
  {
    std::lock_guard lock(g_mutex);
    std::uniform_real_distribution<double> roll(0.0, 1.0);
    const double luck = roll(g_rng), pick = roll(g_rng);
    card = OnBeaten(g_found, enemy_id, luck, pick);
    if (card < 0) return;
    copies = g_found.copies[static_cast<size_t>(card)];
    SaveLocked();
  }
  REXLOG_INFO("[rafe] enemy {} gave {}: {} now", enemy_id, kInfo[card].key, copies);
  std::string text = std::string(SuitOfCard(card) != kNoSuit ? "Suit found: " : "Arcana found: ") + kInfo[card].name;
  if (copies > 1) text += " (" + std::to_string(copies) + " copies, his pairs with it hit harder)";
  notice::Post(text, 6.0);
}

// ---- Input ---------------------------------------------------------------------------

int Answer(uint32_t button, bool press) {
  if (button == 0u || (button != t_hidden.sub && button != t_hidden.rb && button != t_hidden.skill && button != t_hidden.attack)) return -1;
  if (button != t_hidden.skill) return 0;
  if (!press) return L.sub.Holds() ? 1 : 0;
  if (!L.sub.Take()) return 0;
  if (testbot::Active()) REXLOG_INFO("[test] rafe throws his subweapon");
  std::lock_guard lock(S().mutex);
  ++S().n_thrown;
  return 1;
}

bool ReadInput(PPCContext& ctx, uint8_t* base, uint32_t player) {
  if (!player || !REX_KERNEL_MEMORY() || !IsRafe(player) || !IsLocal(player) || !stage_flow::IsInStage()) return false;
  if (player_moves::BookOpen()) {  // the buttons are the book's
    __imp__sub_824495E8(ctx, base);
    L.skill_pressed = L.up = L.down = false;
    L.side = L.turn = 0;
    L.sub = {};
    return true;
  }
  uint32_t attack = kDefaultAttack, sub = kDefaultSub, rb = kDefaultRb, skill = kDefaultSkill;
  const uint32_t pad = U32(player + kPad);
  const PPCContext saved = ctx;
  sub_82223348(ctx, base);
  if (const uint32_t save = ctx.r3.u32; IsGuestPtr(save)) {
    const auto physical = [&](uint32_t action, uint32_t fallback) {
      const uint8_t i = *At(save + kRemap + action);
      return i < 9u ? kPhysical[i] : fallback;
    };
    attack = physical(kActAttack, kDefaultAttack);
    sub = physical(kActSub, kDefaultSub);
    rb = physical(kActRb, kDefaultRb);
    skill = physical(kActSkill, kDefaultSkill);
  }
  // Read here and not on the way through the game's own reading: that leaves the pad alone in the pause of a hit.
  if (L.player == player && *At(player + kScripted) == 0u && static_cast<int32_t>(U32(player + kReadsPad)) < 1) {
    const auto pressed = [&](uint32_t button) {
      ctx.r3.u64 = button;
      ctx.r4.u64 = pad;
      __imp__sub_82445228(ctx, base);
      return (ctx.r3.u32 & 0xFFu) != 0u;
    };
    L.skill_pressed |= pressed(skill);
    L.turn += (pressed(rb) ? 1 : 0) - (pressed(sub) ? 1 : 0);
    const uint32_t dirs = player_moves::Directions(ctx, base, pad);
    L.up = (dirs & player_moves::kInUp) != 0u;
    L.down = (dirs & player_moves::kInDown) != 0u;
    L.side = (dirs & player_moves::kInLeft) ? -1 : (dirs & player_moves::kInRight) ? 1 : 0;
    const bool now = pressed(attack);
    ctx.r3.u64 = attack;
    ctx.r4.u64 = pad;
    __imp__sub_824451B0(ctx, base);
    const uint32_t worn = U32(player + kLoadout);
    L.sub.See(now, (ctx.r3.u32 & 0xFFu) != 0u, L.up, L.side, L.down,
              IsGuestPtr(worn) && IsSubweapon(U32(worn + kSubweaponSlot * 4u)) && !L.rush.on);
  } else {
    L.sub = {};
  }
  ctx = saved;
  t_hidden = {sub, rb, skill, L.sub.Holds() ? attack : 0u};
  __imp__sub_824495E8(ctx, base);
  t_hidden = {};
  return true;
}

// ---- The player's step -----------------------------------------------------------------

void AfterPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool is_local, float dt) {
  if (!is_local || !player || !dll || !REX_KERNEL_MEMORY()) return;
  AgeAndHear(ctx, base, dt);
  const bool his = IsRafe(player), in_stage = stage_flow::IsInStage();
  if (!his || !in_stage || guest::LooksLikeSkeleton(player)) {
    if (L.player) ResetLocal(0);
    g_plays.store(false, std::memory_order_relaxed);
    std::lock_guard lock(S().mutex);
    S().own.on = false;
    return;
  }
  if (L.player != player) ResetLocal(player);
  g_plays.store(true, std::memory_order_relaxed);
  if (!std::isfinite(dt) || dt <= 0.0f || dt > 0.25f) return;
  L.dt = dt;
  L.x = F32(player + kCentre);
  L.y = F32(player + kCentre + 4u);
  L.feet = F32(player + kFeet + 4u);
  L.power = player_moves::ReadAttack(ctx, base, player).power;

  const uint32_t state = U32(dll + kState);
  const int facing = U32(dll + kFacingLeft) == 1u ? -1 : 1;
  const bool grounded = U32(dll + kGround) == 1u;
  const bool hurt = state >= kHurtFirst && state <= kHurtLast, scripted = *At(player + kScripted) != 0u;
  const bool dives = state == kStateDive || U32(dll + kNextState) == kStateDive;  // the game allows no attack in it
  const bool still = U32(player + kFrozen) != 0u;                                 // the pause of a hit
  if (grounded) L.rushed = false;

  Found found = FoundNow();
  if (const int turn = std::exchange(L.turn, 0)) {
    const Suit next = Turn(found.hand, turn > 0 ? 1 : -1, found.copies);
    if (next != found.hand && SetSuit(next)) {
      found.hand = next;
      player_moves::PlaySound(ctx, base, kSeTurn, L.x, L.y);
      if (testbot::Active()) REXLOG_INFO("[test] rafe takes {} in hand", NameOf(next));
      std::lock_guard lock(S().mutex);
      ++S().n_turns;
    }
  }
  L.waits.Step(dt);
  L.sub.Step(dt);
  L.mode.Step(dt);
  L.cast = std::max(0.0f, L.cast - dt);
  StepSkill(ctx, base, player, dll, found, facing, grounded, !hurt && !scripted && !dives && !still && !L.rush.on);
  StepRush(ctx, base, player, dll, grounded, still, hurt || scripted || dives);
  for (Flame& f : L.flames) f.age += dt;
  std::erase_if(L.flames, [](const Flame& f) { return f.age >= kTune.trail_time; });
  SendState(found, facing);

  std::lock_guard lock(S().mutex);
  auto& own = S().own;
  own = {true, L.x, L.feet, L.mode.left / kTune.mode_time, found.hand, L.mode.suit, 0u, Clock::now()};
  for (int s = 0; s < kSuits; ++s) own.owned |= Has(found.copies, CardOf(static_cast<Suit>(s))) ? 1u << s : 0u;
}

void OnWhip(const WhipStep& whip) {
  if (!L.player) return;
  if (!L.lash.Step(whip.live, whip.tip_x, whip.tip_y, std::hypot(whip.tip_x - L.x, whip.tip_y - L.y), L.dt) || !L.mode.On()) return;
  const Suit s = L.mode.suit;
  const float x = L.lash.x, y = L.lash.y;
  const int dir = x < L.x ? -1 : 1;
  Hit h;
  h.damage = Damage(L.power, kPairs[kMagician][s].power, kMagician, s, FoundNow().copies);
  h.attack_id = NewAttackId();
  h.suit = s;
  Fx kind = Fx::kBlast;
  if (s == kFlame) {
    h.left = kTune.blast_time;
    h.box = BlastRect(x, y);
    L.hits.push_back(h);
  } else if (s == kFrost) {
    kind = Fx::kSlam;
    h.left = kTune.slam_time;
    for (const Rect& r : SlamRects(L.x, L.y, x, y)) {
      h.box = r;
      L.hits.push_back(h);
    }
  } else {
    return;
  }
  Send(kind, s, x, y, L.x, L.y, dir);
  if (testbot::Active()) REXLOG_INFO("[test] rafe {} at ({:.0f}, {:.0f}), {:.0f} from him, asks {}", kind == Fx::kBlast ? "blast" : "slam", x, y, std::fabs(x - L.x), h.damage);
  std::lock_guard lock(S().mutex);
  ++(kind == Fx::kBlast ? S().n_blast : S().n_slam);
  if (S().fx.size() < 96) S().fx.push_back({kind, s, x, y, L.x, L.y, dir});
  if (S().sounds.size() < 64) S().sounds.push_back(S().fx.back());  // heard at his next step
}

void AfterHitboxes(PPCContext& ctx, uint8_t* base, uint32_t player) {
  if (!player || player != L.player) return;
  L.live.clear();
  const auto add = [&](const Rect& box, int damage, float rehit, uint32_t id, Arcana a, Suit s) {
    player_moves::AddBox(ctx, base, player, box, player_moves::kPlayerAttack | player_moves::ElementFlags(1u << ElementBit(s)), damage, rehit, id);
    L.live.push_back({box, a, s});
  };
  if (L.hits.empty() && L.flames.empty() && !L.rush.on) return;
  for (Hit& h : L.hits) {
    add(h.box, h.damage, 2.0f, h.attack_id, h.arcana, h.suit);
    h.left -= L.dt;
  }
  std::erase_if(L.hits, [](const Hit& h) { return h.left <= 0.0f; });
  const Copies copies = FoundNow().copies;
  if (L.rush.on) {
    const Suit s = L.rush.suit;
    add(RushRect(L.x, L.feet, L.rush), Damage(L.power, kPairs[kChariot][s].power, kChariot, s, copies), 2.0f, L.rush_id, kChariot, s);
  }
  // One attack for the whole trail, so an enemy across two flames isn't hit twice as often.
  for (const Flame& f : L.flames) add(TrailRect(f.x, f.feet), Damage(L.power, kTune.trail_power, kChariot, kFlame, copies), kTune.trail_again, f.attack_id, kChariot, kFlame);
  std::lock_guard lock(S().mutex);
  S().n_boxes += static_cast<int>(L.live.size());
}

int BodyHeight(uint32_t player) {
  if (!player || player != L.player || !L.rush.on) return 0;
  const uint32_t dll = U32(player + kDll);
  return IsGuestPtr(dll) && L.rush.Low(U32(dll + kGround) == 1u) ? kTune.slide_body : 0;
}

bool Plays() { return g_plays.load(std::memory_order_relaxed); }

// Whose hit was it? His cards' boxes are his own object's; the box nearest to the enemy's middle is the one.
void OnLocalHit(uint32_t enemy, float damage, bool by_player) {
  if (!Plays() || !by_player || !IsGuestPtr(enemy) || L.live.empty() || !(damage > 0.0f)) return;
  const float ex = F32(enemy + kEnemyX), ey = F32(enemy + kEnemyY);
  const Local::Live* best = nullptr;
  float nearest = 150.0f;
  for (const auto& b : L.live) {
    const float d = std::hypot(ex - std::clamp(ex, b.box.x0, b.box.x1), ey - std::clamp(ey, b.box.y0, b.box.y1));
    if (d < nearest) nearest = d, best = &b;
  }
  if (!best) return;
  if (testbot::Active()) REXLOG_INFO("[test] rafe landed {:.0f} with {} {} on {:#x}", damage, NameOf(best->arcana), NameOf(best->suit), enemy);
  if (g_on_pair_hit) g_on_pair_hit(best->arcana, best->suit, enemy);
  std::lock_guard lock(S().mutex);
  ++S().n_hits;
  ++S().n_hits_of[best->arcana][best->suit];
  S().hp_taken += damage;
}

// ---- What others ask about him ----------------------------------------------------------

Whip WhipOf(uint32_t player) {
  Whip w;
  if (!player || !IsRafe(player)) return w;
  if (player == L.player) {
    w.suit = SuitInHand();
    w.mode = L.mode.suit;
  } else {
    const int slot = SlotOf(player);
    std::lock_guard lock(S().mutex);
    if (const Remote* r = FreshLocked(slot)) {
      w.suit = r->suit;
      w.mode = r->mode;
    }
  }
  w.speed = LashSpeed(w.mode);
  return w;
}

Move MoveOf(uint32_t player) {
  if (!player || !IsRafe(player)) return {};
  const auto rush = [](Suit s, float t) {
    Rush r;
    r.suit = s;
    return Move{s == kFrost ? Pose::kSlide : Pose::kRush, s, t, r.Length()};
  };
  if (player == L.player) {
    if (L.rush.on) return rush(L.rush.suit, L.rush.t);
    return L.cast > 0.0f ? Move{Pose::kCast, L.cast_suit, kCastTime - L.cast, kCastTime} : Move{};
  }
  const int slot = SlotOf(player);
  std::lock_guard lock(S().mutex);
  const Remote* r = FreshLocked(slot);
  if (!r) return {};
  if (r->rush != kNoSuit) return rush(r->rush, Age(r->rush_at));
  const float t = Age(r->cast_at);
  return r->cast != kNoSuit && t < kCastTime ? Move{Pose::kCast, r->cast, t, kCastTime} : Move{};
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  Packet p{};
  if (!data || len < sizeof(p)) return;
  std::memcpy(&p, data, sizeof(p));
  const uint64_t session = netplay::sessions::CurrentSessionId();
  if (session == 0u || p.session_id != session || !Sane(p) || !stage_flow::IsInStage() ||
      p.chapter != std::clamp(stage_flow::CurrentStageChapter(), 0, 255)) {
    return;
  }
  const Fx kind = static_cast<Fx>(p.kind);
  const Suit suit = static_cast<Suit>(p.suit);
  auto& s = S();
  std::lock_guard lock(s.mutex);
  Remote& r = s.remotes[p.slot];
  if (kind == Fx::kState) {
    if (!Newer(p.seq, r.seq, Age(r.at))) return;
    const Suit mode = static_cast<Suit>(static_cast<int>(p.mode) - 1), rush = static_cast<Suit>(static_cast<int>(p.rush) - 1);
    if (testbot::Active() && (mode != r.mode || rush != r.rush || suit != r.suit)) {
      REXLOG_INFO("[test] rafe of a friend ({:08X}): hand {} whip {} rush {}", from_vip, NameOf(suit), NameOf(mode), NameOf(rush));
    }
    if (rush != kNoSuit && rush != r.rush) r.rush_at = Clock::now();
    r.seq = p.seq, r.suit = suit, r.mode = mode, r.rush = rush, r.at = Clock::now();
    return;
  }
  if (kind == Fx::kCast) r.cast = suit, r.cast_at = Clock::now();
  if (testbot::Active()) REXLOG_INFO("[test] rafe effect {} {} received", p.kind, NameOf(suit));
  if (s.fx.size() >= 96) return;
  s.fx.push_back({kind, suit, p.x0, p.y0, p.x1, p.y1, p.dir < 0 ? -1 : 1, true});
  if (s.sounds.size() < 64) s.sounds.push_back(s.fx.back());
}

// ---- Drawing (overlay thread): plain shapes until his effects have pictures --------------------
namespace {

struct Rgb {
  float r, g, b;
};
struct Look {
  Rgb core, body, edge;
};
constexpr Look kLooks[kSuits] = {
    {{1.00f, 0.96f, 0.70f}, {1.00f, 0.60f, 0.16f}, {0.78f, 0.16f, 0.06f}},
    {{0.96f, 1.00f, 1.00f}, {0.56f, 0.86f, 1.00f}, {0.16f, 0.42f, 0.80f}},
    {{1.00f, 1.00f, 0.86f}, {0.86f, 0.72f, 1.00f}, {0.46f, 0.26f, 0.86f}},
};
ImU32 Colour(const Rgb& c, float a) { return ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, std::clamp(a, 0.0f, 1.0f))); }

float LifeOf(Fx kind) {
  switch (kind) {
    case Fx::kCast: return 0.55f;
    case Fx::kBlast: return 0.30f;
    case Fx::kSlam: return 0.32f;
    case Fx::kRush: return 0.50f;
    case Fx::kFlame: return kTune.trail_time;
    default: return 0.0f;
  }
}

void DrawCard(ImDrawList* dl, ImVec2 c, float w, float h, const Look& k, float a) {
  if (w < 1.0f) w = 1.0f;
  const ImVec2 p0(c.x - w * 0.5f, c.y - h * 0.5f), p1(c.x + w * 0.5f, c.y + h * 0.5f);
  dl->AddRectFilled(p0, p1, IM_COL32(18, 20, 34, static_cast<int>(235 * a)));
  dl->AddRect(p0, p1, Colour(k.body, a), 0.0f, 0, std::max(1.0f, h * 0.08f));
  dl->AddQuadFilled(ImVec2(c.x, c.y - h * 0.26f), ImVec2(c.x + w * 0.26f, c.y), ImVec2(c.x, c.y + h * 0.26f), ImVec2(c.x - w * 0.26f, c.y), Colour(k.core, a));
}

void DrawItem(ImDrawList* dl, const sorin::View& v, const Item& f) {
  const Look& k = kLooks[f.suit];
  const float t = std::clamp(f.age / LifeOf(f.kind), 0.0f, 1.0f), px = v.Scale();
  const float a = (1.0f - t) * (f.other ? 0.65f : 1.0f);
  const ImVec2 c(v.X(f.x0), v.Y(f.y0));
  switch (f.kind) {
    case Fx::kCast: {  // the two cards turn once above him and come together
      const float apart = 13.0f * (1.0f - t) * px, turn = std::fabs(std::cos(t * 9.4f));
      const float y = c.y - (44.0f + 6.0f * t) * px;
      DrawCard(dl, ImVec2(c.x - apart, y), 11.0f * turn * px, 16.0f * px, k, a);
      DrawCard(dl, ImVec2(c.x + apart, y), 11.0f * turn * px, 16.0f * px, k, a);
      break;
    }
    case Fx::kBlast: {
      const float r = kTune.blast_size * 0.5f * (0.45f + 0.55f * std::sqrt(t)) * px;
      dl->AddCircleFilled(c, r, Colour(k.edge, a * 0.55f), 24);
      dl->AddCircleFilled(c, r * 0.72f, Colour(k.body, a * 0.8f), 24);
      dl->AddCircleFilled(c, r * 0.40f * (1.0f - t * 0.5f), Colour(k.core, a), 24);
      for (int i = 0; i < 8; ++i) {
        const float w = 0.785f * static_cast<float>(i) + 0.3f, x = std::cos(w), y = std::sin(w);
        dl->AddLine(ImVec2(c.x + x * r * 0.7f, c.y + y * r * 0.7f), ImVec2(c.x + x * r * 1.25f, c.y + y * r * 1.25f), Colour(k.core, a), 1.5f * px);
      }
      break;
    }
    case Fx::kSlam: {  // (x1, y1) = his middle: a swing over his head that ends where the whip is
      const ImVec2 him(v.X(f.x1), v.Y(f.y1));
      const float side = static_cast<float>(f.dir), r = (kTune.slam_up - 8.0f) * px, on = std::min(1.0f, t * 3.0f);
      ImVec2 last{};
      constexpr int kParts = 14;
      for (int i = 0; i <= static_cast<int>(on * kParts); ++i) {
        const float w = -2.35f + 2.35f * static_cast<float>(i) / kParts;  // from behind his head to in front
        const ImVec2 p(him.x + side * std::cos(w) * r * 0.8f, him.y + std::sin(w) * r);
        if (i > 0) {
          dl->AddLine(last, p, Colour(k.edge, a * 0.6f), (2.0f + 9.0f * static_cast<float>(i) / kParts) * px);
          dl->AddLine(last, p, Colour(k.core, a), (1.0f + 3.0f * static_cast<float>(i) / kParts) * px);
        }
        last = p;
      }
      dl->AddLine(ImVec2(him.x, c.y), c, Colour(k.body, a * 0.8f), 6.0f * px);
      dl->AddLine(ImVec2(him.x, c.y), c, Colour(k.core, a), 2.0f * px);
      for (int i = 1; i <= 4; ++i) {  // splinters along it
        const float x = him.x + (c.x - him.x) * static_cast<float>(i) / 4.0f, h = (9.0f + 5.0f * t) * px;
        dl->AddTriangleFilled(ImVec2(x - 3.0f * px, c.y), ImVec2(x + 3.0f * px, c.y), ImVec2(x + side * 3.0f * px, c.y - h), Colour(k.core, a));
      }
      break;
    }
    case Fx::kRush: {
      const float x1 = v.X(f.x0 + (f.x1 - f.x0) * std::min(1.0f, t * 1.4f));
      const bool ice = f.suit == kFrost;
      for (int i = 0; i < (ice ? 2 : 4); ++i) {
        const float y = v.Y(f.y0 - (ice ? 1.0f + 3.0f * static_cast<float>(i) : 8.0f + 10.0f * static_cast<float>(i)));
        dl->AddLine(ImVec2(c.x + (x1 - c.x) * t, y), ImVec2(x1, y), Colour(i % 2 ? k.core : k.body, a * 0.8f), (ice ? 3.0f : 1.5f) * px);
      }
      break;
    }
    case Fx::kFlame: {
      const float grow = std::min(1.0f, f.age * 8.0f) * std::min(1.0f, (kTune.trail_time - f.age) * 4.0f);
      for (int i = 0; i < 3; ++i) {
        const float x = c.x + (static_cast<float>(i) - 1.0f) * 8.0f * px;
        const float h = (13.0f + 7.0f * std::sin(f.age * 17.0f + f.x0 * 0.7f + 2.1f * static_cast<float>(i))) * grow * px, lean = std::sin(f.age * 11.0f + f.x0) * 3.0f * px;
        const float b = f.other ? 0.65f : 1.0f;
        dl->AddTriangleFilled(ImVec2(x - 6.0f * px, c.y), ImVec2(x + 6.0f * px, c.y), ImVec2(x + lean, c.y - h * 1.3f), Colour(k.edge, 0.7f * b));
        dl->AddTriangleFilled(ImVec2(x - 4.0f * px, c.y), ImVec2(x + 4.0f * px, c.y), ImVec2(x + lean * 0.8f, c.y - h), Colour(k.body, 0.9f * b));
        dl->AddTriangleFilled(ImVec2(x - 2.0f * px, c.y), ImVec2(x + 2.0f * px, c.y), ImVec2(x + lean * 0.5f, c.y - h * 0.55f), Colour(k.core, b));
      }
      break;
    }
    default: break;
  }
}

}  // namespace

void Draw(ImGuiIO& io) {
  if (!stage_flow::IsInStage()) return;
  const card_aura::Shown pic = card_aura::OnScreen();  // camera and places of the picture that is on the screen
  auto& s = S();
  std::lock_guard lock(s.mutex);
  std::erase_if(s.fx, [](const Item& f) { return f.age >= LifeOf(f.kind) || Age(f.at) > 8.0f; });
  if (pic.swap == 0u || (s.fx.empty() && !s.own.on)) return;
  const auto frame = widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y).picture;
  const sorin::View v{pic.cam_x, pic.cam_y, pic.zoom, pic.view_w, pic.view_h, frame.x, frame.y, frame.w, frame.h};
  if (!v.Valid()) return;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  for (const Item& f : s.fx) DrawItem(dl, v, f);
  if (!s.own.on || Age(s.own.at) > 0.25f) return;
  float x = s.own.x, feet = s.own.feet;
  if (pic.own >= 0 && pic.own < static_cast<int>(std::size(pic.at)) && pic.at[pic.own].ok) x = pic.at[pic.own].x, feet = pic.at[pic.own].feet;
  // Under his feet: his Suits, the one in hand big, and how long the whip stays changed.
  const float px = v.Scale(), y = v.Y(feet) + 15.0f * px;
  int n = 0, at = 0;
  for (int i = 0; i < kSuits; ++i) n += (s.own.owned >> i) & 1u;
  for (int i = 0; i < kSuits; ++i) {
    if (!((s.own.owned >> i) & 1u)) continue;
    const bool hand = i == s.own.suit;
    const float cx = v.X(x) + (static_cast<float>(at++) - static_cast<float>(n - 1) * 0.5f) * 13.0f * px;
    DrawCard(dl, ImVec2(cx, y), (hand ? 9.0f : 6.0f) * px, (hand ? 13.0f : 9.0f) * px, kLooks[i], hand ? 1.0f : 0.45f);
  }
  if (s.own.whip != kNoSuit && s.own.mode > 0.0f) {
    const float w = 18.0f * px, ly = y + 10.0f * px;
    dl->AddLine(ImVec2(v.X(x) - w, ly), ImVec2(v.X(x) + w, ly), IM_COL32(0, 0, 0, 130), 3.0f * px);
    dl->AddLine(ImVec2(v.X(x) - w, ly), ImVec2(v.X(x) - w + 2.0f * w * std::min(1.0f, s.own.mode), ly), Colour(kLooks[s.own.whip].body, 0.95f), 2.0f * px);
  }
}

// ---- Test driver ------------------------------------------------------------------------

void TestSetCopies(int card, int copies) {
  if (!testbot::Active() || card < 0 || card >= kCards) return;
  std::lock_guard lock(g_mutex);
  g_test_cards = true;
  g_found.copies[static_cast<size_t>(card)] = copies;
  g_found = Mended(g_found);
}

std::string DescribeForTest() {
  const Found found = FoundNow();
  std::string cards;
  for (int i = 0; i < kCards; ++i) cards += std::to_string(found.copies[static_cast<size_t>(i)]);
  auto& s = S();
  std::lock_guard lock(s.mutex);
  char b[400];
  std::snprintf(b, sizeof(b),
                "cards %s hand %s whip %s thrown %d turns %d cast %d refused %d blast %d slam %d rush %d way %.0f flames %d boxes %d hits %d damage %.0f "
                "of magician_flame %d magician_frost %d chariot_flame %d chariot_frost %d",
                cards.c_str(), NameOf(found.hand), NameOf(s.own.whip), s.n_thrown, s.n_turns, s.n_cast, s.n_refused, s.n_blast, s.n_slam, s.n_rush, s.rush_way, s.n_flames,
                s.n_boxes, s.n_hits, s.hp_taken, s.n_hits_of[kMagician][kFlame], s.n_hits_of[kMagician][kFrost], s.n_hits_of[kChariot][kFlame],
                s.n_hits_of[kChariot][kFrost]);
  s.n_thrown = s.n_turns = s.n_cast = s.n_refused = s.n_blast = s.n_slam = s.n_rush = s.n_flames = s.n_boxes = s.n_hits = 0;
  s.rush_way = s.hp_taken = 0;
  for (auto& row : s.n_hits_of) std::fill(std::begin(row), std::end(row), 0);
  return b;
}

}  // namespace harmony::rafe_cards
