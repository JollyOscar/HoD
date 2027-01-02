// harmonyrecomp - controller on-screen keyboard for text boxes (see osk.h, osk_core.h).

#include "osk.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include <imgui.h>
#include <imgui_internal.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "osk_core.h"

REXCVAR_DEFINE_BOOL(onscreen_keyboard, true, "HarmonyRecomp",
                    "Controller on-screen keyboard for text boxes (F6 > Settings > Controls > Controller)");

namespace harmony {
namespace {

namespace core = osk::core;

core::Session g_session;
// Frames until a box closed with B stops being edited: one, so the characters typed just
// before still reach it (they are applied in the frame after they were queued).
int g_close_in = 0;
bool g_logged_open = false;

// Every gamepad key of Dear ImGui, ImGuiKey_GamepadStart .. ImGuiKey_GamepadRStickDown.
constexpr int kFirstPadKey = ImGuiKey_GamepadStart;
constexpr int kLastPadKey = ImGuiKey_GamepadRStickDown;

// Dear ImGui's gamepad keys -> XInput bits (the SDK fills them from XInput, SDK change 16).
struct PadKey {
  ImGuiKey key;
  uint16_t bit;
};
constexpr PadKey kPadKeys[] = {
    {ImGuiKey_GamepadDpadUp, core::kUp},     {ImGuiKey_GamepadDpadDown, core::kDown},
    {ImGuiKey_GamepadDpadLeft, core::kLeft}, {ImGuiKey_GamepadDpadRight, core::kRight},
    {ImGuiKey_GamepadStart, core::kStart},   {ImGuiKey_GamepadBack, core::kBack},
    {ImGuiKey_GamepadL1, core::kLB},         {ImGuiKey_GamepadR1, core::kRB},
    {ImGuiKey_GamepadFaceDown, core::kA},    {ImGuiKey_GamepadFaceRight, core::kB},
    {ImGuiKey_GamepadFaceLeft, core::kX},    {ImGuiKey_GamepadFaceUp, core::kY},
};

ImGuiID Owner() {
  static const ImGuiID id = ImHashStr("hrmod_onscreen_keyboard");
  return id;
}

// Raw state, past key ownership: the keyboard reads the keys it keeps from everyone else.
uint16_t ReadPad() {
  ImGuiContext* ctx = ImGui::GetCurrentContext();  // the SDK does not export GImGui
  uint16_t buttons = 0;
  for (const PadKey& k : kPadKeys) {
    if (ImGui::GetKeyData(ctx, k.key)->Down) buttons |= k.bit;
  }
  return buttons;
}

// The text box being edited, if any (Dear ImGui keeps one InputText state, the active one's).
ImGuiInputTextState* ActiveText(ImGuiContext& g) {
  if (g.ActiveId == 0 || g.InputTextState.ID != g.ActiveId) return nullptr;
  return &g.InputTextState;
}

// Each pad key belongs to this window until released: Dear ImGui's navigation (A = activate,
// B = cancel, D-pad = move) and the box's own checks (A = confirm, B = revert) skip it.
// Claimed every frame, so a press that starts next frame is already ours when Dear ImGui
// reads it (an unpressed key's claim carries over into the next frame).
void ClaimPad() {
  for (int k = kFirstPadKey; k <= kLastPadKey; ++k) {
    ImGui::SetKeyOwner(static_cast<ImGuiKey>(k), Owner(), ImGuiInputFlags_LockUntilRelease);
  }
}

void TapKey(ImGuiIO& io, ImGuiKey key) {
  // Down and up in one frame: Dear ImGui trickles them over two frames, so the box sees a press.
  io.AddKeyEvent(key, true);
  io.AddKeyEvent(key, false);
}

void Inject(ImGuiIO& io, const core::Event& e) {
  switch (e.out) {
    case core::Out::kChar: io.AddInputCharacter(static_cast<unsigned int>(static_cast<unsigned char>(e.ch))); break;
    case core::Out::kBackspace: TapKey(io, ImGuiKey_Backspace); break;
    case core::Out::kLeft: TapKey(io, ImGuiKey_LeftArrow); break;
    case core::Out::kRight: TapKey(io, ImGuiKey_RightArrow); break;
    case core::Out::kEnter: TapKey(io, ImGuiKey_Enter); break;
    case core::Out::kClose: g_close_in = 1; break;
  }
}

const char* ActionLabel(core::Key key, core::ShiftMode shift) {
  switch (key) {
    case core::Key::kShift: return shift == core::ShiftMode::kLock ? "CAPS" : "Shift";
    case core::Key::kSpace: return "Space";
    case core::Key::kDelete: return "Delete";
    case core::Key::kDone: return "Done";
    default: return "";
  }
}

// The box's text with a bar at the cursor; stars for a password box. Cut from the left to fit
// (from the right once the bar is at the left edge, so the cursor stays in view).
std::string Preview(const ImGuiInputTextState* state, float max_width, float font_size) {
  if (!state || state->TextA.Size == 0) return "|";
  const int len = std::clamp(state->TextLen, 0, state->TextA.Size);
  std::string text = core::PreviewText(std::string_view(state->TextA.Data, static_cast<size_t>(len)),
                                       state->GetCursorPos(), (state->Flags & ImGuiInputTextFlags_Password) != 0);
  ImFont* font = ImGui::GetFont();
  auto too_wide = [&] { return font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str()).x > max_width; };
  // Keep the end of the text in view, but never cut the cursor bar: past it, cut on the right.
  while (text.size() > 1 && text[0] != '|' && too_wide()) core::DropFirstChar(text);
  while (text.size() > 1 && too_wide()) core::DropLastChar(text);
  return text;
}

void DrawKeyboard(ImGuiIO& io, const core::Keyboard& kb, const ImGuiInputTextState* state) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImFont* font = ImGui::GetFont();
  const float display_w = io.DisplaySize.x, display_h = io.DisplaySize.y;
  const float key_w = std::clamp(display_w * 0.042f, 30.0f, 72.0f);
  const float key_h = key_w * 0.78f;
  const float gap = std::max(3.0f, key_w * 0.08f);
  const float pad = key_w * 0.30f;
  const float fs = std::clamp(key_h * 0.48f, 13.0f, 30.0f);
  const float small_fs = fs * 0.78f;
  const float grid_w = core::kCols * key_w + (core::kCols - 1) * gap;
  const float grid_h = core::kRows * key_h + (core::kRows - 1) * gap;
  const float panel_w = grid_w + 2 * pad;
  const float panel_h = pad + fs * 1.5f + gap * 2 + grid_h + gap * 2 + small_fs * 1.4f + pad;
  const ImVec2 p0((display_w - panel_w) * 0.5f, display_h - panel_h - std::max(8.0f, display_h * 0.02f));
  const ImVec2 p1(p0.x + panel_w, p0.y + panel_h);
  const float round = key_w * 0.12f;
  dl->AddRectFilled(p0, p1, IM_COL32(16, 16, 24, 238), round * 2);
  dl->AddRect(p0, p1, IM_COL32(200, 170, 90, 200), round * 2, 0, 2.0f);

  // What the box holds now.
  const ImVec2 text_p0(p0.x + pad, p0.y + pad);
  const ImVec2 text_p1(p1.x - pad, text_p0.y + fs * 1.5f);
  dl->AddRectFilled(text_p0, text_p1, IM_COL32(0, 0, 0, 200), round);
  const std::string preview = Preview(state, grid_w - pad, fs);
  dl->AddText(font, fs, ImVec2(text_p0.x + pad * 0.5f, text_p0.y + fs * 0.25f), IM_COL32(240, 240, 240, 255),
              preview.c_str());

  const float grid_y = text_p1.y + gap * 2;
  const core::Cell selected = kb.Selected();
  const bool upper = kb.upper();
  for (int row = 0; row < core::kRows; ++row) {
    for (int col = 0; col < core::kCols; ++col) {
      const core::Cell cell = core::CellAt(row, col, upper);
      if (cell.first_col != col) continue;  // an action key is drawn once, at its first column
      const ImVec2 k0(p0.x + pad + col * (key_w + gap), grid_y + row * (key_h + gap));
      const ImVec2 k1(k0.x + cell.span * key_w + (cell.span - 1) * gap, k0.y + key_h);
      const bool is_sel = row == kb.row() && cell.first_col == selected.first_col;
      const bool shift_on = cell.key == core::Key::kShift && kb.shift() != core::ShiftMode::kOff;
      ImU32 bg = IM_COL32(58, 58, 72, 255), fg = IM_COL32(235, 235, 235, 255);
      if (row == core::kActionRow) bg = IM_COL32(44, 50, 70, 255);
      if (shift_on) bg = IM_COL32(60, 100, 170, 255);
      if (is_sel) {
        bg = IM_COL32(230, 185, 70, 255);
        fg = IM_COL32(20, 20, 20, 255);
      }
      dl->AddRectFilled(k0, k1, bg, round);
      char ch_label[2] = {cell.ch, 0};
      const char* label = cell.key == core::Key::kChar ? ch_label : ActionLabel(cell.key, kb.shift());
      const float lfs = cell.key == core::Key::kChar ? fs : small_fs;
      const ImVec2 size = font->CalcTextSizeA(lfs, FLT_MAX, 0.0f, label);
      dl->AddText(font, lfs, ImVec2((k0.x + k1.x - size.x) * 0.5f, (k0.y + k1.y - size.y) * 0.5f), fg, label);
    }
  }

  const char* hints = "A type   X delete   Y space   LB/RB cursor   Back shift   Start done   B close";
  float hfs = small_fs;
  ImVec2 hs = font->CalcTextSizeA(hfs, FLT_MAX, 0.0f, hints);
  if (hs.x > grid_w) {  // shrink to the panel's width
    hfs *= grid_w / hs.x;
    hs = font->CalcTextSizeA(hfs, FLT_MAX, 0.0f, hints);
  }
  dl->AddText(font, hfs, ImVec2((p0.x + p1.x - hs.x) * 0.5f, grid_y + grid_h + gap * 2),
              IM_COL32(190, 190, 200, 255), hints);
}

int g_hint_hidden = -2;  // the last frame somebody hid it

void DrawHint(ImGuiIO& io) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImFont* font = ImGui::GetFont();
  const float fs = std::clamp(io.DisplaySize.y * 0.022f, 13.0f, 26.0f);
  const char* text = "Controller: press any button to type with the on-screen keyboard";
  const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, text);
  const float pad = fs * 0.5f;
  const ImVec2 p0((io.DisplaySize.x - size.x) * 0.5f - pad, io.DisplaySize.y - size.y - pad * 2 - io.DisplaySize.y * 0.02f);
  const ImVec2 p1(p0.x + size.x + pad * 2, p0.y + size.y + pad * 2);
  dl->AddRectFilled(p0, p1, IM_COL32(16, 16, 24, 220), pad);
  dl->AddText(font, fs, ImVec2(p0.x + pad, p0.y + pad), IM_COL32(230, 230, 230, 255), text);
}

// A on a text box (osk_core.h, EditOnA). Two hooks on Dear ImGui's frame, so it works
// whatever order the windows draw in: right after NewFrame, an A press from the controller
// that activates the selected widget is shown as a keyboard press (a text box then starts
// editing, as for Enter; no other widget treats the two differently); before EndFrame the
// controller is put back as the source. No menu code changes.
bool g_source_swapped = false;

void AfterNewFrame(ImGuiContext* ctx, ImGuiContextHook*) {
  ImGuiContext& g = *ctx;
  g_source_swapped = false;
  const ImGuiIO& io = g.IO;
  const ImGuiKeyData* a = ImGui::GetKeyData(ctx, ImGuiKey_NavGamepadActivate);
  core::ActivateFrame f;
  f.enabled = OnScreenKeyboardEnabled();
  f.pad_nav = g.NavInputSource == ImGuiInputSource_Gamepad && (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) &&
              (io.BackendFlags & ImGuiBackendFlags_HasGamepad);
  f.activate = g.ActiveId == 0 && g.NavActivateId != 0 && g.NavActivateFlags == ImGuiActivateFlags_PreferTweak;
  f.a_pressed = a->Down && a->DownDuration == 0.0f;
  if (!core::EditOnA(f)) return;
  g.NavInputSource = ImGuiInputSource_Keyboard;
  g_source_swapped = true;
}

void BeforeEndFrame(ImGuiContext* ctx, ImGuiContextHook*) {
  if (!g_source_swapped) return;
  g_source_swapped = false;
  ImGuiContext& g = *ctx;
  g.NavInputSource = ImGuiInputSource_Gamepad;
  // A widget that A started this frame was started by the controller.
  if (g.ActiveIdIsJustActivated && g.ActiveIdSource == ImGuiInputSource_Keyboard) {
    g.ActiveIdSource = ImGuiInputSource_Gamepad;
  }
}

// Once per Dear ImGui context (the hooks live in it and go with it).
void InstallHooks(ImGuiContext& g) {
  for (const ImGuiContextHook& h : g.Hooks) {
    if (h.Owner == Owner()) return;
  }
  ImGuiContextHook hook;
  hook.Owner = Owner();
  hook.Type = ImGuiContextHookType_NewFramePost;
  hook.Callback = AfterNewFrame;
  ImGui::AddContextHook(&g, &hook);
  hook.Type = ImGuiContextHookType_EndFramePre;
  hook.Callback = BeforeEndFrame;
  ImGui::AddContextHook(&g, &hook);
}

}  // namespace

// For mod_workspace/tools/imgui_checks/osk_harness.cpp (declared there, not in osk.h).
const osk::core::Keyboard& OskKeyboardForTest() { return g_session.keyboard(); }

bool OnScreenKeyboardEnabled() { return REXCVAR_GET(onscreen_keyboard); }
void SetOnScreenKeyboardEnabled(bool on) { rex::cvar::SetFlagByName("onscreen_keyboard", on ? "true" : "false"); }

void HideOnScreenKeyboardHint() { g_hint_hidden = ImGui::GetFrameCount(); }

void OnScreenKeyboardDialog::OnDraw(ImGuiIO& io) {
  ImGuiContext* ctx = ImGui::GetCurrentContext();
  if (!ctx) return;
  ImGuiContext& g = *ctx;
  InstallHooks(g);
  // B on the keyboard: the box stops being edited and keeps its text (Escape would revert it).
  if (g_close_in > 0 && --g_close_in == 0 && ActiveText(g)) {
    ImGui::ClearActiveID();
  }
  ImGuiInputTextState* state = ActiveText(g);
  core::Frame f;
  f.enabled = OnScreenKeyboardEnabled();
  f.text_active = state != nullptr && !(state->Flags & ImGuiInputTextFlags_ReadOnly);
  f.pad_connected = (io.BackendFlags & ImGuiBackendFlags_HasGamepad) != 0;
  f.buttons = ReadPad();
  f.nav_from_pad = g.NavInputSource == ImGuiInputSource_Gamepad;
  f.text_empty = state == nullptr || state->TextLen == 0;
  f.dt = io.DeltaTime;
  const core::Result r = g_session.Update(f);
  if (r.claim) ClaimPad();
  // A box selected with the controller starts with all its text selected (Dear ImGui does
  // that on focus), and the first key would replace it all: start at the end of the text.
  if (r.opened && state && state->HasSelection()) TapKey(io, ImGuiKey_End);
  for (int i = 0; i < r.count; ++i) Inject(io, r.events[i]);
  if (r.opened && !g_logged_open) {
    g_logged_open = true;
    REXLOG_INFO("[osk] on-screen keyboard opened for a text box (controller)");
  }
  if (r.keyboard) {
    DrawKeyboard(io, g_session.keyboard(), state);
  } else if (r.hint && ImGui::GetFrameCount() - g_hint_hidden > 1) {
    DrawHint(io);
  }
}

}  // namespace harmony
