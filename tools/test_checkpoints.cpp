#include <cassert>
#include <iostream>

#include "../src/checkpoints.h"
#include "../src/play_options.h"
using namespace ea::checkpoints;
int main() {
  int registrations = 0, checks = 0;
  auto bind = [&] { ++registrations; return true; };
  auto verify = [&] { ++checks; return true; };
  assert(PrepareProfile(0, true, bind, verify));
  assert(registrations == 1 && checks == 1);
  assert(PrepareProfile(0, false, bind, verify));
  assert(!PrepareProfile(0, false, bind, [] { return false; }));
  assert(!PrepareProfile(4, true, bind, verify));
  assert(!PrepareProfile(0, true, [] { return false; }, verify));
  assert(!PrepareProfile(0, true, bind, [] { return false; }));
  assert(registrations == 2 && checks == 2);
  folder =
      fs::temp_directory_path() /
      ("ea-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  assert(fs::create_directory(folder));
  ea::play::RestoreOptions(folder,false);
  assert(!ea::play::automatic && ea::play::speed==1);
  for(unsigned rate:{2u,4u,1u}){
    assert(ea::play::Remember("combat-speed.txt",rate));
    assert(ea::play::Remember("auto-dialogue.txt",rate==4));
    ea::play::RestoreOptions(folder,false);
    assert(ea::play::speed==rate && ea::play::automatic==(rate==4));
  }
  fs::remove(folder/"combat-speed.txt");
  fs::remove(folder/"auto-dialogue.txt");
  int count = 0;
  for (auto& f : fs::recursive_directory_iterator("Saves")) {
    if (f.path().filename() != "fromsoftware.txt" || f.file_size() != Size) continue;
    Bytes b(Size);
    std::ifstream(f.path(), std::ios::binary).read((char*)b.data(), Size);
    expected = f.path().string().find("DualDisc") == std::string::npos ? 112 : 142;
    if (!Valid(b, expected)) {
      std::cerr << f.path() << " failed\n";
      return 1;
    }
    assert(!Valid(b, expected == 112 ? 142 : 112));
    Write(b);
    assert(Read(Current()) == b);
    if (count == 0) {
      for (int i = 0; i < 10; i++) {
        b[47] = uint8_t(i);
        Write(b);
      }
      assert(std::distance(fs::directory_iterator(folder), fs::directory_iterator{}) == 1);
      assert(Read(Current()) == b);
      assert(Hit(900, 123) && !Hit(900, 160) && !Hit(500, 120));
      assert(!Confirm(1000) && !Confirm(1100) && Confirm(1600));
      assert(!Confirm(2000) && !Confirm(10100));
      Cancel();
      assert(!Confirm(11100));
      std::fstream damaged(Current(), std::ios::in | std::ios::out | std::ios::binary);
      damaged.seekp(47);
      damaged.put(0);
      damaged.close();
      assert(Read(Current()).empty());
      fs::remove(Current());
      auto old = folder / ("EA-1797758246623-" +
                           std::to_string(10000000000ull + Fingerprint(b)).substr(1) + ".emgd");
      std::ofstream(old, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), Size);
      Init();
      assert(Read(Current()) == b);
      fs::remove(old);
    }
    b[12] = 255;
    assert(!Valid(b, expected));
    ++count;
  }
  std::cout << count << " native saves validated\n";
  fs::remove(Current());
  fs::remove(folder);
  return count ? 0 : 1;
}