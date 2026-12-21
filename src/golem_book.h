#pragma once
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>

namespace rex::ui {
class ImmediateDrawer;
}
struct ImGuiIO;
struct ImFontAtlas;
namespace ea::book {
constexpr uint32_t Main = 0x82090D48;
constexpr int Page = 9;
constexpr int DisplayRow(int row) { return row + (row >= 3); }
constexpr int NativeRow(int row) { return row == 3 ? -1 : row - (row > 3); }
constexpr int RailHit(int x, int y) {
  return x >= 113 && x <= 432 && y >= 113 && y < 603 && (y - 113) % 49 < 45 ? (y - 113) / 49 : -1;
}
constexpr bool Golem(unsigned id) {
  return id == 179 || (id >= 5009 && id <= 7499 && id % 10 == 9);
}
constexpr bool Added(unsigned id) { return Golem(id) && id >= 7209; }
constexpr int ListRow(int x, int y) {
  return x >= 115 && x < 535 && y >= 181 && y < 586 ? (y - 181) / 45 : -1;
}
struct ListWheel {
  int remainder = 0;
  void Scroll(int delta, int detent, int hover, int size, int& first, int& current) {
    if (size <= 0 || detent <= 0) return;
    const int64_t total = int64_t(remainder) - delta;
    const auto rows = total / detent;
    remainder = int(total % detent);
    if (!rows) return;
    if (hover >= 0 && hover < Page) {
      first = int(std::clamp<int64_t>(first + rows, 0, std::max(0, size - Page)));
      current = std::min(size - 1, first + hover);
    } else {
      current = int(std::clamp<int64_t>(current + rows, 0, size - 1));
      first = std::clamp(first, current - Page + 1, current);
    }
  }
};
bool Inspect(uint64_t frame, int phase, float x, float y, float w, float h);
bool Key(uint64_t frame, int key);
bool Scroll(uint64_t frame, int delta, int detent, float x, float y, float width, float height);
void ObserveBattle(uint64_t frame);
std::string SkillInfo(unsigned id);
void SetRoot(const std::filesystem::path& root, const std::filesystem::path& models);
void SetDrawer(rex::ui::ImmediateDrawer* drawer);
void Configure(ImFontAtlas* atlas);
void Draw(ImGuiIO& io);
void Cursor(ImGuiIO& io);
void Input(uint64_t frame, unsigned& buttons, int16_t& x, int16_t& y);
int Update(uint64_t frame, uint32_t menu, unsigned current, unsigned enabled, bool point, int x,
           int y, bool& click);
}  // namespace ea::book
