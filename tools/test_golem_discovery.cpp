#include <cassert>
#include <map>

#include "../src/golem_discovery.h"
struct Memory {
  std::map<uint32_t, uint32_t> words;
  bool Read32(uint32_t a, uint32_t& v) {
    v = words[a];
    return true;
  }
  bool Read16(uint32_t a, uint16_t& v) {
    v = uint16_t(words[a]);
    return true;
  }
};
int main() {
  using namespace ea::book;
  using namespace ea::opening_battle;
  Memory m;
  constexpr unsigned party = 0x1000, area = party + 1348;
  auto& b = m.words;
  b[area] = 0x05030000;
  b[area + 16] = 5350;
  b[area + 20] = 0x001a0000;
  b[area + 32] = 5133;
  b[area + 36] = 1;
  b[area + 48] = 176;
  b[area + 52] = 0x101;
  b[party + 30904] = 0x24000;
  b[party + 30908] = 3;
  b[0x24000] = 996044;
  b[0x24004] = 0x02000000;
  b[0x24008] = 996048;
  b[0x2400c] = 0x40000000;
  b[0x24010] = 996060;
  b[0x24014] = 0x82000000;
  Discoveries seen;
  EncounterHistory(m, party, seen);
  assert(seen.count() == 4 && seen[179] && seen[5139] && seen[7489] && seen[7359]);
  assert(!seen[5359] && !seen[7219]);
  b[kSideConfiguration] = 0x31000;
  b[0x31000 + 212] = 1;
  b[kBattleFacade] = 0x32000;
  b[0x32000] = 0x33000;
  b[0x33008] = 0x34000;
  b[0x34000 + 324] = 0x35000;
  b[0x34000 + 328] = 2;
  b[0x35000] = 0x36000;
  b[0x35004] = 0x37000;
  b[0x36000 + 324] = 7218;
  b[0x37000 + 324] = 10;
  BattleEnemies(m, seen);
  assert(seen.count() == 5 && seen[7219]);
  seen.reset();
  EncounterHistory(m, 0x40000, seen);
  assert(seen.none());
}
