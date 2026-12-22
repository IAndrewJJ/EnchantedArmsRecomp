#pragma once
#include <array>
#include "opening_battle.h"

namespace ea::rewards {
// At 82174CE8 the original tally skips any unit with a zero defeat grade,
// even when the ordinary win check has already found the enemy team dead.
// Give only missing grades normal credit. Native code still owns percentages,
// overbreak bonuses, items, wallet limits, and the actual payout.
template <class Memory>
unsigned Repair(Memory& m, uint32_t scene) {
  using namespace opening_battle;
  auto eq = [&](uint32_t p, unsigned offset, uint32_t value) {
    uint32_t actual;
    return Field(m, p, offset, actual) && actual == value;
  };
  uint32_t config, player, enemy, teams, group, table, count;
  if (!eq(scene, 0, 0x8208A1E0) || !eq(scene, 52, 0) ||
      !eq(scene, 108, 0) || !eq(scene, 112, 0) || !eq(scene, 116, 0) ||
      !Field(m, scene, 80, player) || player > 1 || !eq(scene, 48, player) ||
      !Field(m, scene, 84, enemy) || enemy != (player ^ 1u) ||
      !m.Read32(kSideConfiguration, config) || !eq(config, 168, 0xFFFFFFFFu) ||
      !eq(config, 208, player) || !eq(config, 212, enemy) || !eq(config, 256, 1) ||
      !Field(m, scene, 28, teams) || !Field(m, teams, enemy * 4, group) ||
      !Field(m, group, 324, table) || !Field(m, group, 328, count) ||
      !count || count > 40)
    return 0;

  std::array<uint32_t, 40> units{};
  unsigned missing = 0;
  for (unsigned i = 0; i < count; ++i) {
    uint32_t unit, grade, maxHp;
    if (!Field(m, table, 4 * i, unit) || !eq(unit, 15820, enemy) ||
        !eq(unit, 15828, 1) || !eq(unit, 368, 0) ||
        !Field(m, unit, 372, maxHp) || !maxHp ||
        !Field(m, unit, 300, grade) || grade > 3)
      return 0;
    for (unsigned j = 0; j < i; ++j)
      if (units[j] == unit) return 0;
    units[i] = unit;
    if (!grade) {
      if (!m.Writable(unit + 300, 4)) return 0;
      ++missing;
    }
  }
  if (missing)
    for (unsigned i = 0; i < count; ++i)
      if (eq(units[i], 300, 0)) m.Write32(units[i] + 300, 1);
  return missing;
}
}  // namespace ea::rewards
