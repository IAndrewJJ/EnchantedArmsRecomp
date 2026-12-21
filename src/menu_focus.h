#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace ea {
// The UI thread posts coordinates. Only the game thread may touch guest widgets.
class MenuFocus {
  std::mutex lock;
  uint32_t owner = 0;
  unsigned priority = 0;
  uint64_t seen = 0, frozenUntil = 0;
  bool modal = false, busy = false;
  int x = 0, y = 0;
  bool pending = false, confirm = false;

 public:
  unsigned Owner(uint64_t frame) {
    std::lock_guard guard(lock);
    return frame - seen <= 2 ? owner : 0;
  }
  bool Active(uint64_t frame) {
    std::lock_guard guard(lock);
    return owner && frame - seen <= 2;
  }
  // Modal dialogs own input while the list is still being drawn underneath.
  void Block(uint64_t frame, bool dialog) {
    std::lock_guard guard(lock);
    pending = confirm = false;
    owner = 0;
    seen = frame;
    modal = dialog;
    busy = !dialog;
  }
  bool Dialog(uint64_t frame) {
    std::lock_guard guard(lock);
    return modal && frame - seen <= 1;
  }
  bool Busy(uint64_t frame) {
    std::lock_guard guard(lock);
    return busy && frame - seen <= 1;
  }
  void Cancel() {
    std::lock_guard guard(lock);
    pending = confirm = false;
  }
  bool Queue(uint64_t frame, float px, float py, float w, float h, bool letterbox, bool click) {
    std::lock_guard guard(lock);
    if (!owner || frame - seen > 2 || w <= 0 || h <= 0) return false;
    if (frame < frozenUntil || (confirm && !click)) return true;
    float sx = w / 1280, sy = h / 720;
    if (letterbox) sx = sy = std::min(sx, sy);
    x = std::lround((px - w / 2) / sx + 640);
    y = std::lround((py - h / 2) / sy + 360);
    confirm = click;
    pending = true;
    return true;
  }
  bool Poll(uint64_t frame, uint32_t menu, int& px, int& py, bool& click, unsigned rank = 2) {
    std::lock_guard guard(lock);
    if (owner && frame - seen <= 1 && rank < priority) return false;
    priority = rank;
    if (menu != owner || frame - seen > 2) pending = confirm = false;
    if (menu != owner) {
      frozenUntil = 0;
    }
    modal = busy = false;
    seen = frame;
    owner = menu;
    if (!pending) return false;
    px = x;
    py = y;
    click = confirm;
    if (click) frozenUntil = frame + 5;
    pending = confirm = false;
    return true;
  }
};
inline MenuFocus menuFocus;
// M_SELECT exposes text bounds. Include the round crest and the full
// painted bar, and split the ten-pixel gap evenly between adjacent rows.
constexpr bool ReplyHit(int x, int y, int left, int top, int right, int bottom) {
  return left >= 0 && right > left && right <= 1280 && top >= 0 && bottom > top &&
         bottom <= 720 && x >= left - 40 && x < right + 60 && y >= top - 5 && y < bottom + 5;
}
inline bool RowHit(int x, int y, int left, int top, int right, int bottom) {
  return left >= 0 && right <= 1280 && right > left && top >= 0 && bottom <= 720 && bottom > top &&
         x >= left - 56 && x <= right + 12 && std::abs(y - (top + bottom) / 2) <= 24;
}
}  // namespace ea
