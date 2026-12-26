// Stand-in for the SDK's rex/ui/imgui_dialog.h, for osk_harness.cpp only: Draw() calls OnDraw.
#pragma once
#include <imgui.h>
namespace rex::ui {
class ImGuiDrawer;
class ImGuiDialog {
 public:
  virtual ~ImGuiDialog() = default;
  void Draw() { OnDraw(ImGui::GetIO()); }
  virtual bool WantsMouse() const { return true; }

 protected:
  explicit ImGuiDialog(ImGuiDrawer*) {}
  virtual void OnDraw(ImGuiIO&) {}
};
}  // namespace rex::ui
