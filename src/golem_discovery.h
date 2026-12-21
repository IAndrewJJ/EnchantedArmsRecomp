#pragma once
#include <bitset>
#include <cstdint>

#include "opening_battle.h"

namespace ea::book {
using Discoveries = std::bitset<7500>;

// Enemy variants and their recruitable record share a unit family.
// The early dog variants use model 176 and party record 179.
constexpr unsigned PartyId(unsigned id) {
  if (id >= 175 && id <= 179) return 179;
  if (id < 5000 || id > 7499 || (id >= 6930 && id <= 6939)) return 0;
  return id - id % 10 + 9;
}
inline void Reveal(Discoveries& known, unsigned unit) {
  if (auto id = PartyId(unit)) known.set(id);
}

template <class Memory>
void EncounterHistory(Memory& m, uint32_t party, Discoveries& known) {
  using opening_battle::Field;
  // RENC, sub_82248D80 and sub_82248BB8. Byte 7 persists even when
  // byte 6 (the new encounter marker) is cleared by the game.
  for (unsigned area = 0; area < 45; area++) {
    uint32_t at = 1348 + 656 * area, header;
    if (!Field(m, party, at, header)) return;
    unsigned count = (header >> 16) & 255;
    if (count > 40) continue;
    for (unsigned j = 0; j < count; j++) {
      uint32_t unit, flags;
      unsigned offset = at + 16 + 16 * j;
      if (Field(m, party, offset + 4, flags) && (flags & 255) == 1 && Field(m, party, offset, unit))
        Reveal(known, unit);
    }
  }
  // Dual Disc ON_CLEAR events set these two-bit flags to 2. These
  // scripted battles are absent from the original area encounter lists.
  constexpr unsigned rewards[] = {7480, 7210, 7410, 7280, 7460, 7250, 7340, 7240, 7490,
                                  7320, 7230, 7270, 7440, 0,    7300, 7420, 7350};
  uint32_t data, count;
  if (!Field(m, party, 30868 + 36, data) || !data || !Field(m, party, 30868 + 40, count) ||
      count > 1600)
    return;
  for (unsigned i = 0; i < count; i++) {
    uint32_t key, word;
    if (!Field(m, data, 8 * i, key) || key < 996044 || key > 996060 || (key & 3) ||
        !Field(m, data, 8 * i + 4, word))
      continue;
    for (unsigned j = 0; j < 4; j++) {
      unsigned flag = key + j;
      if (flag >= 996047 && ((word >> (30 - 2 * j)) & 3) == 2)
        Reveal(known, rewards[flag - 996047]);
    }
  }
}

template <class Memory>
void BattleEnemies(Memory& m, Discoveries& known) {
  using namespace opening_battle;
  uint32_t config, side, facade, battle, group, units, count;
  if (!m.Read32(kSideConfiguration, config) || !Field(m, config, 212, side) || side > 1 ||
      !m.Read32(kBattleFacade, facade) || !Field(m, facade, 0, battle) ||
      !Field(m, battle, (side + 1) * 4, group) || !Field(m, group, 324, units) ||
      !Field(m, group, 328, count) || count > 16)
    return;
  for (unsigned i = 0; i < count; i++) {
    uint32_t unit, addr;
    uint16_t id;
    if (Field(m, units, 4 * i, unit) && Add(unit, 324, addr) && m.Read16(addr, id))
      Reveal(known, id);
  }
}
}  // namespace ea::book
