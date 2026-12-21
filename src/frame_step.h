#pragma once
#include <algorithm>
#include <cmath>

namespace ea {
// Texture scrolling has its own per-frame vector addition. Scale the increment,
// preserving the accumulated coordinates, wrap period and disabled-mode bits.
inline void ScaleTextureScroll(float (&velocity)[4], double scale) {
  if (scale == 1.0) return;
  for (float& component : velocity) component = float(double(component) * scale);
}

// The menu worker wakes independently of presentation. One original
// animation tick represents 1/30 s, regardless of worker wake frequency.
inline double MenuBackgroundStep(double seconds) {
  if (!std::isfinite(seconds) || seconds < 0 || seconds > .25) return .5;
  return std::min(seconds * 30.0, 2.0);
}

// A temporary 30 Hz fallback for scripted sequences. Only the two supported
// launcher modes can opt in. The launcher preference is never rewritten.
constexpr int SessionLimit(int selected, bool original) {
  return original && selected == 60 ? 30 : selected;
}

// Convert host elapsed time into 30 Hz simulation units at engine update entries.
class FrameStepClock {
 public:
  double Advance(double elapsed_seconds, int requested_fps) {
    if (requested_fps == 0 || requested_fps == 30) return 1.0;
    const double initial = requested_fps > 0 ? 30.0 / requested_fps : 1.0;
    // A load, pause or debugger stop must not become a giant simulation step.
    if (!std::isfinite(elapsed_seconds) || elapsed_seconds <= 0.0 || elapsed_seconds > 0.25)
      return initial;
    return std::clamp(elapsed_seconds * 30.0, 0.000001, 2.0);
  }
};

// The caller supplies positive steps capped at two. Carry the remainder
// across frames so low frame rates do not slow down the world effects.
struct EffectClock {
  double remainder = 0.0;
  unsigned Advance(double step) {
    remainder += step;
    const auto ticks = static_cast<unsigned>(remainder);
    remainder -= ticks;
    return ticks;
  }
};

// The festival reflection uses 32 stacked images. Choose a whole number
// of rows once per swap, shared by every mesh that draws the same water.
struct ReflectionClock {
  EffectClock clock;
  unsigned Advance(double step, bool active) {
    if (!active) {
      clock = {};
      return 1;
    }
    return clock.Advance(step);
  }
};

// VMX loads reverse the four float lanes on the host. The vertical
// increment at guest offset 4 is therefore host lane 2.
inline bool ReflectionScroll(const float (&v)[4]) {
  return v[0] == 0 && v[1] == 0 && v[2] == 1.f / 32 && v[3] == 0;
}

// An engine entry may forward its already-scaled argument to another entry.
// Scope nesting prevents that argument from receiving a second correction.
class FrameStepScope {
 public:
  explicit FrameStepScope(unsigned& depth) : depth_(depth), outer_(depth++ == 0) {}
  ~FrameStepScope() { --depth_; }
  bool outer() const { return outer_; }
  FrameStepScope(const FrameStepScope&) = delete;
  FrameStepScope& operator=(const FrameStepScope&) = delete;

 private:
  unsigned& depth_;
  bool outer_;
};
}  // namespace ea
