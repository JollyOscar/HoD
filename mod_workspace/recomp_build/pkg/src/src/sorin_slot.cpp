// Sorin Valcrest: the mod's own playable character, ID 12.
//
// The roster is data driven. sub_8245BFA8 reads data/player/player_default.def, then lists
// data/player_dll/*.dll and binds every file to the record whose name tag is part of the file
// name. patchers/sorin.py appends Sorin's record to the .def and writes a placeholder file
// dllSorin.dll (no code in it), so the game adds him to its (growable) roster by itself.
//
// The game then loads the character's code module by that path. Sorin has no guest module of his
// own: a second copy of an existing one would want the same load address. This hook loads the
// base character's module instead (the loader counts references, so both can be in a party);
// everything that makes him different is keyed on ID 12 in the mod's own code.
//
// The module object answers "which character am I" through its method table (+576), and chest
// rolls, equipment and damage code ask it. Sorin's object gets its own copy of the table with
// that slot pointing at sub_82466700, a function in the game that returns 12. Other methods can
// be replaced in the same copy without touching the base character.
//
// The sprite drawn in a stage does not come from the roster record: the module names its own file
// (method +608). Sorin's table has a host function there that answers with his path instead.

#include "generated/default/harmonyrecomp_init.h"

#include "rafe.h"
#include "rafe_menu_core.h"
#include "rafe_text.h"
#include "sorin_skills_core.h"
#include "sorin_slot.h"
#include "sorin_text.h"

#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_826565F0);
extern "C" REX_FUNC(__imp__sub_824457B8);
extern "C" REX_FUNC(__imp__sub_825B3890);

namespace {
constexpr char kSorinModule[] = "dllSorin.dll";
constexpr char kBaseModule[] = "dllSoma.dll";  // shorter than kSorinModule: fits in place
static_assert(sizeof(kBaseModule) <= sizeof(kSorinModule));
constexpr size_t kMaxPath = 256;

constexpr uint32_t kSorinId = 12u;
constexpr uint32_t kPlayerIdOff = 2328u;      // player object: cached character ID
constexpr uint32_t kPlayerModuleOff = 2340u;  // player object: the module's character object
constexpr uint32_t kVtableGetId = 576u;
constexpr uint32_t kVtableSpritePath = 608u;  // (this, u8* flag, variant) -> const char* path
constexpr char kBaseSprite[] = "soma/p_soma";
constexpr char kSorinSprite[] = "sorin/p_sorin";
constexpr uint32_t kReturns12 = 0x82466700u;  // li r3,12; blr
constexpr uint32_t kVtableHead = 16u;         // type info in front of the table
constexpr uint32_t kVtableBytes = 2048u;      // highest slot the game uses is below 1200

// Points at the module name inside a path that ends in dllSorin.dll, else null.
char* SorinModuleName(char* path) {
  if (!path) return nullptr;
  const size_t len = strnlen(path, kMaxPath);
  if (len >= kMaxPath || len + 1 < sizeof(kSorinModule)) return nullptr;
  char* tail = path + len - (sizeof(kSorinModule) - 1);
  return std::memcmp(tail, kSorinModule, sizeof(kSorinModule)) == 0 ? tail : nullptr;
}

uint32_t g_vtable_block = 0;  // guest copy, allocated once and refreshed for every new object
uint32_t g_sprite_path = 0;   // guest string handed to the game
uint32_t g_sprite_thunk = 0;  // guest address of SorinSpritePath
uint32_t g_base_sprite_method = 0;

// Method +608 of Sorin's table: the base character's answer with his own folder and file name.
void SorinSpritePath(PPCContext& ctx, uint8_t* base) {
  auto* ks = REX_KERNEL_STATE();
  auto* fn = ks->function_dispatcher()->GetFunction(g_base_sprite_method);
  if (!fn) return;
  fn(ctx, base);
  auto* mem = REX_KERNEL_MEMORY();
  if (!ctx.r3.u32 || !g_sprite_path) return;
  const char* text = mem->TranslateVirtual<const char*>(ctx.r3.u32);
  std::string path(text, strnlen(text, kMaxPath));
  const size_t at = path.find(kBaseSprite);
  static std::string last;
  if (at == std::string::npos) {
    if (path != last) REXLOG_WARN("[sorin] sprite path '{}' left as it is", path);
    last = path;
    return;
  }
  path.replace(at, sizeof(kBaseSprite) - 1, kSorinSprite);
  if (path.size() >= kMaxPath) return;
  if (path != last) REXLOG_INFO("[sorin] sprite path: {} -> {}", text, path);
  last = path;
  std::memcpy(mem->TranslateVirtual<char*>(g_sprite_path), path.c_str(), path.size() + 1);
  ctx.r3.u64 = g_sprite_path;
}

// The base module lifts the sword of three attacks (methods of its attack states: r3 state, +4
// character object, +40 height of the sword) when the weapon is Alucard Sword or Alucard Sword +1:
// their own pictures hang lower. In Sorin's hands every sword has his pictures, so after the
// module's code ran he gets the height all other swords use, read from the module's own constants.
// yamato_wave.cpp wraps these methods and calls AfterAttackStart (one wrapper: see sorin_slot.h).
constexpr uint32_t kUsualSwordHeight[] = {0x83092214u, 0x83092E38u, 0x83092214u};  // 830A15D8, 830A1BC8, 830A1FF0
constexpr uint32_t kObjectWeapon = 312u, kStateObject = 4u, kStateSwordHeight = 40u;
}  // namespace

void harmony::sorin_slot::AfterAttackStart(size_t n, uint32_t state) {
  if (!g_vtable_block || !state || n >= std::size(kUsualSwordHeight)) return;
  auto at = [](uint32_t a) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(a); };
  auto u32 = [&](uint32_t a) { return rex::memory::load_and_swap<uint32_t>(at(a)); };
  const uint32_t object = u32(state + kStateObject);
  if (!object || u32(object) != g_vtable_block + kVtableHead) return;
  const uint32_t weapon = u32(object + kObjectWeapon);
  if (weapon == 16u || weapon == 135u) {
    rex::memory::store_and_swap<uint32_t>(at(state + kStateSwordHeight), u32(kUsualSwordHeight[n]));
  }
}

// sub_826565F0(r3 module path, r4 flags) -> module handle, 0 = failed (LoadLibraryEx)
REX_HOOK_RAW(sub_826565F0) {
  if (harmony::rafe::LoadModule(ctx, base)) return;  // the mod's other character
  auto* mem = REX_KERNEL_MEMORY();
  char* path = (mem && ctx.r3.u32) ? mem->TranslateVirtual<char*>(ctx.r3.u32) : nullptr;
  char* name = SorinModuleName(path);
  if (!name) {
    __imp__sub_826565F0(ctx, base);
    return;
  }
  // The path lives in the character's roster record: put it back after the call.
  std::memcpy(name, kBaseModule, sizeof(kBaseModule));
  __imp__sub_826565F0(ctx, base);
  std::memcpy(name, kSorinModule, sizeof(kSorinModule));
  if (ctx.r3.u32) {
    REXLOG_INFO("[sorin] character module: using {} (handle {:08X})", kBaseModule, ctx.r3.u32);
  } else {
    REXLOG_WARN("[sorin] character module: {} did not load", kBaseModule);
  }
}

// sub_824457B8(r3 player object, r4 module path, r5 player slot): player object constructor
REX_HOOK_RAW(sub_824457B8) {
  auto* mem = REX_KERNEL_MEMORY();
  const bool sorin =
      mem && ctx.r4.u32 && SorinModuleName(mem->TranslateVirtual<char*>(ctx.r4.u32)) != nullptr;
  const bool rafe = mem && harmony::rafe::IsHisModule(ctx.r4.u32);
  __imp__sub_824457B8(ctx, base);
  const uint32_t player = ctx.r3.u32;
  if (rafe) harmony::rafe::AfterConstruct(player);
  if (!sorin || !player) return;
  auto word = [&](uint32_t addr) { return mem->TranslateVirtual<uint8_t*>(addr); };
  const uint32_t object = rex::memory::load_and_swap<uint32_t>(word(player + kPlayerModuleOff));
  if (!object) {
    REXLOG_WARN("[sorin] no character object was created");
    return;
  }
  const uint32_t vtable = rex::memory::load_and_swap<uint32_t>(word(object));
  if (!g_vtable_block) g_vtable_block = mem->SystemHeapAlloc(kVtableHead + kVtableBytes);
  if (!g_vtable_block) {
    REXLOG_WARN("[sorin] no memory for his method table");
    return;
  }
  const uint32_t copy = g_vtable_block + kVtableHead;
  std::memcpy(word(g_vtable_block), word(vtable - kVtableHead), kVtableHead + kVtableBytes);
  rex::memory::store_and_swap<uint32_t>(word(copy + kVtableGetId), kReturns12);
  if (!g_sprite_path) g_sprite_path = mem->SystemHeapAlloc(kMaxPath);
  if (!g_sprite_thunk) {
    g_sprite_thunk = REX_KERNEL_STATE()->function_dispatcher()->AllocateThunk(&SorinSpritePath, 0);
  }
  g_base_sprite_method = rex::memory::load_and_swap<uint32_t>(word(vtable + kVtableSpritePath));
  if (g_sprite_thunk && g_sprite_path) {
    rex::memory::store_and_swap<uint32_t>(word(copy + kVtableSpritePath), g_sprite_thunk);
  } else {
    REXLOG_WARN("[sorin] no room for his sprite method: he will look like the base character");
  }
  rex::memory::store_and_swap<uint32_t>(word(object), copy);
  rex::memory::store_and_swap<uint32_t>(word(player + kPlayerIdOff), kSorinId);
  REXLOG_INFO("[sorin] character object {:08X}: method table {:08X} -> {:08X}, ID {}", object,
              vtable, copy, kSorinId);
}

// sub_825B3890(r3 texts, r4 buffer, r5 its size, r6 text id >> 22, r7 category, r8 index) -> 0, or an error: copies
// a text. His name and story are in the Fuma DLC's text file; without that DLC they come from here. The names of
// his skills always do (sorin_skills_core.h). Rafe's name and cards the same way (rafe_text.h, rafe_menu_core.h).
REX_HOOK_RAW(sub_825B3890) {
  const uint32_t buffer = ctx.r4.u32, room = ctx.r5.u32;
  const char* text = harmony::sorin::TextOfParts(ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
  if (!text) text = harmony::sorin_skills::TextOfParts(ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
  if (!text) text = harmony::rafe::TextOfParts(ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
  if (!text) text = harmony::rafe_menu::CardText(ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
  __imp__sub_825B3890(ctx, base);
  if (!text || !buffer || ctx.r3.u32 == 0u || std::strlen(text) >= room) return;
  if (auto* out = REX_KERNEL_MEMORY()->TranslateVirtual<char*>(buffer)) {
    std::memcpy(out, text, std::strlen(text) + 1u);
    ctx.r3.u64 = 0;
  }
}
