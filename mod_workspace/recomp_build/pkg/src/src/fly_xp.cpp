// Beelzebub's flies give skill experience: once per cast, as much as one hit on an enemy.
//
// A skill's shot gives experience in its own hit function (seven of them), and only if what it touched is an enemy or a
// boss. The flies are neither: they are enemy shots of the module dllshotPsBeelShot, and so are left out like every other
// projectile. The hooks below look for a fly first and then call the game's own add (sub_8245D008), which only counts for
// the player of this machine, so nothing is sent to the others.

#include "generated/default/harmonyrecomp_init.h"

#include <rex/hook.h>
#include <rex/logging.h>

#include "fly_xp.h"
#include "fly_xp_core.h"
#include "skill_levels.h"
#include "skill_levels_core.h"
#include "testbot.h"

extern "C" REX_FUNC(__imp__sub_82490CF0);
extern "C" REX_FUNC(__imp__sub_8249A050);
extern "C" REX_FUNC(__imp__sub_824D5D30);
extern "C" REX_FUNC(__imp__sub_824DE2B8);
extern "C" REX_FUNC(__imp__sub_82500640);
extern "C" REX_FUNC(__imp__sub_8250DE78);
extern "C" REX_FUNC(__imp__sub_82534B38);

namespace {

using namespace harmony::fly_xp;

constexpr uint32_t kWorld = 0x8291D9F0u;       // *(this) + 172: table of world objects
constexpr uint32_t kModuleShot = 0x821EA188u;  // method table of a shot that a dllshot module runs
constexpr uint32_t kFly = 0x85481EF0u;         // method table of dllshotPsBeelShot's object
constexpr uint32_t kFlags = 8u, kOwner = 164u, kModuleObject = 384u;     // of a shot
constexpr uint32_t kCharacterOff = 2328u, kLocalOff = 2352u;             // of a player
constexpr uint32_t kSkillOfShot = 96u, kGivesXp = 1340u;                 // methods of a module's object

OncePerCast g_once;

struct Skill {
  uint32_t kind = 0, id = 0;  // as sub_8245D008 wants them
};

uint32_t ObjectOf(uint8_t* base, uint32_t handle) {
  const uint32_t world = REX_LOAD_U32(kWorld);
  if (handle == 0u || world == 0u) return 0;
  const uint32_t entry = REX_LOAD_U32(world + 172u) + ((handle << 4) & 0xFFFF0u);
  return REX_LOAD_U32(entry) == handle ? REX_LOAD_U32(entry + 4u) : 0u;
}

bool TouchesFly(uint8_t* base, uint32_t contact) {
  const uint32_t object = ObjectOf(base, REX_LOAD_U32(REX_LOAD_U32(contact + 4u) + 16u));
  if (object == 0u || !MayBeFly(REX_LOAD_U32(object + kFlags)) || REX_LOAD_U32(object) != kModuleShot) return false;
  const uint32_t module_object = REX_LOAD_U32(object + kModuleObject);
  return module_object != 0u && REX_LOAD_U32(module_object) == kFly;
}

void Pay(PPCContext& ctx, uint8_t* base, uint32_t owner, Skill skill) {
  const PPCContext saved = ctx;
  ctx.r3.u64 = owner;
  sub_8245CD58(ctx, base);  // handle -> player
  const uint32_t player = ctx.r3.u32;
  ctx = saved;
  if (player == 0u || REX_LOAD_U32(player + kLocalOff) != 1u) return;
  const uint32_t character = REX_LOAD_U32(player + kCharacterOff);
  if (harmony::skill_levels::CategoryOfHit(character, skill.kind, skill.id) == 0u) return;
  const bool pays = g_once.Take();
  if (harmony::testbot::Active()) {
    REXLOG_INFO("[test] fly hit char={} kind={} id={} pays={}", character, skill.kind, skill.id, pays);
  }
  if (!pays) return;
  ctx.r3.u64 = owner;
  ctx.r4.u64 = skill.kind;
  ctx.r5.u64 = skill.id;
  sub_8245D008(ctx, base);
  ctx = saved;
}

// The skill of a shot that a module runs: only the module knows it.
Skill SkillOfModuleShot(PPCContext& ctx, uint8_t* base, uint32_t shot) {
  const uint32_t object = REX_LOAD_U32(shot + kModuleObject);
  const uint32_t methods = REX_LOAD_U32(object);
  const PPCContext saved = ctx;
  ctx.r1.u64 -= 128u;  // room for the two answers
  const uint32_t out = ctx.r1.u32 + 96u;
  REX_STORE_U32(ctx.r1.u32, saved.r1.u32);
  Skill skill;
  ctx.r3.u64 = object;
  REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(methods + kGivesXp));
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = object;
    ctx.r4.u64 = out;
    REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(methods + kSkillOfShot));
    skill = {REX_LOAD_U32(out), REX_LOAD_U32(out + 4u)};
  }
  ctx = saved;
  return skill;
}

}  // namespace

namespace harmony::fly_xp {

void OnCast(uint32_t request_kind) {
  if (skill_levels::CategoryOfRequest(request_kind) == 0u) return;
  g_once.OnCast();
  if (testbot::Active()) REXLOG_INFO("[test] fly cast kind={}", request_kind);
}

}  // namespace harmony::fly_xp

// (r3 shot, r4 kind of contact, r5 contact): a shot touched something. `skill` is what the game itself names for this shot.
#define HRMOD_SHOT_HIT_HOOK(fn, skill)                                            \
  REX_HOOK_RAW(fn) {                                                              \
    const uint32_t shot = ctx.r3.u32;                                             \
    if (IsAttack(ctx.r4.u32) && TouchesFly(base, ctx.r5.u32)) {                   \
      Pay(ctx, base, REX_LOAD_U32(shot + kOwner), skill);                         \
    }                                                                             \
    __imp__##fn(ctx, base);                                                       \
  }

HRMOD_SHOT_HIT_HOOK(sub_82490CF0, SkillOfModuleShot(ctx, base, shot))
HRMOD_SHOT_HIT_HOOK(sub_8249A050, (REX_LOAD_U8(shot + 402u) == 0u ? Skill{REX_LOAD_U32(shot + 424u), REX_LOAD_U32(shot + 428u)} : Skill{}))
HRMOD_SHOT_HIT_HOOK(sub_82534B38, (Skill{REX_LOAD_U32(shot + 360u), REX_LOAD_U32(shot + 356u)}))
// Glyphs with a shot of their own
HRMOD_SHOT_HIT_HOOK(sub_824DE2B8, (Skill{3u, 0u}))
HRMOD_SHOT_HIT_HOOK(sub_824D5D30, (Skill{3u, 1u}))
HRMOD_SHOT_HIT_HOOK(sub_82500640, (Skill{3u, 2u}))
HRMOD_SHOT_HIT_HOOK(sub_8250DE78, (Skill{3u, 3u}))
