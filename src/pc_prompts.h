#pragma once
#include <array>
#include <string>

#include "input_transform.h"
#include "play_options.h"
namespace ea::prompts {
enum Device { Keyboard, Mouse, Pad };
inline std::atomic<Device> device{Keyboard};
inline std::atomic<uint64_t> pcAt{};
inline std::array<std::string, 14> keys, mouse, pad;
inline std::array<std::string, 2> sticks;
inline void Pc(Device source) {
  device = source;
  pcAt = play::Now();
}
inline void Observe(unsigned buttons, int lx, int ly, int rx, int ry) {
  static thread_local unsigned last = 0;
  unsigned movement = (std::abs(lx) > 16000 || std::abs(ly) > 16000 ? 65536 : 0) |
                      (std::abs(rx) > 16000 || std::abs(ry) > 16000 ? 131072 : 0);
  unsigned state = buttons | movement;
  if ((state & ~last) && play::Now() > pcAt.load() + 180) device = Pad;
  last = state;
}
inline std::string Label(unsigned action) {
  if (device == Pad) return pad[action];
  if (device == Mouse && !mouse[action].empty()) return mouse[action];
  return keys[action].empty() ? mouse[action] : keys[action];
}
template <class Get>
void Configure(Get get) {
  const char* names[] = {"a",
                         "b",
                         "x",
                         "y",
                         "start",
                         "back",
                         "left_shoulder",
                         "right_shoulder",
                         "lstick_press",
                         "rstick_press",
                         "dpad_up",
                         "dpad_down",
                         "dpad_left",
                         "dpad_right"};
  const char* pads[] = {"A",  "B",  "X",  "Y",  "Start", "Back", "LB",
                        "RB", "LS", "RS", "Up", "Down",  "Left", "Right"};
  const char* buttons[] = {"LMB", "RMB", "MMB", "Mouse 4", "Mouse 5"};
  for (unsigned i = 0; i < 2; i++) {
    std::string group;
    for (auto dir : {"up", "left", "down", "right"}) {
      auto k = get(std::string(i ? "keybind_rstick_" : "keybind_lstick_") + dir);
      k = k.substr(0, k.find(','));
      if (k.size() != 1) {
        group.clear();
        break;
      }
      group += k;
    }
    sticks[i] = group.empty() ? (i ? "Arrows" : "WASD") : group;
  }
  auto map = ParseButtonMap(get("ea_pad_map"));
  auto flags = get("ea_pointer");
  for (unsigned i = 0; i < 14; i++) {
    auto k = get(std::string("keybind_") + names[map[i]]);
    keys[i] = k.substr(0, k.find(','));
    if (keys[i] == "Return") keys[i] = "Enter";
    pad[i] = pads[map[i]];
    mouse[i].clear();
    if (i < flags.size())
      for (int n = 0; n < 5; n++)
        if ((flags[i] - 'A') & (1 << n)) {
          mouse[i] = buttons[n];
          break;
        }
  }
}
inline std::string Back() { return device == Mouse ? "RMB" : Label(1); }
inline std::string Confirm() { return device == Mouse ? "LMB" : Label(0); }

inline std::u16string Translate(std::u16string_view text, Device source) {
  if (source == Pad) return {};
  auto key = [source](unsigned i) -> std::string {
    if (source == Mouse && i < 2) return i ? "RMB" : "LMB";
    auto label = ((source == Mouse && !mouse[i].empty()) || keys[i].empty()) ? mouse[i] : keys[i];
    if (label == "Mouse 4") return "M4";
    if (label == "Mouse 5") return "M5";
    return label;
  };
  std::u16string result;
  size_t start = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    unsigned id = text[i] - 0x2460;
    if (id > 11) continue;
    std::string label;
    size_t count = 1;
    if (text.substr(i, 4) == u"\u2460\u2461\u2466\u2467") {
      label = key(0);
      count = 4;
    } else if (id <= 3)
      label = key(id);
    else if (id == 4 || id == 5)
      label = sticks[id - 4];
    else if (id == 10 && text.substr(i, 2) == u"\u246a\u246b" && !key(6).empty() &&
             !key(7).empty()) {
      label = key(6) + "/" + key(7);
      count = 2;
    } else if (id >= 10)
      label = key(id - 4);
    if (label.empty() || label.size() > 24 ||
        label.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +-./_") !=
            std::string::npos)
      continue;
    result.append(text.substr(start, i - start));
    result += u'[';
    result.append(label.begin(), label.end());
    result += u']';
    i += count - 1;
    start = i + 1;
  }
  if (!start) return {};
  result.append(text.substr(start));
  return result;
}
}  // namespace ea::prompts
