// enchantedarmsrecomp - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/input/mnk/mnk_input_driver.h>
#include <rex/rex_app.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_notification.h>

#include <cstdlib>
#include <fstream>

#include "checkpoints.h"
#include "pc_prompts.h"
#include "fps_counter.h"
#include "frame_capture.h"
#include "input_controls.h"
#include "menu_pointer.h"
#include "pointer.h"
#include "play_options.h"
REXCVAR_DEFINE_INT32(ea_sprint_key,0,"Enchanted Arms","Hold Shift (0), V (1) or C (2) to sprint");
REXCVAR_DEFINE_BOOL(ea_auto_dialogue,false,"Enchanted Arms","Automatically advance finished conversation lines");
#include "timing_correction.h"

REXCVAR_DECLARE(bool, ea_trace_input);
REXCVAR_DECLARE(int32_t, ea_fps_limit);
REXCVAR_DECLARE(bool, ea_show_fps);
REXCVAR_DECLARE(bool, ea_timing_correction);

class EnchantedarmsrecompApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  using Button = rex::ui::MouseEvent::Button;
  std::unique_ptr<ea::PointerDialog> pointer_;
  unsigned down_[6]{};
  bool pending_left = false;
  int start_x = 0, start_y = 0;
  ea::pages::Wheel scroll;
  ea::pages::ScrollHover hover;
  int physicalX = 0, physicalY = 0;
  bool havePosition = false;
  bool Point(const rex::ui::MouseEvent& e, bool click) {
    const auto frame = ea::GameFrameCount();
    if (click && frame && frame <= ea::pages::memberUntil && !ea::menuFocus.Dialog(frame) &&
        !ea::menuFocus.Busy(frame)) {
      float w = window()->GetActualPhysicalWidth(), h = window()->GetActualPhysicalHeight();
      float sx = w / 1280, sy = h / 720;
      if (rex::cvar::Query<bool>("present_letterbox")) sx = sy = std::min(sx, sy);
      if (sx > 0 && sy > 0)
        if (auto b = ea::CharacterBumper(int((e.x() - w / 2) / sx + 640),
                                         int((e.y() - h / 2) / sy + 360))) {
          ea::menuFocus.Cancel();
          ea::tapped.fetch_or(b);
          return true;
        }
    }
    return ea::menuFocus.Queue(
        ea::GameFrameCount(), e.x(), e.y(), window()->GetActualPhysicalWidth(),
        window()->GetActualPhysicalHeight(), rex::cvar::Query<bool>("present_letterbox"), click);
  }
  Button orbit = Button::kNone;
  ea::MenuRows Inspect() {
    rex::ui::RawImage im;
    auto* gpu = runtime() ? runtime()->graphics_system() : nullptr;
    if (gpu && gpu->presenter() && gpu->presenter()->CaptureGuestOutput(im))
      return ea::InspectMenu(im);
    return {};
  }
  void BeginOrbit(Button button) {
    pending_left = false;
    orbit = button;
    ea::motion.Clear();
    ea::dragging = true;
    bool relative = window()->SetRelativeMouseMode(true);
    if (REXCVAR_GET(ea_trace_input)) REXLOG_INFO("EA pointer orbit: button={}, relative={}", unsigned(button), relative);
  }
  void EndOrbit() {
    if (orbit != Button::kNone) window()->SetRelativeMouseMode(false);
    orbit = Button::kNone;
    pending_left = false;
    ea::dragging = false;
    ea::motion.Clear();
  }
  bool InspectBook(rex::ui::MouseEvent& e,int phase){
    return ea::book::Inspect(ea::GameFrameCount(),phase,e.x(),e.y(),window()->GetActualPhysicalWidth(),window()->GetActualPhysicalHeight());
  }
  void OnMouseMove(rex::ui::MouseEvent& e) override {
    if (!ea::dragging && !pending_left) {
      if (havePosition && physicalX == e.x() && physicalY == e.y()) return;
      physicalX = e.x();
      physicalY = e.y();
      havePosition = true;
      if (!hover.Allow(e.x(), e.y(), ea::play::Now(), ea::wheel.load() != 0,
                       window()->GetActualPhysicalHeight() / 720.f)) return;
    }
    if(e.dx()||e.dy()) ea::prompts::Pc(ea::prompts::Mouse);
    if(InspectBook(e,0)) return;
    if (pending_left && std::hypot(double(e.x() - start_x), double(e.y() - start_y)) > 5) {
      BeginOrbit(Button::kLeft);
    }
    if (ea::dragging)
      ea::motion.Add(e.dx(), e.dy());
    else if (!pending_left && window()->HasFocus() && ea::menuFocus.Active(ea::GameFrameCount()))
      Point(e, false);
  }
  void OnWindowFocusChanged(bool focused) override {
    ea::play::focused=focused;
    if (!focused) ea::play::sprint = false;
    if (!focused) {
      ea::menuFocus.Cancel();
      EndOrbit();
      hover = {};
      scroll = {};
      havePosition = false;
      ea::ReleasePointer();
      for (auto& b : down_) b = 0;
    }
  }
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog() override {
    auto toast = rex::ReXApp::CreateAchievementNotificationDialog();
    ea::SetAchievementToast(toast.get());
    return toast;
  }
  void OnShutdown() override {
    ea::SetAchievementToast(nullptr);
    pointer_.reset();
    ea::book::SetDrawer(nullptr);
    ea::ReleasePointer();
  }
  void OnMouseDown(rex::ui::MouseEvent& e) override {
    ea::prompts::Pc(ea::prompts::Mouse);
    if (!window()->HasFocus()) return;
    ea::menuFocus.Cancel();
    hover = {};
    havePosition = false;
    ea::wheel = 0;
    scroll = {};
    if(e.button()==Button::kLeft&&InspectBook(e,1))return;
    if ((e.button() == Button::kLeft || e.button() == Button::kRight) && !ea::dragging) {
      if (ea::menuFocus.Busy(ea::GameFrameCount())) return;
      if (ea::menuFocus.Dialog(ea::GameFrameCount())) {
        ea::tapped.fetch_or(e.button() == Button::kRight ? 0x2000 : 0x1000);
        return;
      }
      if (ea::menuFocus.Active(ea::GameFrameCount())) {
        if (e.button() == Button::kRight) {
          ea::tapped.fetch_or(0x2000);
          return;
        }
        ea::wheel = 0;
        if (Point(e, true)) return;
      }
      // A confirmed field controller already tells us the click can start a
      // camera drag. Avoid synchronously reading the entire GPU frame here.
      const auto frame = ea::GameFrameCount();
      const bool field = frame && ea::play::fieldInputFrame == frame &&
                         !ea::menuFocus.Active(frame) && frame > ea::play::battleUntil &&
                         frame > ea::play::dialogueUntil;
      auto m = field ? ea::MenuRows{} : Inspect();
      bool camera = rex::cvar::Query<bool>("mnk_mouse");
      if (REXCVAR_GET(ea_trace_input)) REXLOG_INFO("EA pointer down: button={}, menu={}, rows={}, current={}, camera={}",
                  unsigned(e.button()), m.menu, m.count, m.current, camera);
      if (e.button() == Button::kRight) {
        if (m.menu) {
          ea::tapped.fetch_or(0x2000);
          return;
        }
        if (camera) {
          BeginOrbit(Button::kRight);
          return;
        }
      } else if (m.menu) {
        float w = window()->GetActualPhysicalWidth(), h = window()->GetActualPhysicalHeight();
        if (w <= 0 || h <= 0) return;
        float sx = w / 640, sy = h / 360;
        if (rex::cvar::Query<bool>("present_letterbox")) sx = sy = std::min(sx, sy);
        int row = m.hit((e.x() - w / 2) / sx + 320, (e.y() - h / 2) / sy + 180);
        if (m.count >= 2 && row < 0 && e.x() < w * .55f) return;
        // Never confirm an unrelated highlighted row on an unsupported list.
        if (m.count >= 2 && row >= 0 && row != m.current) return;
      } else if (camera) {
        pending_left = true;
        start_x = e.x();
        start_y = e.y();
        return;
      }
    }
    unsigned bits = 0;
    if (!bits) {
      auto flags = rex::cvar::GetFlagByName("ea_pointer");
      auto n = static_cast<unsigned>(e.button());
      for (unsigned i = 0; i < 14 && i < flags.size(); ++i)
        if (n && ((flags[i] - 'A') & (1u << (n - 1)))) bits |= ea::button_bits[i];
    }
    down_[static_cast<unsigned>(e.button())] = bits;
    ea::held.fetch_or(bits);
    ea::tapped.fetch_or(bits);
  }
  void OnMouseUp(rex::ui::MouseEvent& e) override {
    if(e.button()==Button::kLeft && InspectBook(e,2))return;
    if (e.button() == Button::kLeft && pending_left) {
      pending_left = false;
      auto flags = rex::cvar::GetFlagByName("ea_pointer");
      for (unsigned i = 0; i < 14 && i < flags.size(); ++i)
        if ((flags[i] - 'A') & 1) ea::tapped.fetch_or(ea::button_bits[i]);
    }
    if (e.button() == orbit) EndOrbit();
    down_[static_cast<unsigned>(e.button())] = 0;
    unsigned bits = 0;
    for (auto b : down_) bits |= b;
    ea::held = bits;
  }
  void OnMouseWheel(rex::ui::MouseEvent& e) override {
    ea::prompts::Pc(ea::prompts::Mouse);
    ea::menuFocus.Cancel();
    if (!window()->HasFocus() || ea::dragging || !e.scroll_y()) return;
    hover.Begin(havePosition ? physicalX : e.x(), havePosition ? physicalY : e.y(),
                ea::play::Now());
    if (ea::book::Scroll(ea::GameFrameCount(), e.scroll_y(), rex::ui::MouseEvent::kScrollPerDetent,
                         e.x(), e.y(), window()->GetActualPhysicalWidth(),
                         window()->GetActualPhysicalHeight())) {
      ea::wheel = 0;
      e.set_handled(true);
      return;
    }
    auto page = ea::menuFocus.Owner(ea::GameFrameCount());
    int steps = scroll.Steps(page, float(e.scroll_y()) / rex::ui::MouseEvent::kScrollPerDetent);
    if (page != ea::wheelOwner.exchange(page) || ea::wheel.load() * e.scroll_y() < 0) ea::wheel = 0;
    if (steps) ea::wheel = std::clamp(ea::wheel.load() + steps, -6, 6);
    e.set_handled(true);
  }

  void OnKeyDown(rex::ui::KeyEvent& event) override {
    ea::prompts::Pc(ea::prompts::Keyboard);
    if(ea::book::Key(ea::GameFrameCount(),int(event.virtual_key()))){
      event.set_handled(true);return;
    }
    using Key = rex::ui::VirtualKey;
    if (ea::play::sprintKey ? int(event.virtual_key()) == (ea::play::sprintKey==1 ? 86 : 67) :
        (event.virtual_key()==Key::kShift || event.virtual_key()==Key::kLShift || event.virtual_key()==Key::kRShift))
      ea::play::sprint = true;
    ea::menuFocus.Cancel();
    if (event.virtual_key()==Key::kF5 && ea::play::Now()<=ea::checkpoints::browserUntil){
      if(!event.prev_state())ea::checkpoints::request=true;
      event.set_handled(true);return;
    }
    if (event.virtual_key() == rex::ui::VirtualKey::kF2 && !event.is_shift_pressed() &&
        !event.is_ctrl_pressed() && !event.is_alt_pressed()) {
      if (!event.prev_state()) {
        EndOrbit();
        ea::ReleasePointer();
      }
      event.set_handled(true);
      return;
    }
    if (ea::IsFrameCaptureKey(event) || ea::IsBurstKey(event)) {
      try {
        if (!event.prev_state() && runtime() && runtime()->graphics_system()) {
          auto* presenter = runtime()->graphics_system()->presenter();
          std::filesystem::path saved;
          std::string error;
          auto capture = ea::IsBurstKey(event) ? ea::CaptureBurst : ea::CaptureFrame;
          if (presenter &&
              capture(*presenter, cache_root().parent_path() / "captures", saved, error)) {
            REXLOG_INFO("EA screenshot saved: {} (guest output before presenter scaling/overlays)",
                        saved.string());
          } else {
            REXLOG_WARN("EA screenshot failed: {}", presenter ? error : "Presenter is unavailable");
          }
        }
      } catch (const std::exception& error) {
        REXLOG_WARN("EA screenshot failed: {}", error.what());
      }
      event.set_handled(true);
      return;
    }
    if (event.virtual_key() == rex::ui::VirtualKey::kF7 &&
        !event.is_ctrl_pressed() && !event.is_shift_pressed() && !event.is_alt_pressed()) {
      if (!event.prev_state()) {
        ea::play::automatic = !ea::play::automatic.load();
        if(!ea::play::Remember("auto-dialogue.txt",ea::play::automatic.load())) REXLOG_WARN("EA dialogue preference write failed");
        ea::play::noticeUntil = ea::play::Now() + 2000;
        REXLOG_INFO("EA auto dialogue: {}", ea::play::automatic.load());
      }
      event.set_handled(true);
      return;
    }
    if (IsTimingKey(event)) {
      if (!event.prev_state()) ea::ToggleOriginalTiming();
      event.set_handled(true);
      return;
    }
    if (ea::IsFpsCounterKey(event)) {
      // SDL reports prev_state for key-repeat: holding F6 toggles only once.
      if (ea::ShouldToggleFpsCounter(event) && imgui_drawer()) {
        if (fps_counter_)
          fps_counter_.reset();
        else
          fps_counter_ = std::make_unique<ea::FpsCounterDialog>(imgui_drawer());
        REXLOG_INFO("FPS counter {}", fps_counter_ ? "shown" : "hidden");
      }
      event.set_handled(true);
      return;
    }
    if (REXCVAR_GET(ea_trace_input)) {
      REXLOG_INFO("Host key down: {:02X}", static_cast<uint16_t>(event.virtual_key()));
    }
    // ReXApp's private override delegates directly to this SDK dispatcher.
    rex::ui::ProcessKeyEvent(event);
  }

  void OnKeyUp(rex::ui::KeyEvent& event) override {
    using Key = rex::ui::VirtualKey;
    if (ea::play::sprintKey ? int(event.virtual_key()) == (ea::play::sprintKey==1 ? 86 : 67) :
        (event.virtual_key()==Key::kShift || event.virtual_key()==Key::kLShift || event.virtual_key()==Key::kRShift))
      ea::play::sprint = false;
    if (event.virtual_key() == rex::ui::VirtualKey::kF2) {
      event.set_handled(true);
      return;
    }
    if (event.virtual_key() == rex::ui::VirtualKey::kF7 ||
        IsTimingKey(event) ||
        ea::IsFpsCounterKey(event) || ea::IsFrameCaptureKey(event) || ea::IsBurstKey(event)) {
      event.set_handled(true);
      return;
    }
    if (REXCVAR_GET(ea_trace_input)) {
      REXLOG_INFO("Host key up: {:02X}", static_cast<uint16_t>(event.virtual_key()));
    }
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override { ea::book::Configure(atlas); }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    ea::ReleasePointer();
    window()->SetCursorVisibility(rex::ui::Window::CursorVisibility::kHidden);
    ea::book::SetDrawer(immediate_drawer());
    pointer_ = std::make_unique<ea::PointerDialog>(drawer);
    if (REXCVAR_GET(ea_show_fps)) fps_counter_ = std::make_unique<ea::FpsCounterDialog>(drawer);
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
    if (rex::cvar::GetFlagSource("mnk_mode") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("mnk_mode", "true");
    }
    ea::play::sprintKey=REXCVAR_GET(ea_sprint_key);
    // The MNK driver matches modifiers exactly. Retain the original movement
    // bindings and add their shifted counterparts for this session.
    for (auto key : {"keybind_lstick_up", "keybind_lstick_down", "keybind_lstick_left",
                     "keybind_lstick_right"}) {
      auto original = rex::cvar::GetFlagByName(key);
      auto expanded = original;
      std::string_view remaining(original);
      while (!remaining.empty()) {
        auto comma = remaining.find(',');
        auto token = remaining.substr(0, comma);
        if (token.size() == 1 && token.find('+') == token.npos) {
          auto shifted = "Shift+" + std::string(token);
          if (original.find(shifted) == original.npos) expanded += "," + shifted;
        }
        if (comma == remaining.npos) break;
        remaining.remove_prefix(comma + 1);
      }
      if (expanded != original) rex::cvar::SetFlagByName(key, expanded);
    }
  }
  void OnPostSetup() override {
#if defined(_WIN32)
    // Batch short primary buffers until swap. Explicit readbacks and fences
    // can still force submission. Preserve command-line overrides.
    constexpr auto submit = "d3d12_submit_on_primary_buffer_end";
    if (REXCVAR_GET(ea_fps_limit) == 60 &&
        rex::cvar::GetFlagSource(submit) == rex::cvar::Source::kDefault)
      rex::cvar::SetFlagByName(submit, "false");
    REXLOG_INFO("EA graphics: submit on primary buffer end={}", rex::cvar::GetFlagByName(submit));
#endif
    ea::prompts::Configure([](std::string_view key){return rex::cvar::GetFlagByName(key);});
    ea::checkpoints::folder = user_data_root() / "Checkpoints";
    ea::checkpoints::expected = std::filesystem::is_regular_file(game_data_root() / "chr/c7200comp.bnd") ? 142 : 112;
    ea::checkpoints::Init();
    ea::play::RestoreOptions(cache_root().parent_path(),REXCVAR_GET(ea_auto_dialogue));
    REXLOG_INFO("EA restored controls: speed={} auto={} sprint={}",ea::play::speed.load(),ea::play::automatic.load(),ea::play::sprintKey);
    if (auto* input = dynamic_cast<rex::input::InputSystem*>(runtime()->input_system()))
      ea::ConfigureInput(*input);
    // The plugin has now registered vsync. Its worker reads it on every tick.
    // Change only its throttle; retain the guest video mode and timebase.
    rex::cvar::SetFlagByName("vsync", REXCVAR_GET(ea_fps_limit) == 0 ? "true" : "false");
    REXLOG_INFO("EA timing/detail: fps_limit={}, vsync={}, video_hz={}, texture_lod_bias={}",
                REXCVAR_GET(ea_fps_limit), rex::cvar::GetFlagByName("vsync"),
                rex::cvar::GetFlagByName("video_mode_refresh_rate"),
                rex::cvar::GetFlagByName("ea_texture_lod_bias"));
    if (REXCVAR_GET(ea_fps_limit) != 0 && REXCVAR_GET(ea_fps_limit) != 30) {
      if (REXCVAR_GET(ea_timing_correction)) {
        REXLOG_INFO(
            "Engine timing correction is active. Normal-speed 60 FPS has been checked in the "
            "opening area; campaign and higher-rate validation are ongoing.");
      } else {
        REXLOG_WARN(
            "Experimental FPS can accelerate Enchanted Arms gameplay. Normal-speed high FPS is not "
            "validated; use Original for normal play.");
      }
    }
    // GPU flags register when the renderer plugin loads. Record their applied
    // values here so a playtest report can distinguish them from launcher intent.
    REXLOG_INFO(
        "EA renderer flags: scale={}, draw_x={}, draw_y={}, AF={}, target_path={}, "
        "invalid_fetch={}, async_shaders={}, occlusion_queries={}",
        rex::cvar::GetFlagByName("resolution_scale"),
        rex::cvar::GetFlagByName("draw_resolution_scale_x"),
        rex::cvar::GetFlagByName("draw_resolution_scale_y"),
        rex::cvar::GetFlagByName("anisotropic_override"),
        rex::cvar::GetFlagByName("render_target_path_d3d12"),
        rex::cvar::GetFlagByName("gpu_allow_invalid_fetch_constants"),
        rex::cvar::GetFlagByName("async_shader_compilation"),
        rex::cvar::GetFlagByName("occlusion_query_enable"));
    REXLOG_INFO(
        "EA coherency flags: readback_resolve={}, memexport={}, fast_memexport={}, page_state={}",
        rex::cvar::GetFlagByName("readback_resolve"),
        rex::cvar::GetFlagByName("readback_memexport"),
        rex::cvar::GetFlagByName("readback_memexport_fast"),
        rex::cvar::GetFlagByName("clear_memory_page_state"));
    REXLOG_INFO(
        "EA presentation flags: output={}, AA={}, FSR_reduction={}, CAS_sharpness={}, "
        "dither={}, fullscreen={}, letterbox={}, tearing={}, native_2x_msaa={}",
        rex::cvar::GetFlagByName("present_effect"), rex::cvar::GetFlagByName("swap_post_effect"),
        rex::cvar::GetFlagByName("present_fsr_sharpness_reduction"),
        rex::cvar::GetFlagByName("present_cas_additional_sharpness"),
        rex::cvar::GetFlagByName("present_dither"), rex::cvar::GetFlagByName("fullscreen"),
        rex::cvar::GetFlagByName("present_letterbox"),
        rex::cvar::GetFlagByName("d3d12_allow_variable_refresh_rate_and_tearing"),
        rex::cvar::GetFlagByName("native_2x_msaa"));
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    // Staged executables live in bin/; developer builds in .local/build/<config>.
    const auto executable_folder = rex::filesystem::GetExecutableFolder();
    auto project = executable_folder;
    for (int depth = 0; depth < 5; ++depth) {
      if (std::filesystem::is_regular_file(project / "enchantedarmsrecomp_manifest.toml")) {
        break;
      }
      project = project.parent_path();
    }
    const auto game = project / ".local/game";
    if (!std::filesystem::is_regular_file(game / "default.xex")) {
      return;
    }
    const auto local = project / ".local/runtime";
    std::filesystem::create_directories(local);
    if (paths.game_data_root.empty()) {
      paths.game_data_root = game;
    }
    ea::book::SetRoot(paths.game_data_root, project / ".local/golem-models-v2");
    if (rex::cvar::GetFlagByName("user_data_root").empty()) {
      // Direct developer launches can still find saves from older installations.
      // The launcher migrates those saves and supplies the selected folder explicitly.
      const auto saves = project / "Saves";
      paths.user_data_root =
          !std::filesystem::exists(saves) && std::filesystem::is_directory(local / "user")
              ? local / "user"
              : saves;
    }
    if (rex::cvar::GetFlagByName("cache_root").empty()) {
      paths.cache_root = local / "cache";
    }
    paths.config_path = local / "settings.toml";
    if (rex::cvar::GetFlagByName("log_file").empty()) {
      rex::cvar::SetFlagByName("log_file", (local / "desktop-boot.log").string());
    }
  }

  // Opt-in local diagnostic: inspect indirect callbacks that static discovery
  // missed. The loaded image stays in a caller-selected private workspace file.
  void OnPostLoadXexImage() override {
#if defined(_WIN32)
    char* dump_path = nullptr;
    size_t path_size = 0;
    if (_dupenv_s(&dump_path, &path_size, "EA_RECOMP_DUMP_IMAGE") != 0) {
      return;
    }
    std::unique_ptr<char, decltype(&std::free)> owned_path(dump_path, &std::free);
#else
    const char* dump_path = std::getenv("EA_RECOMP_DUMP_IMAGE");
#endif
    if (dump_path && *dump_path) {
      std::ofstream output(dump_path, std::ios::binary);
      if (output) {
        const auto* image = runtime()->memory()->TranslateVirtual<const char*>(REX_IMAGE_BASE);
        output.write(image, REX_IMAGE_SIZE);
      }
    }
  }

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<EnchantedarmsrecompApp>(
        new EnchantedarmsrecompApp(ctx, "enchantedarmsrecomp", PPCImageConfig));
  }

 private:
  static bool IsTimingKey(const rex::ui::KeyEvent& event) {
    return event.virtual_key() == rex::ui::VirtualKey::kF6 && event.is_shift_pressed() &&
           !event.is_ctrl_pressed() && !event.is_alt_pressed() && !event.is_super_pressed();
  }
  std::unique_ptr<ea::FpsCounterDialog> fps_counter_;

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}
  // void OnPostSetup() override {}
  // void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {}
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  // void OnShutdown() override {}
  // void OnConfigurePaths(rex::PathConfig& paths) override {}
};
