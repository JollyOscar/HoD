// Enemy speed for Hard+ / Legend.
//
// sub_825BEF78(world, dt) is the engine's per-frame update loop: it walks the world's object
// list (world+200), resolves each handle through the table at world+172 and calls
// obj->vtable[4](obj, dt). Every actor (players, enemies, shots, chests, gimmicks) is updated
// here, so the hook below is the generated body copied verbatim with one change: the dt handed
// to an enemy is multiplied by the tier's enemy speed. Everything an enemy does (walking,
// animation, attack wind-ups, projectiles it spawns with its own timers) runs faster; players
// and everything else keep the real dt.

#include "generated/default/harmonyrecomp_init.h"

#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <rex/hook.h>
#include <rex/logging.h>

#include "mod_tiers.h"

namespace {

struct ClassInfo {
  bool logged = false;
};

std::mutex g_mutex;
std::unordered_map<uint32_t, ClassInfo> g_classes;  // by vtable

bool Readable(const void* p, size_t len) {
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
  if (mbi.State != MEM_COMMIT) return false;
  if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
  const auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
  return reinterpret_cast<uintptr_t>(p) + len <= end;
}

bool PrintableIdent(const uint8_t* p, size_t max_len, std::string* out) {
  size_t n = 0;
  while (n < max_len && p[n] != 0) {
    const uint8_t c = p[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
      return false;
    ++n;
  }
  if (n < 3 || n >= max_len) return false;
  out->assign(reinterpret_cast<const char*>(p), n);
  return true;
}

// TEMP diagnostic: once per object class, log its update function and any pointer in the object
// that leads to something that looks like an EnemyParam record (codename at +80).
void DiagnoseClass(uint8_t* base, uint32_t obj, uint32_t vt, uint32_t fn) {
  {
    std::lock_guard lock(g_mutex);
    auto& ci = g_classes[vt];
    if (ci.logged || g_classes.size() > 400) return;
    ci.logged = true;
  }
  std::string hits;
  if (obj == 0 || obj >= 0xA0000000u || !Readable(base + obj, 0x400)) {
    REXLOG_INFO("[diag] object class vt={:#x} update={:#x} (object not readable)", vt, fn);
    return;
  }
  for (uint32_t off = 0; off < 0x400; off += 4) {
    const uint32_t p = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + obj + off));
    if (p < 0x40000000u || p >= 0xA0000000u) continue;
    if (!Readable(base + p, 96)) continue;
    std::string name;
    if (PrintableIdent(base + p + 80, 16, &name)) {
      hits += " +" + std::to_string(off) + "->" + name;
    }
    if (PrintableIdent(base + p, 24, &name) && name.size() >= 4) {
      hits += " +" + std::to_string(off) + "=>\"" + name + "\"";
    }
    if (hits.size() > 300) break;
  }
  REXLOG_INFO("[diag] object class vt={:#x} update={:#x}{}", vt, fn, hits);
}

}  // namespace

REX_HOOK_RAW(sub_825BEF78) {
  REX_FUNC_PROLOGUE();
  uint32_t ea{};
  ctx.r12.u64 = ctx.lr;
  ctx.lr = 0x825BEF80;
  __savegprlr_29(ctx, base);
  ctx.fpscr.disableFlushMode();
  REX_STORE_U64(ctx.r1.u32 + -40, ctx.f31.u64);
  ea = -128 + ctx.r1.u32;
  REX_STORE_U32(ea, ctx.r1.u32);
  ctx.r1.u32 = ea;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r3.u32 + 200);
  ctx.r30.u64 = ctx.r3.u64;
  ctx.f31.f64 = ctx.f1.f64;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r10.u32 + 0);
  ctx.cr6.compare<uint32_t>(ctx.r11.u32, ctx.r10.u32, ctx.xer);
  REX_STORE_U32(ctx.r1.u32 + 80, ctx.r11.u32);
  if (ctx.cr6.eq) goto loc_825BF05C;
  ctx.r29.s64 = -2104360960;
  ctx.r31.u64 = REX_LOAD_U32(ctx.r29.u32 + -9784);
loc_825BEFAC:
  ctx.r9.u64 = REX_LOAD_U32(ctx.r11.u32 + 16);
  ctx.r3.s64 = 0;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r30.u32 + 172);
  ctx.r11.u64 = __builtin_rotateleft64(ctx.r9.u32 | (ctx.r9.u64 << 32), 4) & 0xFFFF0;
  ctx.r11.u64 = ctx.r11.u64 + ctx.r10.u64;
  ctx.r10.u64 = REX_LOAD_U32(ctx.r11.u32 + 0);
  ctx.cr6.compare<uint32_t>(ctx.r10.u32, ctx.r9.u32, ctx.xer);
  if (!ctx.cr6.eq) goto loc_825BEFD0;
  ctx.r3.u64 = REX_LOAD_U32(ctx.r11.u32 + 4);
loc_825BEFD0:
  ctx.cr6.compare<uint32_t>(ctx.r31.u32, 0, ctx.xer);
  if (ctx.cr6.eq) goto loc_825BEFE8;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r31.u32 + 220);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  ctx.r11.s64 = 1;
  if (!ctx.cr0.eq) goto loc_825BEFEC;
loc_825BEFE8:
  ctx.r11.s64 = 0;
loc_825BEFEC:
  ctx.r11.u64 = ctx.r11.u32 & 0xFF;
  ctx.cr0.compare<int32_t>(ctx.r11.s32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF008;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 23);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF008;
  ctx.r11.s64 = 1;
  REX_STORE_U8(ctx.r3.u32 + 23, ctx.r11.u8);
loc_825BF008:
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 12);
  ctx.r11.u64 = ctx.r11.u32 & 0x1;
  ctx.cr0.compare<int32_t>(ctx.r11.s32, 0, ctx.xer);
  if (ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 22);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U8(ctx.r3.u32 + 23);
  ctx.cr0.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
  if (!ctx.cr0.eq) goto loc_825BF044;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32 + 0);
  ctx.fpscr.disableFlushMode();
  ctx.f1.f64 = ctx.f31.f64;
  {
    const uint32_t vt = ctx.r11.u32;
    const uint32_t fn = REX_LOAD_U32(vt + 16);
    DiagnoseClass(base, ctx.r3.u32, vt, fn);
  }
  ctx.r11.u64 = REX_LOAD_U32(ctx.r11.u32 + 16);
  ctx.ctr.u64 = ctx.r11.u64;
  ctx.lr = 0x825BF040;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r31.u64 = REX_LOAD_U32(ctx.r29.u32 + -9784);
loc_825BF044:
  ctx.r3.s64 = ctx.r1.s64 + 80;
  ctx.lr = 0x825BF04C;
  sub_825B65C0(ctx, base);
  ctx.r10.u64 = REX_LOAD_U32(ctx.r30.u32 + 200);
  ctx.r11.u64 = REX_LOAD_U32(ctx.r1.u32 + 80);
  ctx.cr6.compare<uint32_t>(ctx.r11.u32, ctx.r10.u32, ctx.xer);
  if (!ctx.cr6.eq) goto loc_825BEFAC;
loc_825BF05C:
  ctx.r1.s64 = ctx.r1.s64 + 128;
  ctx.fpscr.disableFlushMode();
  ctx.f31.u64 = REX_LOAD_U64(ctx.r1.u32 + -40);
  __restgprlr_29(ctx, base);
  return;
}
