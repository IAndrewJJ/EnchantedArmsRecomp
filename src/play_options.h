#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <cstdint>

namespace ea::play {
inline std::atomic<bool> automatic{}, focused{true};
inline std::atomic<bool> sprint{};
inline std::atomic<uint64_t> fieldInputFrame{};
inline std::atomic<unsigned> fieldLocation{~0u};
constexpr bool RunStep(float magnitude, float x, float z) {
  // Full stick only. Ignore teleports and non-finite displacements.
  return magnitude >= .9f && magnitude <= 1.01f && x*x + z*z > .0001f && x*x + z*z <= 1600.f;
}
constexpr float SprintStep(float step) { return step * 1.75f; }
inline std::atomic<unsigned> speed{1};
inline std::atomic<uint64_t> playbackUntil{};
inline std::filesystem::path optionFolder;
inline bool Remember(const char* name,unsigned value){
  if(optionFolder.empty())return false;
  try{
    auto dest=optionFolder/name,tmp=dest;
    tmp+=".tmp";
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(tmp)))return false;
    std::ofstream out(tmp,std::ios::trunc);
    out<<value;
    out.close();
    if(!out)return false;
    std::filesystem::rename(tmp,dest);
    return true;
  }catch(...){return false;}
}
inline void RestoreOptions(const std::filesystem::path& folder,bool defaultAuto){
  optionFolder=folder;
  int value=0;
  speed=(std::ifstream(folder/"combat-speed.txt")>>value && (value==2 || value==4))?value:1;
  automatic=(std::ifstream(folder/"auto-dialogue.txt")>>value && (value==0 || value==1))?bool(value):defaultAuto;
}
inline int sprintKey=0;
struct SpeedButton {
  bool down = false, consumed = false;
  bool Sample(unsigned& buttons, bool playback) {
    const bool held = (buttons & 0x8000) != 0;
    const bool toggle = held && !down && playback;
    down = held;
    consumed = held && (playback || consumed);
    if (consumed) buttons &= ~0x8000u;
    return toggle;
  }
};
inline std::atomic<uint64_t> battleUntil{}, dialogueUntil{}, noticeUntil{};
inline uint64_t Now() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
constexpr bool Phoenix(unsigned skill) { return skill == 101020 || skill == 501020; }
constexpr unsigned Next(unsigned n) { return n == 1 ? 2 : n == 2 ? 4 : 1; }
constexpr bool Action(unsigned state, unsigned paused) {
  return (state == 6 || state == 8) && !paused;
}
// The native loop subtracts one float step until the remaining budget is
// non-positive. A half-step margin avoids a fifth iteration from rounding.
constexpr float Budget(float step, unsigned rate) { return step * (float(rate) - 0.5f); }
struct ReadTimer {
  uint64_t key = 0, since = 0, last = 0;
  bool sent = false;
  unsigned previousLength = 0;
  static constexpr unsigned Delay(unsigned length, unsigned pauses = 0) {
    // Count from the fully revealed prompt. Long lines need reading time
    // even if the player has instant text enabled.
    if (length <= 18) return 1000;
    return std::min(18000u, 1000u + (length - 18) * 75 + std::min(pauses, 6u) * 180);
  }
  bool Tick(uint64_t now, uint64_t line, unsigned length, bool ready, unsigned pauses = 0) {
    if (!ready || !length || !line || key != line || previousLength != length || now - last > 250) {
      previousLength = length;
      key = ready && length ? line : 0;
      since = now;
      sent = false;
    }
    last = now;
    if (!key || sent || now - since < Delay(length, pauses)) return false;
    return sent = true;
  }
};
}  // namespace ea::play
