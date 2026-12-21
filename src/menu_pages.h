#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
namespace ea::pages {
inline std::atomic<uint64_t> memberUntil{}, horizontalUntil{}, statusUntil{};
inline std::atomic<unsigned> detail{}, row{};
inline std::atomic<bool> pinned{};
constexpr int Row(int x, int y, int left, int right, int top, int pitch, int count) {
  return x < left || x >= right || y < top || y >= top + pitch * count ? -1 : (y - top) / pitch;
}
constexpr int Tab(int x, int y, bool ex) {
  if (x < 115 || x >= 522 || y < 373 || y >= 406) return -1;
  return x < 286 ? 0 : x < 405 ? 1 : ex ? 2 : -1;
}
constexpr unsigned Slider(int x) { return (std::clamp(x - 422, 0, 193) * 100 + 96) / 193; }
constexpr int MarkerDistance(int x, int y, unsigned px, unsigned py) {
  if (px > 1024 || py > 512 || x < 90 || x > 850 || y < 120 || y > 580) return 1000000;
  int dx = x - 110 - int((715 * px + 512) / 1024), dy = y - 140 - int((420 * py + 256) / 512);
  return dx * dx + dy * dy;
}
// Track physical mouse movement separately from guest focus. Some lists
// rebuild their widgets while scrolling, and wheel coordinates may be stale.
struct ScrollHover {
  bool active = false;
  int x = 0, y = 0;
  uint64_t until = 0;
  void Begin(int px, int py, uint64_t now) {
    active = true;
    x = px;
    y = py;
    until = now + 180;
  }
  bool Allow(int px, int py, uint64_t now, bool queued, float scale) {
    if (!active) return true;
    if (queued || now < until) {
      x = px;
      y = py;
      if (queued) until = now + 110;
      return false;
    }
    const float tolerance = std::max(5.f, 7.f * scale);
    if (std::abs(px-x) <= tolerance && std::abs(py-y) <= tolerance) return false;
    active = false;
    return true;
  }
};
struct Wheel {
  float remainder = 0;
  unsigned owner = 0;
  int Steps(unsigned page, float units) {
    if (owner != page || remainder * units < 0) remainder = 0;
    owner = page;
    remainder += std::clamp(units, -6.f, 6.f);
    int whole = int(remainder);
    remainder -= whole;
    return whole;
  }
};
}  // namespace ea::pages
