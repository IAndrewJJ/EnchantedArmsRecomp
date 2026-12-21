#include "generated/default/enchantedarmsrecomp_init.h"
#include "frame_pacer.h"
#include "fps_counter.h"
#include "frame_time_window.h"
#include "timing_correction.h"
#include <rex/cvar.h>
#include <rex/hook.h>

REXCVAR_DEFINE_INT32(ea_fps_limit, 0, "Enchanted Arms",
    "Experimental frame pacing: 0=original, -1=unlimited, positive=maximum submissions per second")
    .range(-1, 360).lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// Revision-specific D3D swap boundary, identified by its VdSwap call at 822A9860.
// Retain the entire original swap routine and its result/register writes.
REX_HOOK_RAW(sub_822A9680) {
  using Clock = ea::FramePacer::Clock;
  const auto ready = Clock::now();
  const int limit = ea::BeginEngineFrame();
  if (limit > 0) {
    static thread_local ea::FramePacer pacer;
    pacer.Wait(limit);
  }
  const auto submit = Clock::now();
  __imp__sub_822A9680(ctx, base);
  const auto swapped = Clock::now();
  ea::AdvanceEngineFrameStep(limit);
  ea::RecordGameFrame();

  struct Metrics {
    ea::FramePacer::Clock::time_point start = ea::FramePacer::Clock::now();
    ea::FramePacer::Clock::time_point last;
    bool have_last = false;
    ea::FrameTimeWindow intervals;
    uint32_t frames = 0;
    uint64_t paints = ea::OverlayPaintCount();
    ea::FrameTimeWindow work, swap, wait;
  };
  static thread_local Metrics metrics;
  static thread_local int measured_limit = 0;
  if (limit != measured_limit) {
    metrics = Metrics{};
    measured_limit = limit;
  }
  ++metrics.frames;
  const auto now = ea::FramePacer::Clock::now();
  if (metrics.have_last) {
    const double ms = std::chrono::duration<double, std::milli>(now - metrics.last).count();
    metrics.intervals.Add(ms);
    using Ms = std::chrono::duration<double, std::milli>;
    metrics.work.Add(Ms(ready - metrics.last).count());
    metrics.wait.Add(Ms(submit - ready).count());
    metrics.swap.Add(Ms(swapped - submit).count());
    if (ms >= 100.0) REXLOG_INFO("EA stall: interval_ms={:.1f}, frame={}", ms, ea::GameFrameCount());
  }
  metrics.last = now; metrics.have_last = true;
  const double elapsed = std::chrono::duration<double>(now - metrics.start).count();
  if (elapsed >= 5.0) {
    REXLOG_INFO("EA frame pacing: requested_limit={}, submissions_per_second={:.2f}, samples={}, elapsed={:.2f}s",
                limit, metrics.frames / elapsed, metrics.frames, elapsed);
    const auto stats = metrics.intervals.Summary();
    REXLOG_INFO("EA frame intervals (ms, includes pacing): mean={:.2f}, p50={:.2f}, p95={:.2f}, p99={:.2f}, max={:.2f}, over_50ms={}, intervals={}, percentile_samples={}",
                stats.mean_ms, stats.p50_ms, stats.p95_ms, stats.p99_ms, stats.max_ms,
                stats.over_50ms, stats.intervals, stats.percentile_samples);
    const auto paints = ea::OverlayPaintCount();
    const auto work = metrics.work.Summary(), swap = metrics.swap.Summary();
    REXLOG_INFO("EA frame budget: UI paints/s={:.1f}, pre-swap mean/p95={:.2f}/{:.2f} ms, "
                "pacer mean={:.2f} ms, swap mean/p95={:.2f}/{:.2f} ms",
                (paints - metrics.paints) / elapsed, work.mean_ms, work.p95_ms,
                metrics.wait.Summary().mean_ms, swap.mean_ms, swap.p95_ms);
    metrics.paints = paints;
    metrics.work.Reset();
    metrics.wait.Reset();
    metrics.swap.Reset();
    metrics.intervals.Reset();
    metrics.start = now;
    metrics.frames = 0;
  }
}
