#include "ui_pad.h"

#include "ui_pad_core.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <fmt/format.h>

#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_drawer.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace harmony::ui_pad {

namespace {

std::atomic<rex::input::InputSystem*> g_input{nullptr};
std::atomic<uint32_t> g_kept{0};  // paints that got the last reading

// Is this paint part of a message sent by another thread or program? Those arrive in the middle of whatever the UI thread is doing.
bool InSentMessage() {
#ifdef _WIN32
  return InSendMessageEx(nullptr) != ISMEX_NOSEND;
#else
  return false;
#endif
}

}  // namespace

void Install(rex::ui::ImGuiDrawer* drawer, rex::Runtime* runtime) {
  auto* input = runtime ? static_cast<rex::input::InputSystem*>(runtime->input_system()) : nullptr;
  if (!drawer || !input) return;
  g_input.store(input);
  auto reader = std::make_shared<Reader>();
  drawer->SetGamepadSource([input, reader](rex::ui::ImGuiDrawer::UIGamepad* out) {
    const bool sent = InSentMessage();
    if (sent) ++g_kept;
    Pad pad;
    const bool any = reader->Get(
        !sent,
        [input](Pad* all) {
          bool found = false;
          for (uint32_t user = 0; user < 4; ++user) {
            rex::input::X_INPUT_GAMEPAD g = {};
            if (!input->GetStateForUI(user, &g)) continue;
            found = true;
            Merge(all, {static_cast<uint16_t>(g.buttons), static_cast<int16_t>(g.thumb_lx), static_cast<int16_t>(g.thumb_ly)});
          }
          return found;
        },
        &pad);
    out->buttons = pad.buttons;
    out->lx = pad.lx;
    out->ly = pad.ly;
    return any;
  });
}

#ifdef _WIN32
std::string TestStorm(uint32_t ms) {
  auto* input = g_input.load();
  HWND window = nullptr;
  EnumWindows(
      [](HWND h, LPARAM out) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
        *reinterpret_cast<HWND*>(out) = h;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&window));
  if (!input || !window) return "ui pad storm: no window or no input";
  const auto f6 = [window] {
    const LPARAM scan = static_cast<LPARAM>(MapVirtualKeyW(VK_F6, MAPVK_VK_TO_VSC)) << 16;
    PostMessageW(window, WM_KEYDOWN, VK_F6, scan | 1);
    PostMessageW(window, WM_KEYUP, VK_F6, scan | 0xC0000001);
  };
  f6();
  Sleep(1000);
  // Shared and detached: after a freeze these threads never come back.
  struct Shared {
    std::atomic<bool> stop{false}, pad{false};
    std::atomic<uint32_t> rumbles{0}, paints{0};
  };
  auto s = std::make_shared<Shared>();
  const uint32_t kept = g_kept.load();
  std::thread([s, input] {
    for (uint16_t i = 0; !s->stop; ++i) {
      rex::input::X_INPUT_VIBRATION speed;
      speed.left_motor_speed = static_cast<uint16_t>(i & 1u);  // of 65535
      speed.right_motor_speed = 0;
      if (input->SetState(0, &speed) == 0) s->pad = true;
      ++s->rumbles;
      Sleep(1);
    }
  }).detach();
  std::thread([s, window] {
    while (!s->stop) {
      RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
      ++s->paints;
      Sleep(3);
    }
  }).detach();
  const auto start = std::chrono::steady_clock::now();
  const auto passed = [&] {
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
  };
  bool frozen = false;
  uint32_t after = 0;
  while (!frozen && passed() < ms) {
    after = passed();
    DWORD_PTR result = 0;
    frozen = !SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_NORMAL, 5000, &result);
    Sleep(50);
  }
  s->stop = true;
  if (!frozen) f6();
  return fmt::format("ui pad storm: {} after {} ms, controller {}, {} rumbles, {} forced paints, {} got the last reading",
                     frozen ? "FROZEN" : "alive", frozen ? after : passed(), s->pad ? "yes" : "no", s->rumbles.load(),
                     s->paints.load(), g_kept.load() - kept);
}
#else
std::string TestStorm(uint32_t) { return "ui pad storm: Windows only"; }
#endif

}  // namespace harmony::ui_pad
