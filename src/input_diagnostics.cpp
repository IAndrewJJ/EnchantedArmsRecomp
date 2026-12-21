#include "checkpoints.h"
#include "cheat_rules.h"
#include "guest_memory.h"
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/input/input_system.h>

#include <array>
#include <bit>

#include "battle_pointer.h"
#include "commerce_pointer.h"
#include "generated/default/enchantedarmsrecomp_init.h"
#include "input_controls.h"
#include "input_transform.h"
#include "pointer.h"
#include "play_options.h"
#include "timing_correction.h"
REXCVAR_DEFINE_STRING(ea_pointer, "BAQMAAAAAAAAAA", "Enchanted Arms/Input",
                      "Mouse masks for controller actions");

REXCVAR_DEFINE_STRING(ea_pad_map, "0,1,2,3,4,5,6,7,8,9,10,11,12,13", "Enchanted Arms/Input",
                      "Physical controller button source for each game action")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(ea_left_deadzone, 0.0, "Enchanted Arms/Input",
                      "Additional radial left-stick dead zone")
    .range(0.0, 0.4);
REXCVAR_DEFINE_DOUBLE(ea_right_deadzone, 0.0, "Enchanted Arms/Input",
                      "Additional radial right-stick dead zone")
    .range(0.0, 0.4);
REXCVAR_DEFINE_DOUBLE(ea_camera_response, 1.0, "Enchanted Arms/Input",
                      "Right-stick response multiplier")
    .range(0.25, 2.0);
REXCVAR_DEFINE_BOOL(ea_invert_camera_y, false, "Enchanted Arms/Input",
                    "Invert right-stick camera Y");
REXCVAR_DEFINE_BOOL(ea_swap_triggers, false, "Enchanted Arms/Input", "Swap the physical triggers");

namespace ea {
void ConfigureInput(rex::input::InputSystem& input) {
  // This is a single-player title. Newly connected pads may have a new ordinal;
  // share them with guest player 0 instead of stranding them on player 2/3/4.
  input.SetDeviceAssignment(std::make_unique<rex::input::SharedAssignment>());
}
}  // namespace ea

REXCVAR_DEFINE_BOOL(ea_trace_input, false, "Enchanted Arms",
                    "Log host key events and guest controller transitions");

// Preserve the original wrapper's status and packet, then transform successful
// input samples. Defaults leave all button and stick values unchanged.
REX_HOOK_RAW(sub_82621788) {
  // 822E427C checks connectivity. Only 822E3A04 decodes buttons and sticks.
  const bool gameplay = ctx.lr == 0x822E3A04;
  const auto user = ctx.r3.u32;
  const auto state = ctx.r4.u32;
  __imp__sub_82621788(ctx, base);
  if (ctx.r3.u32 == 0 && state && user < 4) {
    static const auto mapping = ea::ParseButtonMap(REXCVAR_GET(ea_pad_map));
    const auto buttons = REX_LOAD_U16(state + 4);
    const auto pointer = gameplay && user == 0 ? ea::PointerSample() : 0u;
    unsigned mapped = ea::MapButtons(buttons, mapping) | pointer;
    REX_STORE_U16(state + 4, mapped);
    if (gameplay && user == 0) {
      static thread_local ea::play::SpeedButton speedButton;
      const auto frame = ea::GameFrameCount();
      if (speedButton.Sample(mapped, frame && frame <= ea::play::playbackUntil.load() &&
                                     ea::play::focused && frame > ea::play::dialogueUntil.load())) {
        ea::play::speed = ea::play::Next(ea::play::speed.load());
        if(!ea::play::Remember("combat-speed.txt",ea::play::speed.load())) REXLOG_WARN("EA speed preference write failed");
        REXLOG_INFO("EA combat speed: {}x", ea::play::speed.load());
      }
      static thread_local unsigned previous = 0;
      const unsigned pressed = mapped & ~previous & 0xF3F0;
      previous = mapped;
      if (pressed) REXLOG_INFO("EA session action: pressed={:04X}", pressed);
    }
    int16_t lx = int16_t(REX_LOAD_U16(state + 8)), ly = int16_t(REX_LOAD_U16(state + 10));
    int16_t rx = int16_t(REX_LOAD_U16(state + 12)), ry = int16_t(REX_LOAD_U16(state + 14));
    if (gameplay && user == 0) {
      static const double sensitivity = rex::cvar::Query<double>("mnk_sensitivity");
      static thread_local unsigned last = 0;
      static thread_local bool moving = false;
      bool moved = ea::dragging && ea::motion.Apply(rx, ry, sensitivity);
      if (REXCVAR_GET(ea_trace_input) && ((pointer && pointer != last) || (moved && !moving)))
        REXLOG_INFO("EA pointer gameplay: buttons={:04X}, stick=({}, {})", pointer, rx, ry);
      last = pointer;
      moving = ea::dragging && (moving || moved);
    }
    if(gameplay && user==0) ea::prompts::Observe(buttons,lx,ly,rx,ry);
    ea::AdjustStick(lx, ly, REXCVAR_GET(ea_left_deadzone), 1.0, false);
    ea::AdjustStick(rx, ry, REXCVAR_GET(ea_right_deadzone), REXCVAR_GET(ea_camera_response),
                    REXCVAR_GET(ea_invert_camera_y));
    if (gameplay && user == 0) {
      ea::book::Input(ea::GameFrameCount(), mapped, lx, ly);
      REX_STORE_U16(state + 4, mapped);
    }
    REX_STORE_U16(state + 8, uint16_t(lx));
    REX_STORE_U16(state + 10, uint16_t(ly));
    REX_STORE_U16(state + 12, uint16_t(rx));
    REX_STORE_U16(state + 14, uint16_t(ry));
    if (REXCVAR_GET(ea_swap_triggers)) {
      auto left = REX_LOAD_U8(state + 6), right = REX_LOAD_U8(state + 7);
      REX_STORE_U8(state + 6, right);
      REX_STORE_U8(state + 7, left);
    }
  }
  if (!REXCVAR_GET(ea_trace_input) || user >= 4) {
    return;
  }
  const auto status = ctx.r3.u32;
  const auto buttons = status == 0 && state ? REX_LOAD_U16(state + 4) : 0;
  struct Snapshot {
    bool seen = false;
    uint32_t status = 0;
    uint16_t buttons = 0;
  };
  static thread_local std::array<Snapshot, 4> previous;
  auto& last = previous[user];
  if (!last.seen || last.status != status || last.buttons != buttons) {
    REXLOG_INFO("Guest input: user={}, status={:08X}, buttons={:04X}", user, status, buttons);
    last = {true, status, static_cast<uint16_t>(buttons)};
  }
}

namespace {
// The active list owns a focus group and a table of up to 16 row widgets.
// The save browser uses five widgets per slot. Its first widget owns focus.
void UpdateMouseFocus(PPCContext& ctx, uint8_t* base, bool slots) {
  const uint32_t menu = ctx.r3.u32;
  if (slots && REX_LOAD_U32(menu) != 0x8208F548) return;
  if (slots && (!ea::LoadBrowser(REX_LOAD_U32(menu + 1504)) ||
                (REX_LOAD_U32(menu + 0x5a4) != 2 && !REX_LOAD_U32(menu + 1784))))
    ea::checkpoints::Cancel();
  if (REX_LOAD_U32(menu + (slots ? 0x5a4 : 0x4a0)) != 2) return;  // opening, closing or inactive
  // The shared message box may overlap an otherwise active save browser.
  // Changing its backing slot during a prompt can redirect the pending load.
  const auto dialog = REX_LOAD_U32(0x82766B0C);
  if (dialog && REX_LOAD_U32(dialog + 0x58)) {
    if(slots)ea::checkpoints::Cancel();
    // The dialog handles its own buttons in the widget pass.
    return;
  }
  if (slots && REX_LOAD_U32(menu + 0x6f8) != 0) {
    ea::checkpoints::Cancel();
    ea::menuFocus.Block(ea::GameFrameCount(), false);
    return;
  }
  const auto group = REX_LOAD_U32(menu + 0x44);
  if (!group || REX_LOAD_U32(group) != 0x8208E500 || REX_LOAD_U32(group + 16) != menu) return;
  const auto first = REX_LOAD_U32(menu + (slots ? 0x108 : 0xf0));
  const auto count = REX_LOAD_U32(menu + (slots ? 0xf8 : 0xe0));
  const auto capacity = REX_LOAD_U32(menu + (slots ? 0xfc : 0xe4));
  const auto offset = REX_LOAD_U32(menu + (slots ? 0x100 : 0xe8));
  if (capacity == 0 || capacity > (slots ? 8u : 16u) || offset >= count) return;
  const auto focused = REX_LOAD_U32(group + 0x90);
  if (!focused || REX_LOAD_U32(focused + 16) != group) return;
  const auto current = REX_LOAD_U32(focused + 8) - first;
  const auto visible = std::min(capacity, count - offset);
  const unsigned stride = slots ? 20 : 4;
  if (current >= visible || REX_LOAD_U32(menu + 0x50 + stride * current) != focused) return;
  int x = 0, y = 0;
  bool click = false;
  const auto frame = ea::GameFrameCount();
  const bool main =
      !slots && REX_LOAD_U32(menu) == ea::book::Main && visible == 9 && first == 20002;
  bool point = ea::menuFocus.Poll(frame, menu, x, y, click, main ? 3 : 2);
  if (slots && ea::LoadBrowser(REX_LOAD_U32(menu + 1504))) {
    namespace cp = ea::checkpoints;
    auto now = ea::play::Now();
    cp::browserUntil = now + 100;
    bool hit = point && cp::Hit(x, y);
    const bool resume = cp::available && now < cp::resumeUntil.exchange(0) &&
                        REX_LOAD_U32(menu + 1504) == 6;
    if (cp::request.exchange(false) || (hit && click) || resume) {
      if (!resume && !cp::Confirm(now)) return;
      try {
        std::lock_guard guard(cp::mutex);
        auto data = cp::Read(cp::Current());
        auto buffer = REX_LOAD_U32(menu + 1788);
        ea::GuestMemory mem(rex::system::kernel_state()->memory());
        if (data.empty() || !mem.Writable(buffer, cp::Size)) {
          cp::failureUntil = now + 3000;
          return;
        }
        // Native slot reads (822074C0) register the signed-in player before
        // dispatching state 6. A direct checkpoint read skips that file I/O.
        auto user = ctx;
        sub_82301738(user, base);
        const unsigned player = user.r3.u32;
        const auto storage = REX_LOAD_U32(0x82766B88);
        if (!storage || player >= 4) {
          cp::failureUntil = now + 3000;
          REXLOG_WARN("EA checkpoint load stopped: no active save profile");
          return;
        }
        const auto profile = storage + 352 + player * 8;
        const bool empty = !REX_LOAD_U32(profile) && !REX_LOAD_U32(profile + 4);
        auto profileCall = [&](auto routine) {
          auto call = ctx;
          call.r3.u64 = storage;
          call.r4.u64 = player;
          routine(call, base);
          return call.r3.u32 != 0;
        };
        if (!cp::PrepareProfile(player, empty, [&] { return profileCall(sub_8228ACE0); },
                                [&] { return profileCall(sub_8228AD58); })) {
          cp::failureUntil = now + 3000;
          REXLOG_WARN("EA checkpoint load stopped: save profile verification failed");
          return;
        }
        REXLOG_INFO("EA checkpoint save profile verified");
        // The load browser owns a Size-byte staging allocation. Complete the same
        // state-6 read callback as a normal load, without opening a manual slot.
        std::memcpy(rex::system::kernel_state()->memory()->TranslateVirtual(buffer), data.data(),
                    data.size());
      } catch (...) {
        cp::failureUntil = now + 3000;
        return;
      }
      REX_STORE_U8(menu + 1868, 0);
      REX_STORE_U8(menu + 1869, 0);
      REX_STORE_U32(menu + 1784, 6);
      auto call = ctx;
      call.r4.u64 = 60508;
      call.r5.u64 = 2;
      call.r6.u64 = 1;
      sub_82208208(call, base);
      call = ctx;
      call.r3.u64 = menu + 1492;
      sub_82208468(call, base);
      REXLOG_INFO("EA direct checkpoint load: state={}", REX_LOAD_U32(menu + 1784));
      return;
    }
    if (hit) return;
    if (click) cp::confirmUntil = 0;
  }
  int target = -1;
  if (main) {
    ea::MarkMainMenuFrame();
    unsigned enabled = 0;
    for (unsigned i = 0; i < visible; ++i) {
      auto r = REX_LOAD_U32(menu + 0x50 + 4 * i);
      if (r && REX_LOAD_U32(r + 16) == group && REX_LOAD_U32(r + 24) && REX_LOAD_U32(r + 28))
        enabled |= 1u << i;
    }
    target = ea::book::Update(frame, menu, current, enabled, point, x, y, click);
    if (target < 0) return;
  } else if (!point)
    return;
  for (unsigned i = 0; i < visible; ++i) {
    auto row = REX_LOAD_U32(menu + 0x50 + stride * i);
    if (!row || REX_LOAD_U32(row + 16) != group || REX_LOAD_U32(row + 8) != first + i ||
        !REX_LOAD_U32(row + 24) || !REX_LOAD_U32(row + 28))
      continue;
    auto box = REX_LOAD_U32(row + 20);
    if (main ? int(i) != target
             : !box || !ea::RowHit(x, y, slots ? 165 : REX_LOAD_U16(box + 4), REX_LOAD_U16(box + 6),
                                   REX_LOAD_U16(box + 8), REX_LOAD_U16(box + 10)))
      continue;
    if (current != i) {
      // The native focus setter dispatches blur/focus events and refreshes
      // the arrow, help text and preview. Preserve the enclosing PPC call.
      auto call = ctx;
      call.r3.u64 = group;
      call.r4.u64 = row;
      sub_82322048(call, base);
    }
    if (REX_LOAD_U32(group + 0x90) != row) return;
    if (click || (current != i && REXCVAR_GET(ea_trace_input)))
      REXLOG_INFO("EA menu focus: list={:08X}, row={}, click={}", REX_LOAD_U32(menu), i, click);
    if (click) ea::tapped.fetch_or(0x1000);
    return;
  }
}
}  // namespace
REX_HOOK_RAW(sub_8220B478) {
  UpdateMouseFocus(ctx, base, false);
  __imp__sub_8220B478(ctx, base);
}
REX_HOOK_RAW(sub_8220E8D0) {
  UpdateMouseFocus(ctx, base, true);
  __imp__sub_8220E8D0(ctx, base);
}

namespace {
struct BattleBoard {
  uint32_t world, controller;
  int cols, rows;
  ea::BattleView view;

  static std::optional<BattleBoard> Read(uint8_t* base) {
    auto root = REX_LOAD_U32(0x82766AA4);
    if (!root) return {};
    auto battle = REX_LOAD_U32(root);
    if (!battle || REX_LOAD_U32(battle) != 0x8208A210) return {};
    auto world = battle + 4, ctl = REX_LOAD_U32(world + 8), camera = REX_LOAD_U32(world + 0xf358);
    if (!ctl || REX_LOAD_U32(ctl) != 0x8208A048 || REX_LOAD_U32(ctl + 4) != world + 8 || !camera ||
        REX_LOAD_U32(camera) != 0x82089B98)
      return {};
    auto config = REX_LOAD_U32(0x82766A98);
    if (!config) return {};
    auto field = REX_LOAD_U32(config + 48);
    if (!field) return {};
    auto grid = REX_LOAD_U32(field + 12);
    if (!grid) return {};
    auto f = [&](int off) { return std::bit_cast<float>(uint32_t(REX_LOAD_U32(camera + off))); };
    return BattleBoard{
        world,
        ctl,
        int(REX_LOAD_U8(grid + 13)),
        int(REX_LOAD_U8(grid + 12)),
        {f(68), f(72), f(76), f(100), f(104), f(108), f(116), f(120), f(124), f(168)}};
  }

  // Fixed patterns already contain a list of affected units. Only those units
  // may confirm this preview. Never substitute a different attack or target.
  bool PreviewHit(uint8_t* base, int px, int py) const {
    auto cell = view.Pick(px, py, cols, rows);
    if (!cell || REX_LOAD_U32(world + 12) != 9) return false;
    auto n = REX_LOAD_U32(controller + 0x1850), list = REX_LOAD_U32(controller + 0x184c);
    if (!n || n > 40 || list != controller + 0x1858) return false;
    bool enemy = cell->y < 0;
    int x = enemy ? cols - 1 - cell->x : cell->x, y = enemy ? -1 - cell->y : cell->y;
    for (unsigned i = 0; i < n; ++i) {
      auto unit = REX_LOAD_U32(list + 4 * i);
      if (!unit || REX_LOAD_U32(unit + 0x3dcc) != unsigned(enemy)) continue;
      if (ea::InTile(x, y, REX_LOAD_U32(unit + 900), REX_LOAD_U32(unit + 904),
                     REX_LOAD_U32(unit + 508)))
        return true;
    }
    return false;
  }
};
void GridPointer(PPCContext& ctx, uint8_t* base) {
  auto board = BattleBoard::Read(base);
  if (!board || ctx.r5.u32 != board->world || ctx.r3.u32 != board->world + 8 + 0x30) return;
  auto cursor = ctx.r3.u32;
  auto dlg = REX_LOAD_U32(0x82766B0C);
  if (dlg && REX_LOAD_U32(dlg + 0x58)) return;
  int px, py;
  bool click;
  if (!ea::menuFocus.Poll(ea::GameFrameCount(), ctx.lr, px, py, click, 2)) return;
  auto tile = board->view.Pick(px, py, board->cols, board->rows);
  if (!tile) return;
  int x = tile->x, y = tile->y;
  const bool enemy = y < 0;
  auto locked = REX_LOAD_U32(cursor + 20), side = REX_LOAD_U32(cursor + 24);
  if (locked && side != unsigned(enemy)) return;
  auto unit = REX_LOAD_U32(cursor);
  unsigned size = unit ? REX_LOAD_U32(unit + 508) : 1;
  if (!size || size > unsigned(std::min(board->cols, board->rows))) return;
  int localX = enemy ? board->cols - 1 - x : x, localY = enemy ? -1 - y : y;
  if (localX + int(size) > board->cols || localY + int(size) > board->rows) return;
  // The targeting mask uses mirrored coordinates on the opposing field.
  if (REX_LOAD_U32(cursor + 28)) {
    if (REX_LOAD_U32(cursor + 32) != unsigned(enemy)) return;
    auto mask = board->world + 0xf5b8 + (enemy ? 0x2c24 : 0);
    if (!REX_LOAD_U32(mask + 0xbb8 + 44 * (16 * localY + localX))) return;
  }
  REX_STORE_U32(cursor + 4, x);
  REX_STORE_U32(cursor + 8, y);
  if (locked) {
    REX_STORE_U32(cursor + 12, localX);
    REX_STORE_U32(cursor + 16, localY);
  }
  if (click) {
    REXLOG_INFO("EA grid click: phase={:08X}, tile=({}, {})", uint32_t(ctx.lr), x, y);
    ea::tapped.fetch_or(0x1000);
  }
}
}  // namespace
REX_HOOK_RAW(sub_8217EFB8) {
  GridPointer(ctx, base);
  __imp__sub_8217EFB8(ctx, base);
}

// Press Start has no selectable row. Its own update runs even while the
// three title buttons are hidden, before the button group starts polling.
REX_HOOK_RAW(sub_82209F58) {
  const auto o = ctx.r3.u32;
  const auto title = REX_LOAD_U32(0x82766af8);
  const auto message = REX_LOAD_U32(0x82766b0c);
  if (title && REX_LOAD_U32(title) == 0x8208F870 && REX_LOAD_U32(title + 20) == o &&
      REX_LOAD_U32(o) == 0x8208F6E0 && REX_LOAD_U32(o + 0x5c) == 1 &&
      (!message || !REX_LOAD_U32(message + 0x58))) {
    ea::checkpoints::pendingVictory = false;
    ea::checkpoints::resumeUntil = 0;
    int x, y;
    bool click;
    if (ea::menuFocus.Poll(ea::GameFrameCount(), o + 1, x, y, click, 3) && click)
      ea::tapped.fetch_or(0x10);
  }
  __imp__sub_82209F58(ctx, base);
}

// Hit-test additional native button groups using the same rectangle and enabled
// flag as the game. List pages above have larger row hit areas and take priority.
REX_HOOK_RAW(sub_82321AB0) {
  const auto g = ctx.r3.u32;
  auto process = [&] {
    if (REX_LOAD_U32(g) != 0x8208E500 || !REX_LOAD_U32(g + 24) || !REX_LOAD_U32(g + 28)) return;
    auto o = REX_LOAD_U32(g + 16), focus = REX_LOAD_U32(g + 0x90);
    if (!o || !focus || REX_LOAD_U32(o + 0x44) != g) return;
    const auto kind = REX_LOAD_U32(focus);
    const bool options = REX_LOAD_U32(o) == 0x820957b0 || REX_LOAD_U32(o) == 0x82095598;
    if (kind != 0x820A0FD0 && !(options && (kind == 0x820a0190 || kind == 0x820954c0))) return;
    auto dlg = REX_LOAD_U32(0x82766B0C);
    bool modal = dlg && REX_LOAD_U32(dlg + 0x58);
    if (modal ? o != dlg : o == dlg) return;
    auto vt = REX_LOAD_U32(o);
    if (vt == ea::book::Main || vt == 0x8208F548 || REX_LOAD_U32(vt + 8) == 0x8220B7E0 ||
        REX_LOAD_U32(vt + 12) == 0x8220B8A8)
      return;
    auto entries = REX_LOAD_U32(g + 0x40), n = REX_LOAD_U32(g + 0x44);
    if (!entries || !n || n > 512) return;
    const auto family = REX_LOAD_U32(focus + 12);
    const auto counter = REX_LOAD_U32(0x82766B08);
    const bool quantity = counter && REX_LOAD_U32(counter) == 0x82093F98 &&
                          REX_LOAD_U32(counter + 0x58);
    if (!modal && quantity && counter != o) return;
    const auto frame = ea::GameFrameCount();
    auto setFocus = [&](uint32_t row) {
      if (row != REX_LOAD_U32(g + 0x90)) {
        auto call = ctx;
        call.r3.u64 = g;
        call.r4.u64 = row;
        sub_82322048(call, base);
      }
      return REX_LOAD_U32(g + 0x90) == row;
    };
    if (vt == 0x8208F6E0) {
      const auto title = REX_LOAD_U32(0x82766af8);
      if (!title || REX_LOAD_U32(title) != 0x8208F870 || REX_LOAD_U32(title + 20) != o ||
          REX_LOAD_U32(title + 0xec) != o)
        return;
      const auto phase = REX_LOAD_U32(o + 0x5c);
      int x, y;
      bool click;
      if (phase != 2 || family != 10101) return;
      namespace cp = ea::checkpoints;
      const auto now = ea::play::Now();
      cp::titleUntil = now + 90;
      static thread_local uint32_t dimmed = 0;
      const bool point = ea::menuFocus.Poll(frame, o, x, y, click, 3);
      const bool over = point && cp::available && ea::ContinueHit(x, y);
      // Use the native blur/focus events for the painted selection. Keep
      // the group pointer intact for keyboard and controller navigation.
      if (dimmed && dimmed != focus) dimmed = 0;
      if (point || ea::prompts::device != ea::prompts::Mouse) {
        if (over != bool(dimmed)) {
          auto visual = ctx;
          visual.r3.u64 = focus;
          visual.r4.u64 = over ? 8 : 7;
          visual.r5.u64 = focus;
          visual.r6.u64 = 0;
          sub_82314588(visual, base);
          dimmed = over ? focus : 0;
        }
      }
      if (!point) return;
      if (over) {
        // Hover belongs to the painted button alone. On click dispatch the
        // native title transition once, without moving focus or pressing A.
        if (click && now >= cp::resumeUntil) {
          cp::resumeUntil = now + 12000;
          cp::titleUntil = 0;
          auto call = ctx;
          call.r3.u64 = o;
          dimmed = 0;
          sub_8220A328(call, base);
          REXLOG_INFO("EA Continue requested from title");
        }
        return;
      }
      const auto id = ea::TitleButton(x, y);
      if (!id) return;
      for (unsigned i = 0; i < n; ++i) {
        auto r = REX_LOAD_U32(entries + 4 * i);
        if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != g ||
            REX_LOAD_U32(r + 8) != id || !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        if (setFocus(r) && click) {
          cp::resumeUntil = 0;
          ea::tapped.fetch_or(0x1000);
        }
        return;
      }
      return;
    }
    if (vt == 0x82092B08 || vt == 0x82094C80) {
      const bool skill = vt == 0x82092B08;
      const unsigned phase = REX_LOAD_U32(o + (skill ? 0x80 : 0x54));
      if (phase > 1) return;
      // The equipped group still updates when the learned panel owns input.
      // Route its pointer to the panel selected by the native input handler.
      const bool learned = skill && phase == 1;
      const auto list = o + (learned ? 0xe0 : 0x88);
      const auto panel = learned ? REX_LOAD_U32(o + 0x6c) : g;
      if (!panel || REX_LOAD_U32(panel) != 0x8208E500 || REX_LOAD_U32(panel + 16) != o ||
          !REX_LOAD_U32(panel + 24) || !REX_LOAD_U32(panel + 28))
        return;
      int x, y;
      bool click;
      if (!ea::menuFocus.Poll(frame, panel, x, y, click, 4)) return;
      unsigned id, index = 0;
      if (skill) {
        const auto bumper = ea::CharacterBumper(x, y);
        if (bumper) {
          if (click) ea::tapped.fetch_or(bumper);
          return;
        }
        const int row = ea::SkillRow(x, y, learned);
        if (row < 0 || REX_LOAD_U32(list) != 0x8209243C ||
            REX_LOAD_U32(list + 0x4c) != panel || REX_LOAD_U32(list + 0x50) != 20602)
          return;
        const unsigned first = REX_LOAD_U32(list + 0x20), count = REX_LOAD_U32(list + 16);
        if (count > 4096 || first >= count || unsigned(row) >= count - first ||
            unsigned(row) >= REX_LOAD_U32(list + 12))
          return;
        id = 20602 + row;
        index = first + row;
      } else {
        if (family != 21201) return;
        id = ea::PartyButton(x, y, phase, REX_LOAD_U32(o + 0x294), REX_LOAD_U32(o + 0x290));
        if (!id) return;
      }
      const auto table = REX_LOAD_U32(panel + 64), size = REX_LOAD_U32(panel + 68);
      if (!table || size > 512) return;
      for (unsigned i = 0; i < size; ++i) {
        auto r = REX_LOAD_U32(table + 4 * i);
        if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != panel ||
            REX_LOAD_U32(r + 8) != id || !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        if (skill) {
          if (REX_LOAD_U32(list + 8) != index || REX_LOAD_U32(panel + 144) != r) {
            auto call = ctx;
            call.r3.u64 = list;
            call.r4.u64 = index;
            sub_8220CEC0(call, base);
          }
          if (REX_LOAD_U32(list + 8) != index || REX_LOAD_U32(panel + 144) != r) return;
        } else if (!setFocus(r))
          return;
        if (click) {
          REXLOG_INFO("EA list click: menu={:08X}, phase={}, id={}", vt, phase, id);
          ea::tapped.fetch_or(0x1000);
        }
        return;
      }
      return;
    }
    if (vt == 0x82095BB8) {
      const auto phase = REX_LOAD_U32(o + 0x3fc);
      int x, y;
      bool click;
      if (phase > 1 || !ea::menuFocus.Poll(frame, o, x, y, click, 3)) return;
      const int row = ea::SwapRow(x, y, phase, REX_LOAD_U32(o + 0x1c8),
                                  REX_LOAD_U32(o + 0x3d8), REX_LOAD_U32(o + 0x3f4));
      if (row < 0) return;
      const unsigned id = (phase ? 50110 : 50102) + row;
      for (unsigned j = 0; j < n; ++j) {
        const auto r = REX_LOAD_U32(entries + 4 * j);
        if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != g ||
            REX_LOAD_U32(r + 8) != id || !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        if (setFocus(r) && REX_LOAD_U32(o + 0x3f8) == unsigned(row) && click)
          ea::tapped.fetch_or(0x1000);
        break;
      }
      return;
    }
    if (ea::CommerceList(vt)) {
      // 822194F8 reads the list index, independently of the visible arrow.
      // Use its own setter and per-screen preview callback. Never call the
      // purchase/exchange handler here, even when confirming an item.
      const auto list = o + 0x50;
      if (REX_LOAD_U32(list) != 0x8209243C || REX_LOAD_U32(o + 0x9c) != g) return;
      const auto first = REX_LOAD_U32(o + 0x70), count = REX_LOAD_U32(o + 0x60);
      const auto capacity = REX_LOAD_U32(o + 0x5c);
      int x, y;
      bool click;
      if (!ea::menuFocus.Poll(frame, o, x, y, click, 3) || first >= count ||
          !capacity || capacity > 16 || count > 4096)
        return;
      for (unsigned i = 0; i < std::min(capacity, count - first); ++i) {
        const auto r = REX_LOAD_U32(o + 0xac + 24 * i);
        if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != g ||
            REX_LOAD_U32(r + 8) != REX_LOAD_U32(o + 0xa0) + i ||
            !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        const auto box = REX_LOAD_U32(r + 20);
        if (!box || x < 130 || x > 590 || std::abs(y - int(REX_LOAD_U16(box + 6)) - 12) > 13)
          continue;
        const unsigned index = first + i;
        if (REX_LOAD_U32(o + 0x58) != index || focus != r) {
          auto call = ctx;
          call.r3.u64 = list;
          call.r4.u64 = index;
          sub_8220CEC0(call, base);
          if (REX_LOAD_U32(o + 0x58) != index) return;
          call = ctx;
          call.r3.u64 = o;
          call.r4.u64 = index;
          switch (vt) {
            case 0x82095918:
              sub_8222CAF8(call, base);
              break;
            case 0x820959C8:
            case 0x82095DA0:
              sub_82232000(call, base);
              break;
            case 0x82095A78:
              sub_8222EEA8(call, base);
              break;
            case 0x82094E00:
              sub_82224120(call, base);
              break;
            case 0x82096C78:
              sub_8223A378(call, base);
              break;
          }
        }
        if (click && REX_LOAD_U32(g + 0x90) == r && REX_LOAD_U32(o + 0x58) == index) {
          REXLOG_INFO("EA widget shop: menu={:08X}, item={}", vt, index);
          ea::tapped.fetch_or(0x1000);
        }
        return;
      }
      return;
    }
    auto valid = [&](uint32_t r) {
      if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != g ||
          REX_LOAD_U32(r + 12) != family || !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
        return false;
      auto box = REX_LOAD_U32(r + 20);
      if (!box) return false;
      int l = REX_LOAD_U16(box + 4), t = REX_LOAD_U16(box + 6), right = REX_LOAD_U16(box + 8),
          bottom = REX_LOAD_U16(box + 10);
      return l < right && t < bottom && right <= 1280 && bottom <= 720;
    };
    if (vt == 0x82093F98) {
      int x, y;
      bool click;
      if (!quantity || !ea::menuFocus.Poll(frame, o, x, y, click, 6)) return;
      for (unsigned i = 0; i < n; ++i) {
        auto r = REX_LOAD_U32(entries + i * 4);
        if (!r || REX_LOAD_U32(r) != 0x820A0FD0 || REX_LOAD_U32(r + 16) != g ||
            !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        const auto id = REX_LOAD_U32(r + 8), box = REX_LOAD_U32(r + 20);
        if (!box || (id != 11001 && id != 11002)) continue;
        const bool confirm = id == 11002;
        const auto hit = ea::CounterButton(x, y, confirm ? REX_LOAD_U16(box + 4) : 510,
            REX_LOAD_U16(box + 6), confirm ? REX_LOAD_U16(box + 8) : 775,
            REX_LOAD_U16(box + 10), confirm);
        if (hit == ea::CounterHit::Miss) continue;
        if (setFocus(r) && click) {
          ea::tapped.fetch_or(confirm ? 0x1000 : hit == ea::CounterHit::Increase ? 8 : 4);
        }
        return;
      }
      return;
    }
    if (vt == 0x820957b0 || vt == 0x82095598 || vt == 0x820948e0) {
      const bool sound = vt == 0x820957b0, enemy = vt == 0x820948e0;
      unsigned first = enemy ? 20602 : sound ? 60102 : 60402;
      if (family != first - 1) return;
      int x, y;
      bool click;
      if (!ea::menuFocus.Poll(frame, o, x, y, click, 4)) return;
      int row = ea::pages::Row(x, y, 120, enemy ? 425 : 650, 106, 55, enemy ? 9 : 4);
      if (row < 0) return;
      for (unsigned i = 0; i < n; i++) {
        auto r = REX_LOAD_U32(entries + 4 * i);
        const bool bar = !enemy && row < (sound ? 3 : 2);
        const unsigned widget = bar ? 0x820a0190 : (sound || enemy) ? 0x820a0fd0 : 0x820954c0;
        if (!r || REX_LOAD_U32(r) != widget || REX_LOAD_U32(r + 16) != g ||
            REX_LOAD_U32(r + 12) != family || REX_LOAD_U32(r + 8) != first + row ||
            !REX_LOAD_U32(r + 24) || !REX_LOAD_U32(r + 28))
          continue;
        if (!setFocus(r) || !click) return;
        if (enemy) {
          ea::tapped.fetch_or(0x1000);
          return;
        }
        if (x < 390) return;
        if (!bar || x < 422 || x > 615) {
          ea::tapped.fetch_or(x < 519 ? 4 : 8);
          return;
        }
        auto slider = REX_LOAD_U32(o + 1232 + row * 8);
        if (slider != r || REX_LOAD_U32(slider + 60) != 0 || REX_LOAD_U32(slider + 64) != 100)
          return;
        auto call = ctx;
        call.r3.u64 = slider;
        call.r4.u64 = ea::pages::Slider(x);
        sub_82324700(call, base);
        call = ctx;
        call.r3.u64 = o;
        call.r4.u64 = first + row;
        if (sound)
          sub_8222B930(call, base);
        else if (row == 0)
          sub_82229320(call, base);
        else
          sub_822293B8(call, base);
        return;
      }
      return;
    }
    if (!valid(focus)) return;
    if (vt == 0x820908D0 || vt == 0x82090970) return;
    if (modal) {
      unsigned buttons = 0;
      for (unsigned i = 0; i < n; i++)
        if (valid(REX_LOAD_U32(entries + 4 * i))) ++buttons;
      if (buttons == 1) {
        ea::menuFocus.Block(ea::GameFrameCount(), true);
        return;
      }
    }
    int x, y;
    bool click;
    const bool confirmation = vt == 0x8208FE88 || vt == 0x82090CA8 || vt == 0x8208F0D8;
    const bool casino = vt == 0x82096AA0 || vt == 0x82096B50 || vt == 0x820969E0;
    const unsigned rank = modal ? 7 : confirmation ? 4 : casino ? 2 : 1;
    if (!ea::menuFocus.Poll(ea::GameFrameCount(), o, x, y, click, rank)) return;
    uint32_t nearest = 0;
    int best = 1000000;
    for (unsigned i = 0; i < n; ++i) {
      auto r = REX_LOAD_U32(entries + 4 * i);
      if (!valid(r)) continue;
      auto box = REX_LOAD_U32(r + 20);
      int l = REX_LOAD_U16(box + 4), t = REX_LOAD_U16(box + 6), right = REX_LOAD_U16(box + 8),
          bottom = REX_LOAD_U16(box + 10);
      if (casino && (x < l || x > right || y < t || y > bottom)) continue;
      if (x < l - 14 || x > right + 14 || y < t - 7 || y > bottom + 7) continue;
      int dx = x - (l + right) / 2, dy = y - (t + bottom) / 2;
      if (dx * dx + dy * dy < best) {
        nearest = r;
        best = dx * dx + dy * dy;
      }
    }
    if (!nearest) return;
    if (nearest != focus) {
      auto call = ctx;
      call.r3.u64 = g;
      call.r4.u64 = nearest;
      sub_82322048(call, base);
    }
    if (click && REX_LOAD_U32(g + 0x90) == nearest) {
      REXLOG_INFO("EA widget click: menu={:08X}, id={}", vt, REX_LOAD_U32(nearest + 8));
      ea::tapped.fetch_or(0x1000);
    }
  };
  process();
  __imp__sub_82321AB0(ctx, base);
}

// Action rows are temporarily hidden during the custom draw pass. Read the
// stable widgets during the skill window's update, before gamepad navigation.
REX_HOOK_RAW(sub_821D55F8) {
  auto process = [&] {
    auto o = ctx.r3.u32;
    if (REX_LOAD_U32(o) != 0x820908D0) return;
    auto g = REX_LOAD_U32(o + 0x44);
    if (!g || !REX_LOAD_U32(g + 24) || !REX_LOAD_U32(g + 28)) return;
    auto dlg = REX_LOAD_U32(0x82766B0C);
    if (dlg && REX_LOAD_U32(dlg + 0x58)) return;
    auto board = BattleBoard::Read(base);
    if (!board || REX_LOAD_U32(board->world + 12) != 9) return;
    int x, y;
    bool click;
    if (!ea::menuFocus.Poll(ea::GameFrameCount(), o, x, y, click, 3)) return;
    if (x >= 72 && x < 432 && y >= 389 && y < 423) {
      unsigned tab = 2 - (x - 72) / 120, current = REX_LOAD_U32(o + 0x37b0);
      if (current < 3 && current != tab && REX_LOAD_U32(o + 0x3770 + 16 * tab))
        ea::tapped.fetch_or((current + 1) % 3 == tab ? 4 : 8);
      return;
    }

    auto tab = REX_LOAD_U32(o + 0x37b0);
    if (tab >= 3) return;
    auto count = REX_LOAD_U32(o + 0x3770 + 16 * tab), offset = REX_LOAD_U32(o + 0x37b8);
    if (offset >= count || count > 128) return;
    if (x >= 70 && x < 642 && y >= 452 && y < 597) {
      unsigned i = (y - 452) / 29;
      if (i >= count - offset) return;
      auto row = REX_LOAD_U32(o + 0x88 + i * 0x124);
      if (!row || REX_LOAD_U32(row + 16) != g || REX_LOAD_U32(row + 8) != 0x76c2u + i ||
          !REX_LOAD_U32(row + 24) || !REX_LOAD_U32(row + 28))
        return;
      if (REX_LOAD_U32(g + 144) != row) {
        auto call = ctx;
        call.r3.u64 = g;
        call.r4.u64 = row;
        sub_82322048(call, base);
        if (REX_LOAD_U32(g + 144) != row) return;
        if (REX_LOAD_U32(o + 0x68c) != i) {
          call = ctx;
          call.r3.u64 = o;
          call.r4.u64 = 0x76c2u + i;
          sub_821D7EA8(call, base);
        }
        REXLOG_INFO("EA ability hover: tab={}, row={}", tab, i);
      }
      if (click && REX_LOAD_U32(o + 0x68c) == i) ea::tapped.fetch_or(0x1000);
    } else if (click && board->PreviewHit(base, x, y)) {
      REXLOG_INFO("EA confirmed highlighted battle target");
      ea::tapped.fetch_or(0x1000);
    }
  };
  process();
  __imp__sub_821D55F8(ctx, base);
}

// M_SELECT uses text widgets instead of the regular button focus group.
// The native update reads selection at +340 and confirms from input word 0.
REX_HOOK_RAW(sub_821ED2B0) {
  const auto o = ctx.r3.u32, input = ctx.r4.u32;
  auto handle = [&]() -> bool {
    if (!o || !input || REX_LOAD_U32(o) != 0x8208ED40 || !REX_LOAD_U8(o + 104) ||
        !REX_LOAD_U32(o + 16)) return false;
    const auto count = REX_LOAD_U32(o + 336), current = REX_LOAD_U32(o + 340);
    const auto group = REX_LOAD_U32(o + 68);
    if (!count || count > 6 || current >= count || !group || REX_LOAD_U32(group) != 0x8208E500 ||
        REX_LOAD_U32(group + 16) != o || !REX_LOAD_U32(group + 28)) return false;
    const auto dialog = REX_LOAD_U32(0x82766B0C);
    if (dialog && REX_LOAD_U32(dialog + 0x58)) return false;
    int x, y;
    bool click;
    if (!ea::menuFocus.Poll(ea::GameFrameCount(), o, x, y, click, 6)) return false;
    for (unsigned i = 0; i < count; ++i) {
      const auto row = REX_LOAD_U32(o + 120 + i * 36);
      if (!row || REX_LOAD_U32(row) != 0x820A0E40 || REX_LOAD_U32(row + 16) != group ||
          !REX_LOAD_U32(row + 24) || !REX_LOAD_U32(row + 28)) continue;
      const auto box = REX_LOAD_U32(row + 20);
      if (!box || !ea::ReplyHit(x, y, REX_LOAD_U16(box + 4), REX_LOAD_U16(box + 6),
                                REX_LOAD_U16(box + 8), REX_LOAD_U16(box + 10))) continue;
      if (i != current) {
        REX_STORE_U32(o + 340, i);
        auto call = ctx;
        call.r3.u64 = o;
        sub_821ED940(call, base);
      }
      if (click) REXLOG_INFO("EA dialogue choice: row={} count={}", i + 1, count);
      return click;
    }
    return false;
  };
  if (!handle()) {
    __imp__sub_821ED2B0(ctx, base);
    return;
  }
  // Scope confirmation to this update. Suppress directional repeats that
  // would otherwise move the highlight before the game reads A.
  const auto pressed = REX_LOAD_U32(input), repeated = REX_LOAD_U32(input + 4);
  REX_STORE_U32(input, pressed | 0x1000);
  REX_STORE_U32(input + 4, repeated & ~0x33u);
  __imp__sub_821ED2B0(ctx, base);
  REX_STORE_U32(input, pressed);
  REX_STORE_U32(input + 4, repeated);
}

// The caller passes a private copy of the input packet to the message handler.
// Only advance this line. Never queue a controller press for the following scene.
REX_HOOK_RAW(sub_821E9158) {
  static thread_local ea::play::ReadTimer timer;
  const auto o = ctx.r3.u32, input = ctx.r4.u32;
  const auto frame = ea::GameFrameCount();
  const auto now = ea::play::Now();
  bool advance = false;
  if (ctx.lr == 0x821E8408 && o && input && REX_LOAD_U32(o) == 0x8208EBD0) {
    auto style = REX_LOAD_U32(o + 0x8c);
    auto msg = REX_LOAD_U32(o + 0x448);
    auto text = REX_LOAD_U32(o + 0x458);
    auto count = REX_LOAD_U32(o + 0x66c);
    auto dialog = REX_LOAD_U32(0x82766b0c);
    auto counter = REX_LOAD_U32(0x82766b08);
    auto prompt = (style == o + 0x50 || style == o + 0x64) ? REX_LOAD_U32(style + 16) : 0;
    auto line = msg ? REX_LOAD_U32(msg + 0x114) : 0;
    if (count && line && prompt) ea::play::dialogueUntil = frame + 2;
    bool ready =
        ea::play::automatic && ea::play::focused && line && text == o + 0x460 && count &&
        count < 256 && !REX_LOAD_U16(text + count * 2) && prompt && REX_LOAD_U32(prompt + 24) &&
        REX_LOAD_U32(prompt + 28) && !(REX_LOAD_U32(line + 0x14) & 4) && !REX_LOAD_U32(o + 0x680) &&
        !REX_LOAD_U8(o + 0x679) && REX_LOAD_U8(o + 0x67f) && !REX_LOAD_U32(input) &&
        !(dialog && REX_LOAD_U32(dialog + 0x58)) && !(counter && REX_LOAD_U32(counter + 0x58)) &&
        !ea::menuFocus.Active(frame) && !ea::menuFocus.Busy(frame) && !ea::menuFocus.Dialog(frame);
    uint64_t identity = (uint64_t(o) << 32) | line;
    unsigned pauses = 0;
    if (ready) {
      // Dialogue can reuse the same message object for consecutive pages.
      for (unsigned i = 0; i < count; ++i) {
        const auto c = REX_LOAD_U16(text + 2 * i);
        identity = (identity ^ c) * 1099511628211ull;
        if (c == ',' || c == '.' || c == '?' || c == '!' || c == 0x2026) ++pauses;
      }
    }
    advance = timer.Tick(now, identity, count, ready, pauses);
  } else
    timer.Tick(now, 0, 0, false);
  if (advance) {
    REX_STORE_U32(input, 0x1000);
    REXLOG_INFO("EA dialogue advanced");
  }
  __imp__sub_821E9158(ctx, base);
  if (advance) REX_STORE_U32(input, 0);
}

// Only the field player's stick-driven command writer identifies the actor.
// Other actors and scripted commands use the same ring-buffer helper.
namespace {
std::atomic<uint32_t> fieldPlayer{};
}

// Capture only while the field controller accepts movement. The game normally
// samples the player's position on menu entry, not every frame.
namespace {
void FieldCheckpoint(PPCContext& ctx, uint8_t* base) {
  namespace cp = ea::checkpoints;
  static thread_local uint64_t next = 0, stable = 0, last = 0;
  static thread_local unsigned previousMap = ~0u;
  auto now = ea::play::Now(), frame = ea::GameFrameCount();
  if (!ea::play::focused || frame <= ea::play::battleUntil || frame <= ea::play::dialogueUntil ||
      ea::menuFocus.Active(frame) || ea::menuFocus.Dialog(frame) || ea::menuFocus.Busy(frame))
    return;
  auto scene = REX_LOAD_U32(0x82766a74);
  if (!scene) return;
  unsigned index = REX_LOAD_U32(scene + 16);
  if (index > 1) return;
  auto area = REX_LOAD_U32(scene + 20 + 4 * index);
  if (!area || !REX_LOAD_U32(area + 40)) return;
  unsigned map =
      (REX_LOAD_U32(area + 4) << 16) | (REX_LOAD_U32(area + 8) << 8) | REX_LOAD_U32(area + 12);
  ea::play::fieldInputFrame = frame;
  ea::play::fieldLocation = (map & 0xffff0000) | ((map >> 8) & 255);
  if (!cp::pendingVictory) {
    last = 0;
    previousMap = ~0u;
    return;
  }
  if (map != previousMap || now - last > 2000) {
    stable = now;
    if (map != previousMap) next = 0;
    previousMap = map;
  }
  last = now;
  if (now < stable + 750 || now < next) return;
  next = now + 5000;
  ea::GuestMemory mem(rex::system::kernel_state()->memory());
  uint32_t owner, data, count;
  if (!ea::cheats::Owner(mem, owner) || !ea::cheats::Roster(mem, owner, data, count) ||
      count != cp::expected || REX_LOAD_U32(owner + 4) != 0x454d4744 || REX_LOAD_U32(owner + 20) ||
      REX_LOAD_U32(owner + 28) || REX_LOAD_U32(owner + 32) != 4)
    return;
  auto memory = rex::system::kernel_state()->memory();
  auto scratch = memory->SystemHeapAlloc(cp::Size + 64);
  if (!scratch) return;
  struct Free {
    rex::memory::Memory* mem;
    unsigned address;
    ~Free() { mem->SystemHeapFree(address); }
  } release{memory, scratch};
  auto* dest = memory->TranslateVirtual(scratch + 64);
  std::memset(dest, 0, cp::Size);
  // Preserve the manual save metadata and position cache. The native
  // play clock still advances as it would when entering the menu.
  auto* header = memory->TranslateVirtual(owner + 32);
  auto* position = memory->TranslateVirtual(owner + 720);
  struct Preserve {
    uint8_t *header, *position;
    uint8_t original[96];
    Preserve(uint8_t* h, uint8_t* p) : header(h), position(p) {
      std::memcpy(original, h, 32);
      std::memcpy(original + 32, p, 64);
    }
    ~Preserve() {
      std::memcpy(header, original, 32);
      std::memcpy(position, original + 32, 64);
    }
  } preserve(header, position);
  auto call = ctx;
  call.r3.u64 = owner + 688;
  sub_8224BA60(call, base);
  if (REX_LOAD_U32(owner + 720) != (map >> 16) || REX_LOAD_U32(owner + 724) != ((map >> 8) & 255) ||
      REX_LOAD_U32(owner + 728) != (map & 255))
    return;
  call.r3.u64 = owner;
  sub_8223E090(call, base);
  call.r3.u64 = scratch;
  sub_82244490(call, base);
  call.r3.u64 = scratch;
  call.r4.u64 = scratch + 64;
  call.r5.u64 = cp::Size;
  call.r6.u64 = 2;
  sub_82244A68(call, base);
  if (!call.r3.u32) return;
  call.r3.u64 = owner;
  call.r4.u64 = scratch;
  sub_82247F10(call, base);
  bool ok = call.r3.u32 != 0;
  call.r3.u64 = scratch;
  sub_82244AA0(call, base);
  next = now + 30000;
  if (!ok) return;
  try {
    std::lock_guard guard(cp::mutex);
    cp::Write({dest, dest + cp::Size});
    cp::pendingVictory = false;
    cp::savedUntil = ea::play::Now() + 2000;
    REXLOG_INFO("EA field checkpoint saved, map={:06X}, roster={}", map, count);
  } catch (const std::exception& e) {
    cp::failureUntil = now + 2200;
    REXLOG_WARN("EA checkpoint skipped: {}", e.what());
  }
}
}  // namespace
REX_HOOK_RAW(sub_821057F8) {
  if (ctx.lr == 0x821081A0) fieldPlayer = ctx.r3.u32 - 2424;
  if (ctx.lr == 0x821081A0 && REX_LOAD_U32(ctx.r4.u32 + 8) != 0) {
    FieldCheckpoint(ctx, base);
  }
  __imp__sub_821057F8(ctx, base);
}

#ifdef _WIN32
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState(int);
#endif
static bool SprintHeld(){
#ifdef _WIN32
  int key=ea::play::sprintKey;
  return (GetAsyncKeyState(key==1 ? 'V' : key==2 ? 'C' : 0x10)&0x8000)!=0;
#else
  return ea::play::sprint;
#endif
}
// 82108538 computes per-step root motion, then submits it for collision.
// Its local +36/+44 are horizontal deltas. Leave vertical motion, facing,
// animation clocks, and the source stick sample intact.
REX_HOOK_RAW(sub_821058A8) {
  if (ctx.lr == 0x82108788 && ctx.r31.u32 == fieldPlayer.load() &&
      ctx.r4.u32 == ctx.r1.u32 + 144 && ea::play::focused && SprintHeld()) {
    const auto frame = ea::GameFrameCount();
    if (frame > ea::play::battleUntil.load() && frame > ea::play::dialogueUntil.load() &&
        !ea::menuFocus.Active(frame)) {
      auto read = [&](uint32_t at) { return std::bit_cast<float>(uint32_t(REX_LOAD_U32(at))); };
      const auto cmd = ctx.r4.u32;
      const float x = read(cmd + 36), z = read(cmd + 44);
      if (ea::play::RunStep(read(ctx.r29.u32 + 8), x, z)) {
        REX_STORE_U32(cmd + 36, std::bit_cast<uint32_t>(ea::play::SprintStep(x)));
        REX_STORE_U32(cmd + 44, std::bit_cast<uint32_t>(ea::play::SprintStep(z)));
        static thread_local bool logged = false;
        if (!logged) {
          REXLOG_INFO("EA sprint: field run 1.75x, initial horizontal step ({}, {})", x, z);
          logged = true;
        }
      }
    }
  }
  __imp__sub_821058A8(ctx, base);
}

#include <map>
#include <mutex>

// FMG lookup returns a borrowed big-endian UTF-16 pointer. Keep replacements
// alive for cached menus, leaving the original tables intact for gamepads.
REX_HOOK_RAW(sub_823214C0) {
  using namespace ea::prompts;
  const uint32_t table = REX_LOAD_U32(ctx.r3.u32);
  __imp__sub_823214C0(ctx, base);
  const auto source = device.load();
  const auto ptr = ctx.r3.u32;
  if (!ptr || source == Pad || ptr < table) return;
  const auto bytes = REX_LOAD_U32(table + 4), items = REX_LOAD_U32(table + 16);
  // English keyguide, linehelp and menu resources only. Exclude the font map.
  if (!((bytes == 7920 && items == 178) || (bytes == 30576 && items == 539) ||
        (bytes == 53984 && items == 1118)))
    return;
  const auto offset = ptr - table;
  if (offset >= bytes || (offset & 1)) return;
  static std::mutex lock;
  static std::map<std::array<uint32_t, 3>, uint32_t> cache;
  std::lock_guard guard(lock);
  const std::array<uint32_t, 3> id{bytes, offset, uint32_t(source)};
  if (auto it = cache.find(id); it != cache.end()) {
    if (it->second) ctx.r3.u64 = it->second;
    return;
  }
  std::u16string text;
  for (uint32_t n = 0; n < 512 && 2 * n + 2 <= bytes - offset; n++) {
    auto ch = REX_LOAD_U16(ptr + 2 * n);
    if (ch) {
      text.push_back(char16_t(ch));
      continue;
    }
    auto translated = Translate(text, source);
    if (translated.empty()) {
      cache.emplace(id, 0);
      return;
    }
    const auto size = uint32_t(2 * (translated.size() + 1));
    static uint32_t pool = 0, used = 0;
    constexpr uint32_t capacity = 128 * 1024;
    if (!pool) pool = rex::system::kernel_state()->memory()->SystemHeapAlloc(capacity);
    if (!pool || size > capacity - used) return;
    const uint32_t out = pool + used;
    for (uint32_t j = 0; j < size / 2; j++)
      REX_STORE_U16(out + 2 * j, uint16_t(translated.c_str()[j]));
    if (used < 1024)
      REXLOG_INFO("EA native prompt: table={} offset={} device={} text={}", bytes, offset,
                  unsigned(source), std::string(translated.begin(), translated.end()));
    used += size;
    cache.emplace(id, out);
    ctx.r3.u64 = out;
    return;
  }
}

// Lua's protected call saves a guest jump target on its stack. A guest longjmp
// restores registers but cannot unwind the surrounding native C++ calls.
// Only unwind to the matching protected frame on the current thread.
namespace {
struct LuaTrap {
  uint32_t state, frame, status;
};
thread_local const LuaTrap* activeTrap = nullptr;
struct TrapScope {
  const LuaTrap* previous = activeTrap;
  explicit TrapScope(const LuaTrap& trap) { activeTrap = &trap; }
  ~TrapScope() { activeTrap = previous; }
};
}

REX_HOOK_RAW(sub_8210F250) {
  const auto saved = ctx;
  // The original pushes 448 bytes and links its error record at SP+80.
  const LuaTrap trap{ctx.r3.u32, ctx.r1.u32 - 448u + 80u, 0};
  TrapScope scope(trap);
  try {
    __imp__sub_8210F250(ctx, base);
  } catch (const LuaTrap& error) {
    if (error.state != trap.state || error.frame != trap.frame) throw;
    const auto previous = REX_LOAD_U32(trap.frame);
    REX_STORE_U32(trap.state + 88, previous);
    ctx = saved;
    ctx.r3.u64 = error.status;
    REXLOG_INFO("EA Lua protected call recovered: callback={:08X} status={}", saved.r4.u32, error.status);
  }
}

REX_HOOK_RAW(sub_8210F208) {
  const auto state = ctx.r3.u32;
  const auto frame = REX_LOAD_U32(state + 88);
  if (frame && activeTrap && activeTrap->state == state && activeTrap->frame == frame) {
    REX_STORE_U32(frame + 336, ctx.r4.u32);
    throw LuaTrap{state, frame, ctx.r4.u32};
  }
  __imp__sub_8210F208(ctx, base);
}

namespace {
bool PageBlocked(uint8_t* base) {
  auto d = REX_LOAD_U32(0x82766b0c);
  return d && REX_LOAD_U32(d + 0x58);
}
// Invoke the same list setter and preview callbacks as native navigation.
void PointList(PPCContext& ctx, uint8_t* base, unsigned page, unsigned list, int row, bool click,
               bool weapon) {
  if (row < 0) return;
  unsigned count = REX_LOAD_U32(list + 16), offset = REX_LOAD_U32(list + 32),
           cap = REX_LOAD_U32(list + 12);
  if (count > 4096 || offset >= count || unsigned(row) >= cap || unsigned(row) >= count - offset)
    return;
  unsigned index = offset + row;
  if (REX_LOAD_U32(list + 8) != index) {
    auto call = ctx;
    call.r3.u64 = list;
    call.r4.u64 = index;
    sub_8220CEC0(call, base);
    if (REX_LOAD_U32(list + 8) != index) return;
    call = ctx;
    call.r3.u64 = page;
    if (weapon) {
      sub_821F6550(call, base);
      call = ctx;
      call.r3.u64 = page;
      sub_821F6140(call, base);
    } else
      sub_821FDA08(call, base);
  }
  if (click) ea::tapped.fetch_or(0x1000);
}
void CharacterPage(PPCContext& ctx, uint8_t* base) {
  using namespace ea::pages;
  auto root = ctx.r3.u32;
  if (REX_LOAD_U32(root) != 0x82090ea0 || PageBlocked(base)) return;
  auto n = REX_LOAD_U32(root + 13608), stack = REX_LOAD_U32(root + 13604);
  if (!stack || !n || n > 8) return;
  auto o = REX_LOAD_U32(stack + 8 * (n - 1));
  if (!o) return;
  auto vt = REX_LOAD_U32(o);
  if (vt == 0x82092628) return;
  auto frame = ea::GameFrameCount();
  memberUntil = frame + 2;
  int x, y;
  bool click;
  if (vt == 0x82092850) {
    auto list = o + 1412;
    if (REX_LOAD_U32(list) == 0x8209243c && ea::menuFocus.Poll(frame, o, x, y, click, 4)) {
      PointList(ctx, base, o, list, Row(x, y, 116, 557, 184, 31, 8), click, true);
    }
    return;
  }
  if (vt != 0x82091178) return;
  auto p = REX_LOAD_U32(o + 144);
  if (!p || REX_LOAD_U32(p) != 0x82094ff8) return;
  auto ch = REX_LOAD_U32(p + 1348), tab = REX_LOAD_U32(p + 1352);
  if (!ch || tab > 2) return;
  static thread_local unsigned lastCh = 0, lastTab = 0;
  if (lastCh != ch || lastTab != tab || frame > statusUntil) {
    detail = 0;
    pinned = false;
  }
  lastCh = ch;
  lastTab = tab;
  statusUntil = frame + 2;
  horizontalUntil = frame + 2;
  if (!ea::menuFocus.Poll(frame, p, x, y, click, 4)) return;
  auto t = Tab(x, y, !REX_LOAD_U32(p + 1516));
  if (t >= 0) {
    detail = 0;
    pinned = false;
    if (tab != unsigned(t)) {
      REX_STORE_U32(p + 1352, t);
      auto call = ctx;
      call.r3.u64 = p;
      sub_82225540(call, base);
      call = ctx;
      call.r3.u64 = p;
      sub_82225268(call, base);
    }
    return;
  }
  int r = Row(x, y, 116, 615, 425, 29, tab == 2 ? 3 : 5);
  if (r < 0) {
    if (!pinned || click) {
      detail = 0;
      pinned = false;
    }
    return;
  }
  if (pinned && !click) return;
  unsigned start = tab == 0 ? 132 : tab == 1 ? 96 : 116;
  int visible = 0;
  for (unsigned i = 0; i < (tab == 2 ? 3u : 5u); ++i) {
    unsigned id = REX_LOAD_U32(ch + 172 + start + 4 * i);
    if (!id || id == ~0u) continue;
    auto db = REX_LOAD_U32(0x82766b1c);
    if (!db) return;
    auto lookup = ctx;
    lookup.r3.u64 = db + 484;
    lookup.r4.u64 = id;
    sub_822403F0(lookup, base);
    if (!lookup.r3.u32) continue;
    if (visible++ != r) continue;
    bool unpin = click && pinned && detail == id;
    row = r;
    detail = unpin ? 0 : id;
    pinned = click && !unpin;
    return;
  }
  if (!pinned) detail = 0;
}
}  // namespace
REX_HOOK_RAW(sub_821EFAB0) {
  CharacterPage(ctx, base);
  __imp__sub_821EFAB0(ctx, base);
}
REX_HOOK_RAW(sub_821FBC08) {
  using namespace ea::pages;
  auto o = ctx.r3.u32, parent = REX_LOAD_U32(o + 12), p = REX_LOAD_U32(o + 104);
  if (REX_LOAD_U32(o) == 0x820931b0 && parent && REX_LOAD_U32(parent + 20) == o && p &&
      p == REX_LOAD_U32(o + 88) && REX_LOAD_U32(p) == 0x820930d0 && REX_LOAD_U32(p + 28) &&
      !REX_LOAD_U32(o + 120) && !PageBlocked(base)) {
    int x, y;
    bool click;
    if (ea::menuFocus.Poll(ea::GameFrameCount(), p, x, y, click, 4)) {
      if (click && x >= 90 && x <= 453 && y >= 105 && y < 160)
        ea::tapped.fetch_or(x < 270 ? 0x100 : 0x200);
      else
        PointList(ctx, base, p, p + 172, Row(x, y, 115, 493, 210, 30, 12), click, false);
    }
  }
  __imp__sub_821FBC08(ctx, base);
}
REX_HOOK_RAW(sub_821FF658) {
  using namespace ea::pages;
  auto o = ctx.r3.u32, parent = REX_LOAD_U32(o + 12), g = REX_LOAD_U32(o + 68);
  if (REX_LOAD_U32(o) == 0x82093250 && parent && REX_LOAD_U32(parent + 20) == o && g &&
      REX_LOAD_U32(g + 24) && REX_LOAD_U32(g + 28) && !PageBlocked(base)) {
    int x, y;
    bool click;
    auto frame = ea::GameFrameCount();
    horizontalUntil = frame + 2;
    if (ea::menuFocus.Poll(frame, o, x, y, click, 4)) {
      if (x >= 834 && x <= 1209 && y >= 134 && y < 556) {
        if (click) ea::tapped.fetch_or(y >= 196 ? 0x1000 : x < 1020 ? 4 : 8);
      } else {
        auto count = REX_LOAD_U32(o + 224), list = REX_LOAD_U32(o + 220),
             coords = REX_LOAD_U32(0x8277218c);
        int best = 257;
        unsigned target = count;
        if (coords && list && count <= 37)
          for (unsigned i = 0; i < count; i++) {
            auto id = REX_LOAD_U32(list + 4 * i);
            if (id >= 37) continue;
            int dist = MarkerDistance(x, y, REX_LOAD_U16(coords + 8 * id + 4),
                                      REX_LOAD_U16(coords + 8 * id + 6));
            if (dist < best) {
              best = dist;
              target = i;
            }
          }
        if (target < count) {
          if (target != REX_LOAD_U32(o + 204)) {
            REX_STORE_U32(o + 204, target);
            auto call = ctx;
            call.r3.u64 = o;
            sub_821FF258(call, base);
          }
          if (click) ea::tapped.fetch_or(0x1000);
        }
      }
    }
  }
  __imp__sub_821FF658(ctx, base);
}
REX_HOOK_RAW(sub_82247F78) {
  if (ctx.lr == 0x822084ec || ctx.lr == 0x82209440) {
    ea::checkpoints::pendingVictory = false;
    ea::checkpoints::resumeUntil = 0;
  }
  __imp__sub_82247F78(ctx, base);
}
