#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace ea {
// A quick click must survive multiple controller queries in a rendered frame.
struct PointerPulse {
  uint64_t until = 0;
  unsigned bits = 0;
  bool Ready(uint64_t frame) const { return !until || frame >= until + 2; }
  unsigned Sample(uint64_t frame, unsigned pressed) {
    if (frame >= until) bits = 0;
    if (pressed) {
      bits |= pressed;
      until = frame + 3;
    }
    return bits;
  }
};
struct PointerMotion {
  std::atomic<int> dx{}, dy{};
  void Clear() { dx = dy = 0; }
  void Add(float x, float y) {
    dx.fetch_add(int(std::round(x * 16)));
    dy.fetch_add(int(std::round(y * 16)));
  }
  // The Xbox stick has a dead zone. Scale the vector, preserving diagonal angles.
  bool Apply(int16_t& x, int16_t& y, double sensitivity) {
    double a = dx.exchange(0) / 16.0, b = -dy.exchange(0) / 16.0;
    double length = std::hypot(a, b);
    if (length < 0.01) return false;
    double scale = std::min(32767., 10500. + length * 1250. * sensitivity) / length;
    x = int16_t(std::clamp(std::lround(x + a * scale), -32767L, 32767L));
    y = int16_t(std::clamp(std::lround(y + b * scale), -32767L, 32767L));
    return true;
  }
};
}  // namespace ea
