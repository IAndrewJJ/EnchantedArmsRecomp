#pragma once
#include "frame_rate_tracker.h"
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/ui_event.h>

namespace ea {
void RecordGameFrame();
uint64_t GameFrameCount();
bool IsFpsCounterKey(const rex::ui::KeyEvent& event);
bool ShouldToggleFpsCounter(const rex::ui::KeyEvent& event);
void DrawFpsCounter(const FrameRateSample& sample, ImGuiIO& io);

void SetAchievementToast(const rex::ui::ImGuiDialog* toast);
void RecordOverlayPaint();
uint64_t OverlayPaintCount();
// Only passive overlays can rely exclusively on guest frame notifications.
// Registration and drawing both run on the UI thread.
class FrameDrivenDialog : public rex::ui::ImGuiDialog {
 public:
  explicit FrameDrivenDialog(rex::ui::ImGuiDrawer* drawer);
  ~FrameDrivenDialog() override;
};

class FpsCounterDialog final : public FrameDrivenDialog {
 public:
  explicit FpsCounterDialog(rex::ui::ImGuiDrawer* drawer);
 protected:
  void OnDraw(ImGuiIO& io) override;
 private:
  FrameRateTracker tracker_;
};
}  // namespace ea
