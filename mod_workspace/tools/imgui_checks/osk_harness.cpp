// End-to-end check of the controller on-screen keyboard (src/osk.cpp) against the real Dear ImGui
// of the pinned SDK, headless (no window, no game), with src/game_dialog_nav.cpp in scenario 4.
//   python mod_workspace/tools/imgui_checks/run_osk_harness.py [--imgui <sdk>/thirdparty/imgui]
//
// The three SDK headers osk.cpp includes are stood in for by stubs/ (ImGuiDialog::Draw calls
// OnDraw; one bool cvar; a printf log). The pad is fed exactly like the SDK's
// ImGuiDrawer::FeedGamepad (SDK change 16): one AddKeyEvent per XInput bit before NewFrame. The
// keyboard window is drawn before the window with the text box, as in the game (it is created at
// startup; F6 and the game's dialogs later). Scenario 4 draws the SDK's KeyboardInputDialog
// (XamShowKeyboardUI) as build.py patches it.
#include <cstdio>
#include <cstring>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "game_dialog_nav.h"
#include "osk.h"
#include "osk_core.h"

namespace core = harmony::osk::core;

static int g_fail = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_fail;                                                    \
    }                                                              \
  } while (0)

namespace {

struct Harness {
  harmony::OnScreenKeyboardDialog osk{nullptr};
  char buf[32] = {};
  int buf_size = sizeof(buf);  // what InputText is told (smaller: a box that fills up)
  bool submitted = false;
  int frames = 0;
  bool draw_osk = true;
  bool focus_first = true;  // false: the player selects the box with the D-pad and A

  void Feed(uint16_t buttons) {
    ImGuiIO& io = ImGui::GetIO();
    static const std::pair<uint16_t, ImGuiKey> kButtons[] = {
        {0x0001, ImGuiKey_GamepadDpadUp},   {0x0002, ImGuiKey_GamepadDpadDown}, {0x0004, ImGuiKey_GamepadDpadLeft},
        {0x0008, ImGuiKey_GamepadDpadRight}, {0x0010, ImGuiKey_GamepadStart},   {0x0020, ImGuiKey_GamepadBack},
        {0x0100, ImGuiKey_GamepadL1},       {0x0200, ImGuiKey_GamepadR1},       {0x1000, ImGuiKey_GamepadFaceDown},
        {0x2000, ImGuiKey_GamepadFaceRight}, {0x4000, ImGuiKey_GamepadFaceLeft}, {0x8000, ImGuiKey_GamepadFaceUp},
    };
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    for (const auto& [bit, key] : kButtons) io.AddKeyEvent(key, (buttons & bit) != 0);
  }

  void Frame(uint16_t buttons) {
    Feed(buttons);
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = 1.0f / 60.0f;
    io.DisplaySize = ImVec2(1280, 720);
    ImGui::NewFrame();
    if (draw_osk) osk.Draw();
    ImGui::SetNextWindowPos(ImVec2(100, 100));
    ImGui::SetNextWindowSize(ImVec2(400, 200));
    ImGui::Begin("F6 menu");
    if (frames == 0 && focus_first) ImGui::SetKeyboardFocusHere();  // the SDK's name box focuses its field like this
    if (ImGui::InputText("##name", buf, static_cast<size_t>(buf_size), ImGuiInputTextFlags_EnterReturnsTrue)) submitted = true;
    ImGui::Button("OK");
    ImGui::End();
    ImGui::Render();
    ++frames;
  }
  void Tap(uint16_t b) {
    Frame(b);
    Frame(0);
    Frame(0);  // a down+up pair is trickled over two frames
  }
  bool Active() {
    ImGuiContext& g = *GImGui;
    return g.ActiveId != 0 && g.InputTextState.ID == g.ActiveId;
  }
};

void NewContext() {
  if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.Fonts->AddFontDefault();
  io.Fonts->Build();
}

// Type one character by walking the keyboard's highlight there (tap: press and release a button).
template <class Tap>
void TypeWith(Tap&& tap, const core::Keyboard& kb, char c) {
  for (int guard = 0; guard < 100; ++guard) {
    bool done = false, moved = false;
    for (int row = 0; row < core::kCharRows && !moved && !done; ++row) {
      for (int col = 0; col < core::kCols; ++col) {
        if ((kb.upper() ? core::kUpper : core::kLower)[row][col] != c) continue;
        if (kb.row() != row) tap(core::kDown);
        else if (kb.col() != col) tap(col > kb.col() ? core::kRight : core::kLeft);
        else { tap(core::kA); done = true; }
        moved = true;
        break;
      }
    }
    if (done) return;
    if (!moved) tap(core::kBack);
  }
}

void Type(Harness& h, const core::Keyboard& kb, char c) {
  TypeWith([&](uint16_t b) { h.Tap(b); }, kb, c);
}

}  // namespace

// The keyboard state lives in osk.cpp; reach it through the same Session type for the test.
namespace harmony { const osk::core::Keyboard& OskKeyboardForTest(); }

int main() {
  // 0) Without the keyboard (the bug): the focused box gets A as "confirm" and B as "revert".
  {
    NewContext();
    Harness h;
    h.draw_osk = false;
    std::strcpy(h.buf, "old");
    h.Frame(0);
    h.Frame(0);
    CHECK(h.Active());
    h.Tap(core::kB);
    CHECK(!h.Active());
    CHECK(std::string(h.buf) == "old");  // nothing could be typed
  }

  // 1) With it: a press opens the keyboard, "Alex" is typed, Start submits, A never confirmed early.
  {
    NewContext();
    Harness h;
    h.Frame(0);
    h.Frame(0);
    CHECK(h.Active());
    h.Tap(core::kA);  // opens the keyboard; this A must neither type nor confirm
    CHECK(h.Active() && !h.submitted && h.buf[0] == 0);
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    CHECK(kb.open());
    for (char c : std::string("Alex")) Type(h, kb, c);
    CHECK(std::string(h.buf) == "Alex");
    CHECK(h.Active() && !h.submitted);
    h.Tap(core::kX);  // delete
    CHECK(std::string(h.buf) == "Ale");
    h.Tap(core::kY);  // space
    CHECK(std::string(h.buf) == "Ale ");
    h.Tap(core::kStart);
    CHECK(h.submitted);
    CHECK(!h.Active());
    CHECK(std::string(h.buf) == "Ale ");
  }

  // 1b) What the real box does with the keys: X on a two-byte character ("\xC3\xA9", e acute)
  //     deletes all of it, and a full box (3 characters + terminator) takes no more and stays
  //     terminated inside its size.
  {
    NewContext();
    Harness h;
    std::strcpy(h.buf, "Jos\xC3\xA9");
    h.Frame(0);
    h.Frame(0);
    h.Tap(core::kA);
    CHECK(harmony::OskKeyboardForTest().open());
    h.Tap(core::kX);
    CHECK(std::string(h.buf) == "Jos");
    h.Tap(core::kX);
    CHECK(std::string(h.buf) == "Jo");
  }
  {
    NewContext();
    Harness h;
    h.buf_size = 4;
    std::strcpy(h.buf, "abc");
    h.Frame(0);
    h.Frame(0);
    h.Tap(core::kA);
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    Type(h, kb, '1');
    h.Tap(core::kY);
    CHECK(std::string(h.buf) == "abc" && h.buf[3] == 0 && h.buf[4] == 0);
    h.Tap(core::kX);
    Type(h, kb, '1');
    CHECK(std::string(h.buf) == "ab1");
  }

  // 2) B closes the keyboard and keeps the text (Dear ImGui's B alone would revert it).
  {
    NewContext();
    Harness h;
    std::strcpy(h.buf, "Sorin");
    h.Frame(0);
    h.Frame(0);
    h.Tap(core::kA);
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    Type(h, kb, '2');
    CHECK(std::string(h.buf) == "Sorin2");
    h.Tap(core::kB);
    h.Frame(0);
    CHECK(!h.Active());
    CHECK(!h.submitted);
    CHECK(std::string(h.buf) == "Sorin2");
  }

  // 3) Selected in a menu with the D-pad (Dear ImGui's own navigation): with the setting off,
  //    A does nothing on a text box (Dear ImGui: A activates, Y is "text input"); Y starts
  //    editing and opens the keyboard, and Start submits what was typed.
  {
    NewContext();
    Harness h;
    h.focus_first = false;
    h.Frame(0);
    ImGui::SetWindowFocus("F6 menu");
    h.Frame(0);
    h.Tap(core::kDown);  // to the OK button and back: the nav cursor shows after a move
    h.Tap(core::kUp);
    CHECK(GImGui->NavId == ImHashStr("##name", 0, ImGui::FindWindowByName("F6 menu")->ID));
    CHECK(!h.Active());
    harmony::SetOnScreenKeyboardEnabled(false);
    h.Tap(core::kA);
    CHECK(!h.Active());
    harmony::SetOnScreenKeyboardEnabled(true);
    h.Tap(core::kY);
    CHECK(h.Active());
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    CHECK(kb.open());
    CHECK(h.buf[0] == 0 && !h.submitted);
    Type(h, kb, 'Q');
    Type(h, kb, '7');
    CHECK(std::string(h.buf) == "Q7");
    h.Tap(core::kStart);
    CHECK(h.submitted && std::string(h.buf) == "Q7");
  }

  // 4) The game's own name box (the SDK's KeyboardInputDialog for XamShowKeyboardUI, its OnDraw
  //    copied as patched by build.py), with GameDialogNavDialog drawn first as in the game.
  //    Nothing pressed: no keyboard (a keyboard player types as before). A press opens it, A
  //    types instead of confirming, B keeps the text, then D-pad to OK and A answers the box.
  {
    NewContext();
    harmony::GameDialogNavDialog nav(nullptr);
    harmony::OnScreenKeyboardDialog osk(nullptr);
    std::string title = "Name your save###xam_dialog_1";
    char text[32] = "Hero";
    bool has_opened = false, closed = false, cancelled = true;
    std::string result;
    auto frame = [&](uint16_t buttons) {
      Harness feed;
      feed.Feed(buttons);
      ImGuiIO& io = ImGui::GetIO();
      io.DeltaTime = 1.0f / 60.0f;
      io.DisplaySize = ImVec2(1280, 720);
      ImGui::NewFrame();
      nav.Draw();
      osk.Draw();
      if (!closed) {
        bool first_draw = false;
        if (!has_opened) {
          ImGui::OpenPopup(title.c_str());
          has_opened = true;
          first_draw = true;
        }
        if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
          if (first_draw) ImGui::SetKeyboardFocusHere();
          if (ImGui::InputText("##body", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue)) {
            result = text; cancelled = false; ImGui::CloseCurrentPopup(); closed = true;
          }
          if (!closed && ImGui::Button("OK")) {
            result = text; cancelled = false; ImGui::CloseCurrentPopup(); closed = true;
          }
          if (!closed) {
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) { result.clear(); cancelled = true; ImGui::CloseCurrentPopup(); closed = true; }
          }
          ImGui::EndPopup();
        } else {
          closed = true;
        }
      }
      ImGui::Render();
    };
    auto tap = [&](uint16_t b) { frame(b); frame(0); frame(0); };
    for (int i = 0; i < 5; ++i) frame(0);
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    CHECK(!kb.open() && !closed);
    tap(core::kA);  // opens the keyboard; does not answer the box
    CHECK(kb.open() && !closed);
    // Walk to '5' (row 0, column 4) and type it.
    while (kb.row() != 0) tap(core::kUp);
    while (kb.col() != 4) tap(kb.col() < 4 ? core::kRight : core::kLeft);
    tap(core::kA);
    CHECK(std::string(text) == "Hero5");
    tap(core::kB);  // keyboard away, text kept, box still open
    frame(0);
    CHECK(!kb.open() && !closed && std::string(text) == "Hero5");
    tap(core::kDown);  // from the box to OK
    tap(core::kA);
    CHECK(closed && !cancelled && result == "Hero5");
  }

  // 5) A on a text box: in a menu with a box, a button, a checkbox and a slider, driven only
  //    with the D-pad and A, A starts editing the box and opens the keyboard (the A that
  //    opened it types nothing and does not confirm), Start submits; A still clicks the
  //    button once, ticks the checkbox and starts tweaking the slider (no number box); and
  //    Dear ImGui is left with the controller as its input source after every frame.
  //    Run twice: keyboard window drawn before the menu (as in the game) and after it.
  for (int osk_first = 1; osk_first >= 0; --osk_first) {
    NewContext();
    harmony::OnScreenKeyboardDialog osk(nullptr);
    char box[32] = "";
    bool box_submitted = false, check = false;
    int clicks = 0;
    float slider = 0.5f;
    ImGuiID box_id = 0, button_id = 0, check_id = 0, slider_id = 0;
    bool source_ok = true;
    auto frame = [&](uint16_t buttons) {
      Harness feed;
      feed.Feed(buttons);
      ImGuiIO& io = ImGui::GetIO();
      io.DeltaTime = 1.0f / 60.0f;
      io.DisplaySize = ImVec2(1280, 720);
      ImGui::NewFrame();
      if (osk_first) osk.Draw();
      ImGui::SetNextWindowPos(ImVec2(100, 100));
      ImGui::SetNextWindowSize(ImVec2(400, 300));
      ImGui::Begin("F6 menu");
      if (ImGui::InputText("##box", box, sizeof(box), ImGuiInputTextFlags_EnterReturnsTrue)) box_submitted = true;
      box_id = ImGui::GetItemID();
      if (ImGui::Button("Apply")) ++clicks;
      button_id = ImGui::GetItemID();
      ImGui::Checkbox("Show", &check);
      check_id = ImGui::GetItemID();
      ImGui::SliderFloat("Volume", &slider, 0.0f, 1.0f);
      slider_id = ImGui::GetItemID();
      ImGui::End();
      if (!osk_first) osk.Draw();
      ImGui::Render();
      // After a frame with A down, Dear ImGui must see the controller again (the keyboard's own
      // Enter for Done does switch it to the keyboard, as any real Enter would).
      if (buttons == core::kA) {
        if (GImGui->NavInputSource != ImGuiInputSource_Gamepad) source_ok = false;
        if (GImGui->ActiveId != 0 && GImGui->ActiveIdSource != ImGuiInputSource_Gamepad) source_ok = false;
      }
    };
    auto tap = [&](uint16_t b) { frame(b); frame(0); frame(0); };
    auto editing = [&] { return GImGui->ActiveId == box_id && GImGui->InputTextState.ID == box_id; };
    frame(0);
    ImGui::SetWindowFocus("F6 menu");
    frame(0);
    tap(core::kDown);  // the nav cursor shows after a move
    while (GImGui->NavId != box_id) tap(core::kUp);
    CHECK(!editing());
    const core::Keyboard& kb = harmony::OskKeyboardForTest();
    tap(core::kA);
    CHECK(editing());
    CHECK(kb.open());
    CHECK(box[0] == 0 && !box_submitted);
    TypeWith(tap, kb, 'X');
    CHECK(std::string(box) == "X" && editing() && !box_submitted);  // empty box: Shift once
    tap(core::kStart);
    CHECK(box_submitted && !editing());

    // Button: A clicks it once, nothing else becomes active.
    while (GImGui->NavId != button_id) tap(core::kDown);
    tap(core::kA);
    CHECK(clicks == 1 && !editing() && !kb.open());
    // Checkbox: A ticks it.
    while (GImGui->NavId != check_id) tap(core::kDown);
    tap(core::kA);
    CHECK(check && !kb.open());
    // Slider: A starts tweaking (active, no number box), B leaves it.
    while (GImGui->NavId != slider_id) tap(core::kDown);
    frame(core::kA);
    CHECK(GImGui->ActiveId == slider_id && !ImGui::TempInputIsActive(slider_id));
    frame(0);
    frame(0);
    CHECK(GImGui->ActiveId == slider_id && !ImGui::TempInputIsActive(slider_id) && !kb.open());
    tap(core::kB);
    CHECK(GImGui->ActiveId == 0);
    CHECK(source_ok);
  }

  ImGui::DestroyContext();
  if (g_fail) return 1;
  std::printf("osk_imgui_harness: all checks passed\n");
  return 0;
}
