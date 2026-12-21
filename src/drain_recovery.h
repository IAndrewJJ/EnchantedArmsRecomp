#pragma once
#include "opening_battle.h"

namespace ea {
// Called only at the native 300-tick action timeout. An expired effect can
// leave an outstanding count after all of its unit callbacks have vanished.
template <class Memory>
bool StalledDrain(Memory& m, uint32_t action) {
  using namespace opening_battle;
  auto eq = [&](uint32_t p, uint32_t off, uint32_t expected) {
    uint32_t v;
    return Field(m, p, off, v) && v == expected;
  };
  uint32_t order, skill, actor, world, pending, targets;
  if (!eq(action, 0, 0x8208999c) || !eq(action, 0xe4, 1) || !eq(action, 0xf8, 0) ||
      !eq(action, 0x420, 1) || !Field(m, action, 12, order) || !Field(m, order, 4, skill) ||
      (skill != 7330 && skill != 0x203a && skill != 0x235a &&
       skill != 104020) ||  // Voice, Dance, Bark
      !Field(m, order, 0, actor) ||
      !eq(actor, 0x124, action) || !eq(actor, 0x3dd0, 2) || !Field(m, action, 8, world) ||
      world <= 4 || !eq(world - 4, 0, 0x8208a210) || !Field(m, action, 0xd4, pending) ||
      !Field(m, action, 24, targets) ||
      (skill == 104020 && pending != 0) ||  // Lohengrin only needs a timer reset.
      pending > targets || targets > 40)
    return false;
  bool found = false;
  for (unsigned side = 0; side < 2; ++side) {
    uint32_t group, table, count;
    if (!Field(m, world, side * 4, group) || !Field(m, group, 324, table) ||
        !Field(m, group, 328, count) || !count || count > 40) return false;
    for (unsigned i = 0; i < count; ++i) {
      uint32_t unit, owner;
      if (!Field(m, table, i * 4, unit) || !Field(m, unit, 0x3ecc, owner) || owner) return false;
      if (actor == unit && (side == 0 || skill == 7330)) found = true;
    }
  }
  return found;
}
}  // namespace ea
