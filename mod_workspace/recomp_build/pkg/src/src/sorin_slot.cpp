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

#include "generated/default/harmonyrecomp_init.h"

#include <cstdint>
#include <cstring>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

extern "C" REX_FUNC(__imp__sub_826565F0);

namespace {
constexpr char kSorinModule[] = "dllSorin.dll";
constexpr char kBaseModule[] = "dllSoma.dll";  // shorter than kSorinModule: fits in place
static_assert(sizeof(kBaseModule) <= sizeof(kSorinModule));
constexpr size_t kMaxPath = 256;
}  // namespace

// sub_826565F0(r3 module path, r4 flags) -> module handle, 0 = failed (LoadLibraryEx)
REX_HOOK_RAW(sub_826565F0) {
  auto* mem = REX_KERNEL_MEMORY();
  char* path = (mem && ctx.r3.u32) ? mem->TranslateVirtual<char*>(ctx.r3.u32) : nullptr;
  char* name = nullptr;
  if (path) {
    const size_t len = strnlen(path, kMaxPath);
    if (len < kMaxPath && len + 1 >= sizeof(kSorinModule)) {
      char* tail = path + len - (sizeof(kSorinModule) - 1);
      if (std::memcmp(tail, kSorinModule, sizeof(kSorinModule)) == 0) name = tail;
    }
  }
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
