// Stand-in for the SDK's rex/cvar.h, for osk_harness.cpp only: one bool (onscreen_keyboard).
#pragma once
#include <string_view>
inline bool g_stub_cvar_bool = true;
#define REXCVAR_DEFINE_BOOL(name, def, cat, desc) static const bool g_stub_cvar_##name = (g_stub_cvar_bool = (def))
#define REXCVAR_GET(name) g_stub_cvar_bool
namespace rex::cvar {
inline void SetFlagByName(std::string_view, std::string_view value) { g_stub_cvar_bool = value == "true"; }
}  // namespace rex::cvar
