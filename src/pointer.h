#pragma once
#include <imgui.h>
#include <rex/input/mnk/mnk_input_driver.h>
#include <rex/ui/imgui_dialog.h>

#include <atomic>

#include "checkpoints.h"
#include "commerce_pointer.h"
#include "fps_counter.h"
#include "golem_book.h"
#include "input_transform.h"
#include "menu_focus.h"
#include "menu_pages.h"
#include "pc_prompts.h"
#include "play_options.h"
#include "pointer_motion.h"

namespace ea {
inline std::atomic<unsigned> held{}, tapped{};
inline std::atomic<int> wheel{};
inline std::atomic<unsigned> wheelOwner{};
inline std::atomic<bool> dragging{};
inline PointerMotion motion;
inline std::atomic<unsigned> reset_id{};
inline void ReleasePointer() {
  motion.Clear();
  ++reset_id;
  held = tapped = 0;
  wheel = 0;
  dragging = false;
  rex::input::mnk::SetMouseLookActive(false);
}
inline unsigned PointerSample() {
  static thread_local PointerPulse pulse;
  static thread_local unsigned generation = 0;
  if (generation != reset_id.load()) {
    generation = reset_id.load();
    pulse = {};
  }
  auto frame = GameFrameCount();
  unsigned pressed = tapped.exchange(0);
  int n = wheel.load();
  if (n && menuFocus.Owner(frame) != wheelOwner) wheel = n = 0;
  if (!pressed && n && pulse.Ready(frame) && wheel.compare_exchange_strong(n, n + (n > 0 ? -1 : 1)))
    pressed = frame && frame <= pages::horizontalUntil ? (n > 0 ? 4 : 8) : (n > 0 ? 1 : 2);
  unsigned bits = held.load() | pulse.Sample(frame, pressed);
  return bits;
}
class PointerDialog final : public FrameDrivenDialog {
 public:
  explicit PointerDialog(rex::ui::ImGuiDrawer* d) : FrameDrivenDialog(d) {}
  void OnDraw(ImGuiIO& io) override {
    RecordOverlayPaint();
    book::Draw(io);
    const auto frame = GameFrameCount();
    bool battle = frame && frame <= play::battleUntil.load();
    bool show = play::Now() < play::noticeUntil.load() ||
                (play::automatic && frame && frame <= play::dialogueUntil.load());
    namespace cp = checkpoints;
    const auto now = play::Now();
    if (frame && frame <= pages::memberUntil && prompts::device != prompts::Pad) {
      auto* hud = ImGui::GetForegroundDrawList();
      auto* font = ImGui::GetFont();
      float sx = io.DisplaySize.x / 1280, sy = io.DisplaySize.y / 720;
      if (rex::cvar::Query<bool>("present_letterbox")) sx = sy = std::min(sx, sy);
      auto at = [&](float x, float y) {
        return ImVec2(io.DisplaySize.x / 2 + (x - 640) * sx, io.DisplaySize.y / 2 + (y - 360) * sy);
      };
      auto gold = IM_COL32(242, 211, 148, 255);
      for (int i = 0; i < 2; i++) {
        float x = i ? 779 : 432;
        auto label = prompts::keys[6 + i];
        if (label.empty()) label = i ? "3" : "1";
        float h = 19 * std::min(sx, sy);
        h *= std::min(1.f,
                      30 * sx / std::max(1.f, font->CalcTextSizeA(h, 10000, 0, label.c_str()).x));
        float w = font->CalcTextSizeA(h, 10000, 0, label.c_str()).x;
        auto a = at(x - 17, 108), b = at(x + 17, 133);
        hud->AddRectFilled(a, b, IM_COL32(12, 33, 37, 255), 5 * sy);
        hud->AddRect(a, b, gold, 5 * sy);
        hud->AddText(font, h, {(a.x + b.x - w) / 2, (a.y + b.y - h) / 2}, IM_COL32_WHITE,
                     label.c_str());
      }
      unsigned id = pages::detail;
      if (id && frame <= pages::statusUntil) {
        float y = 425 + 29 * pages::row.load();
        hud->AddRect(at(124, y), at(614, y + 29), gold, 5 * sy, 0, 2 * sy);
        auto text = book::SkillInfo(id);
        if (!text.empty()) {
          hud->AddRectFilled(at(630, 425), at(1155, 590), IM_COL32(8, 26, 31, 240), 8 * sy);
          hud->AddRect(at(630, 425), at(1155, 590), gold, 8 * sy);
          hud->PushClipRect(at(640, 430), at(1145, 582), true);
          hud->AddText(font, 21 * std::min(sx, sy), at(648, 437), IM_COL32_WHITE, text.c_str(),
                       nullptr, 490 * sx);
          hud->PopClipRect();
        }
      }
    }
    const bool title = now < cp::titleUntil && now >= cp::browserUntil;
    if ((title || now < cp::browserUntil) && cp::available) {
      auto* hud = ImGui::GetForegroundDrawList();
      float sx = io.DisplaySize.x / 1280, sy = io.DisplaySize.y / 720;
      if (rex::cvar::Query<bool>("present_letterbox")) sx = sy = std::min(sx, sy);
      float cx = io.DisplaySize.x / 2, cy = io.DisplaySize.y / 2;
      ImVec2 a(cx + ((title ? 196 : cp::Left) - 640) * sx,
               cy + ((title ? 380 : cp::Top) - 360) * sy);
      ImVec2 b(cx + ((title ? 500 : cp::Right) - 640) * sx,
               cy + ((title ? 426 : cp::Bottom) - 360) * sy);
      bool hot = io.MousePos.x >= a.x && io.MousePos.x < b.x && io.MousePos.y >= a.y &&
                 io.MousePos.y < b.y;
      bool confirm = now < cp::confirmUntil;
      auto gold = IM_COL32(241, 211, 148, 255);
      hud->AddRectFilled(a, b, hot ? IM_COL32(103, 73, 45, 250) : IM_COL32(12, 33, 37, 248),
                         8 * sy);
      hud->AddRect(a, b, gold, 8 * sy, 0, 1.5f * sy);
      auto* font = ImGui::GetFont();
      auto line = [&](const char* text, float y, float size, ImU32 color) {
        float h = size * std::min(sx, sy);
        float width = font->CalcTextSizeA(h, 10000, 0, text).x;
        hud->AddText(font, h, {(a.x + b.x - width) / 2, a.y + y * sy - h / 2}, color, text);
      };
      if (title)
        line("Continue", 23, 25, hot ? IM_COL32_WHITE : gold);
      else if (now < cp::failureUntil)
        line("Checkpoint unavailable", 27, 22, gold);
      else if (confirm) {
        line("Confirm checkpoint load", 17, 23, gold);
        line("Unsaved progress will be lost", 39, 16, IM_COL32_WHITE);
      } else
        line("Load Checkpoint", 27, 25, hot ? IM_COL32_WHITE : gold);
    }
    if (now < cp::savedUntil) {
      auto* hud = ImGui::GetForegroundDrawList();
      const char* label = "Checkpoint saved";
      const float h = std::clamp(io.DisplaySize.y / 48.f, 16.f, 32.f);
      auto* font = ImGui::GetFont();
      const float w = font->CalcTextSizeA(h, 1000.f, 0, label).x;
      const float x = io.DisplaySize.x - w - 34, y = io.DisplaySize.y - h - 29;
      hud->AddRectFilled({x - 14, y - 8}, {x + w + 14, y + h + 8}, IM_COL32(9, 28, 36, 230), 8);
      hud->AddText(font, h, {x, y}, IM_COL32(245, 216, 158, 255), label);
    }
    if (show || battle) {
      auto* hud = ImGui::GetForegroundDrawList();
      const std::string label =
          show ? (play::automatic ? "F7   Auto dialogue ON" : "F7   Auto dialogue OFF")
               : prompts::Label(3) + "   Combat " + std::to_string(play::speed.load()) + "x";
      float h = std::clamp(io.DisplaySize.y / 48.f, 16.f, 32.f);
      auto* font = ImGui::GetFont();
      float w = font->CalcTextSizeA(h, 1000.f, 0, label.c_str()).x;
      hud->AddRectFilled({14, 14}, {42 + w, 30 + h}, IM_COL32(9, 28, 36, 222), 8);
      hud->AddText(font, h, {28, 21}, IM_COL32(245, 216, 158, 255), label.c_str());
    }
    if (dragging || !ImGui::IsMousePosValid(&io.MousePos)) return;
    book::Cursor(io);
  }
};
}  // namespace ea
