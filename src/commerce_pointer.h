#pragma once
#include <cstdint>

namespace ea {
inline bool CommerceList(uint32_t vt) {
  switch (vt) {
    case 0x82095918: case 0x820959C8: case 0x82095A78:
    case 0x82095DA0: case 0x82094E00: case 0x82096C78: return true;
    default: return false;
  }
}

// Native menu coordinates, after the same letterbox transform as the main menu.
inline int SwapRow(int x, int y, unsigned phase, unsigned carried, unsigned reserve,
                   unsigned offset) {
  if (phase > 1 || carried > 8 || reserve > 128 || offset > reserve ||
      y < 140 || y >= 588) return -1;
  const unsigned row = (y - 140) / 56;
  if ((y - 140) % 56 >= 52) return -1;
  if (phase == 0 && x >= 174 && x <= 514 && row < carried) return int(row);
  if (phase == 1 && x >= 594 && x <= 935 && (!row || offset + row <= reserve))
    return int(row);
  return -1;
}

constexpr bool ContinueHit(int x, int y) {
  return x >= 196 && x < 500 && y >= 380 && y < 426;
}
constexpr bool LoadBrowser(unsigned mode) {
  // The title screen opens the dedicated load scene. In-game Load uses mode 2.
  return mode == 2 || mode == 6;
}
constexpr unsigned TitleButton(int x, int y) {
  if (x < 196 || x > 500 || y < 432 || y >= 564) return 0;
  return 10102 + (y - 432) / 44;
}

// Both Skill panels reuse button IDs. Resolve only within the active list.
constexpr int SkillRow(int x, int y, bool learned) {
  const int dy = y - (learned ? 402 : 212);
  if (x < 118 || x > (learned ? 742 : 668) || dy < 0 || dy >= (learned ? 180 : 150))
    return -1;
  return dy / 30;
}
constexpr unsigned CharacterBumper(int x, int y) {
  if (y < 104 || y >= 160) return 0;
  if (x >= 410 && x < 452) return 0x100;
  if (x >= 758 && x < 802) return 0x200;
  return 0;
}
constexpr unsigned PartyButton(int x, int y, unsigned phase, unsigned count, unsigned offset) {
  // The first click picks the party member. During the swap either column
  // is a valid destination, regardless of the current keyboard focus.
  if (phase > 1 || y < 142 || y >= 142 + 9 * 51) return 0;
  const unsigned row = (y - 142) / 51;
  if (x >= 116 && x <= 476 && row < 4)
    return 21202 + row;
  // The first fixed entry is Remove. The other eight rows scroll.
  if (phase == 1 && x >= 515 && x <= 873 &&
      count <= 128 && offset < count && (!row || offset + row < count))
    return 21210 + row;
  return 0;
}

enum class CounterHit { Miss, Decrease, Increase, Confirm };
inline CounterHit CounterButton(int x, int y, int left, int top, int right, int bottom,
                                bool confirm) {
  if (left >= right || top >= bottom || right > 1280 || bottom > 720) return CounterHit::Miss;
  if (y < top - 5 || y > bottom + 5 || x < left - 16 || x > right + 16)
    return CounterHit::Miss;
  if (confirm) return CounterHit::Confirm;
  return x < (left + right) / 2 ? CounterHit::Decrease : CounterHit::Increase;
}
}  // namespace ea
