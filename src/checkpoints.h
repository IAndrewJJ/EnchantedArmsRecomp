#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace ea::checkpoints {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
constexpr unsigned Size = 0xee000;

// Match the normal load path before publishing any checkpoint bytes.
// Preserve existing registrations and reject a different signed-in user.
template <class Register, class Verify>
bool PrepareProfile(unsigned player, bool empty, Register bind, Verify verify) {
  if (player >= 4) return false;
  if (empty && !bind()) return false;
  return verify();
}
inline unsigned Word(const Bytes& b, size_t at) {
  return (unsigned(b.at(at)) << 24) | (unsigned(b.at(at + 1)) << 16) |
         (unsigned(b.at(at + 2)) << 8) | b.at(at + 3);
}
// Identify the native format, exact chunk boundaries and roster before a restore.
inline bool Valid(const Bytes& b, unsigned roster) {
  if (b.size() != Size || Word(b, 0) != 0x454d4744 || Word(b, 4) != 16 || Word(b, 8) != 4 ||
      Word(b, 16) != 4)
    return false;
  size_t end = 16ull + Word(b, 12), pos = 48;
  if (end > Size) return false;
  for (auto tag : {"FLAG", "PLYR", "PRTY", "WRLD", "RECO", "MENU", "MINI", "LVBT", "LVBT"}) {
    if (pos + 16 > end || memcmp(b.data() + pos, tag, 4) || Word(b, pos + 4) != 16) return false;
    size_t next = pos + 16 + Word(b, pos + 12);
    if (next > end) return false;
    if (!strcmp(tag, "PLYR") && (next - pos != 112 || Word(b, pos + 16) != b[25] ||
                                 Word(b, pos + 20) != b[26] || Word(b, pos + 24) != b[27]))
      return false;
    if (!strcmp(tag, "PRTY")) {
      size_t p = pos + 36;
      for (int i = 0; i < 2; i++) {
        if (p + 16 > next || Word(b, p) != 0x464f524d) return false;
        p += 16 + Word(b, p + 12);
      }
      if (p + 80 > next || Word(b, p) != 0x43415252 || Word(b, p + 16) != roster) return false;
      p += 80;
      for (unsigned i = 0; i < roster; i++) {
        if (p + 96 > next || Word(b, p) != 0x43484152 || Word(b, p + 4) != 16) return false;
        p += 16 + Word(b, p + 12);
      }
      if (p + 16 > next || Word(b, p) != 0x4954454d) return false;
    }
    pos = next;
  }
  return pos == end;
}
inline uint32_t Fingerprint(const Bytes& b) {
  uint32_t h = 2166136261u;
  for (auto byte : b) h = (h ^ byte) * 16777619u;
  return h;
}
inline fs::path folder;
inline unsigned expected;
inline std::mutex mutex;
inline std::atomic<uint64_t> savedUntil{}, titleUntil{}, resumeUntil{}, browserUntil{}, failureUntil{}, confirmUntil{};
inline std::atomic<bool> request{}, available{}, pendingVictory{};
constexpr int Left = 827, Right = 1214, Top = 99, Bottom = 153;
constexpr bool Hit(int x, int y) { return x >= Left && x < Right && y >= Top && y < Bottom; }
inline fs::path Current() { return folder / "Checkpoint.emgd"; }
inline Bytes Read(const fs::path& p) {
  if (!fs::is_regular_file(fs::symlink_status(p))) return {};
  Bytes bytes(Size);
  std::ifstream f(p, std::ios::binary | std::ios::ate);
  if (!f || f.tellg() != Size + 4 || !f.seekg(0).read(reinterpret_cast<char*>(bytes.data()), Size))
    return {};
  uint32_t check = 0;
  for (int i = 0; i < 4; i++) check = (check << 8) | uint8_t(f.get());
  if (!f || check != Fingerprint(bytes) || !Valid(bytes, expected)) return {};
  return bytes;
}
inline void Write(const Bytes& b) {
  if (folder.empty() || !Valid(b, expected))
    throw std::runtime_error("Unexpected checkpoint layout");
  fs::create_directories(folder);
  auto dest = Current(), tmp = dest;
  tmp += ".partial";
  if (fs::is_symlink(fs::symlink_status(dest)) || fs::exists(fs::symlink_status(tmp)))
    throw std::runtime_error("Unsafe checkpoint path");
  try {
    std::ofstream f(tmp, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), Size);
    auto check = Fingerprint(b);
    for (int i = 3; i >= 0; i--) f.put(char(check >> (8 * i)));
    f.close();
    if (!f || Read(tmp) != b) throw std::runtime_error("Checkpoint verification failed");
    fs::rename(tmp, dest);
    available = true;
  } catch (...) {
    std::error_code ec;
    fs::remove(tmp, ec);
    throw;
  }
}
inline void Init() {
  std::lock_guard guard(mutex);
  try {
    if (fs::exists(Current())) {
      available = !Read(Current()).empty();
      return;
    }
    if (!fs::is_directory(folder)) return;
    std::vector<fs::path> old;
    for (auto& entry : fs::directory_iterator(folder)) {
      auto name = entry.path().filename().string();
      if (name.size() == 32 && name.starts_with("EA-") && name.ends_with(".emgd") &&
          name[16] == '-' && fs::is_regular_file(entry.symlink_status()) &&
          entry.file_size() == Size)
        old.push_back(entry.path());
    }
    std::sort(old.rbegin(), old.rend());
    for (auto& p : old) {
      Bytes b(Size);
      if (std::ifstream(p, std::ios::binary).read(reinterpret_cast<char*>(b.data()), Size) &&
          Valid(b, expected) &&
          std::to_string(10000000000ull + Fingerprint(b)).substr(1) ==
              p.filename().string().substr(17, 10)) {
        Write(b);
        break;
      }
    }
  } catch (...) {
    available = false;
  }
}
inline void Cancel() {
  browserUntil = 0;
  confirmUntil = 0;
  request = false;
}
inline bool Confirm(uint64_t now) {
  if (!available) return false;
  if (now >= confirmUntil) {
    confirmUntil = now + 8000;
    return false;
  }
  if (now + 7500 < confirmUntil) return false;
  Cancel();
  return true;
}
}  // namespace ea::checkpoints
