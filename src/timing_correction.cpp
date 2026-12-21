#include "timing_correction.h"
#include "cheats.h"
#include "golem_book.h"

#include <rex/cvar.h>
#include <rex/hook.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>

#include "frame_step.h"
#include "play_options.h"
#include "fps_counter.h"
#include "guest_memory.h"
#include "drain_recovery.h"
#include "opening_battle.h"
#include "generated/default/enchantedarmsrecomp_init.h"

REXCVAR_DECLARE(int32_t, ea_fps_limit);
REXCVAR_DEFINE_BOOL(
    ea_timing_correction, true, "Enchanted Arms",
    "Correct engine and animated-surface timing for high FPS; campaign validation is ongoing")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(ea_trace_timing, false, "Enchanted Arms",
                    "Log bounded engine-step measurements for local timing comparisons")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {
std::atomic<double> frame_step{0.0};
std::atomic<uint64_t> main_menu_until{0};
thread_local double menu_step = -1;
std::atomic<unsigned> reflection_ticks{1};
std::atomic<bool> requested_original{false};
// Expire automatically even if a battle is unloaded without another update.
std::atomic<uint64_t> phoenixUntil{0};
bool PhoenixActive() {
  const auto until = phoenixUntil.load(std::memory_order_relaxed);
  return until && ea::GameFrameCount() <= until;
}
std::atomic<bool> snapshot_requested{false};
thread_local unsigned step_depth = 0;
thread_local unsigned script_depth = 0;

enum class Boundary { World, Manager, Script, Timer, Exploration, Interface, Background, Count };
constexpr std::array<const char*, size_t(Boundary::Count)> boundary_names = {
    "world", "manager", "script", "timer", "exploration", "interface", "background"};

double StepScale() {
  const int limit = REXCVAR_GET(ea_fps_limit);
  if (!REXCVAR_GET(ea_timing_correction) || limit == 0 || limit == 30) return 1.0;
  const double current = frame_step.load(std::memory_order_relaxed);
  return current > 0.0 ? current : (limit > 0 ? 30.0 / limit : 1.0);
}

void CorrectFloatArgument(double& argument, bool outer) {
  if (!outer) return;
  const double scale = StepScale();
  // Preserve Original/disabled mode bit-for-bit, including double arguments.
  if (scale != 1.0) argument = double(float(argument * scale));
}

void TraceStep(Boundary boundary, double original, double applied, uint32_t caller) {
  if (!REXCVAR_GET(ea_trace_timing)) return;
  // Sampling is bounded per engine boundary, independent of the number of NPCs.
  struct Sample {
    uint32_t calls = 0;
    double sum = 0.0;
  };
  static thread_local std::array<Sample, size_t(Boundary::Count)> samples{};
  const size_t index = size_t(boundary);
  Sample& sample = samples[index];
  ++sample.calls;
  sample.sum += applied;
  if (sample.calls <= 4 || (sample.calls % 300) == 0) {
    REXLOG_INFO(
        "EA engine step: boundary={}, input={}, applied={}, caller={:08X}, calls={}, "
        "cumulative_steps={}",
        boundary_names[index], original, applied, caller, sample.calls, sample.sum);
    rex::FlushLogging();
  }
}
}  // namespace

namespace ea {
void MarkMainMenuFrame() {
  main_menu_until.store(GameFrameCount() + 1, std::memory_order_relaxed);
}
void ToggleOriginalTiming() {
  const int selected = REXCVAR_GET(ea_fps_limit);
  const bool original = selected == 60 && !requested_original.load();
  requested_original.store(original);
  snapshot_requested.store(true);
  REXLOG_INFO("EA timing check: selected={}, requested={}", selected, SessionLimit(selected, original));
  rex::FlushLogging();
}

int BeginEngineFrame() {
  return SessionLimit(REXCVAR_GET(ea_fps_limit), requested_original.load());
}

void AdvanceEngineFrameStep(int limit) {
  using Clock = std::chrono::steady_clock;
  static thread_local Clock::time_point previous;
  const auto now = Clock::now();
  static thread_local int last_limit = 0;
  const bool reset = previous == Clock::time_point{} || last_limit != limit;
  const double elapsed = reset ? 0.0 : std::chrono::duration<double>(now - previous).count();
  previous = now;
  last_limit = limit;
  const auto step = FrameStepClock{}.Advance(elapsed, limit);
  frame_step.store(step, std::memory_order_relaxed);
  static thread_local ReflectionClock reflections;
  reflection_ticks.store(reflections.Advance(step, limit == 60 && REXCVAR_GET(ea_timing_correction)),
                         std::memory_order_relaxed);
}
}  // namespace ea

// Called by the generated instruction hook after the exploration update's
// fixed-step load, before it dispatches the loaded scenes and camera updates.
void EAExplorationFrameStep(PPCRegister& step) {
  const double input = step.f64;
  CorrectFloatArgument(step.f64, true);
  TraceStep(Boundary::Exploration, input, step.f64, 0x820EE10C);
}

void EAInterfaceFrameStep(PPCRegister& step) {
  const double input = step.f64;
  CorrectFloatArgument(step.f64, true);
  TraceStep(Boundary::Interface, input, step.f64, 0x821B1254);
}

// The background worker sleeps 5 ms at 8223C9E8. Reusing the last swap
// delta on every wake advances its model and textures multiple times.
REX_HOOK_RAW(sub_8223C9B0) {
  using Clock = std::chrono::steady_clock;
  static thread_local Clock::time_point previous{};
  static thread_local uint32_t scene = 0;
  const auto frame = ea::GameFrameCount();
  const double saved = menu_step;
  if (frame && frame <= main_menu_until.load(std::memory_order_relaxed) &&
      ea::BeginEngineFrame() == 60 && REXCVAR_GET(ea_timing_correction)) {
    const auto now = Clock::now();
    const bool reset = scene != ctx.r3.u32 || previous == Clock::time_point{};
    const double elapsed = std::chrono::duration<double>(now - previous).count();
    menu_step = reset ? .5 : ea::MenuBackgroundStep(elapsed);
    scene = ctx.r3.u32;
    previous = now;
  } else {
    previous = {};
    menu_step = -1;
  }
  __imp__sub_8223C9B0(ctx, base);
  menu_step = saved;
}

void EAMenuSceneFrameStep(PPCRegister& step) {
  const double input = step.f64;
  if (menu_step >= 0) step.f64 = float(input * menu_step);
  else CorrectFloatArgument(step.f64, true);
  TraceStep(Boundary::Background, input, step.f64, 0x8223CA0C);
}

namespace {
// m01_00_00_341 is bound to m0003 and m1100..m1105. Check the map
// as well as the model number since other zones reuse these identifiers.
bool FestivalReflection(uint32_t model) {
  ea::GuestMemory m(rex::system::kernel_state()->memory());
  using ea::opening_battle::Field;
  uint32_t id, record, name, a, b, c;
  return Field(m, model, 16, id) && (id == 3 || (id >= 1100 && id <= 1105)) &&
         Field(m, model, 32, record) && Field(m, record, 0, name) && Field(m, name, 28, a) &&
         Field(m, name, 32, b) && Field(m, name, 36, c) && a == 0x6d30315f && b == 0x30305f30 &&
         (c >> 16) == 0x305c;
}
}  // namespace

void EATextureScrollStep(PPCVRegister& velocity, PPCRegister& model) {
  // Static material layers need neither clock reads nor velocity scaling.
  const auto& v = velocity.f32;
  if (v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 0) return;
  if (menu_step >= 0) {
    ea::ScaleTextureScroll(velocity.f32, menu_step);
    return;
  }
  const double scale = StepScale();
  if (ea::ReflectionScroll(velocity.f32) && ea::BeginEngineFrame() == 60 &&
      REXCVAR_GET(ea_timing_correction) && FestivalReflection(model.u32)) {
    const auto ticks = reflection_ticks.load(std::memory_order_relaxed);
    ea::ScaleTextureScroll(velocity.f32, ticks);
    static thread_local bool logged = false;
    if (!logged) {
      REXLOG_INFO("EA festival reflections: whole-frame animation active");
      logged = true;
    }
    return;
  }
  ea::ScaleTextureScroll(velocity.f32, scale);
  if (REXCVAR_GET(ea_trace_timing)) {
    using Clock = std::chrono::steady_clock;
    static thread_local auto previous = Clock::time_point{};
    const auto now = Clock::now();
    if (previous == Clock::time_point{} || now - previous >= std::chrono::seconds(5)) {
      REXLOG_INFO(
          "EA texture scroll: model={:08X}, step_scale={}, corrected_velocity=({}, {}, {}, {})",
          model.u32, scale, velocity.f32[0], velocity.f32[1], velocity.f32[2], velocity.f32[3]);
      previous = now;
    }
  }
}

REX_HOOK_RAW(sub_820EE028) {
  ea::FrameStepScope scope(step_depth);
  if (scope.outer()) ea::RefreshCheats();
  __imp__sub_820EE028(ctx, base);
}

namespace {
thread_local unsigned battleRate = 1;
}
void EABattleBudget(PPCRegister& budget, PPCRegister& step, PPCRegister& fast) {
  if (battleRate <= 1 || !(step.f64 > 0)) return;
  budget.f64 = ea::play::Budget(float(step.f64), battleRate);
  fast.u64 = 1;
}

// An alternate event update forwards its incoming step. The exploration path
// above instead loads its own constant and needs an instruction hook.
REX_HOOK_RAW(sub_82185E08) {
  ea::FrameStepScope scope(step_depth);
  if (scope.outer()) ea::RefreshCheats();
  const double input = ctx.f1.f64;
  CorrectFloatArgument(ctx.f1.f64, scope.outer());
  const auto sceneObject = REX_LOAD_U32(ctx.r3.u32 + 0x14e80);
  auto savedRate = battleRate;
  battleRate = 1;
  if (REX_LOAD_U32(ctx.r3.u32) == 0x8208A210 && sceneObject &&
      REX_LOAD_U32(sceneObject) == 0x8208A1E0) {
    auto frame = ea::GameFrameCount();
    ea::play::battleUntil = frame + 2;
    const bool actionPhase = ea::play::Action(REX_LOAD_U32(sceneObject + 4), 0);
    if (actionPhase) ea::book::ObserveBattle(frame);
    // The three native attack slots at 821649B8 hold an order at +12.
    // Keep summon playback at 1x without changing the selected frame rate.
    bool phoenix = false;
    if (actionPhase) {
      for (unsigned i = 0; i < 3; ++i) {
        auto slot = REX_LOAD_U32(ctx.r3.u32 + 0xe544 + 4 * i);
        if (!slot || REX_LOAD_U32(slot) != 0x8208999c || !REX_LOAD_U32(slot + 0xe4)) continue;
        auto order = REX_LOAD_U32(slot + 12);
        if (order && ea::play::Phoenix(REX_LOAD_U32(order + 4))) {
          phoenix = true;
          break;
        }
      }
    }
    if (phoenix && !PhoenixActive())
      REXLOG_INFO("EA Summon Phoenix: frame limit={}", ea::BeginEngineFrame());
    // Allow trailing particle strips to expire before restoring fast playback.
    if (phoenix) phoenixUntil.store(frame + 15, std::memory_order_relaxed);
    if (ea::play::Action(REX_LOAD_U32(sceneObject + 4), REX_LOAD_U32(sceneObject + 8)) &&
        frame > ea::play::dialogueUntil.load() && ea::play::focused) {
      ea::play::playbackUntil = frame + 1;
      battleRate = PhoenixActive() ? 1u : ea::play::speed.load();
    } else {
      ea::play::playbackUntil = 0;
    }
  }
  // Read only on the battle thread, at the same dispatch boundary as the
  // original state load. No game addresses or save data go into the log.
  if (snapshot_requested.exchange(false)) {
    ea::GuestMemory memory(rex::system::kernel_state()->memory());
    uint32_t scene, state, paused;
    if (ea::opening_battle::Field(memory, ctx.r3.u32, 0x14E80, scene) &&
        ea::opening_battle::Field(memory, scene, 4, state) &&
        ea::opening_battle::Field(memory, scene, 8, paused)) {
      REXLOG_INFO("EA battle timing: state={}, paused={}, step={}", state, paused, ctx.f1.f64);
      rex::FlushLogging();
    }
  }
  TraceStep(Boundary::World, input, ctx.f1.f64, ctx.lr);
  __imp__sub_82185E08(ctx, base);
  battleRate = savedRate;
}

// Generic scene manager updates also run outside a world update (menus/events).
REX_HOOK_RAW(sub_821378D0) {
  ea::FrameStepScope scope(step_depth);
  if (scope.outer()) ea::RefreshCheats();
  const double input = ctx.f1.f64;
  CorrectFloatArgument(ctx.f1.f64, scope.outer());
  TraceStep(Boundary::Manager, input, ctx.f1.f64, ctx.lr);
  if (REXCVAR_GET(ea_trace_timing)) {
    static thread_local uint32_t previous_target = 0xFFFFFFFF;
    const bool active = REX_LOAD_U32(ctx.r3.u32 + 196) != 0;
    const uint32_t table = REX_LOAD_U32(ctx.r3.u32);
    const uint32_t target = active ? REX_LOAD_U32(table + 8) : 0;
    if (target != previous_target) {
      REXLOG_INFO("EA scene manager: object={:08X}, active={}, target={:08X}, caller={:08X}",
                  ctx.r3.u32, active, target, ctx.lr);
      previous_target = target;
    }
  }
  __imp__sub_821378D0(ctx, base);
}

// Script updates supply a fixed 1000 units per 30 Hz frame. Their returned
// fractional step is subsequently forwarded to scene updates by the caller.
REX_HOOK_RAW(sub_821A5FB8) {
  ea::FrameStepScope frame_scope(step_depth);
  ea::FrameStepScope script_scope(script_depth);
  __imp__sub_821A5FB8(ctx, base);
}

REX_HOOK_RAW(sub_821A40F0) {
  if (script_depth != 0) {
    const int32_t input = ctx.r4.s32;
    const double scale = StepScale();
    if (scale != 1.0) ctx.r4.s64 = static_cast<int32_t>(std::llround(double(input) * scale));
    TraceStep(Boundary::Script, double(input) / 1000.0, double(ctx.r4.s32) / 1000.0, ctx.lr);
  }
  __imp__sub_821A40F0(ctx, base);
}

REX_HOOK_RAW(sub_820D45C8) {
  ea::FrameStepScope scope(step_depth);
  const uint64_t input_bits = ctx.f1.u64;
  const double input = ctx.f1.f64;
  CorrectFloatArgument(ctx.f1.f64, scope.outer());
  TraceStep(Boundary::Timer, input, ctx.f1.f64, ctx.lr);
  __imp__sub_820D45C8(ctx, base);
  // This leaf originally preserves f1. Its caller reuses it for a sibling
  // update, so leaking our scaled argument would apply the correction twice.
  ctx.f1.u64 = input_bits;
}

// Local diagnostics for the shared per-frame dispatchers. Discover active
// virtual targets before deciding whether an effect needs a timing correction.
REX_HOOK_RAW(sub_822F67D8) {
  if (REXCVAR_GET(ea_trace_timing)) {
    static thread_local std::array<uint32_t, 8> previous{};
    for (unsigned i = 0; i < previous.size(); ++i) {
      const uint32_t object = REX_LOAD_U32(ctx.r3.u32 + i * 4);
      uint32_t target = 0;
      if (object != 0 && REX_LOAD_U32(object + 4) != 0) {
        const uint32_t table = REX_LOAD_U32(object);
        target = REX_LOAD_U32(table + 16);
      }
      if (target != previous[i]) {
        REXLOG_INFO("EA shared update: slot={}, object={:08X}, target={:08X}, caller={:08X}", i,
                    object, target, ctx.lr);
        previous[i] = target;
      }
    }
  }
  __imp__sub_822F67D8(ctx, base);
}

// The dual-disc texture archive crowds out s9002.mdl (0x95800 bytes).
// The native renderer draws RGB axes when this mesh is missing. Grow only
// the RPG Sfx Texture heap, before any graphics allocations are made.
REX_HOOK_RAW(sub_820D0B18) {
  if (ctx.lr == 0x820D1D6C && ctx.r3.u32 == 0x82767C38 && ctx.r4.u32 == 0x1438000) {
    ctx.r4.u64 += 0x100000;
    REXLOG_INFO("EA SFX graphics heap expanded by 1 MiB");
  }
  __imp__sub_820D0B18(ctx, base);
}

// Check the actual model and motion records once after archive loading.
REX_HOOK_RAW(sub_8215B1F0) {
  const auto table = ctx.r3.u32;
  __imp__sub_8215B1F0(ctx, base);
  if (!ctx.r3.u32 || !table) return;
  const unsigned slot = REX_LOAD_U16(table + 4 + 2 * 9002);
  if (slot >= 512) {
    REXLOG_WARN("EA SFX: Phoenix model absent after archive load");
    return;
  }
  const auto entry = table + 20004 + slot * 16;
  REXLOG_INFO("EA SFX: Phoenix mesh={}, animation={}", REX_LOAD_U32(entry + 4) != 0,
              REX_LOAD_U32(entry + 8) != 0 && REX_LOAD_U32(entry + 12) != 0);
}

// The first SFX pool owns environmental emitters. Birth and retirement
// use an integer generation counter (8216044C, 82160634), but lifetimes
// use float ticks. Run complete ticks so expiry and emission stay in sync.
// Draw submission (821606A8), camera and other pools remain per frame.
REX_HOOK_RAW(sub_82160370) {
  const auto pool = ctx.r3.u32;
  const auto system = REX_LOAD_U32(0x82766a88);
  if (!system || pool != REX_LOAD_U32(system + 0x394df8)) {
    __imp__sub_82160370(ctx, base);
    return;
  }
  static thread_local ea::EffectClock clock;
  static thread_local uint32_t last_pool = 0;
  if (pool != last_pool) {
    clock = {};
    last_pool = pool;
  }
  const double step = ctx.f1.f64;
  if (ea::BeginEngineFrame() != 60 || !REXCVAR_GET(ea_timing_correction) ||
      !REX_LOAD_U32(system + 0xc4) || !(step > 0 && step <= 2)) {
    clock = {};
    __imp__sub_82160370(ctx, base);
    return;
  }
  const unsigned ticks = clock.Advance(step);
  static thread_local unsigned logged = 0;
  if (logged < 6 && step < 1.0) {
    ++logged;
    REXLOG_INFO("EA world effects: input={}, ticks={}", step, ticks);
  }
  for (unsigned i = 0; i < ticks; ++i) {
    auto call = ctx;
    call.f1.f64 = 1.0;
    __imp__sub_82160370(call, base);
  }
}

// The timeout at 82165C70 resends event 6 every tick. Once queued, this
// rearms the delay at +424 forever. Allow the original countdown and result
// handling to run, without changing the attack, damage, or animation.
REX_HOOK_RAW(sub_82168810) {
  if (ctx.lr == 0x82165C74 && ctx.r4.u32 == 6) {
    const auto action = ctx.r3.u32;
    ea::GuestMemory m(rex::system::kernel_state()->memory());
    if (ea::StalledDrain(m, action) && m.Writable(action + 0xd4, 4) &&
        m.Writable(action + 0xe0, 4)) {
      REXLOG_INFO("EA action timeout recovery: skill={:04X}, stale callbacks={}",
                  REX_LOAD_U32(REX_LOAD_U32(action + 12) + 4),
                  REX_LOAD_U32(action + 0xd4));
      if (REX_LOAD_U32(action + 0xd4)) m.Write32(action + 0xd4, 0);
      m.Write32(action + 0xe0, 0);
      return;
    }
  }
  __imp__sub_82168810(ctx, base);
}
