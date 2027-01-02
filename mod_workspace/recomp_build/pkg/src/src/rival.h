// Rival, the curse Hunted: some time into a stage another character steps in and fights the player. Rules and numbers: rival_core.h.
// What the game does by itself and what is changed here: rival.cpp. In a room every PC has its own copy of the rival; the host's
// decides where it is, what it does and when it is beaten, and each PC works out the hits of and on its own player.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct ImGuiIO;
struct PPCContext;

namespace harmony::rival {

bool Is(uint32_t player);  // whether this player object is the rival
bool Wanted();             // whether one is in this stage, there already or not
int Slot();                // its place in the game's player list, -1 = not on it

// Round TakeDamage. `refused`: the hit is not to count (on the rival, but not from this PC's player).
class HitScope {
 public:
  HitScope(PPCContext& ctx, uint8_t* base, uint32_t victim, uint32_t attack_handle);
  ~HitScope();
  HitScope(const HitScope&) = delete;
  HitScope& operator=(const HitScope&) = delete;
  bool refused() const { return refused_; }

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  bool on_rival_ = false, refused_ = false;
  uint32_t victim_ = 0, control_ = 0, deaths_ = 0;
  uint8_t unhurt_ = 0;
};

// The player behind an attack, also through the shots of its shots; 0 = none.
uint32_t Attacker(uint8_t* base, uint32_t attack_handle);

// The group a hit box goes into (r4 of sub_823C4C40, `shape` its r3): the rival's body attacks count as an enemy's.
uint32_t BoxGroup(uint32_t owner_handle, uint32_t shape, uint32_t group, uint32_t return_address);

// The finished damage of a hit, after DEF (sub_8245F478): what the game is to take off for it.
double DamageOnRival(PPCContext& ctx, uint8_t* base, double damage);
double DamageOnPlayer(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t attack_handle, double damage);  // unchanged when the rival isn't behind it

// Round ReadPlayerInput (sub_824495E8): true when the rival's pad was filled in and the caller must call EndInput after it.
bool BeginInput(PPCContext& ctx, uint8_t* base, uint32_t player, float dt);
void EndInput(uint32_t player);

// Round the place where the game starts an attack: from the hook on sub_82448A58 to the start of sub_82447D40 (hooked in cards.cpp).
void BeginAttack(uint32_t player);
void EndAttack(uint32_t player);

// Before the game steps its objects (sub_825BEF78).
void OnWorldStep(PPCContext& ctx, uint8_t* base, float dt);

// True once per stage when the rival was beaten: the boss chest gives one more item.
bool TakeReward();

// In a room: guests tell the host which characters their game has, and the host works out the ones everybody has.
void OnMainLoopTick();
uint16_t SharedCastNow();  // the host's result so far; never locks

void OnCastPacket(uint32_t from_vip, const uint8_t* data, size_t len);
void OnNetPacket(uint32_t from_vip, bool from_host, const uint8_t* data, size_t len);
void Draw(ImGuiIO& io);

// Test driver. The next stage gets this character (0 = the usual rules), `wait` seconds after it starts.
void TestArm(int character, float wait);
void TestSetHp(float hp);
void TestWithout(uint16_t cast);  // this game counts as one without these characters (bit n - 1 = character n)
bool TestHere();
bool TestPos(float* x, float* y);
std::string TestDescribe();

}  // namespace harmony::rival
