#include <cassert>
#include <map>

#include "../src/battle_pointer.h"
#include "../src/commerce_pointer.h"
#include "../src/drain_recovery.h"
#include "../src/golem_book.h"
#include "../src/menu_focus.h"
#include "../src/menu_pages.h"
#include "../src/pc_prompts.h"
#include "../src/play_options.h"
#include "../src/pointer_motion.h"
int main() {
  static_assert(ea::ContinueHit(196,380) && ea::ContinueHit(499,425));
  static_assert(!ea::ContinueHit(350,432) && !ea::ContinueHit(350,493));
  static_assert(!ea::TitleButton(350,402) && ea::TitleButton(350,493)==10103);
  static_assert(ea::LoadBrowser(6) && ea::LoadBrowser(2) && !ea::LoadBrowser(1));
  {
    using namespace ea::pages;
    static_assert(Tab(191, 390, true) == 0 && Tab(350, 390, true) == 1 && Tab(475, 390, true) == 2);
    static_assert(Tab(475, 390, false) == -1 && Tab(475, 424, true) == -1);
    static_assert(Row(241, 241, 120, 650, 106, 55, 4) == 2 &&
                  Row(241, 326, 120, 650, 106, 55, 4) == -1);
    static_assert(Row(201, 231, 116, 557, 184, 31, 8) == 1 &&
                  Row(145, 568, 115, 493, 210, 30, 12) == 11);
    static_assert(Slider(422) == 0 && Slider(519) == 50 && Slider(615) == 100);
    static_assert(MarkerDistance(468, 350, 512, 256) == 0 &&
                  MarkerDistance(500, 350, 512, 256) > 256);
    Wheel scroll;
    assert(scroll.Steps(1, .5f) == 0 && scroll.Steps(1, .5f) == 1);
    assert(scroll.Steps(1, .75f) == 0 && scroll.Steps(1, -.5f) == 0);
    assert(scroll.Steps(2, -.5f) == 0 && scroll.Steps(2, -.5f) == -1);
  }
  {
    using namespace ea::prompts;
    std::map<std::string,std::string> cfg{{"ea_pad_map","1,0,2,3,4,5,6,7,8,9,10,11,12,13"},
      {"ea_pointer","BAQMAAAAAAAAAA"},{"keybind_b","Space,Semicolon"},{"keybind_a","E"},{"keybind_start","Return"}};
    Configure([&](std::string_view key){return cfg[std::string(key)];});
    Pc(Keyboard);assert(Confirm()=="Space" && Back()=="E" && Label(4)=="Enter");
    Pc(Mouse);assert(Confirm()=="LMB" && Back()=="RMB" && Label(2)=="Mouse 5");
    assert(Translate(u"\u2460:OK \u2461:Back",Mouse)==u"[LMB]:OK [RMB]:Back");
    assert(Translate(u"\u2460:OK \u2461:Back",Keyboard)==u"[Space]:OK [E]:Back");
    assert(Translate(u"\u2460:OK",Pad).empty() && Translate(u"\u2473",Mouse).empty());
    assert(Translate(u"\u2462:Info",Mouse)==u"[M5]:Info");
    keys[6]="1";keys[7]="3";
    assert(Translate(u"\u246a\u246b:Select \u2465:Rotate",Mouse)==u"[1/3]:Select [Arrows]:Rotate");
    pcAt=0;Observe(0x1000,0,0,0,0);assert(Confirm()=="B" && Back()=="A");
    Pc(Mouse);Observe(0,0,0,0,0);assert(device==Mouse);
  }
  static_assert(ea::play::RunStep(1.f, 5.f, -6.f));
  static_assert(!ea::play::RunStep(.45f, 5.f, -6.f));
  static_assert(!ea::play::RunStep(1.f, 0.f, 0.f));
  static_assert(!ea::play::RunStep(1.f, 41.f, 0.f));
  static_assert(ea::play::SprintStep(-10.f) == -17.5f);
  static_assert(ea::play::Phoenix(101020) && ea::play::Phoenix(501020));
  static_assert(!ea::play::Phoenix(101021) && !ea::play::Phoenix(8250));
  static_assert(ea::TitleButton(210, 455) == 10102);
  static_assert(ea::TitleButton(300, 500) == 10103);
  static_assert(ea::TitleButton(490, 540) == 10104);
  static_assert(!ea::TitleButton(600, 500));
  {
    ea::play::SpeedButton speed;
    unsigned y = 0x8000;
    assert(!speed.Sample(y, false) && y == 0x8000);
    y = 0;
    assert(!speed.Sample(y, true));
    y = 0x9000;
    assert(speed.Sample(y, true) && y == 0x1000);
    y = 0x8000;
    assert(!speed.Sample(y, true) && !y);
    y = 0x8000;
    assert(!speed.Sample(y, false) && !y);
    y = 0;
    assert(!speed.Sample(y, false));
  }
  static_assert(ea::CharacterBumper(430, 120) == 0x100);
  static_assert(ea::CharacterBumper(780, 140) == 0x200);
  static_assert(!ea::CharacterBumper(510, 135));
  static_assert(ea::SkillRow(421, 417, true) == 0);
  static_assert(ea::SkillRow(692, 567, true) == 5);
  static_assert(ea::SkillRow(300, 348, true) < 0);
  static_assert(ea::SkillRow(300, 348, false) == 4);
  static_assert(ea::SkillRow(300, 417, false) < 0);
  static_assert(ea::PartyButton(150, 165, 0, 6, 0) == 21202);
  static_assert(ea::PartyButton(150, 320, 0, 6, 0) == 21205);
  static_assert(!ea::PartyButton(600, 165, 0, 6, 0));
  // Click a source, cross to reserves, then return to the left without arrows.
  static_assert(ea::PartyButton(600, 165, 1, 6, 0) == 21210);
  static_assert(ea::PartyButton(600, 216, 1, 6, 0) == 21211);
  static_assert(ea::PartyButton(600, 420, 1, 6, 0) == 21215);
  static_assert(ea::PartyButton(150, 320, 1, 6, 0) == 21205);
  static_assert(!ea::PartyButton(600, 471, 1, 6, 0));
  static_assert(!ea::PartyButton(600, 420, 1, 6, 1));
  static_assert(!ea::PartyButton(500, 216, 1, 6, 0));
  static_assert(!ea::PartyButton(600, 216, 2, 6, 0));
  {
    struct Memory {
      std::map<unsigned, unsigned> fields;
      bool Read32(unsigned a, unsigned& out) {
        if (!fields.count(a)) return false;
        out = fields.at(a);
        return true;
      }
    } m;
    constexpr unsigned a = 0x1000, actor = 0x10000, enemy = 0x20000;
    m.fields = {{a,0x8208999c},{a+0xe4,1},{a+0xf8,0},{a+0x420,1},{a+12,0x2000},
                {0x2004,0x203a},{0x2000,actor},{actor+0x124,a},{actor+0x3dd0,2},
                {a+8,0x3004},{0x3000,0x8208a210},{a+0xd4,2},{a+24,2},
                {0x3004,0x4000},{0x3008,0x5000},{0x4000+324,0x6000},{0x4000+328,1},
                {0x5000+324,0x7000},{0x5000+328,1},{0x6000,actor},{0x7000,enemy},
                {actor+0x3ecc,0},{enemy+0x3ecc,0}};
    assert(ea::StalledDrain(m,a));
    m.fields[0x2004] = 104020;
    assert(!ea::StalledDrain(m, a));
    m.fields[a + 0xd4] = 0;
    assert(ea::StalledDrain(m, a));
    m.fields[a + 0xd4] = 2;
    m.fields[0x2004] = 7330;
    assert(ea::StalledDrain(m, a));
    m.fields[0x2004] = 0x235a;
    m.fields[a+0xd4] = 1;
    assert(ea::StalledDrain(m,a));
    m.fields[enemy+0x3ecc] = actor;
    assert(!ea::StalledDrain(m,a));
    m.fields[enemy+0x3ecc] = 0;
    m.fields[0x2004]++;
    assert(!ea::StalledDrain(m,a));
    m.fields[0x2004]--;
    m.fields[a+0xf8] = 1;
    assert(!ea::StalledDrain(m,a));
    m.fields[a+0xf8] = 0;
    m.fields.erase(0x7000);
    assert(!ea::StalledDrain(m,a));
  }
  // Bargain salesman, four replies centered in the guest viewport.
  for (int rows = 1; rows <= 6; ++rows) {
    int top = 365 - rows * 21;
    for (int y = top - 6; y <= top - 5 + 42 * rows; ++y) {
      int hits = 0;
      for (int i = 0; i < rows; ++i) {
        int t = top + i * 42;
        if (ea::ReplyHit(638, y, 350, t, 910, t + 32)) {
          assert(i == (y - top + 5) / 42);
          ++hits;
        }
      }
      assert(hits == int(y >= top - 5 && y < top - 5 + rows * 42));
    }
  }
  assert(ea::ReplyHit(315, 296, 350, 281, 910, 313));
  assert(ea::ReplyHit(960, 420, 350, 407, 910, 439));
  assert(!ea::ReplyHit(100, 296, 350, 281, 910, 313));
  assert(!ea::ReplyHit(640, 590, 350, 407, 910, 439));
  assert(!ea::ReplyHit(640, 290, 0, 0, 32896, 32896));
  assert(ea::play::Next(1) == 2 && ea::play::Next(2) == 4 && ea::play::Next(4) == 1);
  for (int state = 0; state <= 12; ++state) {
    assert(!ea::play::Action(state, 1));
    assert(ea::play::Action(state, 0) == (state == 6 || state == 8));
  }
  for (unsigned speed : {2, 4})
    for (int i = 1; i <= 20000; ++i) {
      float tick = i / 10000.f;
      float budget = ea::play::Budget(tick, speed);
      unsigned steps = 0;
      do {
        ++steps;
        budget -= tick;
      } while (budget > 0);
      assert(steps == speed);
    }
  using Reading = ea::play::ReadTimer;
  static_assert(Reading::Delay(18) == 1000);
  static_assert(Reading::Delay(78, 2) == 5860);
  static_assert(Reading::Delay(255, 8) == 18000);
  Reading longLine;
  for (unsigned ms = 0; ms < 5860; ms += 20) assert(!longLine.Tick(ms, 3, 78, true, 2));
  assert(longLine.Tick(5860, 3, 78, true, 2));
  assert(!longLine.Tick(5880, 3, 78, true, 2));
  assert(!longLine.Tick(5900, 3, 79, true, 2));
  ea::play::ReadTimer timer;
  int advances = 0;
  for (unsigned ms = 0; ms < 10000; ms += 16) {
    if (timer.Tick(ms, 1, 18, true)) {
      ++advances;
      assert(ms >= 1000 && ms < 1016);
    }
  }
  assert(advances == 1);
  for (unsigned ms = 10000; ms < 20000; ms += 16) assert(!timer.Tick(ms, 2, 18, false));
  assert(!timer.Tick(20100, 2, 18, true));
  assert(!timer.Tick(25000, 2, 18, true));
  for (unsigned ms = 25016; ms < 30000; ms += 16) advances += timer.Tick(ms, 2, 18, true);
  assert(advances == 2);
  for (int i = 0; i < 9; ++i) {
    int row = ea::book::DisplayRow(i);
    assert(ea::book::RailHit(240, 135 + 49 * row) == row);
    assert(ea::book::NativeRow(row) == i);
  }
  {
    ea::book::ListWheel scroll;
    int first = 0, current = 4;
    int hover = ea::book::ListRow(200, 381);
    assert(hover == 4 && ea::book::ListRow(200, 586) == -1);
    for (int delta : {-30, -30, -60}) scroll.Scroll(delta, 120, hover, 135, first, current);
    assert(first == 1 && current == 5);
    scroll.Scroll(-360, 120, hover, 135, first, current);
    assert(first == 4 && current == 8);
    scroll.Scroll(-24000, 120, hover, 135, first, current);
    assert(first == 126 && current == 130);
    scroll.Scroll(120, 120, hover, 135, first, current);
    assert(first == 125 && current == 129);
    scroll.Scroll(24000, 120, hover, 135, first, current);
    assert(first == 0 && current == 4);
    scroll.Scroll(-120, 120, -1, 135, first, current);
    assert(first == 0 && current == 5);
    scroll.Scroll(-120, 120, 2, 4, first, current);
    assert(first == 0 && current == 2);
    first = current = 0;
    scroll.Scroll(-120, 120, 3, 0, first, current);
    assert(first == 0 && current == 0);
  }
  assert(ea::book::RailHit(180, 282) == 3);
  assert(ea::book::NativeRow(3) == -1);
  assert(ea::book::NativeRow(7) == 6 && ea::book::NativeRow(8) == 7);
  assert(ea::book::RailHit(180, 610) == -1);
  assert(ea::book::Golem(179) && ea::book::Golem(5029) && ea::book::Golem(7499));
  int added = 0;
  for (unsigned i = 0; i < 8000; ++i) added += ea::book::Added(i);
  assert(added == 30 && ea::book::Added(7209) && ea::book::Added(7499));
  assert(!ea::book::Golem(10) && !ea::book::Golem(31));
  assert(ea::CommerceList(0x82095918) && ea::CommerceList(0x82096C78));
  assert(!ea::CommerceList(0x82095BB8));
  assert(ea::SwapRow(300, 448, 0, 6, 0, 0) == 5);
  assert(ea::SwapRow(300, 504, 0, 6, 0, 0) == -1);
  assert(ea::SwapRow(700, 168, 0, 6, 0, 0) == -1);
  assert(ea::SwapRow(700, 168, 1, 6, 0, 0) == 0);
  assert(ea::SwapRow(700, 224, 1, 6, 10, 9) == 1);
  assert(ea::SwapRow(700, 280, 1, 6, 10, 9) == -1);
  assert(ea::SwapRow(700, 168, 2, 6, 0, 0) == -1);
  using ea::CounterButton;
  using ea::CounterHit;
  assert(CounterButton(520, 275, 510, 263, 775, 287, false) == CounterHit::Decrease);
  assert(CounterButton(770, 275, 510, 263, 775, 287, false) == CounterHit::Increase);
  assert(CounterButton(650, 330, 532, 362, 762, 386, true) == CounterHit::Miss);
  assert(CounterButton(650, 374, 532, 362, 762, 386, true) == CounterHit::Confirm);
  // Wheel bursts, delayed motion, stationary pointer and renewed hover.
  {
    ea::pages::ScrollHover hover;
    assert(hover.Allow(80, 400, 1, false, 1));
    hover.Begin(80, 400, 10);
    assert(!hover.Allow(83, 412, 100, false, 1));
    assert(!hover.Allow(83, 418, 250, true, 1));
    assert(!hover.Allow(83, 425, 320, false, 1));
    assert(!hover.Allow(83, 425, 3000, false, 1));
    assert(!hover.Allow(83, 431, 3100, false, 1));
    assert(hover.Allow(83, 442, 3200, false, 1));
    hover.Begin(300, 310, 3300);
    hover.Begin(300, 310, 3400);
    assert(!hover.Allow(300, 322, 3600, false, 2));
    assert(hover.Allow(300, 350, 3700, false, 2));
  }
  ea::MenuFocus menu;
  int px, py;
  bool click;
  assert(!menu.Poll(1, 45, px, py, click));
  assert(menu.Queue(1, 300, 202.5, 1920, 1080, true, false));
  assert(menu.Poll(2, 45, px, py, click) && !click);
  assert(ea::RowHit(px, py, 165, 123, 415, 147));
  assert(!ea::RowHit(px, py, 165, 178, 415, 202));
  assert(menu.Queue(2, 520, 135, 1920, 720, true, true));
  menu.Queue(2, 0, 0, 1920, 720, true, false);
  assert(menu.Poll(3, 45, px, py, click) && click && px == 200 && py == 135);
  assert(!menu.Poll(3, 45, px, py, click));
  menu.Queue(3, 0, 0, 1280, 720, true, true);
  assert(!menu.Poll(4, 46, px, py, click));
  assert(!menu.Active(7));

  menu.Block(8, true);
  assert(menu.Dialog(8) && !menu.Active(8));
  assert(!menu.Queue(8, 300, 120, 1280, 720, true, true));
  menu.Block(9, false);
  assert(menu.Busy(9) && !menu.Dialog(9));
  assert(!menu.Poll(10, 46, px, py, click));
  assert(!menu.Busy(10));
  assert(menu.Queue(10, 300, 120, 1280, 720, true, true));
  assert(menu.Poll(10, 46, px, py, click) && click);
  menu.Queue(11, 300, 300, 1280, 720, true, false);
  assert(!menu.Poll(11, 46, px, py, click));

  // Captured cafeteria battle camera and tile centers, in 1280x720 coordinates.
  ea::BattleView view{.993884f, .056043f, .095154f, -.110432f, .504385f,
                      .856388f, 198.777f, 97.375f,  1544.67f,  .95993f};
  auto expect = [&](int x, int y, int col, int row) {
    auto cell = view.Pick(x * 2, y * 2, 4, 3);
    assert(cell && cell->x == col && cell->y == row);
  };
  expect(358, 214, 1, 1);
  expect(373, 268, 1, 2);
  expect(407, 172, 2, 0);
  expect(282, 110, 0, -3);
  expect(370, 123, 2, -2);
  for (int col = 0; col < 4; ++col) {
    for (int row = -3; row < 3; ++row) {
      float x = (col - 1.5f) * 250.f,
            z = row < 0 ? (-row - 1) * 250.f + 150.f : -150.f - row * 250.f;
      float scale = 360.f / (std::tan(view.fov * .5f) * (x * view.xz + z * view.zz + view.tz));
      auto picked =
          view.Pick(std::lround(640 + scale * (x * view.xx + z * view.zx + view.tx)),
                    std::lround(360 - scale * (x * view.xy + z * view.zy + view.ty)), 4, 3);
      assert(picked && picked->x == col && picked->y == row);
    }
  }
  assert(!view.Pick(729, 316, 4, 3));  // center divider
  assert(!view.Pick(0, 0, 4, 3));
  assert(!view.Pick(640, 360, 0, 3));
  assert(!ea::BattleView{}.Pick(640, 360, 4, 3));
  assert(ea::InTile(2, 1, 1, 0, 2) && !ea::InTile(3, 1, 1, 0, 2));
  assert(!menu.Poll(20, 50, px, py, click, 4));
  assert(menu.Queue(20, 450, 220, 1280, 720, true, true));
  assert(!menu.Poll(20, 51, px, py, click, 1));
  assert(menu.Poll(20, 50, px, py, click, 4) && click);
  assert(!menu.Poll(51, 51, px, py, click, 3));
  assert(!menu.Poll(52, 51, px, py, click, 3));
  assert(menu.Queue(52, 700, 168, 1280, 720, true, false));
  assert(menu.Poll(53, 51, px, py, click, 3));
  ea::PointerPulse pulse;
  assert(pulse.Ready(0));
  assert(pulse.Sample(5, 0x2000) == 0x2000);
  for (int frame = 5; frame < 8; ++frame) {
    for (int read = 0; read < 5; ++read) assert(pulse.Sample(frame, 0) == 0x2000);
  }
  assert(!pulse.Sample(8, 0));
  assert(!pulse.Ready(9) && pulse.Ready(10));
  assert(pulse.Sample(10, 2) == 2);
  assert(!pulse.Sample(13, 0));
  assert(pulse.Sample(16, 0x1000) == 0x1000);

  ea::PointerMotion motion;
  int16_t x = 0, y = 0;
  motion.Add(.5f, 0);
  motion.Add(.5f, 0);
  assert(motion.Apply(x, y, 1) && x > 10000 && !y);
  assert(!motion.Apply(x, y, 1));
  x = 0;
  motion.Add(-160, 160);
  assert(motion.Apply(x, y, 1) && x == y && x < 0);
  assert(std::hypot(x, y) <= 32768);
  motion.Add(20, 0);
  motion.Clear();
  assert(!motion.Apply(x, y, 1));
  motion.Add(0, -1000);
  assert(motion.Apply(x, y, 1) && y > 0);
}
