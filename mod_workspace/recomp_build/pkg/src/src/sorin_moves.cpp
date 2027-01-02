// Sorin Valcrest's skills: see sorin_moves.h.

#include "generated/default/harmonyrecomp_init.h"

#include "sorin_moves.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <toml++/toml.hpp>

#include "achievements.h"
#include "balance_probe.h"
#include "card_aura.h"
#include "mod_extras.h"
#include "netplay/online.h"
#include "netplay/sessions.h"
#include "party_scale.h"
#include "rafe_cards.h"
#include "rival.h"
#if __has_include("sorin_gear_core.h")
#include "sorin_gear_core.h"
#define SORIN_HAS_GEAR 1
#endif
#include "sorin_counter.h"
#include "sorin_level9_core.h"
#include "sorin_moves_core.h"
#include "sorin_moves_fx.h"
#include "sorin_skills.h"
#include "sorin_rise_fx.h"
#include "sorin_lift.h"
#include "sorin_lift_core.h"
#include "sorin_ultimate_fx.h"
#include "stage_flow.h"
#include "testbot.h"
#include "sorin_sound.h"
#include "weapon_sound.h"
#include "widescreen.h"

extern "C" REX_FUNC(__imp__sub_82449C30);  // UpdateSprite(player)
extern "C" REX_FUNC(__imp__sub_824495E8);  // ReadPlayerInput(player, dt)
extern "C" REX_FUNC(__imp__sub_824451B0);  // ButtonHeld(button, pad)
extern "C" REX_FUNC(__imp__sub_82445228);  // ButtonPressed(button, pad)

namespace harmony::sorin_moves {
namespace {

using namespace harmony::sorin;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kSorinId = 12u;
// Nothing hurts him from the catch to the end of his answer, and a little longer.
static_assert(counter::kTune.after >= static_cast<float>(FindAnim(kCounterCut)->ticks) / 60.0f + 0.1f);

// Player object
constexpr uint32_t kHandleOff = 4u, kOpdOff = 44u, kSkeletonOpdOff = 52u, kFeetOff = 2260u,
                   kCentreOff = 2284u, kActiveOff = 2321u, kIdOff = 2328u, kDllOff = 2340u,
                   kLocalOff = 2352u, kPadOff = 2356u, kScriptedOff = 2364u, kScriptedHeldOff = 2368u, kScriptedPressedOff = 2372u, kLoadoutOff = 2504u,
                   kFrozenOff = 2932u, kReadsPadOff = 2380u, kPosOff = 2260u, kShoveOff = 2520u,
                   kInputListOff = 2416u, kInputCountOff = 2420u,  // recent inputs (sub_82449A40)
                   kRowOff = 88u;
// Character object
constexpr uint32_t kPhysicsOff = 88u, kGroundOff = 556u, kStateOff = 572u, kNextStateOff = 580u, kNextPoseOff = 588u, kFacingLeftOff = 592u;
constexpr uint32_t kStateIdle = 1u, kStateSwing = 23u, kStateSlide = 10u, kStateJump = 11u, kStateDive = 22u;  // the last = dive kick
constexpr uint32_t kAnimOff = 56u, kAnimStartedOff = 113u;  // player: logical animation, 0 = restart it
constexpr uint32_t kLogicalCrouch = 21u;
// Sprite animation object (OPD): file data, ticks and seconds into the animation
constexpr uint32_t kOpdData = 12u, kOpdTicks = 20u, kOpdSeconds = 104u, kOpdDataCounts = 60u,
                   kOpdFrameCount = 56u, kOpdFrames = 68u, kOpdBoxes = 72u, kOpdAnims = 80u, kOpdSteps = 84u;
constexpr uint32_t kSwingFirst = 62u, kSwingLast = 64u;  // sprite animations of his normal swings
constexpr uint32_t kPhysX = 328u, kPhysVx = 336u, kPhysVy = 340u;
constexpr uint32_t kGetMpSlot = 664u, kFindMotionSlot = 1068u;
constexpr uint32_t kHurtFirst = 26u, kHurtLast = 31u;
// Enemy object
constexpr uint32_t kEnemyPosOff = 88u, kEnemyHpOff = 152u;

// Engine globals
constexpr uint32_t kObjectsPtr = 0x8291D9F0u, kObjectTable = 172u;  // handle -> object: 16 bytes each, by its low half
constexpr uint32_t kMapPtr = 0x8291D918u, kCameraPtr = 0x8291D9B8u;
constexpr uint32_t kViewHeight = 0x8291CFACu, kViewWidth = 0x8291CFB8u;
constexpr uint32_t kCamZoom = 664u, kCamX = 736u, kCamY = 740u;
constexpr uint32_t kRectVtable = 0x821E10C0u, kRectType = 1u;
constexpr uint32_t kElementFlags = 0x821CA1E4u;  // 12 hit-flag words, one per element bit
constexpr uint32_t kPlayerAttackFlags = 0x80000001u;

// The game's menu manager and its state: 3 no menu, 4 one opens (a grimoire), 5 it is open, 6 it closes. The book itself asks this
// byte whether it is still being read (sub_82399608).
constexpr uint32_t kMenuManagerPtr = 0x8291D954u, kMenuState = 916u, kMenuOpens = 4u, kMenuCloses = 6u;

// Buttons as the game numbers them, and where the save keeps the remapping (sub_824495E8)
constexpr uint32_t kRemapOff = 4120u;
constexpr uint32_t kPhysical[9] = {13, 14, 15, 16, 7, 8, 9, 10, 6};
constexpr uint32_t kActAttack = 0u, kActSub = 1u, kActRb = 2u, kActSkill = 3u;
constexpr uint32_t kDefaultAttack = 15u, kDefaultSub = 16u, kDefaultRb = 8u, kDefaultSkill = 14u;
constexpr uint32_t kDpadUp = 1u, kDpadDown = 2u, kDpadLeft = 3u, kDpadRight = 4u;
// Bits of the game's list of recent inputs
constexpr uint32_t kInLeft = 1u, kInRight = 2u, kInUp = 4u, kInDown = 8u, kInAttack = 0x20u;

// The game's own sound effects
enum Se : uint32_t {
  kSeDash = 3,
  kSeSwing = 29,
  kSeCut = 45,
  kSeHeavy = 172,
  kSeReady = 217,
  kSeNo = 220,
  kSeThrow = 374,
  kSeBlades = 376,
  kSeAwaken = 386,
};

// Damage that is live for a short time after a delay: a box in the room, the attack boxes of the
// sprite frame being shown, or the flying edge of a draw.
enum class HitShape : uint8_t { kBox, kSprite, kWave };
struct Hit {
  HitShape shape = HitShape::kBox;
  int anim = 0, tick = -1;                 // kSprite: animation, last tick already used
  int until = 10000;                       // kSprite: the tick at which this cut is over
  float x = 0, y = 0, reach = 0, age = 0;  // kWave
  int dir = 1;
  bool strong = false;
  Rect box;
  float delay = 0, left = 0, rehit = 2.0f;
  int damage = 1;
  uint32_t attack_id = 0;
  int cut = 0;           // 1..3: which cut of a perfect draw, for CutSound()
  sorin_skills::Skill skill = sorin_skills::kNone;  // what levels up from it, and whose level makes it stronger
  float vx = 0, vy = 0;  // blades in flight
};

struct Enemy {
  float x = 0, y = 0, hp = 0;
  Clock::time_point at{};
};

struct RemoteState {
  float x = 0, y = 0;
  bool blades = false, awake = false, taunt = false;
  int sword = 0, dir = 1;
  uint32_t seq = 0;
  float blade_age = 0;
  Clock::time_point at{};
  int slot = -1;  // which of the game's player slots he is, the same on every PC
  int glint = 0;  // a full charge glints at his sheath (SheathOf), 0 = none
  int blade_count = kBlades;
};

#pragma pack(push, 1)
struct SorinPacket {
  uint32_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t chapter;
  uint8_t kind;  // Fx
  uint64_t session_id;
  uint32_t seq;
  int8_t dir;
  uint8_t flags;  // PackLook: his sword and, for kState, 1 = blades, 2 = awake
  uint16_t pose;  // his sprite animation for this move, 0 = none; kState: kTauntAnim while he taunts, 112 / 114 / 131 = a full charge glints
  float x0, y0, x1, y1;  // kState: x0, y0 = where he is, x1 = blade age, y1 = his player slot
  float ox, oy;          // where he stands
  uint8_t number;        // kShot: which blade; kState: how many circle him; other skills: 1 = with the hit of level 9
};
#pragma pack(pop)

// The local player's moves: game thread only.
struct Local {
  uint32_t player = 0;
  float x = 0, y = 0;
  float dt = 1.0f / 60.0f;  // the last step's game time
  DrawCharge draw;
  DiveDraw dive;
  KeptDraw kept;     // a draw let go in the middle of a move
  Pressed sub;       // Y, remembered for a moment
  SkillPress skill;  // B
  FarCharge far;
  bool far_big = false;  // what the waiting Y is
  float far_lead = 0;
  RunHold run_hold;
  bool walks = false;       // on the ground and free to walk
  float swing_age = -1.0f;  // seconds into the standing swing he is in, below 0 = none
  float swing_length = 0;
  Focus focus;
  harmony::sorin::counter::Counter counter;  // Down + B (sorin_counter.h)
  float since_catch = 99.0f;  // seconds since it caught one (test log)
  uint32_t attacker = 0;      // handle of who hit him in the stance
  bool rose = false;          // he did his rising cut since he last stood: the next one after he has landed
  rise::Rise rise;            // Up + B (sorin_rise_core.h)
  float rise_feet = 0;        // his feet when he left the ground
  float rise_x = 0, rise_slide = 0;  // where he began, how far he slides in
  ultimate::Ultimate ult;     // B alone with five bright diamonds (sorin_ultimate_core.h)
  ultimate::DoubleTap leave;  // B alone twice ends the awakened form
  bool hit_pending = false;  // TakeDamage asked about a hit: AfterTakeDamage says whether it took HP
  float since_hit = 99.0f;   // seconds since a hit that took HP
  std::vector<Hit> hits;
  bool attack_pressed = false, attack_held = false, sub_pressed = false, sub_held = false, skill_pressed = false;
  bool rb_pressed = false;
  bool up = false, down = false;
  int side = 0;   // -1 left, 1 right
  int chain = 0;  // which cut of the combination comes next
  float chain_left = 0;
  bool turn_far = false, turn_dash = false, turn_sheathe = false;  // alternate poses
  int swing_frames = 0;  // press attack for the game: the swing pose of a skill
  float far_wait = 0, dash_wait = 0;
  float dash_left = 0, dash_from = 0;
  int dash_dir = 1;
  bool blades = false;
  int blade_count = kBlades;
  float blade_age = 0;
  uint32_t blade_id = 0;
  uint32_t next_id = 0;
  float mp_debt = 0;
  float state_send = 0;
  float up_time = 0;  // how long Up is held with no skill used
  bool state_was_live = false;
  int dir = 1, sword = 0;
  uint32_t weapon = 0;
  struct Live {
    Rect box;
    bool strong = false;
    sorin_skills::Skill skill = sorin_skills::kNone;
  };
  std::vector<Live> live;  // the boxes of this frame
  struct {  // the cut of a perfect draw that is out now or was the last one
    uint32_t attack_id = 0;
    int cut = 0, frames = 0;
    bool hit = false, missed = false;
    std::vector<Rect> boxes;  // of this frame
  } cut;
  std::unordered_map<uint32_t, float> sparked;  // enemy -> seconds until it may spark again
  // For his achievements (achievements_core.h, SorinStage)
  std::vector<Rect> perfect;  // boxes of this frame that belong to a perfect draw, any of its three cuts
  bool landed = true;         // the last perfect draw has gone into an enemy (counted once a draw)
  struct HitMark {
    Clock::time_point at{};
    bool perfect = false;
  };
  std::unordered_map<uint32_t, HitMark> last_hit;  // enemy -> his last hit on it
};
Local L;

// Poses by player object (this client's own Sorin and friends' ones): game thread only.
struct PoseSlot {
  uint32_t player = 0;
  Pose pose;
  uint32_t game_anim = 0;  // the animation the game itself wants
  bool swinging = false;
  // for StepPose
  Stance from = Stance::kStand;  // his stance when the pose began
  uint32_t state = 0;
  float swing_age = -1;        // seconds since the game began its swing, below 0 = none
  bool cut_in = false;         // it began one since the pose is on
  Under under;                 // the game's animation underneath the pose
  float guard = 0;             // a friend's: what is left of his counter's stance
};
PoseSlot g_poses[6];

PoseSlot* SlotOf(uint32_t player) {
  for (auto& p : g_poses) {
    if (p.player == player) return &p;
  }
  return nullptr;
}

Pose* PoseOf(uint32_t player, bool add) {
  if (PoseSlot* p = SlotOf(player)) return &p->pose;
  if (!add) return nullptr;
  for (auto& p : g_poses) {
    if (p.player == 0u) {
      p = {player, {}};
      return &p.pose;
    }
  }
  g_poses[0] = {player, {}};  // stale objects from earlier stages: start over
  for (size_t i = 1; i < std::size(g_poses); ++i) g_poses[i] = {};
  return &g_poses[0].pose;
}

// Shared with the drawing and network threads.
struct Shared {
  std::mutex mutex;
  std::vector<FxItem> fx;
  std::vector<FxItem> remote_sounds;
  std::unordered_map<uint32_t, RemoteState> remotes;
  std::unordered_map<uint32_t, std::pair<ImVec2, Clock::time_point>> remote_bodies;
  std::unordered_map<int, std::pair<ImVec2, Clock::time_point>> slot_bodies;  // the same by player slot
  std::unordered_map<int, float> slot_drop;  // from his feet up to his middle (below 0), by player slot
  std::unordered_map<uint32_t, Aura> auras;  // 0 = you, else the friend's address (drawing thread)
  std::unordered_map<uint32_t, GhostDance> ghosts;  // the same keys
  GhostArt ghost_art;
  std::unordered_map<uint32_t, Enemy> enemies;
  View view;
  std::vector<Rect> boxes;  // live damage boxes (test overlay)
  Rect body;  // test bed: where he can be hit
  // what the local overlay shows
  int blade_count = kBlades;
  bool show = false, blades = false, awake = false, ready = false, taunt = false;
  float cx = 0, cy = 0, feet = 0, charge = 0, blade_age = 0;
  int stance = 0, dir = 1;  // for the glint at his sheath
  int pips = 0, bright = 0, sword = 0;
  Clock::time_point at{};
  // test counters
  int n_draw = 0, n_perfect = 0, n_far = 0, n_dash = 0, n_blades = 0, n_shots = 0, n_awake = 0, n_big = 0,
      n_boxes = 0, n_iframes = 0, n_sparks = 0, n_swings = 0, n_ults = 0, n_rises = 0;
  float dash_moved = 0, atk = 0, mp = 0, held = 0;
};
Shared& S() {
  static Shared s;
  return s;
}

std::atomic<bool> g_test_act_as{false}, g_test_boxes{false};
std::atomic<int> g_test_focus{-1}, g_test_bright{-1};
int64_t SteadyMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }
std::atomic<int64_t> g_ult_hit_ms{0};  // when a hit of his ultimate was last put into the game
std::atomic<float> g_ult_age{-1.0f};  // his own ultimate, for the camera; below 0 = none
std::atomic<float> g_test_window{0.0f}, g_test_freeze{0.0f};
std::atomic<int> g_test_look{-1};  // test bed: the colours of this sword, whatever he holds
std::atomic<bool> g_local_sorin{false};
std::atomic<uint32_t> g_seq{0}, g_fx_seed{0};
uint32_t g_scratch = 0;  // guest memory for the hit shape
uint32_t g_inputs = 0;   // the same for MotionWith()

struct InputRead {
  uint32_t attack = kDefaultAttack, sub = kDefaultSub, rb = kDefaultRb, skill = kDefaultSkill;
  bool attack_pressed = false, attack_held = false, sub_pressed = false, sub_held = false, skill_pressed = false, rb_pressed = false;
  bool up = false, down = false, swing = false, hide_attack = false;
  int side = 0;
};
thread_local InputRead* t_read = nullptr;

bool Ok(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u; }
uint8_t* At(uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); }
uint32_t U32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(At(a)); }
uint8_t U8(uint32_t a) { return *At(a); }
void PutU32(uint32_t a, uint32_t v) { rex::memory::store_and_swap<uint32_t>(At(a), v); }
float F32(uint32_t a) {
  const uint32_t bits = U32(a);
  float v;
  std::memcpy(&v, &bits, sizeof(v));
  return v;
}
void PutF32(uint32_t a, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  PutU32(a, bits);
}

bool IsLocal(uint32_t player) {
  return U32(player + kLocalOff) == 1u && U8(player + kActiveOff) != 0u;
}
bool IsSorin(uint32_t player) {
  if (U32(player + kIdOff) == kSorinId) return true;
  return g_test_act_as.load(std::memory_order_relaxed) && IsLocal(player);
}

// Does his sprite file hold his own animations? (Not in the test bed's stand-in.)
bool HasOwnAnims(uint32_t player) {
  if (U32(player + kIdOff) != kSorinId) return false;
  const uint32_t opd = U32(player + kOpdOff);
  if (!Ok(opd) || opd == U32(player + kSkeletonOpdOff)) return false;
  const uint32_t data = U32(opd + kOpdData);
  const uint32_t counts = Ok(data) ? U32(data + kOpdDataCounts) : 0u;
  return Ok(counts) && rex::memory::load_and_swap<uint16_t>(At(counts)) >= kAnimCount;
}

uint16_t U16(uint32_t a) { return rex::memory::load_and_swap<uint16_t>(At(a)); }
void PutU16(uint32_t a, uint32_t v) { rex::memory::store_and_swap<uint16_t>(At(a), static_cast<uint16_t>(v)); }

// Walks the steps of one of his animations in the loaded sprite file: fn(first tick, end tick,
// frame). Returns its length in ticks. Only after HasOwnAnims().
template <typename Fn>
int ForSteps(uint32_t player, int anim, Fn&& fn) {
  const uint32_t data = U32(U32(player + kOpdOff) + kOpdData);
  const uint32_t heads = U32(data + kOpdAnims), lists = U32(data + kOpdSteps);
  if (!Ok(heads) || !Ok(lists)) return 0;
  const uint32_t head = U32(heads + static_cast<uint32_t>(anim) * 4u);
  const uint32_t steps = U32(lists + static_cast<uint32_t>(anim) * 4u);
  if (!Ok(head) || !Ok(steps)) return 0;
  const uint32_t n = std::min<uint32_t>(U16(head + 33u), 64u);
  int tick = 0;
  for (uint32_t i = 0; i < n; ++i) {
    const int end = tick + U16(steps + i * 21u + 2u);
    fn(tick, end, U16(steps + i * 21u));
    tick = end;
  }
  return tick;
}

// The attack boxes (all but box 0, his body) of the frames shown after tick `prev` up to `now`.
void SpriteBoxes(uint32_t player, int anim, int prev, int now, int dir, std::vector<Rect>* out) {
  const uint32_t data = U32(U32(player + kOpdOff) + kOpdData);
  const uint32_t frames = U32(data + kOpdFrames), boxes = U32(data + kOpdBoxes), count = U32(data + kOpdFrameCount);
  if (!Ok(frames) || !Ok(boxes) || !Ok(count)) return;
  const float fx = F32(player + kFeetOff), fy = F32(player + kFeetOff + 4u);
  ForSteps(player, anim, [&](int first, int end, uint32_t frame) {
    if (first > now || (end <= prev + 1 && end <= now) || frame >= U16(count)) return;
    const uint32_t head = U32(frames + frame * 4u), list = U32(boxes + frame * 4u);
    if (!Ok(head) || !Ok(list)) return;
    const uint32_t n = std::min<uint32_t>(U16(head + 39u), 8u);
    for (uint32_t i = 1; i < n; ++i) {
      const uint32_t b = list + i * 8u;
      out->push_back(SpriteRect(fx, fy, dir, static_cast<int16_t>(U16(b)), static_cast<int16_t>(U16(b + 2u)),
                                U16(b + 4u), U16(b + 6u)));
    }
  });
}

void PlayPose(uint32_t player, int anim) {
  if (!HasOwnAnims(player)) return;
  if (Pose* p = PoseOf(player, true)) p->Play(anim);
}

// After a pose the game's animation starts from its top, or goes on if it already ran before the pose
// and hits: a swing or slide that has hit must not do so again.
void BackToGame(uint32_t player) {
  const PoseSlot* slot = SlotOf(player);
  const int anim = slot ? static_cast<int>(slot->game_anim) : 0;
  const int ticks = HasOwnAnims(player) ? ForSteps(player, anim, [](int, int, uint32_t) {}) : 0;
  const int at = slot && ticks > 0 ? slot->under.Resume(anim, ticks) : -1;
  if (at < 0) {
    *At(player + kAnimStartedOff) = 0;
    return;
  }
  const uint32_t opd = U32(player + kOpdOff);
  PutU32(opd + kOpdTicks, static_cast<uint32_t>(at));
  PutF32(opd + kOpdSeconds, static_cast<float>(at) / 59.94f);
}

// True = his dive kick just hit something and he bounces off it.
bool StepPose(uint32_t player, uint32_t dll, float dt) {
  PoseSlot* slot = SlotOf(player);
  if (!slot) return false;
  Pose* p = &slot->pose;
  const int game_anim = static_cast<int>(slot->game_anim);
  const uint32_t state = U32(dll + kStateOff), old_state = std::exchange(slot->state, state);
  const bool swings = IsSwing(game_anim), starts = swings && slot->swing_age < 0.0f;
  slot->swing_age = !swings ? -1.0f : starts ? 0.0f : slot->swing_age + dt;
  const bool bounced = old_state == kStateDive && state == kStateJump;
  if (p->id == 0) {
    slot->cut_in = false;
    return bounced;
  }
  if (U32(player + kFrozenOff) == 0u) slot->under.Step(dt);
  if (p->t == 0.0f) {
    slot->from = StanceOf(game_anim);
    // An attack pressed in the dash still counts when it ends (friends don't get the dash pose itself).
    slot->cut_in = (p->id == 117 || p->id == 134) && swings && slot->swing_age <= kTune.dash_time + dt;
  }
  slot->cut_in |= starts;
  // The game's kicks hit with their own animation. A friend's draw may arrive while he still dives here.
  const bool kicks = (state == kStateDive && (old_state != state || IsLocal(player))) ||
                     (state == kStateSlide && old_state != state && p->id != 116);
  if (kicks || GivesWay(*p, slot->from, game_anim, slot->cut_in)) {
    p->Stop();
  } else if ((state >= kHurtFirst && state <= kHurtLast) || !HasOwnAnims(player)) {
    p->Stop();
  } else {
    const Stance body = StanceOf(game_anim);
    if ((p->id == 110 || p->id == 132) && body != Stance::kStand) p->Stop();  // he moves on before the sheathe is over
    const Pose was = *p;
    // The rising cut waits with him in the pause of a hit: cut and flight stay together.
    const float step = p->id == rise::kAnim && U32(player + kFrozenOff) != 0u ? 0.0f : dt;
    // The game's own taunt is no standing animation to it, and his goes on to its held picture.
    p->Step(step, state == kStateIdle || body == Stance::kStand || p->id == kTauntUp, ForSteps(player, p->id, [](int, int, uint32_t) {}));
    const auto begins = [&](int anim, float tick) {  // the guard clicks 20 ticks into the sound
      return p->id == anim && p->t >= tick && (was.id != anim || was.t < tick);
    };
    if (begins(110, 0.0f) || begins(132, 8.0f)) {
      harmony::sorin_sound::Play(harmony::weapon_sound::kSorinSheathe, player, F32(player + kFeetOff), F32(player + kFeetOff + 4u));
    }
  }
  if (p->id == 0) BackToGame(player);
  return bounced;
}

// Runs guest functions with the caller's registers put back afterwards.
template <typename Fn>
void Guest(PPCContext& ctx, Fn&& fn) {
  const PPCContext saved = ctx;
  fn();
  ctx = saved;
}

float PlayerMp(PPCContext& ctx, uint8_t* base, uint32_t dll) {
  const uint32_t vt = U32(dll);
  const uint32_t fn = Ok(vt) ? U32(vt + kGetMpSlot) : 0u;
  if (!Ok(fn)) return 0.0f;
  double mp = 0;
  Guest(ctx, [&] {
    ctx.r3.u64 = dll;
    REX_CALL_INDIRECT_FUNC(fn);
    mp = ctx.f1.f64;
  });
  return std::isfinite(mp) ? static_cast<float>(mp) : 0.0f;
}
void AddMp(PPCContext& ctx, uint8_t* base, uint32_t player, float delta) {
  Guest(ctx, [&] {
    ctx.r3.u64 = player;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;  // no floating number
    ctx.r6.u64 = 1u;  // no sound
    ctx.f1.f64 = delta;
    sub_8244E3C8(ctx, base);
  });
}
void PlayAt(PPCContext& ctx, uint8_t* base, uint32_t se, float x, float y) {
  Guest(ctx, [&] {
    ctx.r3.u64 = se;
    ctx.r4.s64 = static_cast<int32_t>(x);
    ctx.r5.s64 = static_cast<int32_t>(y);
    sub_82250AD8(ctx, base);
  });
}
// A perfect draw has a sound of its own; without the file it is one of the game's.
void PlayPerfect(PPCContext& ctx, uint8_t* base, uint32_t player, float x, float y) {
  const bool own = harmony::weapon_sound::Ready(harmony::weapon_sound::kSorinPerfect);
  if (own) harmony::weapon_sound::PlayAt(harmony::weapon_sound::kSorinPerfect, player, x, y);
  else PlayAt(ctx, base, kSeHeavy, x, y);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin perfect sound: {}", own ? "his own" : "the game's");
  harmony::sorin_sound::Perfect(player);
}

// One of the three cuts of a perfect draw (1..3) went into an enemy, or an echo (2, 3) through nothing but air.
void CutSound(uint32_t player, float x, float y, int cut, bool hit) {
  namespace ws = harmony::weapon_sound;
  cut = std::clamp(cut, 1, static_cast<int>(std::size(kPerfectBeats)));
  ws::PlayAt(hit ? ws::kSorinCutHit + static_cast<uint32_t>(cut - 1) : ws::kSorinCutMiss, player, x, y,
             hit && player != L.player ? 0.5f : 1.0f);  // a friend's hits are softer, as his effects are fainter
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin cut {} {} for {}", cut, hit ? "hits" : "misses", player == L.player ? "him" : "a friend");
  }
}

uint32_t FxSound(Fx kind) {
  switch (kind) {
    case Fx::kDraw: return kSeSwing;
    case Fx::kFar: return kSeCut;
    case Fx::kDash: return kSeDash;
    case Fx::kShot: return kSeThrow;
    case Fx::kAwaken: return kSeAwaken;
    case Fx::kUltimate: return kSeHeavy;
    case Fx::kRise: return kSeSwing;
    default: return 0;
  }
}

// His own sound for a move, else the game's. `delay`: a blade that leaves later than the first.
void PlayMove(PPCContext& ctx, uint8_t* base, Fx kind, uint32_t player, float x, float y, float delay) {
  namespace ws = harmony::weapon_sound;
  bool own = false;
  switch (kind) {
    case Fx::kFar: own = harmony::sorin_sound::Play(ws::kSorinFar, player, x, y); break;
    case Fx::kDash: own = harmony::sorin_sound::Play(ws::kSorinDash, player, x, y); break;
    case Fx::kRise: harmony::sorin_sound::Play(ws::kSorinDash, player, x, y); break;  // the leap, over the swing
    case Fx::kShot: own = harmony::sorin_sound::Play(ws::kSorinShot, player, x, y, delay); break;
    case Fx::kAwaken: own = harmony::sorin_sound::Awaken(player, x, y); break;
    case Fx::kUltimate:
      own = ws::Ready(ws::kSorinUltimate);
      if (own) ws::PlayAt(ws::kSorinUltimate, player, x, y, player == L.player ? 1.0f : 0.6f);
      if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate sound: {}", own ? "his own" : "the game's");
      break;
    default: break;
  }
  if (const uint32_t se = own ? 0u : FxSound(kind)) PlayAt(ctx, base, se, x, y);
}

struct Weapon {
  uint32_t id = 0xFFFFFFFFu;
  float atk = 1.0f;  // the game's ATK for it: STR, gear and mastery included
  uint32_t flags = kPlayerAttackFlags;
  SwordTraits traits;
  int sword = 0;  // 0..kSwords-1, see kLooks
};

Weapon ReadWeapon(PPCContext& ctx, uint8_t* base, uint32_t player) {
  Weapon w;
  const uint32_t loadout = U32(player + kLoadoutOff);
  if (!Ok(loadout)) return w;
  const uint32_t gid = U32(loadout);
  double power = 0;
  uint32_t elements = 0, id = 0xFFFFFFFFu;
  Guest(ctx, [&] {
    ctx.r3.u64 = gid;
    sub_823C8BE8(ctx, base);
    id = ctx.r3.u32;
    if (id == 0xFFFFFFFFu) return;
    ctx.r3.u64 = player;
    ctx.r4.u64 = id;
    sub_824519C8(ctx, base);
    power = ctx.f1.f64;
    ctx.r3.u64 = id;
    sub_8246C768(ctx, base);
    elements = ctx.r3.u32;
  });
  w.id = id;
  if (std::isfinite(power) && power > 0) w.atk = static_cast<float>(power);
  for (uint32_t i = 0; i < 12u; ++i) {
    if (elements & (1u << i)) w.flags |= U32(kElementFlags + i * 4u);
  }
#ifdef SORIN_HAS_GEAR
  const DrawTraits& d = TraitsForWeapon(id);
  w.traits = {d.power_pct / 100.0f, d.charge_pct / 100.0f, d.reach_pct / 100.0f,
              static_cast<float>(d.perfect_mp)};
  if (IsOwnSword(id)) w.sword = static_cast<int>(OwnLook(id));
  if (IsBorrowedSword(id)) w.sword = static_cast<int>(BorrowedLook(id, elements));
#endif
  if (const int t = g_test_look.load(std::memory_order_relaxed); t >= 0) w.sword = t;
  return w;
}

// Puts one hit box into this frame's collision, like the game's own sword boxes.
void AddBox(PPCContext& ctx, uint8_t* base, uint32_t player, const Hit& h, const Rect& box,
            uint32_t flags) {
  if (L.ult.on) g_ult_hit_ms.store(SteadyMs(), std::memory_order_relaxed);
  if (!g_scratch) g_scratch = REX_KERNEL_MEMORY()->SystemHeapAlloc(64);
  const uint32_t map = U32(kMapPtr);
  if (!g_scratch || !Ok(map)) return;
  const float cx = (box.x0 + box.x1) * 0.5f, cy = (box.y0 + box.y1) * 0.5f;
  if (!std::isfinite(cx) || !std::isfinite(cy)) return;
  const uint32_t shape = g_scratch, push = g_scratch + 32u;
  PutU32(shape, kRectVtable);
  PutU32(shape + 4u, kRectType);
  PutF32(shape + 8u, box.x0);
  PutF32(shape + 12u, box.y0);
  PutF32(shape + 16u, box.x1);
  PutF32(shape + 20u, box.y1);
  PutF32(push, 0.0f);
  PutF32(push + 4u, 0.0f);
  Guest(ctx, [&] {
    ctx.r3.u64 = map;
    ctx.r4.s64 = static_cast<int32_t>(cx);
    ctx.r5.s64 = static_cast<int32_t>(cy);
    sub_823C3150(ctx, base);
    const uint32_t room = ctx.r3.u32 & 0xFFu;
    ctx.r1.u64 = ctx.r1.u32 - 160u;  // our own frame: the last argument goes on the stack
    PutU32(ctx.r1.u32 + 84u, h.attack_id);
    ctx.r3.u64 = shape;
    ctx.r4.u64 = flags;
    ctx.r5.u64 = room;
    ctx.r6.u64 = U32(player + kHandleOff);
    ctx.r7.u64 = 0u;
    ctx.r8.s64 = h.damage;
    ctx.r10.u64 = push;
    ctx.f1.f64 = h.rehit;
    sub_823C4C40(ctx, base);
  });
}

uint32_t NewAttackId() { return 0x6000u + (L.next_id++ & 0xFFFu); }

void Send(Fx kind, float x0, float y0, float x1, float y1, int dir, uint8_t flags = 0, int pose = 0, int number = 0) {
  if (!harmony::netplay::online::Connected()) return;
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u) return;
  SorinPacket p{};
  p.magic = harmony::extras::ExtrasNetMagic();
  p.version = harmony::extras::ExtrasNetWireVersion();
  p.type = kPktSorin;
  p.chapter = static_cast<uint8_t>(std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255));
  p.kind = static_cast<uint8_t>(kind);
  p.session_id = session;
  p.seq = ++g_seq;
  p.dir = static_cast<int8_t>(dir);
  p.flags = PackLook(L.sword, flags);
  p.x0 = x0;
  p.y0 = y0;
  p.x1 = x1;
  p.y1 = y1;
  p.ox = L.x;
  p.oy = L.y;
  p.pose = static_cast<uint16_t>(pose);
  p.number = static_cast<uint8_t>(number);
  harmony::extras::BroadcastExtrasPacket(&p, sizeof(p));
}

void AddFx(FxItem f, int Shared::*counter = nullptr) {
  f.at = Clock::now();
  f.seed = ++g_fx_seed * 977u;
  std::lock_guard lock(S().mutex);
  if (S().fx.size() < 96) S().fx.push_back(f);
  if (counter) ++(S().*counter);
}

// `pose` = his sprite animation for the move; without his sprites the game's own swing stands in.
void Show(PPCContext& ctx, uint8_t* base, Fx kind, float x0, float y0, float x1, float y1, int dir,
          int pose, int blade = 0, float age = 0.0f, bool nine = false) {
  if (pose) {
    if (HasOwnAnims(L.player)) {
      PlayPose(L.player, pose);
    } else if (kind != Fx::kAwaken) {
      L.swing_frames = 1;
    }
  }
  if (kind == Fx::kPerfect) PlayPerfect(ctx, base, L.player, x0, y0);
  PlayMove(ctx, base, kind, L.player, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, kTune.blade_shot_gap * static_cast<float>(blade));
  if (kind == Fx::kDraw || kind == Fx::kRise) harmony::sorin_sound::Slash(L.player, L.weapon, static_cast<uint32_t>(L.sword), x0, y0);
  FxItem f{kind, x0, y0, x1, y1, dir};
  f.pose = pose;
  f.sword = L.sword;
  f.delay = kTune.blade_shot_gap * static_cast<float>(blade);
  f.age = age;
  f.nine = nine;
  AddFx(f);
  Send(kind, x0, y0, x1, y1, dir, 0, pose, kind == Fx::kShot ? blade : nine ? 1 : 0);
}

// Nearest living enemy ahead (or on either side), or false.
// `blades`: for the orbiting blades, which fly at enemies on both sides.
bool FindTarget(float cx, float cy, int dir, bool blades, float* tx, float* ty) {
  float best = -1.0f;
  const auto now = Clock::now();
  std::lock_guard lock(S().mutex);
  for (const auto& [obj, e] : S().enemies) {
    if (e.hp <= 0.0f || now - e.at > std::chrono::milliseconds(150)) continue;
    float score = TargetScore(e.x - cx, e.y - cy, dir, blades);
    if (score < 0.0f && blades) score = TargetScore(e.x - cx, e.y - cy, -dir, true);
    if (score < 0.0f || (best >= 0.0f && score >= best)) continue;
    best = score;
    *tx = e.x;
    *ty = e.y - kTune.aim_rise;
  }
  return best >= 0.0f;
}

// Which way he answers a hit he caught: to the enemy it came from; if that was a shot, to the nearest enemy in reach.
int CounterAim(float cx, float cy, int dir) {
  uint32_t obj = 0;
  if (const uint32_t all = U32(kObjectsPtr), table = Ok(all) ? U32(all + kObjectTable) : 0u; Ok(table)) {
    const uint32_t at = table + (L.attacker & 0xFFFFu) * 16u;
    if (L.attacker && U32(at) == L.attacker) obj = U32(at + 4u);
  }
  const auto now = Clock::now();
  float dx = 0.0f, best = 220.0f;
  bool direct = false;
  {
    std::lock_guard lock(S().mutex);
    for (const auto& [o, e] : S().enemies) {
      if (e.hp <= 0.0f || now - e.at > std::chrono::milliseconds(150)) continue;
      const float d = std::hypot(e.x - cx, e.y - cy);
      if (o != obj && d >= best) continue;
      best = d;
      dx = e.x - cx;
      if (o == obj) {
        direct = true;
        break;
      }
    }
  }
  const int aim = CounterSide(dx, dir);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin counter aims {} from {}, attacker {} at {:.0f}", aim, dir, direct ? "known" : "nearest", dx);
  return aim;
}

// The level of a skill makes its hits stronger.
float SkillPower(sorin_skills::Skill s) { return s == sorin_skills::kNone ? 1.0f : sorin_skills::Power(sorin_skills::Level(s)); }

// Whether a skill used now has what level 9 gives it (sorin_level9_core.h).
bool Nine(sorin_skills::Skill s) {
  const int level = sorin_skills::Level(s);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin uses {} at level {}", sorin_skills::kInfo[s].name, level);
  return level9::Has(level);
}

// What a hit of a skill asks for, with its level in it: all of his hits with a skill go through here.
int SkillDamage(sorin_skills::Skill s, float atk, float power, const SwordTraits& traits) {
  power *= SkillPower(s);
  const int damage = MoveDamage(atk, power, traits, L.focus);
  if (s != sorin_skills::kNone && harmony::testbot::Active()) {  // the circling blades ask every frame: only what is new
    static sorin_skills::Skill last_skill = sorin_skills::kNone;
    static int last_damage = 0;
    if (s != last_skill || damage != last_damage) {
      REXLOG_INFO("[test] sorin skill {} asks {}: attack {:.1f} power {:.4f} level {}", sorin_skills::kInfo[s].name, damage, atk,
                  power, sorin_skills::Level(s));
    }
    last_skill = s, last_damage = damage;
  }
  return damage;
}

// One hit per beat in the same box, each its own attack; the biggest one lands heavy.
void AddBeats(Hit h, float delay, float atk, float power, const SwordTraits& traits, std::span<const Beat> beats) {
  for (const Beat& b : beats) {
    if (h.cut) ++h.cut;
    h.delay = delay + b.at;
    h.left = kBeatActive;
    h.strong = b.share >= kStrongShare;
    h.damage = SkillDamage(h.skill, atk, power * b.share, traits);
    h.attack_id = NewAttackId();
    L.hits.push_back(h);
  }
}

void ResetLocal(uint32_t player) {
  const uint32_t id = L.next_id;
  L = Local{};
  L.player = player;
  L.next_id = id;
}

void FireBlades(PPCContext& ctx, uint8_t* base, float cx, float cy, int dir, float atk, bool send_pose) {
  float tx = cx + dir * kTune.blade_default, ty = cy;
  FindTarget(cx, cy, dir, true, &tx, &ty);
  for (int i = 0; i < L.blade_count; ++i) {
    float bx, by;
    BladePos(cx, cy, L.blade_age, i, &bx, &by, L.blade_count);
    const float d = std::max(std::hypot(tx - bx, ty - by), 1.0f);
    Hit h;
    h.skill = sorin_skills::kBlades;
    h.box = CentredRect(bx, by, kTune.blade_size, kTune.blade_size);
    h.delay = kTune.blade_shot_gap * static_cast<float>(i);
    h.left = kTune.blade_shot_time;
    h.vx = (tx - bx) / d * kTune.blade_shot_speed;
    h.vy = (ty - by) / d * kTune.blade_shot_speed;
    h.damage = SkillDamage(h.skill, atk, kTune.blade_shot_power, {});
    h.attack_id = NewAttackId();
    L.hits.push_back(h);
    const float reach = kTune.blade_shot_speed * kTune.blade_shot_time;
    Show(ctx, base, Fx::kShot, bx, by, bx + (tx - bx) / d * reach, by + (ty - by) / d * reach, dir,
         i == 0 && send_pose ? 120 : 0, i);
  }
  L.blades = false;
  std::lock_guard lock(S().mutex);
  S().n_shots += L.blade_count;
}

// His normal swings throw off the sword's sparks too; every client sees them from the animation.
void WatchSwing(uint32_t player, int dir, const Weapon& weapon) {
  PoseSlot* p = SlotOf(player);
  if (!p) return;
  const bool on = p->pose.id == 0 && p->game_anim >= kSwingFirst && p->game_anim <= kSwingLast &&
                  U32(U32(player + kOpdOff) + kOpdTicks) < 12u;
  if (on && !p->swinging) {
    FxItem f;
    f.kind = Fx::kSwing;
    f.x0 = F32(player + kFeetOff);
    f.y0 = F32(player + kFeetOff + 4u) - (p->game_anim == kSwingLast ? 18.0f : 31.0f);
    f.dir = dir;
    f.sword = weapon.sword;
    f.other = player != L.player;
    harmony::sorin_sound::Slash(player, weapon.id, static_cast<uint32_t>(weapon.sword), f.x0, f.y0);
    AddFx(f, &Shared::n_swings);
    if (player == L.player && IsLocal(player)) harmony::achievements::OnSorinSwing();
  }
  p->swinging = on;
}

void AgeEffects(float dt) {
  if (!std::isfinite(dt) || dt <= 0.0f || dt > 0.25f) return;
  std::lock_guard lock(S().mutex);
  for (auto& f : S().fx) f.age += dt;
}

void SnapshotView() {
  View v;
  const uint32_t cam = U32(kCameraPtr);
  if (Ok(cam)) {
    v.zoom = F32(cam + kCamZoom);
    if (v.zoom > 0.01f) {  // the game keeps the corner in zoomed pixels, y counted upwards
      v.cam_x = F32(cam + kCamX) / v.zoom;
      v.cam_y = -F32(cam + kCamY) / v.zoom;
    }
  } else {
    v.zoom = 0.0f;
  }
  v.view_w = static_cast<float>(U32(kViewWidth));
  v.view_h = static_cast<float>(U32(kViewHeight));
  std::lock_guard lock(S().mutex);
  S().view = v;
}

// A friend's Sorin is awakened (or taunts), from the state his own PC sends.
bool FriendState(uint8_t* base, uint32_t player, bool RemoteState::*what) {
  const int slot = harmony::party_scale::SlotOf(base, player);
  if (slot < 0) return false;
  const auto now = Clock::now();
  std::lock_guard lock(S().mutex);
  for (const auto& [vip, r] : S().remotes) {
    if (r.slot == slot && r.*what && now - r.at < std::chrono::milliseconds(1500)) return true;
  }
  return false;
}

bool FriendAwake(uint8_t* base, uint32_t player) { return FriendState(base, player, &RemoteState::awake); }

// A friend's Sorin burns while he stands awakened and hides his face while he taunts, as on his own PC.
void PoseFriend(uint8_t* base, uint32_t player, uint32_t dll) {
  PoseSlot* slot = SlotOf(player);
  Pose* pose = slot ? &slot->pose : nullptr;
  if (!pose || !HasOwnAnims(player) || (pose->id != 0 && pose->id != 122 && !IsTaunt(pose->id) && pose->id != kTauntDown)) return;
  const bool idle = (U32(dll + kStateOff) == kStateIdle || slot->game_anim == kGameTaunt) &&
                    harmony::stage_flow::IsInStage();
  const bool taunt = idle && FriendState(base, player, &RemoteState::taunt);
  const int want = !idle ? 0 : taunt ? kTauntUp : FriendAwake(base, player) ? 122 : 0;
  if (taunt && IsTaunt(pose->id)) return;
  if (idle && !taunt && IsTaunt(pose->id)) {
    LowerHand(pose);
  } else if (idle && pose->id == kTauntDown && !taunt) {
    return;  // it ends by itself
  } else if (want) {
    pose->Play(want);
  } else if (pose->id) {
    pose->Stop();
    BackToGame(player);
  }
}

// His counter's stance ends in a movement of its own, so that both players see when it stops catching.
void EndCounterStance(Pose* pose, const char* whose) {
  pose->Play(pose->id == kCounterAir ? kCounterAirEnd : kCounterStandEnd);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin stance of {} lowered, pose {}", whose, pose->id);
}

// A friend's stance: his PC tells its length once, at the start. The answer or a hurt state takes its place by itself.
void GuardFriend(uint32_t player, float dt) {
  PoseSlot* slot = SlotOf(player);
  if (!slot || slot->guard <= 0.0f) return;
  if (!IsCounterStance(slot->pose.id)) {
    slot->guard = 0.0f;
    return;
  }
  slot->guard -= dt;
  if (slot->guard <= 0.0f) EndCounterStance(&slot->pose, "a friend");
  else slot->pose.Play(StanceOf(static_cast<int>(slot->game_anim)) == Stance::kAir ? kCounterAir : kCounterStand);
}

void PlayRemoteSounds(PPCContext& ctx, uint8_t* base) {
  std::vector<FxItem> list;
  {
    std::lock_guard lock(S().mutex);
    list.swap(S().remote_sounds);
  }
  for (const auto& f : list) {
    uint32_t who = 0;
    if (f.pose) {  // the friend's Sorin this came from is the body nearest to where he stood
      float best = 300.0f;
      {
        std::lock_guard lock(S().mutex);
        for (const auto& [obj, b] : S().remote_bodies) {
          const float d = std::hypot(b.first.x - f.ox, b.first.y - f.oy);
          if (Clock::now() - b.second < std::chrono::milliseconds(200) && d < best) {
            best = d;
            who = obj;
          }
        }
      }
      if (who) PlayPose(who, f.pose);
    }
    if (f.kind == Fx::kGuard) {
      PoseSlot* slot = who ? SlotOf(who) : nullptr;
      if (slot && IsCounterStance(slot->pose.id)) slot->guard = std::clamp(f.y1, 0.0f, 5.0f);
      if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin stance of a friend {:.2f} s, pose {}", f.y1, slot ? slot->pose.id : 0);
    }
    if (f.kind == Fx::kFlip || f.kind == Fx::kGuard) continue;
    if (f.kind == Fx::kHit || f.kind == Fx::kMiss) {
      CutSound(1u, f.x0, f.y0, static_cast<int>(f.y1), f.kind == Fx::kHit);
      continue;
    }
    if (f.kind == Fx::kPerfect) PlayPerfect(ctx, base, who ? who : 1u, f.x0, f.y0);
    PlayMove(ctx, base, f.kind, who ? who : 1u, (f.x0 + f.x1) * 0.5f, (f.y0 + f.y1) * 0.5f, f.delay);
    if ((f.kind == Fx::kDraw || f.kind == Fx::kRise) && who) {
      harmony::sorin_sound::Slash(who, ReadWeapon(ctx, base, who).id, static_cast<uint32_t>(f.sword), f.x0, f.y0);
    }
  }
}

void Count(int Shared::*counter) {
  std::lock_guard lock(S().mutex);
  ++(S().*counter);
}

}  // namespace

// Both also for Rafe (rafe.cpp). Moves him sideways on the engine's next step, up to the first wall: +2520 is the displacement
// the engine adds to a player's position (a boss pushing him, a moving floor), and the two probes
// give back the x where his body still fits. Small steps, so a thin wall is never skipped.
float Reach(PPCContext& ctx, uint8_t* base, uint32_t player, float dx, float lift) {
  const float from = F32(player + kPosOff) + F32(player + kShoveOff);
  const float y = F32(player + kPosOff + 4u) - lift;
  const float side = dx < 0.0f ? -1.0f : 1.0f;
  float x = from, left = std::fabs(dx);
  Guest(ctx, [&] {
    while (left > 0.0f) {
      const float piece = std::min(left, 12.0f);
      left -= piece;
      ctx.r3.u64 = player;
      ctx.r6.u64 = 1u;
      ctx.r7.u64 = 0u;
      ctx.f1.f64 = x + side * piece;
      ctx.f2.f64 = y;
      (side < 0.0f ? sub_82456668 : sub_82456280)(ctx, base);
      const float to = static_cast<float>(ctx.f1.f64);
      const float gain = (to - x) * side;
      if (!std::isfinite(to) || gain <= 0.0f || gain > piece + 0.5f) break;
      x = to;
      if (gain < piece - 0.5f) break;
    }
  });
  return x - from;
}

void Shove(PPCContext& ctx, uint8_t* base, uint32_t player, float dx) {
  const float go = Reach(ctx, base, player, dx, 0.0f);
  PutF32(player + kShoveOff, F32(player + kShoveOff) + go);
}

// The directions held, as the game puts them into its list of recent inputs (sub_824495E8): the pad's cross, else the stick.
uint32_t Directions(PPCContext& ctx, uint8_t* base, uint32_t pad) {
  uint32_t dirs = 0;
  Guest(ctx, [&] {
    const auto held = [&](uint32_t button, uint32_t bit) {
      ctx.r3.u64 = button;
      ctx.r4.u64 = pad;
      __imp__sub_824451B0(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) != 0u) dirs |= bit;
    };
    held(kDpadLeft, kInLeft);
    held(kDpadRight, kInRight);
    held(kDpadUp, kInUp);
    held(kDpadDown, kInDown);
    if (dirs) return;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445318(ctx, base);
    const double x = ctx.f1.f64;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445380(ctx, base);
    const double y = ctx.f1.f64;
    dirs |= x < -0.5 ? kInLeft : x > 0.5 ? kInRight : 0u;
    dirs |= y > 0.5 ? kInUp : y < -0.5 ? kInDown : 0u;
  });
  return dirs;
}

// Would the game find one of the character's motions if `now` were the next entry of its list of recent inputs?
// Asks the game's own comparison, which changes nothing.
bool MotionWith(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t now) {
  constexpr uint32_t kMost = 24u;  // the game keeps 20
  if (!g_inputs) g_inputs = REX_KERNEL_MEMORY()->SystemHeapAlloc((kMost + 2u) * 4u);
  const uint32_t dll = U32(player + kDllOff), list = U32(player + kInputListOff);
  const uint32_t vt = Ok(dll) ? U32(dll) : 0u, fn = Ok(vt) ? U32(vt + kFindMotionSlot) : 0u;
  if (!g_inputs || !Ok(fn) || !Ok(list)) return false;
  uint32_t n = 0;
  for (uint32_t node = U32(list); Ok(node) && node != list && n < kMost; node = U32(node)) PutU32(g_inputs + 4u * n++, U32(node + 8u));
  PutU32(g_inputs + 4u * n++, now);
  int found = -1;
  Guest(ctx, [&] {
    ctx.r3.u64 = dll;
    ctx.r4.u64 = g_inputs;
    ctx.r5.u64 = n;
    ctx.r6.u64 = g_inputs + (kMost + 1u) * 4u;
    REX_CALL_INDIRECT_FUNC(fn);
    found = ctx.r3.s32;
  });
  return found >= 0;
}

// Test bed only: the motions his character module knows, newest input first (sub_830A66F8 compares them).
static void TraceMotions(uint32_t dll) {
  static uint32_t seen = 0;
  if (!harmony::testbot::Active() || seen == dll) return;
  const uint32_t motions = U32(dll + 332u), skills = U32(dll + 348u), n = std::min(U32(dll + 340u), 64u);
  if (!Ok(motions) || !n) return;
  seen = dll;
  for (uint32_t i = 0; i < n; ++i) {
    std::string keys;
    uint32_t at = U32(motions + i * 4u);
    for (int k = 0; Ok(at) && k < 12 && U32(at); ++k, at += 4u) keys += fmt::format(" {:#x}", U32(at));
    REXLOG_INFO("[test] sorin motion {} kind {} skill {}:{}", i, U32(dll + 344u), Ok(skills) ? U32(skills + i * 4u) : 0u, keys);
  }
}

constexpr float kStaggerComes = 0.04f;  // seconds after a hit in which his state may not show it yet

// Test bed only: what the engine does with him while he charges or dashes.
static void TraceStep(uint32_t player, uint32_t dll, float dt, uint32_t state, bool hit_stop, bool scripted) {
  if (!harmony::testbot::Active()) return;
  static int frames = 0;
  static bool was = false;
  const bool on = L.dash_left > 0.0f || L.skill_pressed || L.attack_pressed;
  if (on && !was) frames = 24;
  was = on;
  if (frames <= 0) return;
  --frames;
  const uint32_t phys = U32(dll + kPhysicsOff);
  REXLOG_INFO("[test] sorin step dt {:.4f} state {} ground {} stop {} script {} held {} pressed {} charge {:.2f} "
              "dash {:.2f} centre {:.1f} phys {:.1f} vx {:.1f} vy {:.1f}",
              dt, state, U32(dll + kGroundOff), hit_stop, scripted, L.attack_held, L.attack_pressed, L.draw.held,
              L.dash_left, F32(player + kCentreOff), Ok(phys) ? F32(phys + kPhysX) : 0.0f,
              Ok(phys) ? F32(phys + kPhysVx) : 0.0f, Ok(phys) ? F32(phys + kPhysVy) : 0.0f);
}

bool BookOpen() {
  const uint32_t at = U32(kMenuManagerPtr), menu = Ok(at) ? U32(at) : 0u;
  if (!Ok(menu)) return false;
  const uint8_t state = U8(menu + kMenuState);
  return state >= kMenuOpens && state <= kMenuCloses;
}

bool OnButtonPressed(PPCContext& ctx, uint8_t* base) {
  if (const int his = harmony::rafe_cards::Answer(ctx.r3.u32, true); his >= 0) {
    ctx.r3.u64 = static_cast<uint32_t>(his);
    return true;
  }
  InputRead* r = t_read;
  if (!r) return false;
  const uint32_t button = ctx.r3.u32;
  if (button != r->attack && button != r->sub && button != r->skill && button != r->rb) return false;
  __imp__sub_82445228(ctx, base);
  const bool on = (ctx.r3.u32 & 0xFFu) != 0u;
  if (button == r->attack) {
    r->attack_pressed |= on;
    if (r->hide_attack) ctx.r3.u64 = 0u;
    if (r->swing) ctx.r3.u64 = 1u;
  } else {
    (button == r->sub ? r->sub_pressed : button == r->skill ? r->skill_pressed : r->rb_pressed) |= on;
    ctx.r3.u64 = 0u;
  }
  return true;
}

// Test bed only: how far each of his own animations was played, on every PC.
static void TracePose(uint8_t* base, uint32_t player, float dt) {
  if (!harmony::testbot::Active() || !HasOwnAnims(player)) return;
  struct Seen {
    int id = 0, steps = 0, last = -1;
    float t = 0, shown = 0;  // shown: seconds of the counter's stance
  };
  static std::unordered_map<uint32_t, Seen> all;
  const Pose* p = PoseOf(player, true);
  Seen& s = all[player];
  if (IsCounterStance(s.id) && p->id != s.id) {
    REXLOG_INFO("[test] sorin stance pose {} shown {:.2f} s, then {}", s.id, s.shown, p->id);
    s.shown = 0.0f;
  }
  if (p->id != s.id || p->t < s.t) {
    if (const Anim* a = FindAnim(s.id); a && (!a->loop || s.id == 122 || s.id == kTauntAnim)) {
      int steps = 0;
      const int ticks = ForSteps(player, s.id, [&](int, int, uint32_t) { ++steps; });
      REXLOG_INFO("[test] sorin anim slot {} {} played {:.0f} of {} ticks, {} of {} steps, then {}",
                  harmony::party_scale::SlotOf(base, player), s.id, s.t, ticks, s.steps, steps, p->id);
    }
    s = {p->id, 0, -1, 0, s.shown};
  }
  if (IsCounterStance(s.id)) s.shown += dt;
  s.t = p->t;
  int step = 0, i = 0;
  if (p->id) ForSteps(player, p->id, [&](int first, int, uint32_t) { if (static_cast<float>(first) <= p->t) step = i; ++i; });
  if (step != s.last) ++s.steps;
  s.last = step;
}

// Test bed only: every dive kick on this PC, his own and friends'.
static void TraceDive(uint8_t* base, uint32_t player, uint32_t dll, float dt) {
  if (!harmony::testbot::Active()) return;
  struct Dive {
    bool on = false;
    float t = 0, y = 0;
    int covered = 0;  // steps in which a pose of his hid the kick
  };
  static std::unordered_map<uint32_t, Dive> all;
  Dive& d = all[player];
  const uint32_t state = U32(dll + kStateOff), phys = U32(dll + kPhysicsOff);
  const PoseSlot* slot = SlotOf(player);
  const float y = F32(player + kFeetOff + 4u);
  if (state == kStateDive) {
    if (!d.on) d = {true, 0, y, 0};
    d.t += dt;
    if (slot && slot->pose.id) ++d.covered;
  } else if (d.on) {
    d.on = false;
    REXLOG_INFO("[test] sorin dive slot {} {} after {:.2f} s, fell {:.0f}, covered {} steps, then state {} vy {:.0f} ready {}",
                harmony::party_scale::SlotOf(base, player), state == kStateJump ? "bounced" : "ended", d.t, y - d.y,
                d.covered, state, Ok(phys) ? F32(phys + kPhysVy) : 0.0f, IsLocal(player) && L.draw.ready);
  }
}

static void StartRise(PPCContext& ctx, uint8_t* base, const Weapon& w, int dir) {
  L.rise.Start(dir);
  L.rose = true;
  const bool nine = Nine(sorin_skills::kRising);
  for (const rise::Cut& c : level9::Rise(nine)) {
    Hit h;
    h.shape = HitShape::kSprite;
    h.anim = rise::kAnim;
    h.tick = c.from - 1;
    h.until = c.to;
    h.left = 2.0f;  // the animation ends it
    h.dir = dir;
    h.strong = c.share >= kStrongShare;
    h.skill = sorin_skills::kRising;
    h.damage = SkillDamage(h.skill, w.atk, rise::kTune.power * c.share, {});
    h.attack_id = NewAttackId();
    L.hits.push_back(h);
  }
  L.rise_x = L.x;
  L.rise_slide = rise::kTune.slide;
  {
    std::lock_guard lock(S().mutex);
    const auto now = Clock::now();
    for (const auto& [obj, e] : S().enemies) {
      const float ahead = (e.x - L.x) * static_cast<float>(dir);
      if (ahead > -rise::kReachBack && std::fabs(e.y - L.y) < 60.0f && e.hp > 0.0f && now - e.at < std::chrono::milliseconds(200)) {
        L.rise_slide = std::min(L.rise_slide, rise::SlideTo(ahead));
      }
    }
  }
  const float x = L.x + L.rise_slide * static_cast<float>(dir);  // where he leaves the ground
  Show(ctx, base, Fx::kRise, x, L.y, x, L.y, dir, rise::kAnim, 0, 0.0f, nine);
  Count(&Shared::n_rises);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin rise starts at ({:.0f}, {:.0f}), slides {:.0f}, atk {:.1f}", L.x, L.y, L.rise_slide, w.atk);
  harmony::balance_probe::TestLogBodies(L.x, L.y, 400);
}

// One step of it: he stands, leaves the ground by the game's own jump, and flies at the cut's speed until it is over.
// Begun in the air he hangs there while he slides in, and then flies in the air state he is in: a jump of the game's would
// give him his double jump back.
static void StepRise(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool grounded, bool still, bool broken, float dt) {
  using Do = rise::Rise::Do;
  const bool was = L.rise.on;
  const float from = L.rise.t;
  const Do now = L.rise.Step(dt, still, broken);
  if (was && broken) {
    std::erase_if(L.hits, [](const Hit& h) { return h.shape == HitShape::kSprite && h.anim == rise::kAnim; });
    if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin rise broken off at {:.2f} s", from);
  }
  if (L.rise.wait > 0.0f && harmony::testbot::Active()) {  // the leap, and the fall after it
    REXLOG_INFO("[test] sorin rise {:.3f} s step {} state {} feet {:.1f} still {}", rise::kTune.cooldown - L.rise.wait, static_cast<int>(now),
                U32(dll + kStateOff), F32(player + kFeetOff + 4u), still);
  }
  const uint32_t phys = U32(dll + kPhysicsOff);
  if (now == Do::kNothing || !Ok(phys)) return;
  PutF32(phys + kPhysVx, 0.0f);
  PutU32(dll + kFacingLeftOff, L.rise.dir < 0 ? 1u : 0u);  // the slash is on this side
  if ((now == Do::kStand || now == Do::kLaunch) && !still) {
    if (const float go = rise::SlideAt(L.rise.t) - rise::SlideAt(from); go > 0.0f) Shove(ctx, base, player, go * L.rise_slide / rise::kTune.slide * static_cast<float>(L.rise.dir));
  }
  if (now == Do::kStand && !grounded) PutF32(phys + kPhysVy, 0.0f);
  if (now == Do::kLaunch) {
    L.rise_feet = F32(player + kFeetOff + 4u);
    if (grounded) {
      PutU32(dll + kNextStateOff, kStateJump);
      PutU32(dll + kNextPoseOff, 0u);
    } else {
      PutF32(phys + kPhysVy, -rise::kTune.speed);
    }
  } else if (now == Do::kFly || now == Do::kLetGo) {
    PutF32(phys + kPhysVy, now == Do::kFly ? -rise::kTune.speed : -rise::kTune.carry);
  }
}

static void StartUltimate(PPCContext& ctx, uint8_t* base, uint32_t player, const Weapon& w, int dir) {
  L.focus.bright = std::max(L.focus.bright - ultimate::kTune.cost, 0);
  L.draw.Cancel();
  L.far.Cancel();
  L.kept = {};
  L.ult.Start(L.x, L.y);
  Hit h;
  h.box = ultimate::Area(L.x, L.y);
  AddBeats(h, 0.0f, w.atk, ultimate::kTune.power, {}, ultimate::kBeats);  // awakened: focus.Power() counts it in
  Show(ctx, base, Fx::kUltimate, L.x, L.y, L.x, L.y, dir, ultimate::kWait);
  Count(&Shared::n_ults);
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate starts at ({:.0f}, {:.0f}), atk {:.1f}", L.x, L.y, w.atk);
}

// One step of it. `broken`: a partner's dual crush, a cutscene or a hit he could not stop took over, so nothing more
// of it happens. Before the burst its diamonds come back and the form goes on (ultimate::BreakOff).
static void StepUltimate(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, int dir, bool grounded, bool broken, float dt) {
  if (broken) {
    const float at = L.ult.t;
    const bool back = ultimate::BreakOff(L.ult, L.focus);
    REXLOG_INFO("[sorin] ultimate broken off at {:.2f} s ({})", at, back ? "diamonds given back, still awakened" : "form over");
    if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate broken off at {:.2f} s back {}", at, back ? 1 : 0);
    L.hits.clear();
    g_ult_age.store(-1.0f, std::memory_order_relaxed);
    if (Pose* p = PoseOf(player, false)) p->Stop();
    BackToGame(player);
    std::lock_guard lock(S().mutex);
    std::erase_if(S().fx, [](const FxItem& f) { return f.kind == Fx::kUltimate && !f.other; });
    return;
  }
  if (const uint32_t phys = U32(dll + kPhysicsOff); Ok(phys)) {  // he stops where he is, in the air too
    PutF32(phys + kPhysVx, 0.0f);
    if (!grounded) PutF32(phys + kPhysVy, 0.0f);
  }
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate at {:.2f} s feet {:.1f} {}", L.ult.t, F32(player + kFeetOff + 4u), grounded ? "ground" : "air");
  const auto now = L.ult.Advance(dt);
  if (now.pose && now.pose != ultimate::kWait) {
    PlayPose(player, now.pose);
    Send(Fx::kFlip, L.x, L.y, L.x, L.y, dir, 0, now.pose);
  }
  if (now.burst) L.focus.End();
  g_ult_age.store(L.ult.on ? L.ult.t : -1.0f, std::memory_order_relaxed);
  if (now.over && harmony::testbot::Active()) REXLOG_INFO("[test] sorin ultimate over");
}

bool HitSoundIsOurs() {
  return harmony::weapon_sound::Ready(harmony::weapon_sound::kSorinUltimate) &&
         SteadyMs() - g_ult_hit_ms.load(std::memory_order_relaxed) < 80;
}

void UltimateShake(float* x, float* y) {
  const float t = g_ult_age.load(std::memory_order_relaxed);
  if (t < 0.0f) return;
  const ultimate::Kick k = ultimate::KickAt(t);
  *x += k.x;
  *y += k.y;
}

void AfterPlayerStep(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t dll, bool is_local,
                     float dt) {
  if (!player || !dll || !REX_KERNEL_MEMORY()) return;
  harmony::sorin_sound::OnPlayer(player, IsSorin(player), is_local, harmony::party_scale::SlotOf(base, player),
                                 F32(player + kCentreOff), F32(player + kCentreOff + 4u), dt);
  if (!IsSorin(player)) {
    if (is_local) {
      g_local_sorin.store(false, std::memory_order_relaxed);
      SnapshotView();
      AgeEffects(dt);
      PlayRemoteSounds(ctx, base);
    }
    return;
  }
  const int dir = U32(dll + kFacingLeftOff) == 1u ? -1 : 1;
  if (HasOwnAnims(player)) PoseOf(player, true);
  TracePose(base, player, dt);
  const float cx = F32(player + kCentreOff), cy = F32(player + kCentreOff + 4u);
  if (!is_local) {
    if (std::isfinite(dt) && dt > 0.0f && dt < 0.25f) {
      StepPose(player, dll, dt);
      GuardFriend(player, dt);
    }
    PoseFriend(base, player, dll);
    TraceDive(base, player, dll, dt);
    harmony::sorin_sound::OnLasting(player, false,
                                    {FriendState(base, player, &RemoteState::blades), FriendAwake(base, player),
                                     FriendState(base, player, &RemoteState::taunt)}, cx, cy, dt);
    WatchSwing(player, dir, ReadWeapon(ctx, base, player));
    std::lock_guard lock(S().mutex);
    if (S().remote_bodies.size() > 16) S().remote_bodies.clear();
    S().remote_bodies[player] = {ImVec2(cx, cy), Clock::now()};
    S().slot_bodies[harmony::party_scale::SlotOf(base, player)] = {ImVec2(cx, cy), Clock::now()};
    S().slot_drop[harmony::party_scale::SlotOf(base, player)] = cy - F32(player + kFeetOff + 4u);
    return;
  }
  SnapshotView();
  AgeEffects(dt);
  PlayRemoteSounds(ctx, base);
  if (L.player != player) ResetLocal(player);
  const bool in_stage = harmony::stage_flow::IsInStage();
  g_local_sorin.store(in_stage, std::memory_order_relaxed);
  if (const float still = g_test_freeze.exchange(0.0f); still > 0.0f) {
    REXLOG_INFO("[test] the game stands still for {:.1f} s", still);
    std::this_thread::sleep_for(std::chrono::duration<float>(std::min(still, 10.0f)));
  }
  if (!std::isfinite(dt) || dt <= 0.0f || dt > 0.25f) return;
  if (const int f = g_test_focus.exchange(-1); f >= 0 && !L.focus.awake) L.focus.pips = std::min(f, kTune.focus_max);
  if (const int b = g_test_bright.exchange(-1); b >= 0 && L.focus.awake) L.focus.bright = std::min(b, kTune.focus_max);

  const uint32_t opd = U32(player + kOpdOff);
  const bool down = opd != 0u && opd == U32(player + kSkeletonOpdOff);
  if (!in_stage || down) {  // his powers and focus end when he falls
    ResetLocal(player);
    g_ult_age.store(-1.0f, std::memory_order_relaxed);
    std::lock_guard lock(S().mutex);
    std::erase_if(S().fx, [](const FxItem& f) { return f.kind == Fx::kUltimate && !f.other; });
    S().show = S().awake = S().blades = S().taunt = false;
    S().pips = S().bright = 0;
    return;
  }
  L.x = cx;
  L.y = cy;
  L.dt = dt;
  if (U32(player + kIdOff) == kSorinId) sorin_skills::AddXp(ctx, base, U32(player + kHandleOff));  // not a test's stand-in
  // His dive kick hit: he flips off it. Not while he sheathes: the glint at the sheath must stay readable.
  if (StepPose(player, dll, dt) && !L.draw.charging && HasOwnAnims(player)) {
    PlayPose(player, kDiveBounce);
    Send(Fx::kFlip, cx, cy, cx, cy, dir, 0, kDiveBounce);
  }
  TraceDive(base, player, dll, dt);
  const uint32_t state = U32(dll + kStateOff);
  const PoseSlot* shown = SlotOf(player);
  const int game_anim = shown ? static_cast<int>(shown->game_anim) : 0;
  const Stance body = StanceOf(game_anim);
  const bool grounded = U32(dll + kGroundOff) == 1u && body != Stance::kAir;
  const bool crouching = grounded && (body == Stance::kCrouch || U32(player + kAnimOff) == kLogicalCrouch);
  const bool rests = state == kStateIdle || game_anim == kGameTaunt;  // his standing poses may show
  const bool hurt = state >= kHurtFirst && state <= kHurtLast;
  const bool scripted = U8(player + kScriptedOff) != 0u;
  const bool hit_stop = U32(player + kFrozenOff) != 0u;  // the pause when a swing lands
  const bool dives = state == kStateDive || U32(dll + kNextStateOff) == kStateDive;  // the game allows no attack in it
  if (grounded && !L.rise.on) L.rose = false;
  StepRise(ctx, base, player, dll, grounded, hit_stop, hurt || scripted || dives, dt);
  const bool can_act = !hurt && !scripted && !dives && L.dash_left <= 0.0f && !L.ult.on && !L.rise.on;
  const bool may_charge = !hurt && !scripted && !L.ult.on;  // in every move of his
  L.since_hit = std::min(L.since_hit + dt, 99.0f);
  L.since_catch = std::min(L.since_catch + dt, 99.0f);
  // The stagger of a hit shows one step after it: a skill started in between would be thrown away, so it waits.
  const bool may_start = can_act && L.since_hit > kStaggerComes;
  // A flinch that took no HP (a hit the game turned away) leaves the draw charging; a real hit has
  // already stopped it in AfterTakeDamage.
  if (HurtStopsDraw(hurt, L.since_hit) || scripted) {
    if (L.draw.charging) REXLOG_INFO("[sorin] draw stopped: {}", scripted ? "scripted (dual crush or a cutscene)" : "hurt");
    L.draw.Cancel();
    L.far.Cancel();
  }
  if (hurt || scripted) {
    L.dive = {};
    L.kept = {};
  }
  // Another move or a hurt state ends the stance, as if it caught nothing. Letting go of Down, landing or falling does not.
  if (L.counter.Guarding() && !can_act) L.counter.Cancel();
  if (L.counter.Step(dt) == harmony::sorin::counter::Event::kWhiff && harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin counter whiff");
  }
  if (L.ult.on) StepUltimate(ctx, base, player, dll, dir, grounded, hurt || scripted, dt);
  L.leave.Step(dt);
  L.walks = grounded && !crouching && can_act && !IsSwing(game_anim) && state != kStateSlide;
  L.swing_age = grounded && !crouching && can_act && state == kStateSwing && IsSwing(game_anim) && shown ? shown->swing_age : -1.0f;
  if (L.swing_age >= 0.0f && HasOwnAnims(player)) {
    L.swing_length = static_cast<float>(ForSteps(player, game_anim, [](int, int, uint32_t) {})) / 60.0f;
  }
  TraceStep(player, dll, dt, state, hit_stop, scripted);
  TraceMotions(dll);
  L.far_wait = std::max(0.0f, L.far_wait - dt);
  L.dash_wait = std::max(0.0f, L.dash_wait - dt);
  L.focus.Step(dt);
  if ((L.chain_left -= dt) <= 0.0f && !L.draw.charging) L.chain = 0;

  const Weapon w = ReadWeapon(ctx, base, player);
  L.dir = dir;
  L.sword = w.sword;
  L.weapon = w.id;
  WatchSwing(player, dir, w);
  std::erase_if(L.sparked, [&](auto& kv) { return (kv.second -= dt) <= 0.0f; });
  const auto spend = [&](float cost) {
    if (PlayerMp(ctx, base, dll) < cost) {
      PlayAt(ctx, base, kSeNo, cx, cy);
      return false;
    }
    AddMp(ctx, base, player, -cost);
    return true;
  };

  // The stance is on screen exactly as long as it catches: a skill that takes its place ends it, on his friends' screens too.
  const auto leave_stance = [&] {
    if (!L.counter.Guarding()) return;
    L.counter.Cancel();
    Send(Fx::kGuard, cx, cy, cx, 0.001f, dir, 0, grounded ? kCounterStand : kCounterAir);
    if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin counter stance left for a skill");
  };

  // Charging goes on in every move; what is let go comes out when the move allows it. His counter has to be over too:
  // the stance would guard the draw, and the draw would cover its two slashes.
  const bool counters = L.counter.Guarding() || L.counter.strike ||
                        (shown && shown->pose.id == kCounterCut && shown->pose.t < static_cast<float>(FindAnim(kCounterCut)->free));
  const bool lets = can_act && !counters;

  // Quickdraw
  const bool sheathes = L.attack_pressed || (L.attack_held && !L.draw.charging);  // still held after a dash or a hit
  DrawResult d = L.dive.Step(
      dives, state == kStateJump,
      L.draw.Step(sheathes && may_charge, L.attack_held, dt, w.traits, L.focus.awake),
      L.draw, w.traits, L.focus.awake, dt);
  // Counter: a hit caught in the stance is answered now by two slashes that count as a perfect draw and cost nothing.
  const bool countered = L.counter.TakeStrike();
  const DrawResult let_go = d;
  d = L.kept.Step(d, lets, L.draw);
  if (harmony::testbot::Active() && d != let_go) {
    REXLOG_INFO("[test] sorin draw {} {}: dash {:.2f} rise {} counter {}", static_cast<int>(std::max(d, let_go)),
                d == DrawResult::kNone ? "waits" : "comes out", L.dash_left, L.rise.on, counters);
  }
  if (harmony::testbot::Active() && ((L.draw.charging && sheathes && may_charge) || (L.sub_pressed && !L.up && may_charge))) {
    REXLOG_INFO("[test] sorin charge starts: {} dash {:.2f} rise {} counter {} pose {}", L.sub_pressed ? "Y" : "X", L.dash_left, L.rise.on,
                counters, shown ? shown->pose.id : 0);
  }
  if (countered) {
    d = DrawResult::kPerfect;
    if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin counter strike crouching {} can_act {}", crouching, can_act);
  }
  if (d == DrawResult::kReady) {
    if (!harmony::sorin_sound::Play(harmony::weapon_sound::kSorinReady, player, cx, cy)) PlayAt(ctx, base, kSeReady, cx, cy);
    if (grounded && !crouching && rests && !(shown && KeepsMove(shown->pose.id))) PlayPose(player, 106);  // the hilt flashes
  } else if (d != DrawResult::kNone && can_act) {
    const bool perfect = d == DrawResult::kPerfect;
    int aim = dir;  // his answer goes to what hit him, also behind him
    if (countered) {
      aim = CounterAim(cx, cy, dir);
      if (aim != dir) PutU32(dll + kFacingLeftOff, aim < 0 ? 1u : 0u);
      L.dir = aim;
    }
    const float reach = (perfect ? kTune.draw_perfect_reach : kTune.draw_reach) * w.traits.reach;
    int anim = !grounded ? (perfect ? kPerfectAir : 112) : crouching ? (perfect ? kPerfectCrouch : 114) : kPerfectStand;
    if (anim == kPerfectStand && !perfect) {
      anim = kCutChain[L.chain];
      L.chain = (L.chain + 1) % static_cast<int>(std::size(kCutChain));
      L.chain_left = kChainTime;
    }
    const bool two = countered;  // his counter: two slashes, no flying edge
    const bool nine = two && Nine(sorin_skills::kCounter);
    if (two) anim = kCounterCut;
    Hit h;  // the slash his sprite draws, then its edge flying on; one attack, so one hit per enemy
    if (HasOwnAnims(player)) {
      h.shape = HitShape::kSprite;
      h.anim = anim;
      h.left = 1.0f;
    } else {
      h.box = AheadRect(cx, cy, aim, 74.0f, 44.0f);
      h.left = 0.10f;
    }
    h.strong = perfect;
    h.cut = perfect ? 1 : 0;
    if (countered) h.skill = sorin_skills::kCounter;
    const float perfect_power =
        kTune.draw_perfect_power * L.focus.PerfectPower() * (countered ? harmony::sorin::counter::kTune.power : 1.0f);
    h.damage = SkillDamage(h.skill, w.atk, perfect ? perfect_power * kPerfectBeats[0].share : kTune.draw_power, w.traits);
    h.attack_id = NewAttackId();
    if (!two) L.hits.push_back(h);
    h.shape = HitShape::kWave;
    h.x = cx;
    h.y = WaveMid(cy, perfect);
    h.dir = aim;
    h.reach = reach;
    h.left = kTune.wave_delay + kTune.wave_time;
    if (!two) L.hits.push_back(h);
    if (perfect) {
      Hit e;
      e.box = two ? harmony::sorin::CounterRect(cx, h.y, aim, reach) : EchoRect(cx, h.y, aim, reach);
      e.cut = 1;  // AddBeats counts on from the draw itself
      e.skill = h.skill;
      AddBeats(e, 0.0f, w.atk, perfect_power, w.traits,
               two ? level9::Counter(nine) : std::span<const Beat>(kPerfectBeats).subspan(1));
      if (!countered || harmony::sorin::counter::kTune.focus) {
        const bool was_full = L.focus.bright >= ultimate::kTune.cost;
        L.focus.OnPerfect();
        if (!was_full && L.focus.bright >= ultimate::kTune.cost) {
          harmony::sorin_sound::Play(harmony::weapon_sound::kSorinUltReady, player, cx, cy);
        }
      }
      const float back = w.traits.perfect_mp * (L.focus.awake ? kTune.awake_perfect_mp : 1.0f);
      if (back > 0.0f && (!countered || harmony::sorin::counter::kTune.mp_back)) {
        AddMp(ctx, base, player, back);
      }
    }
    Show(ctx, base, perfect ? Fx::kPerfect : Fx::kDraw, cx, cy, cx + aim * reach, cy, aim, anim, 0, 0.0f, nine);
    if (anim == kPerfectStand && HasOwnAnims(player)) {  // every second perfect draw ends in a spinning sheathe
      if (L.turn_sheathe) PoseOf(player, true)->follow = 132;
      L.turn_sheathe = !L.turn_sheathe;
    }
    Count(perfect ? &Shared::n_perfect : &Shared::n_draw);
    harmony::achievements::OnSorinDraw(perfect);
    if (perfect) L.landed = false;
  }

  // Y: distant cut (held: a big one), Up + Y or RB: blades. Where the skill page shows them: kSlotSkill in sorin_skills_core.h.
  if (L.rb_pressed || (L.sub_pressed && L.up)) L.sub.Press(true);
  if (!hurt && !scripted) {
    switch (L.far.Step(L.sub_pressed && !L.up, L.sub_held, dt)) {
      case FarResult::kReady:
        if (!harmony::sorin_sound::Play(harmony::weapon_sound::kSorinReady, player, cx, cy)) PlayAt(ctx, base, kSeReady, cx, cy);
        break;
      case FarResult::kQuick:
      case FarResult::kBig:
        L.far_big = L.far.held >= kTune.far_charge;
        L.far_lead = std::min(L.far.held, kTune.far_lead);
        L.sub.Press(false);
        L.sub.keeps = L.far.held >= kTune.input_buffer;
        break;
      default: break;
    }
  }
  if (L.skill_pressed && harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin B pressed: up {} side {} down {} {} pause {} state {} anim {} can_act {} age {:.2f}", L.up, L.side, L.down,
                grounded ? "ground" : "air", hit_stop, state, game_anim, can_act, L.skill.Waits() ? L.skill.age : -1.0f);
  }
  if (L.skill_pressed) L.skill.Press(L.up, L.side, L.down, !grounded);
  L.skill.See(L.up, L.side, L.down);
  if (L.sub.Waits() && (L.sub.keeps ? lets && may_start : may_start)) {
    if (L.sub.up) {
      L.sub.Use();
      if (L.blades) {
        leave_stance();
        FireBlades(ctx, base, cx, cy, dir, w.atk, true);
      } else if (spend(kTune.blade_mp)) {
        leave_stance();
        L.blades = true;
        L.blade_age = 0.0f;
        L.blade_id = NewAttackId();
        L.blade_count = level9::Blades(Nine(sorin_skills::kBlades));
        L.next_id += static_cast<uint32_t>(L.blade_count);
        if (!harmony::sorin_sound::Play(harmony::weapon_sound::kSorinBlades, player, cx, cy)) PlayAt(ctx, base, kSeBlades, cx, cy);
        PlayPose(player, 119);
        Count(&Shared::n_blades);
      }
    } else if (L.far_big &= PlayerMp(ctx, base, dll) >= kTune.far_big_mp;  // too little MP left: the quick one
               L.far_wait <= 0.0f && L.sub.Use() && spend(L.far_big ? kTune.far_big_mp : kTune.far_mp)) {
      leave_stance();
      const bool big = L.far_big, nine = Nine(sorin_skills::kDistant);
      const float width = big ? kTune.far_big_width : kTune.far_width, lead = big ? 0.0f : L.far_lead;
      float tx = cx + dir * kTune.far_default, ty = cy;
      const bool aimed = FindTarget(cx, cy, dir, false, &tx, &ty);
      if ((tx - cx) * dir < kTune.far_open) tx = cx + dir * kTune.far_open;
      if (harmony::testbot::Active()) {
        REXLOG_INFO("[test] sorin far target {} at ({:.0f}, {:.0f}) from ({:.0f}, {:.0f}) dir {}", aimed, tx, ty,
                    cx, cy, dir);
        std::lock_guard lock(S().mutex);
        for (const auto& [obj, e] : S().enemies) {
          if (Clock::now() - e.at > std::chrono::milliseconds(150) || std::fabs(e.x - cx) > 900.0f) continue;
          REXLOG_INFO("[test] sorin candidate {:#x} hp {:.0f} at ({:.0f}, {:.0f})", obj, e.hp, e.x, e.y);
        }
      }
      Hit h;
      h.skill = sorin_skills::kDistant;
      h.box = CentredRect(tx, ty, width, big ? kTune.far_big_height : kTune.far_height);
      if (big) AddBeats(h, kTune.far_delay, w.atk, kTune.far_big_power, {}, level9::Far(nine, true));
      else AddBeats(h, kTune.far_delay - lead, w.atk, kTune.far_power, {}, level9::Far(nine, false));
      L.far_wait = big ? kTune.far_big_cooldown : kTune.far_cooldown;
      Show(ctx, base, Fx::kFar, tx - width * 0.5f, ty, tx + width * 0.5f, ty, dir, (L.turn_far = !L.turn_far) ? 118 : 133, 0,
           lead, nine);
      Count(big ? &Shared::n_big : &Shared::n_far);
    }
  }

  // B: dash cut, awakened form, ultimate or counter (SkillPress)
  if (L.skill.Waits() && may_start) {
    using What = SkillPress::What;
    What what = L.skill.Which();
    const bool form = L.focus.CanAwaken() || (L.focus.awake && L.focus.bright >= ultimate::kTune.cost);
    if (harmony::sorin_counter::On()) {
      if (crouching && (what == What::kWait || what == What::kPlain)) what = What::kDown;
    } else if (what == What::kDown) {
      what = What::kDash;
    }
    if (L.skill.air && what == What::kPlain && !form) what = What::kDash;
    const auto refuse = [&] {
      L.skill.Use();
      PlayAt(ctx, base, kSeNo, cx, cy);
    };
    const auto used = [&](const char* name) {
      if (harmony::testbot::Active()) {
        REXLOG_INFO("[test] sorin B is {} after {:.3f} s, pressed {} now {} state {} anim {}", name, L.skill.age, L.skill.air ? "air" : "ground",
                    grounded ? "ground" : "air", state, game_anim);
      }
      return L.skill.Use();
    };
    switch (what) {
      case What::kWait: break;
      case What::kDown: {
        const float mp = harmony::sorin::counter::kTune.stance_mp;
        if (!L.counter.Ready()) {
          if (L.skill.left <= dt) refuse();
        } else if (used("counter") && (mp <= 0.0f || spend(mp))) {
          const float test = g_test_window.load(std::memory_order_relaxed);
          L.counter.Start(test > 0.0f ? test : harmony::sorin_counter::Window());
          PlayPose(player, grounded ? kCounterStand : kCounterAir);
          Send(Fx::kGuard, cx, cy, cx, L.counter.guard, dir, 0, grounded ? kCounterStand : kCounterAir);
          if (!harmony::sorin_sound::Play(harmony::weapon_sound::kSorinReady, player, cx, cy)) PlayAt(ctx, base, kSeReady, cx, cy);
          if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin counter stance {:.2f} s", L.counter.guard);
        }
        break;
      }
      case What::kUp:
        if (L.rose && !grounded) refuse();  // one each time he leaves the ground, so he can't climb with it
        else if (state != kStateSlide && L.rise.Ready() && used("rise") && spend(rise::kTune.mp)) StartRise(ctx, base, w, dir);
        break;
      case What::kPlain: {
        const bool twice = L.skill.twice;
        used("plain");
        if (L.focus.awake && L.focus.bright >= ultimate::kTune.cost) {
          StartUltimate(ctx, base, player, w, dir);
        } else if (L.focus.awake) {
          if (L.leave.Press() || twice) {
            L.leave = {};
            leave_stance();
            L.focus.End();
            PlayPose(player, 123);
          } else {
            PlayAt(ctx, base, kSeNo, cx, cy);  // not enough bright diamonds yet
          }
        } else if (L.focus.Awaken()) {
          leave_stance();
          if (Nine(sorin_skills::kAwaken)) L.focus.bright = level9::kAwakenBright;
          Show(ctx, base, Fx::kAwaken, cx, cy, cx, cy, dir, 121);
          Count(&Shared::n_awake);
        } else {
          PlayAt(ctx, base, kSeNo, cx, cy);
        }
        break;
      }
      case What::kDash:
        if (L.dash_wait <= 0.0f && used("dash") && spend(kTune.dash_mp)) {
          L.dash_left = kTune.dash_time;
          L.dash_dir = L.skill.side ? L.skill.side : dir;  // to the side held with the button, even if he has not turned yet
          PutU32(dll + kFacingLeftOff, L.dash_dir < 0 ? 1u : 0u);
          L.dash_from = cx;
          L.dash_wait = kTune.dash_cooldown;
          PlayPose(player, 116);
        }
        break;
    }
  }
  if (const uint32_t phys = U32(dll + kPhysicsOff); Ok(phys) && can_act) {
    // He stands still in the stance; answering in the air he falls slowly, so the slashes stay with him.
    if (L.counter.Guarding() && grounded && state != kStateSlide) PutF32(phys + kPhysVx, 0.0f);
    if (counters && !L.counter.Guarding() && !grounded) PutF32(phys + kPhysVy, std::min(F32(phys + kPhysVy), kCounterFall));
  }
  if (!L.sub.keeps || lets || !may_charge) L.sub.Step(dt);
  L.skill.Step(dt);
  const bool still = grounded && !crouching && can_act && rests && !L.draw.charging && !L.attack_held && !L.far.charging;
  L.up_time = L.up && still && !L.attack_pressed && !L.sub_pressed && !L.skill_pressed && !L.rb_pressed ? L.up_time + dt : 0.0f;
  L.attack_pressed = L.sub_pressed = L.skill_pressed = L.rb_pressed = false;

  if (L.dash_left > 0.0f && (!hit_stop || dives)) {
    const uint32_t phys = U32(dll + kPhysicsOff);
    const float step = dives ? 0.0f : std::min(dt, L.dash_left);
    L.dash_left -= dt;
    if (dives) {  // a dive kick ends the dash: stopping him now would leave him hanging in the air
      L.dash_left = 0.0f;
    } else if (Ok(phys) && !hurt && !scripted) {
      Shove(ctx, base, player, L.dash_dir * kTune.dash_speed * step);
      if (state != kStateSlide) PutF32(phys + kPhysVx, 0.0f);  // a slide gets its speed once, at its start
      PutF32(phys + kPhysVy, 0.0f);
    } else {
      L.dash_left = 0.0f;
    }
    if (L.dash_left <= 0.0f) {
      const float to = cx + L.dash_dir * kTune.dash_speed * step;
      const bool nine = Nine(sorin_skills::kDash);
      Hit h;
      h.skill = sorin_skills::kDash;
      h.box = {std::min(L.dash_from, to) - kTune.dash_past, cy - kTune.dash_height * 0.5f,
               std::max(L.dash_from, to) + kTune.dash_past, cy + kTune.dash_height * 0.5f};
      AddBeats(h, kTune.dash_delay, w.atk, kTune.dash_power, {}, level9::Dash(nine));
      Show(ctx, base, Fx::kDash, L.dash_from, cy, to, cy, L.dash_dir,
           dives ? 0 : (L.turn_dash = !L.turn_dash) ? 117 : 134, 0, 0.0f, nine);
      Count(&Shared::n_dash);
      std::lock_guard lock(S().mutex);
      S().dash_moved = std::fabs(cx - L.dash_from);
    }
  }

  // Standing poses: sheathed while charging, face in his palm while he taunts, burning while awakened.
  bool taunt = false;
  if (HasOwnAnims(player)) {
    Pose* pose = PoseOf(player, true);
    const bool stance = ((L.draw.charging && L.draw.held > 0.2f) || (L.far.charging && L.far.held > 0.2f)) && !IsSwing(game_anim) && !dives && state != kStateSlide;
    int want = 0;
    if (L.ult.on) want = L.ult.t < ultimate::kTune.burst ? ultimate::kWait : 0;
    else if (L.counter.Guarding()) want = grounded ? kCounterStand : kCounterAir;  // as long as it catches
    else if (stance && crouching) want = 113;
    else if (stance && !grounded) want = 111;
    else if (stance && rests) want = L.draw.ready || L.far.ready ? 131 : 105;
    else if (L.up_time >= kTauntWait) want = pose->id == kTauntAnim ? kTauntAnim : kTauntUp;
    else if (L.focus.awake && rests) want = 122;
    const Anim* now_playing = FindAnim(pose->id);
    const bool standing_pose = now_playing && ((now_playing->loop && pose->id != 116) || pose->id == kTauntUp);
    const bool lowers = pose->id == kTauntDown && want != 122;  // a charge or another taunt doesn't wait for his hand
    if (IsCounterStance(pose->id) && !L.counter.Guarding() && can_act) {  // nothing came
      EndCounterStance(pose, "him");
    } else if (IsTaunt(pose->id) && rests && grounded && !crouching && (!want || want == 122)) {
      LowerHand(pose);
    } else if (want && (pose->id == 0 || standing_pose || lowers || pose->id == kDiveBounce) && pose->id != want) {
      pose->Play(want);
    } else if (!want && standing_pose) {
      pose->Stop();
      BackToGame(player);
    }
    taunt = IsTaunt(pose->id);
  }

  if (L.blades) {
    L.blade_age += dt;
    if (L.blade_age >= kTune.blade_time) FireBlades(ctx, base, cx, cy, dir, w.atk, false);
  }
  if (L.focus.awake && !L.ult.on) {
    L.mp_debt += kTune.awake_mp_per_s * sorin_skills::Drain(sorin_skills::Level(sorin_skills::kAwaken)) * dt;
    if (L.mp_debt >= 1.0f) {
      const float whole = std::floor(L.mp_debt);
      L.mp_debt -= whole;
      if (PlayerMp(ctx, base, dll) < whole) {
        L.focus.End();
      } else {
        AddMp(ctx, base, player, -whole);
      }
    }
  }

  harmony::sorin_sound::OnLasting(player, true, {L.blades, L.focus.awake, taunt}, cx, cy, dt);

  // Friends see the lasting effects (blades, aura, taunt, the glint of a full charge) from a small state packet, 10 times a second.
  const bool glints = L.draw.ready || L.far.ready;
  const bool live = L.blades || L.focus.awake || taunt || glints;
  L.state_send -= dt;
  if ((live && L.state_send <= 0.0f) || live != L.state_was_live) {
    L.state_send = 0.1f;
    L.state_was_live = live;
    Send(Fx::kState, cx, cy, L.blade_age, static_cast<float>(harmony::party_scale::SlotOf(base, player)), dir,
         static_cast<uint8_t>((L.blades ? 1 : 0) | (L.focus.awake ? 2 : 0)),
         taunt ? kTauntAnim : !glints ? 0 : !grounded ? 112 : crouching ? 114 : 131, L.blade_count);
  }

  const float mp = harmony::testbot::Active() ? PlayerMp(ctx, base, dll) : 0.0f;
  std::lock_guard lock(S().mutex);
  auto& s = S();
  s.show = true;
  s.mp = mp;
  s.held = L.draw.charging ? L.draw.held : L.far.charging ? L.far.held : 0.0f;
  s.atk = w.atk;
  s.cx = cx;
  s.cy = cy;
  s.feet = F32(player + kFeetOff + 4u);
  s.blades = L.blades;
  s.blade_count = L.blade_count;
  s.blade_age = L.blade_age;
  s.awake = L.focus.awake;
  s.taunt = taunt;
  s.pips = L.focus.pips;
  s.bright = L.focus.bright;
  s.sword = L.sword;
  s.ready = L.draw.ready || L.far.ready;
  s.stance = !grounded ? 112 : crouching ? 114 : 0;
  s.dir = dir;
  s.charge = L.draw.charging
                 ? std::min(1.0f, L.draw.held / DrawCharge::ChargeTime(w.traits, L.focus.awake))
                 : L.far.charging ? std::min(1.0f, L.far.held / kTune.far_charge) : 0.0f;
  s.at = Clock::now();
}

// Test bed only: the box he can be hit in, as the game built it for this frame (the first handle in
// player +2452: kind, room and index of a collider; its shape at +12), from his feet and facing right.
static void TraceBody(uint32_t player) {
  const uint32_t list = U32(player + 2452u), handle = Ok(list) && U32(player + 2448u) ? U32(list) : 0u;
  const uint32_t world = U32(0x8291D918u), rooms = Ok(world) ? U32(world + 4u) : 0u;
  const uint32_t room = Ok(rooms) && handle ? U32(rooms + ((handle >> 22u) & 0xFFu) * 4u) : 0u;
  if (!Ok(room)) return;
  const uint32_t kind = room + (handle >> 30u == 2u ? 32u : handle >> 30u == 1u ? 48u : 64u);
  const uint32_t begin = U32(kind + 4u), at = begin + (handle & 0x3FFFFFu) * 4u;
  const uint32_t collider = Ok(begin) && at < U32(kind + 8u) ? U32(at) : 0u;
  const uint32_t shape = Ok(collider) ? U32(collider + 12u) : 0u;
  if (!Ok(shape)) return;
  const float fx = F32(player + kFeetOff), fy = F32(player + kFeetOff + 4u);
  Rect r{F32(shape + 8u), F32(shape + 12u), F32(shape + 16u), F32(shape + 20u)};
  {
    std::lock_guard lock(S().mutex);
    S().body = r;
  }
  const PoseSlot* slot = SlotOf(player);
  const int pose = slot ? slot->pose.id : 0, game = slot ? static_cast<int>(slot->game_anim) : 0;
  const int box[4] = {static_cast<int>(std::lround(L.dir > 0 ? r.x0 - fx : fx - r.x1)), static_cast<int>(std::lround(r.y0 - fy)),
                      static_cast<int>(std::lround(L.dir > 0 ? r.x1 - fx : fx - r.x0)), static_cast<int>(std::lround(r.y1 - fy))};
  static int last[6] = {};
  const int now[6] = {pose, pose ? 0 : game, box[0], box[1], box[2], box[3]};
  if (std::equal(now, now + 6, last)) return;
  std::copy(now, now + 6, last);
  REXLOG_INFO("[test] sorin body pose {} game {} box {} {} {} {}", pose, game, box[0], box[1], box[2], box[3]);
}

void AfterHitboxes(PPCContext& ctx, uint8_t* base, uint32_t player) {
  if (!player || player != L.player) return;
  L.live.clear();
  L.cut.boxes.clear();
  L.perfect.clear();
  if (!IsSorin(player) || !IsLocal(player)) return;
  if (harmony::testbot::Active()) TraceBody(player);
  if (L.hits.empty() && !L.blades) {
    std::lock_guard lock(S().mutex);
    S().boxes.clear();
    return;
  }
  const float dt = L.dt;
  const Weapon w = ReadWeapon(ctx, base, player);
  const auto add = [&](const Hit& h, const Rect& box) {
    AddBox(ctx, base, player, h, box, w.flags);
    L.live.push_back({box, h.strong, h.skill});
    if (h.cut) {
      L.perfect.push_back(box);
      // The end of one cut may share a frame with the start of the next: only ever go on to a newer one.
      const uint32_t on = (h.attack_id - L.cut.attack_id) & 0xFFFu;  // NewAttackId() wraps
      if ((on > 0u && on < 0x800u) || !L.cut.cut) L.cut = {h.attack_id, h.cut};
      if (h.attack_id == L.cut.attack_id) L.cut.boxes.push_back(box);
    }
  };
  std::vector<Rect> sprite;
  for (auto& h : L.hits) {
    if (h.delay > 0.0f) {
      h.delay -= dt;
      continue;
    }
    h.left -= dt;
    if (h.shape == HitShape::kSprite) {
      const Pose* p = PoseOf(player, false);
      if (!p || p->id != h.anim || !HasOwnAnims(player)) {  // the cut was broken off or is over
        if (harmony::testbot::Active() && h.anim == rise::kAnim) REXLOG_INFO("[test] sorin rise cut from {} dropped at {}, pose {}", h.tick, p ? p->t : -1.0f, p ? p->id : -1);
        h.left = 0.0f;
        continue;
      }
      const int now = static_cast<int>(p->t);
      sprite.clear();
      if (now <= h.tick) continue;  // not its turn yet, or he waits in the pause of a hit
      SpriteBoxes(player, h.anim, h.tick, std::min(now, h.until - 1), L.dir, &sprite);
      h.tick = now;
      if (now >= h.until) h.left = 0.0f;
      for (Rect r : sprite) {
        // The boxes reach back over the way he slid in, but only a little behind the place he began at.
        if (h.anim == rise::kAnim) (h.dir > 0 ? r.x0 : r.x1) = h.dir > 0 ? std::max(r.x0, L.rise_x - rise::kReachBack) : std::min(r.x1, L.rise_x + rise::kReachBack);
        if (harmony::testbot::Active() && h.anim == rise::kAnim) REXLOG_INFO("[test] sorin rise box tick {}: {:.0f} {:.0f} {:.0f} {:.0f}", now, r.x0, r.y0, r.x1, r.y1);
        add(h, r);
      }
    } else if (h.shape == HitShape::kWave) {
      const float prev = h.age;
      h.age += dt;
      if (const Wave v = WaveAt(h.age, prev, h.reach, h.strong); v.live) {
        add(h, WaveRect(v, h.x, h.y, h.dir, h.strong));
      }
    } else {
      add(h, h.box);
      h.box.x0 += h.vx * dt;
      h.box.x1 += h.vx * dt;
      h.box.y0 += h.vy * dt;
      h.box.y1 += h.vy * dt;
    }
  }
  // An echo is as long as its whole way at once, so what it hits it hits right away: nothing by its third frame is a
  // miss. (The first cut needs none of this: the swing itself is in the sound of the draw.)
  if (L.cut.cut > 1 && !L.cut.boxes.empty() && !L.cut.hit && !L.cut.missed && ++L.cut.frames == 3) {
    const Rect& b = L.cut.boxes.back();
    const float x = (b.x0 + b.x1) * 0.5f, y = (b.y0 + b.y1) * 0.5f;
    L.cut.missed = true;
    CutSound(player, x, y, L.cut.cut, false);
    Send(Fx::kMiss, x, y, x, static_cast<float>(L.cut.cut), L.dir);
  }
  std::erase_if(L.hits, [](const Hit& h) { return h.left <= 0.0f; });
  if (L.blades) {
    const float cx = F32(player + kCentreOff), cy = F32(player + kCentreOff + 4u);
    for (int i = 0; i < L.blade_count; ++i) {
      float bx, by;
      BladePos(cx, cy, L.blade_age, i, &bx, &by, L.blade_count);
      Hit h;
      h.skill = sorin_skills::kBlades;
      h.rehit = kTune.blade_rehit;
      h.damage = SkillDamage(h.skill, w.atk, kTune.blade_power, {});
      h.attack_id = L.blade_id + static_cast<uint32_t>(i);
      add(h, CentredRect(bx, by, kTune.blade_size, kTune.blade_size));
    }
  }
  std::lock_guard lock(S().mutex);
  S().n_boxes += static_cast<int>(L.live.size());
  S().boxes.clear();
  for (const auto& b : L.live) S().boxes.push_back(b.box);
}

// Sparks where his sword meets the enemy: the point of the cut nearest to the enemy's middle.
void OnLocalHit(uint32_t enemy, float damage) {
  if (!g_local_sorin.load(std::memory_order_relaxed) || !L.player || !Ok(enemy)) return;
  if (harmony::testbot::Active()) {
    const PoseSlot* slot = SlotOf(L.player);
    // +176 DEF, +196 resistance to slashes in %, +544 petrified (DEF gone, damage doubled: sub_82246DF0)
    REXLOG_INFO("[test] sorin landed {:.0f} pose {} game {} boxes {} on {:#x} def {:.1f} resists {} stone {}", damage, slot ? slot->pose.id : 0,
                slot ? slot->game_anim : 0, L.live.size(), enemy, F32(enemy + 176u), static_cast<int16_t>(U16(enemy + 196u)), U8(enemy + 544u));
  }
  const float ex = F32(enemy + kEnemyPosOff), ey = F32(enemy + kEnemyPosOff + 4u);
  if (!std::isfinite(ex) || !std::isfinite(ey)) return;
  if (L.rise.on && L.rise.launched && damage > 0.0f &&
      std::any_of(L.live.begin(), L.live.end(), [](const auto& b) { return b.skill == sorin_skills::kRising; })) {
    const float cap = lift::CapAt(L.rise.t, L.rise_feet - F32(L.player + kFeetOff + 4u));
    if (harmony::sorin_lift::Caught c; harmony::sorin_lift::Catch(enemy, L.rise.t, cap, &c)) {
      Send(Fx::kLift, L.rise.t, cap, c.x, c.y, L.dir, 0, c.number);
    }
  }
  // His achievements: was this a cut of a perfect draw (the same nearness as the cut sound below)?
  const bool on_perfect = std::any_of(L.perfect.begin(), L.perfect.end(), [&](const Rect& b) {
    return std::hypot(ex - std::clamp(ex, b.x0, b.x1), ey - std::clamp(ey, b.y0, b.y1)) < 150.0f;
  });
  const auto now = Clock::now();
  if (L.last_hit.size() > 256) {
    std::erase_if(L.last_hit, [&](const auto& kv) { return now - kv.second.at > std::chrono::seconds(10); });
  }
  L.last_hit[enemy] = {now, on_perfect};
  if (on_perfect) harmony::achievements::OnSorinPerfectHit(enemy);
  if (on_perfect && !L.landed) {
    L.landed = true;
    harmony::achievements::OnSorinPerfectLanded();
  }
  // One sound for each cut of a perfect draw, however many enemies it goes through.
  int cut = 0;
  for (const Rect& b : L.cut.boxes) {
    if (!L.cut.hit && std::hypot(ex - std::clamp(ex, b.x0, b.x1), ey - std::clamp(ey, b.y0, b.y1)) < 150.0f) {
      cut = L.cut.cut;
      L.cut.hit = true;
      CutSound(L.player, std::clamp(ex, b.x0, b.x1), std::clamp(ey, b.y0, b.y1), cut, true);
    }
  }
  if (!L.sparked.emplace(enemy, 0.045f).second && !cut) return;
  Rect best = AheadRect(L.x, L.y, L.dir, 55.0f, 40.0f);  // a normal swing: the game has its box
  bool strong = false;
  float nearest = -1.0f;
  sorin_skills::Skill used = sorin_skills::kNone;
  for (const auto& [box, heavy, skill] : L.live) {
    const float d = std::hypot(ex - std::clamp(ex, box.x0, box.x1), ey - std::clamp(ey, box.y0, box.y1));
    if (nearest >= 0.0f && d >= nearest) continue;
    nearest = d;
    best = box;
    strong = heavy;
    used = d < 150.0f ? skill : sorin_skills::kNone;  // farther: a swing hit, and a skill is out somewhere else
  }
  sorin_skills::CountHit(used);
  if (L.focus.awake) sorin_skills::CountHit(sorin_skills::kAwaken);  // it levels with everything he lands in it
  const float x = std::clamp(ex, best.x0, best.x1), y = std::clamp(ey, best.y0, best.y1);
  if (std::hypot(x - ex, y - ey) > 400.0f) return;
  FxItem f{Fx::kHit, x, y, strong ? 1.6f : 1.0f, 0.0f, L.dir};
  f.sword = L.sword;
  AddFx(f, &Shared::n_sparks);
  Send(Fx::kHit, x, y, f.x1, static_cast<float>(cut), L.dir);  // y1: a friend hears the cut too
}

LastHit LastLocalHitOn(uint32_t enemy) {
  const auto it = L.last_hit.find(enemy);
  if (!g_local_sorin.load(std::memory_order_relaxed) || it == L.last_hit.end()) return {};
  return {std::chrono::duration<float>(Clock::now() - it->second.at).count(), it->second.perfect};
}

uint32_t PoseAnim(uint32_t player, uint32_t anim) {
  if (!player || !REX_KERNEL_MEMORY()) return anim;
  PoseSlot* slot = SlotOf(player);
  if (!slot) return anim;
  if (anim != 0xFFFFFFFFu) slot->game_anim = anim;
  const Pose* p = &slot->pose;
  if (anim != 0xFFFFFFFFu && HasOwnAnims(player)) {
    slot->under.See(static_cast<int>(anim), p->id != 0, static_cast<float>(U32(U32(player + kOpdOff) + kOpdTicks)));
  }
  if (p->id == 0 || !HasOwnAnims(player)) return anim;
  const uint32_t opd = U32(player + kOpdOff);
  uint32_t ticks = static_cast<uint32_t>(std::max(p->t, 0.0f));
  // The game goes on by one tick before it draws. Past the last one that would be the first picture again, for one frame
  // at the end of a move. Not the rising cut: its last tick still hits.
  if (const Anim* a = FindAnim(p->id); a && !a->loop && p->id != rise::kAnim) ticks = std::min(ticks, static_cast<uint32_t>(std::max(a->ticks - 2, 0)));
  PutU32(opd + kOpdTicks, ticks);
  PutF32(opd + kOpdSeconds, static_cast<float>(ticks) / 59.94f);
  return static_cast<uint32_t>(p->id);
}

bool OnlyBodyBox(uint32_t player) { return PoseAnim(player, 0xFFFFFFFFu) != 0xFFFFFFFFu; }

bool IsLocalSorin(uint32_t player) { return player && player == L.player && IsSorin(player) && IsLocal(player); }

bool StandsToCounter(uint32_t player) {  // not in its last steps: the game looks for hits after the stance has run out
  return player && player == L.player && L.counter.guard > 2.0f * L.dt && IsSorin(player) && IsLocal(player);
}

bool OnTakeDamage(uint32_t player, double damage, uint32_t flags, uint32_t owner) {
  if (damage < 0.0 || !player || player != L.player) return false;
  if (!IsSorin(player) || !IsLocal(player)) return false;
  if (L.dash_left > 0.0f) {
    Count(&Shared::n_iframes);
    return true;
  }
  if (L.ult.on || L.rise.Safe()) {
    Count(&Shared::n_iframes);
    return true;
  }
  // Caught from the sheath. Poison at work is no attack to answer, but it can't hurt him during the answer either.
  if (harmony::sorin_counter::On() && (flags != 0u || L.counter.shield > 0.0f) && L.counter.OnHit()) {
    if (L.counter.caught == 1) {
      L.attacker = owner;
      L.since_catch = 0.0f;
    }
    if (harmony::testbot::Active()) {
      REXLOG_INFO("[test] sorin counter caught damage {:.0f} n {} answer {} flags {:#x} shield {:.2f}", damage, L.counter.caught, L.counter.strike,
                  flags, L.counter.shield);
    }
    return true;
  }
  L.hit_pending = damage > 0.0;  // the game may still turn it away: AfterTakeDamage decides
  return false;
}

void AfterTakeDamage(uint32_t player, double damage, float hp_before, float hp_after) {
  if (!player || player != L.player || !std::exchange(L.hit_pending, false)) return;
  if (!HitLanded(damage, hp_before, hp_after)) {
    static int told = 0;  // a few lines, to see what turns hits away
    if (told < 20) {
      ++told;
      REXLOG_INFO("[sorin] hit of {:.0f} took no HP ({:.0f}): draw and focus kept", damage, hp_after);
    }
    return;
  }
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] sorin hurt, HP {:.0f} -> {:.0f}, {:.2f} s after a catch, guard {:.2f}", hp_before, hp_after, L.since_catch, L.counter.guard);
  }
  if (L.draw.charging) REXLOG_INFO("[sorin] draw stopped: hit, HP {:.0f} -> {:.0f}", hp_before, hp_after);
  L.since_hit = 0.0f;
  L.draw.Cancel();
  L.far.Cancel();
  L.kept = {};
  L.focus.OnHurt();
  harmony::achievements::OnSorinHurt();
}

// The palette row he is drawn with (player +88, 0..7 = his outfit): rows 16..23 of c_sorin.col are
// the outfits awakened. Colours a player picked themselves stay.
uint32_t AwakenedRow(uint8_t* base, uint32_t player) {
  const uint32_t row = U16(player + kRowOff);
  if (row > 7u || U32(player + kIdOff) != kSorinId || !harmony::stage_flow::IsInStage()) return row;
  const bool awake = IsLocal(player) ? L.player == player && L.focus.awake : FriendAwake(base, player);
  if (!awake || harmony::extras::OutfitHasCustomColours(kSorinId, static_cast<int>(row))) return row;
  return row + 16u;
}

void Init(const std::filesystem::path& user_data_root, const std::filesystem::path& game_data_root) {
  harmony::sorin_counter::Init(user_data_root);  // a mod_sorin_counter.toml can switch the counter off
  const auto dir = !game_data_root.empty() ? game_data_root : user_data_root.parent_path() / "game" / "assets";
  const auto read = [&](const char* name) {
    std::ifstream in(dir / "data" / "hrmod" / name, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };
  const std::vector<char> b = read("sorin_ghost.bin"), fx = read("sorin_fx.bin");
  std::lock_guard lock(S().mutex);
  const bool fx_ok = harmony::sorin::g_fx_art.Load({reinterpret_cast<const uint8_t*>(fx.data()), fx.size()});
  REXLOG_INFO("[mod] Sorin's effect pictures: {}", fx_ok ? "loaded" : "sorin_fx.bin not found, his skills show only lines and sparks");
  const bool ok = S().ghost_art.Load({reinterpret_cast<const uint8_t*>(b.data()), b.size()});
  REXLOG_INFO("[mod] Sorin's taunt ghost: {}", ok ? "loaded" : "sorin_ghost.bin not found, he taunts without it");
}

bool RiseTime(float* t) {
  *t = L.rise.t;
  return L.rise.on;
}

bool WantsEnemies() { return g_local_sorin.load(std::memory_order_relaxed); }

void OnEnemyUpdate(uint32_t obj) {
  Enemy e;
  e.x = F32(obj + kEnemyPosOff);
  e.y = F32(obj + kEnemyPosOff + 4u);
  e.hp = F32(obj + kEnemyHpOff);
  e.at = Clock::now();
  if (!std::isfinite(e.x) || !std::isfinite(e.y) || !std::isfinite(e.hp)) return;
  std::lock_guard lock(S().mutex);
  auto& all = S().enemies;
  if (all.size() > 256) {
    std::erase_if(all, [&](const auto& kv) { return e.at - kv.second.at > std::chrono::seconds(1); });
  }
  all[obj] = e;
}

void OnNetPacket(uint32_t from_vip, const uint8_t* data, size_t len) {
  if (!data || len < sizeof(SorinPacket)) return;
  SorinPacket p{};
  std::memcpy(&p, data, sizeof(p));
  const uint64_t session = harmony::netplay::sessions::CurrentSessionId();
  if (session == 0u || p.session_id != session || p.kind >= static_cast<uint8_t>(Fx::kCount)) return;
  if (p.chapter != std::clamp(harmony::stage_flow::CurrentStageChapter(), 0, 255)) return;
  const float coords[] = {p.x0, p.y0, p.x1, p.y1};
  if (!std::isfinite(p.ox) || !std::isfinite(p.oy)) return;
  for (float v : coords) {
    if (!std::isfinite(v) || std::fabs(v) > 1e6f) return;
  }
  if (p.kind == static_cast<uint8_t>(Fx::kLift)) {
    harmony::sorin_lift::OnRemote({p.pose, p.x1, p.y1}, p.x0, p.y0);
    return;
  }
  const auto now = Clock::now();
  auto& s = S();
  std::lock_guard lock(s.mutex);
  if (p.kind == static_cast<uint8_t>(Fx::kState)) {
    auto& r = s.remotes[from_vip];
    if (r.at != Clock::time_point{} && now - r.at < std::chrono::seconds(3) && p.seq <= r.seq) return;
    r = {p.x0, p.y0, (PackedExtra(p.flags) & 1) != 0, (PackedExtra(p.flags) & 2) != 0, p.pose == kTauntAnim,
         PackedLook(p.flags), p.dir < 0 ? -1 : 1, p.seq, p.x1, now,
         static_cast<int>(std::clamp(p.y1, -1.0f, 7.0f))};
    r.blade_count = std::clamp<int>(p.number, kBlades, level9::kBlades);
    r.glint = p.pose == 112 || p.pose == 114 || p.pose == 131 ? p.pose : 0;
    if (harmony::testbot::Active() && r.glint) REXLOG_INFO("[test] sorin glint {} received", r.glint);
    return;
  }
  if (s.fx.size() > 64 || s.remote_sounds.size() > 64) return;
  FxItem f{static_cast<Fx>(p.kind), p.x0, p.y0, p.x1, p.y1, p.dir < 0 ? -1 : 1, now,
           p.ox, p.oy, FindAnim(p.pose) ? p.pose : 0};
  f.sword = PackedLook(p.flags);
  f.other = true;
  if (f.kind == Fx::kShot) f.delay = kTune.blade_shot_gap * static_cast<float>(std::min<int>(p.number, level9::kBlades - 1));
  else f.nine = p.number != 0;
  f.seed = p.seq * 977u;
  if (f.kind != Fx::kFlip && f.kind != Fx::kMiss && f.kind != Fx::kGuard) s.fx.push_back(f);
  if (f.kind != Fx::kHit || p.y1 > 0.5f) s.remote_sounds.push_back(f);  // the game plays its own hit sound
  if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin effect {} received, look {} number {}", p.kind, f.sword, p.number);
}

// ---- Drawing (ImGui thread): pale gold steel over deep green ----------------------------------
namespace {

ImU32 Gold(float a) { return ImGui::GetColorU32(ImVec4(1.00f, 0.90f, 0.62f, a)); }
ImU32 Green(float a) { return ImGui::GetColorU32(ImVec4(0.18f, 0.62f, 0.42f, a)); }
ImU32 White(float a) { return ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 0.96f, a)); }
ImU32 Shade(float a) { return ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, a)); }

}  // namespace

void Draw(ImGuiIO& io) {
  if (!harmony::stage_flow::IsInStage()) return;
  const auto now = Clock::now();
  const float now_s = static_cast<float>(
      std::fmod(std::chrono::duration<double>(now.time_since_epoch()).count(), 1000.0));
  const auto age = [&](Clock::time_point at) { return std::chrono::duration<float>(now - at).count(); };
  // Camera and bodies of the picture on the screen, not of the game's newest step.
  const harmony::card_aura::Shown pic = harmony::card_aura::OnScreen();
  static uint32_t stepped = 0;
  static float waited = 0.0f;
  waited += io.DeltaTime;
  const bool step = pic.swap == 0u || pic.swap != stepped || waited > 0.1f;  // the flame moves with him: once per picture
  const float flame_dt = step ? std::exchange(waited, 0.0f) : 0.0f;
  stepped = pic.swap;
  auto& s = S();
  std::lock_guard lock(s.mutex);
  std::erase_if(s.fx, [&](const FxItem& f) { return f.age > FxLife(f) || age(f.at) > 8.0f; });
  View v = s.view;
  if (pic.swap != 0u) {
    v.cam_x = pic.cam_x;
    v.cam_y = pic.cam_y;
    v.zoom = pic.zoom;
    v.view_w = pic.view_w;
    v.view_h = pic.view_h;
  }
  const auto place = [&](int slot) { return slot >= 0 && slot < static_cast<int>(std::size(pic.at)) && pic.at[slot].ok ? &pic.at[slot] : nullptr; };
  float own_x = s.cx, own_feet = s.feet;
  if (const auto* at = place(pic.own)) {
    own_x = at->x;
    own_feet = at->feet;
  }
  const float own_y = own_feet + (s.cy - s.feet);
  // The game's picture in the window (the whole window at 16:9).
  const harmony::widescreen::core::Rect frame = harmony::widescreen::FrameFor(io.DisplaySize.x, io.DisplaySize.y).picture;
  v.win_x = frame.x;
  v.win_y = frame.y;
  v.win_w = frame.w;
  v.win_h = frame.h;
  if (harmony::testbot::Active()) {
    static Clock::time_point last{};
    static float slid = 0.0f, lean = 0.0f;  // how far the newest place and camera are off the picture, and the flame at his head off him
    if (s.show && pic.swap != 0u) {
      View old = v;
      old.cam_x = s.view.cam_x;
      old.cam_y = s.view.cam_y;
      old.zoom = s.view.zoom;
      slid = std::max(slid, std::hypot(old.X(s.cx) - v.X(own_x), old.Y(s.cy) - v.Y(own_y)));
      if (const auto it = s.auras.find(0u); it != s.auras.end() && it->second.level > 0.0f) lean = std::max(lean, std::fabs(it->second.j[4].x - it->second.body_x));
    }
    if (now - last > std::chrono::seconds(2)) {
      REXLOG_INFO("[test] sorin on screen: picture {} own slot {}, the old way was off by {:.1f} px, flame at his head {:.1f} units off him", pic.swap, pic.own, slid, lean);
      slid = lean = 0.0f;
      last = now;
      REXLOG_INFO("[test] sorin view cam ({:.1f}, {:.1f}) zoom {:.3f} view {:.0f}x{:.0f} window {:.0f}x{:.0f} he ({:.1f}, {:.1f}) "
                  "on screen ({:.0f}, {:.0f}) show {} fx {}", v.cam_x, v.cam_y, v.zoom, v.view_w, v.view_h, v.win_w, v.win_h, s.cx,
                  s.cy, v.X(s.cx), v.Y(s.cy), s.show, s.fx.size());
    }
  }
  if (!v.Valid()) return;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();  // under the F6 menu and the mod's own overlays
  for (const auto& f : s.fx) {
    if (f.kind == Fx::kUltimate) DrawUltimate(dl, v, f);
    else if (f.kind == Fx::kRise) {  // drawn by its own file
      const Fade fade(f.other);
      DrawRise(dl, v, f, LookOf(f.sword));
    } else {
      DrawFx(dl, v, f);
    }
  }
  if (g_test_boxes.load(std::memory_order_relaxed)) {
    const Rect& b = s.body;  // where he can be hit
    dl->AddRect(ImVec2(v.X(b.x0), v.Y(b.y0)), ImVec2(v.X(b.x1), v.Y(b.y1)), IM_COL32(60, 160, 255, 255), 0.0f, 0, 2.0f);
    for (const Rect& r : s.boxes) {
      dl->AddRect(ImVec2(v.X(r.x0), v.Y(r.y0)), ImVec2(v.X(r.x1), v.Y(r.y1)), IM_COL32(255, 40, 40, 255), 0.0f, 0, 2.0f);
    }
  }

  const auto aura = [&](uint32_t who, float x, float y, bool on, int sword) {
    if (!on && !s.auras.contains(who)) return;
    Aura& a = s.auras[who];
    a.Step(x, y, on, flame_dt);
    DrawAura(dl, v, a, LookOf(sword));
    if (!on && a.level <= 0.0f) s.auras.erase(who);
  };
  const auto ghost = [&](uint32_t who, float x, float feet, bool on, int dir) {
    if (!on && !s.ghosts.contains(who)) return;
    if (s.ghost_art.ticks <= 0) return;
    if (harmony::testbot::Active() && !s.ghosts.contains(who)) REXLOG_INFO("[test] sorin ghost dances for {}", who ? "a friend" : "him");
    GhostDance& g = s.ghosts[who];
    g.Step(on, io.DeltaTime);
    DrawGhost(dl, v, s.ghost_art, g, x, feet, dir);
    if (g.Over()) s.ghosts.erase(who);
  };
  for (const auto& [vip, r] : s.remotes) {
    const bool fresh = age(r.at) <= 0.6f;
    if ((!fresh || (!r.blades && !r.awake && !r.taunt && !r.glint)) && !s.auras.contains(vip) && !s.ghosts.contains(vip)) continue;
    float x = r.x, y = r.y, best = 250.0f;  // follow his body here: smoother than the packets
    const auto own = r.slot >= 0 ? s.slot_bodies.find(r.slot) : s.slot_bodies.end();
    const bool known = own != s.slot_bodies.end() && age(own->second.second) < 0.2f;
    if (known) {
      x = own->second.first.x;
      y = own->second.first.y;
    }
    for (const auto& [obj, b] : s.remote_bodies) {
      if (known) break;
      const float d = std::hypot(b.first.x - r.x, b.first.y - r.y);
      if (age(b.second) < 0.2f && d < best) {
        best = d;
        x = b.first.x;
        y = b.first.y;
      }
    }
    if (const auto* at = place(r.slot)) {
      const auto drop = s.slot_drop.find(r.slot);
      x = at->x;
      y = at->feet + (drop != s.slot_drop.end() ? drop->second : -kFeetBelow);
    }
    const Fade fade(true);
    aura(vip, x, y, fresh && r.awake, r.sword);
    ghost(vip, x, y + kFeetBelow, fresh && r.taunt, r.dir);
    if (fresh) DrawLasting(dl, v, x, y, r.blades ? r.blade_count : 0, r.blade_age + age(r.at), r.awake, now_s, r.sword);
    if (fresh && r.glint) {
      const Spot at = SheathOf(r.glint);
      Shine(dl, ImVec2(v.X(x + static_cast<float>(r.dir) * at.x), v.Y(y + at.y)), 0.6f + 0.08f * std::sin(now_s * 40.0f), v.Scale(),
            0.12f * static_cast<float>(r.dir), LookOf(r.sword), 0.95f);
    }
  }

  if (!s.show || age(s.at) > 0.25f) {
    s.auras.erase(0u);
    s.ghosts.erase(0u);
    return;
  }
  aura(0u, own_x, own_y, s.awake, s.sword);
  ghost(0u, own_x, own_feet, s.taunt, s.dir);
  DrawLasting(dl, v, own_x, own_y, s.blades ? s.blade_count : 0, s.blade_age, s.awake, now_s, s.sword);
  const float k = v.Scale();
  // Focus pips under his feet, the charge as a line that fills above them.
  if (s.pips > 0 || s.charge > 0.15f || s.awake) {
    const float y = v.Y(own_feet) + 10 * k, x = v.X(own_x), r = 4.5f * k;
    for (int i = 0; i < kTune.focus_max && s.awake; ++i) {  // awakened: the bright ones
      DrawBright(dl, ImVec2(x + (static_cast<float>(i) - (kTune.focus_max - 1) * 0.5f) * 13 * k, y + 8 * k), k, i < s.bright,
                 s.bright >= ultimate::kTune.cost, now_s - 0.09f * static_cast<float>(i), LookOf(s.sword));
    }
    for (int i = 0; i < kTune.focus_max && !s.awake; ++i) {
      const float px = x + (static_cast<float>(i) - (kTune.focus_max - 1) * 0.5f) * 13 * k;
      const float py = y + 8 * k;
      const ImVec2 up(px, py - r), rt(px + r, py), dn(px, py + r), lt(px - r, py);
      dl->AddQuadFilled(up, rt, dn, lt, i < s.pips ? Gold(0.95f) : Shade(0.45f));
      dl->AddQuad(up, rt, dn, lt, Green(0.9f), 1.0f);
    }
    if (s.charge > 0.15f) {
      const float w = 34 * k;
      dl->AddLine(ImVec2(x - w, y), ImVec2(x + w, y), Shade(0.5f), 4 * k);
      dl->AddLine(ImVec2(x - w, y), ImVec2(x - w + 2 * w * s.charge, y),
                  s.ready ? White(1.0f) : Gold(0.9f), 3 * k);
    }
  }
  if (s.ready) {  // the glint: release now
    const Spot at = SheathOf(s.stance);
    const ImVec2 c(v.X(own_x + static_cast<float>(s.dir) * at.x), v.Y(own_y + at.y));
    Shine(dl, c, 0.6f + 0.08f * std::sin(now_s * 40.0f), k, 0.12f * static_cast<float>(s.dir), LookOf(s.sword), 0.95f);
  }
}

void TestActAs(bool on) { g_test_act_as.store(on && harmony::testbot::Active()); }
void TestShowBoxes(bool on) { g_test_boxes.store(on && harmony::testbot::Active()); }
void TestSetFocus(int pips) { g_test_focus.store(pips); }
void TestSetBright(int n) { g_test_bright.store(n); }
void TestCounterWindow(float seconds) { g_test_window.store(harmony::testbot::Active() ? seconds : 0.0f); }
void TestFreeze(float seconds) { g_test_freeze.store(harmony::testbot::Active() ? seconds : 0.0f); }
void TestSetLook(int look) { g_test_look.store(harmony::testbot::Active() ? look : -1); }
float TestCharge() {
  std::lock_guard lock(S().mutex);
  return S().held;
}

std::string DescribeForTest() {
  auto& s = S();
  std::lock_guard lock(s.mutex);
  char b[512];
  std::snprintf(b, sizeof(b),
                "draws %d perfect %d far %d big %d dash %d moved %.0f blades %d shots %d awakened %d "
                "boxes %d iframes %d sparks %d swings %d sword %d pips %d bright %d ults %d rises %d awake %d enemies %zu atk %.1f mp %.0f cam (%.0f, %.0f) "
                "zoom %.3f view %.0fx%.0f player (%.0f, %.0f) screen (%.2f, %.2f)",
                s.n_draw, s.n_perfect, s.n_far, s.n_big, s.n_dash, s.dash_moved, s.n_blades, s.n_shots,
                s.n_awake, s.n_boxes, s.n_iframes, s.n_sparks, s.n_swings, s.sword, s.pips, s.bright, s.n_ults, s.n_rises, s.awake ? 1 : 0, s.enemies.size(), s.atk, s.mp,
                s.view.cam_x, s.view.cam_y, s.view.zoom, s.view.view_w, s.view.view_h, s.cx, s.cy,
                (s.cx - s.view.cam_x) * s.view.zoom / std::max(s.view.view_w, 1.0f),
                (s.cy - s.view.cam_y) * s.view.zoom / std::max(s.view.view_h, 1.0f));
  s.n_draw = s.n_perfect = s.n_far = s.n_big = s.n_dash = s.n_blades = s.n_shots = s.n_awake = 0;
  s.n_boxes = s.n_iframes = s.n_sparks = s.n_swings = s.n_ults = s.n_rises = 0;
  return b;
}

}  // namespace harmony::sorin_moves

// sub_82449C30(player): every frame, gives his sprite its position, angle and palette row.
REX_HOOK_RAW(sub_82449C30) {
  using namespace harmony::sorin_moves;
  const uint32_t player = ctx.r3.u32;
  if (!player || !REX_KERNEL_MEMORY() || U32(player + kIdOff) != kSorinId) {
    __imp__sub_82449C30(ctx, base);
    return;
  }
  const uint32_t row = U16(player + kRowOff), shown = AwakenedRow(base, player);
  if (shown != row) PutU16(player + kRowOff, shown);
  __imp__sub_82449C30(ctx, base);
  if (shown != row) PutU16(player + kRowOff, row);
  if (harmony::testbot::Active()) {
    static std::unordered_map<int, uint32_t> last;
    const int slot = harmony::party_scale::SlotOf(base, player);
    const uint32_t opd = U32(player + kOpdOff);
    const uint32_t now = Ok(opd) ? U16(opd + 84u) : 0xFFFFu;
    if (const auto it = last.find(slot); it == last.end() || it->second != now) {
      last[slot] = now;
      REXLOG_INFO("[test] sorin row slot {} = {} (local {})", slot, now, IsLocal(player));
    }
  }
}

// sub_824495E8(player, dt): turns the pad into the player's action masks. For the local Sorin,
// his skill buttons are read on the way (sub_824451B0 / sub_82445228) and hidden from the game.
REX_HOOK_RAW(sub_824495E8) {
  using namespace harmony::sorin_moves;
  const uint32_t player = ctx.r3.u32;
  if (harmony::rival::BeginInput(ctx, base, player, static_cast<float>(ctx.f1.f64))) {
    __imp__sub_824495E8(ctx, base);
    harmony::rival::EndInput(player);
    return;
  }
  if (harmony::rafe_cards::ReadInput(ctx, base, player)) return;
  if (!player || !REX_KERNEL_MEMORY() || !IsLocal(player) || !IsSorin(player) ||
      !harmony::stage_flow::IsInStage()) {
    __imp__sub_824495E8(ctx, base);
    return;
  }
  if (L.player == player && L.ult.on && U8(player + kScriptedOff) == 0u) {
    // His ultimate: the game reads the pad as in a cutscene, with nothing pressed, for this one call.
    const uint32_t held = U32(player + kScriptedHeldOff), pressed = U32(player + kScriptedPressedOff);
    *At(player + kScriptedOff) = 1u;
    PutU32(player + kScriptedHeldOff, 0u);
    PutU32(player + kScriptedPressedOff, 0u);
    __imp__sub_824495E8(ctx, base);
    *At(player + kScriptedOff) = 0u;
    PutU32(player + kScriptedHeldOff, held);
    PutU32(player + kScriptedPressedOff, pressed);
    L.attack_pressed = L.sub_pressed = L.skill_pressed = L.rb_pressed = L.attack_held = L.sub_held = L.up = L.down = false;
    L.side = 0;
    L.run_hold = {};
    return;
  }
  if (BookOpen()) {  // the buttons are the book's: B there is "back", not his dash cut
    __imp__sub_824495E8(ctx, base);
    if (L.player == player) {
      L.attack_pressed = L.sub_pressed = L.skill_pressed = L.attack_held = L.sub_held = L.up = L.down = false;
      L.side = 0;
      L.draw.Cancel();
      L.far.Cancel();
      L.kept = {};
      L.run_hold = {};
    }
    return;
  }
  InputRead read;
  uint32_t save = 0;
  const uint32_t pad = U32(player + kPadOff);
  Guest(ctx, [&] {
    sub_82223348(ctx, base);
    save = ctx.r3.u32;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = pad;
    sub_82445380(ctx, base);
    read.up = ctx.f1.f64 > 0.5;
    read.down = ctx.f1.f64 < -0.5;
    ctx.r3.u64 = kDpadUp;
    ctx.r4.u64 = pad;
    __imp__sub_824451B0(ctx, base);
    read.up |= (ctx.r3.u32 & 0xFFu) != 0u;
    ctx.r3.u64 = kDpadDown;
    ctx.r4.u64 = pad;
    __imp__sub_824451B0(ctx, base);
    read.down |= (ctx.r3.u32 & 0xFFu) != 0u;
  });
  if (Ok(save)) {
    const auto physical = [&](uint32_t action, uint32_t fallback) {
      const uint8_t i = U8(save + kRemapOff + action);
      return i < 9u ? kPhysical[i] : fallback;
    };
    read.attack = physical(kActAttack, kDefaultAttack);
    read.sub = physical(kActSub, kDefaultSub);
    read.rb = physical(kActRb, kDefaultRb);
    read.skill = physical(kActSkill, kDefaultSkill);
  }
  // The game does not look at the pad in the pause of a hit (+2932): his buttons are read here all the same, so nothing
  // pressed in it is lost and a charge goes on.
  const bool frozen = U32(player + kFrozenOff) != 0u;
  const bool reads = U8(player + kScriptedOff) == 0u && static_cast<int32_t>(U32(player + kReadsPadOff)) < 1;
  if (L.player == player) {
    bool pressed = false, held = false;
    const auto button = [&](uint32_t which, bool* down, bool* on) {
      Guest(ctx, [&] {
        ctx.r3.u64 = which;
        ctx.r4.u64 = pad;
        __imp__sub_82445228(ctx, base);
        *down = (ctx.r3.u32 & 0xFFu) != 0u;
        ctx.r3.u64 = which;
        ctx.r4.u64 = pad;
        __imp__sub_824451B0(ctx, base);
        *on = (ctx.r3.u32 & 0xFFu) != 0u;
      });
    };
    button(read.attack, &pressed, &held);
    if (reads && frozen) {
      bool on = false;
      read.attack_pressed = pressed, read.attack_held = held;
      button(read.sub, &read.sub_pressed, &read.sub_held);
      button(read.skill, &read.skill_pressed, &on);
      button(read.rb, &read.rb_pressed, &on);
    }
    const uint32_t dirs = Directions(ctx, base, pad);
    read.side = (dirs & kInLeft) ? -1 : (dirs & kInRight) ? 1 : 0;
    const bool pushes = (dirs & (kInLeft | kInRight)) != 0u && !(dirs & kInDown);
    const float dt = std::isfinite(ctx.f1.f64) ? std::clamp(static_cast<float>(ctx.f1.f64), 0.0f, 0.25f) : 0.0f;
    const bool motion = pressed && MotionWith(ctx, base, player, dirs | kInAttack);
    const PoseSlot* shown = SlotOf(player);
    const bool cuts = L.dash_left > 0.0f || L.rise.on;  // a tap swings after them
    const bool in_move = cuts || L.counter.Guarding() || (shown && KeepsMove(shown->pose.id));
    if (L.run_hold.Step(pressed, held, (L.walks && pushes) || in_move, motion, L.draw.charging, L.draw.ready, dt, cuts)) L.swing_frames = 1;
    const uint32_t dll = U32(player + kDllOff);
    if (L.swing_age >= 0.0f && Ok(dll) && U32(dll + kStateOff) == kStateSwing && U32(dll + kNextStateOff) == 0u &&
        L.run_hold.Cuts(held, pushes, L.swing_age, L.swing_length)) {
      PutU32(dll + kNextStateOff, kStateIdle);
      PutU32(dll + kNextPoseOff, 0u);
      if (harmony::testbot::Active()) REXLOG_INFO("[test] sorin swing cut at {:.2f} of {:.2f} s", L.swing_age, L.swing_length);
    }
    read.hide_attack = L.run_hold.on;
    if (pressed && harmony::testbot::Active()) {
      REXLOG_INFO("[test] sorin attack pressed: walks {} dirs {} inputs {} motion {} hidden {} state {}", L.walks, dirs,
                  U32(player + kInputCountOff), motion, read.hide_attack, Ok(dll) ? U32(dll + kStateOff) : 0u);
    }
  }
  read.swing = L.player == player && L.swing_frames > 0 && !frozen;  // the game has to see it
  if (read.swing) --L.swing_frames;
  t_read = &read;
  __imp__sub_824495E8(ctx, base);
  t_read = nullptr;
  if (L.player != player) return;
  L.attack_pressed |= read.attack_pressed;
  L.sub_pressed |= read.sub_pressed;
  L.skill_pressed |= read.skill_pressed;
  L.rb_pressed |= read.rb_pressed;
  L.attack_held = read.attack_held;
  L.sub_held = read.sub_held;
  L.up = read.up;
  L.down = read.down;
  L.side = read.side;
}

// sub_824451B0(button, pad) -> is it held
REX_HOOK_RAW(sub_824451B0) {
  using namespace harmony::sorin_moves;
  const uint32_t button = ctx.r3.u32;
  __imp__sub_824451B0(ctx, base);
  if (const int his = harmony::rafe_cards::Answer(button, false); his >= 0) ctx.r3.u64 = static_cast<uint32_t>(his);
  InputRead* r = t_read;
  if (!r) return;
  if (button == r->attack) {
    r->attack_held |= (ctx.r3.u32 & 0xFFu) != 0u;
    if (r->hide_attack) ctx.r3.u64 = 0u;
    if (r->swing) ctx.r3.u64 = 1u;
  } else if (button == r->sub || button == r->skill || button == r->rb) {
    if (button == r->sub) r->sub_held |= (ctx.r3.u32 & 0xFFu) != 0u;
    ctx.r3.u64 = 0u;
  }
}

// ---- Counter draw (sorin_counter.h) ------------------------------------------------------

namespace {
std::atomic<bool> g_counter_on{true};
std::atomic<float> g_counter_window{harmony::sorin::counter::kTune.window};
}  // namespace

void harmony::sorin_counter::Init(const std::filesystem::path& user_data_root) {
  std::ifstream in(user_data_root / "mod_sorin_counter.toml", std::ios::binary);
  if (!in) return;  // no file: on, as shipped
  try {
    const auto tbl = toml::parse(in, std::string_view("mod_sorin_counter.toml"));
    g_counter_on = tbl["enabled"].value_or(true);
    const double proposal = harmony::sorin::counter::kTune.window;
    const double w = tbl["test_window"].value_or(proposal);
    g_counter_window = static_cast<float>(std::clamp(std::isfinite(w) ? w : proposal, 0.05, 5.0));
  } catch (const toml::parse_error& err) {
    REXLOG_WARN("[sorin] mod_sorin_counter.toml can't be read, the counter draw stays as it is: {}", err.what());
    return;
  }
  REXLOG_INFO("[sorin] counter draw {}: stance {:.2f} s", g_counter_on ? "on" : "off", g_counter_window.load());
}

bool harmony::sorin_counter::On() { return g_counter_on.load(std::memory_order_relaxed); }

float harmony::sorin_counter::Window() { return g_counter_window.load(std::memory_order_relaxed); }
