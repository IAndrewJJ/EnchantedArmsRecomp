#pragma once
#include <cmath>
#include <optional>

namespace ea {
struct Tile {
  int x, y;
};
struct BattleView {
  // X and Z rows and translation from the native world-to-view matrix.
  float xx, xy, xz, zx, zy, zz, tx, ty, tz, fov;
  std::optional<Tile> Pick(int px, int py, int cols, int rows) const {
    if (px < 0 || py < 0 || px >= 1280 || py >= 720 || !(fov > 0.05f && fov < 3.f) || cols < 1 ||
        cols > 16 || rows < 1 || rows > 16)
      return {};
    const float scale = std::tan(fov * .5f) / 360.f;
    const float u = (px - 640) * scale, v = (360 - py) * scale;
    const float a = xx - u * xz, b = zx - u * zz, c = xy - v * xz, d = zy - v * zz;
    const float det = a * d - b * c;
    if (!(std::abs(det) > 1e-5f)) return {};
    const float x = ((u * tz - tx) * d - (v * tz - ty) * b) / det;
    const float z = ((v * tz - ty) * a - (u * tz - tx) * c) / det;
    if (!(x * xz + z * zz + tz > 0 && x >= -125 * cols && x < 125 * cols && std::abs(z) >= 25 &&
          std::abs(z) < 25 + 250 * rows))
      return {};
    int row = int((std::abs(z) - 25) / 250);
    return Tile{int(x / 250.f + cols * .5f), z > 0 ? -1 - row : row};
  }
};
inline bool InTile(int x, int y, int left, int top, int size) {
  return size >= 1 && size <= 16 && left >= 0 && top >= 0 && left < 16 && top < 16 && x >= left &&
         x < left + size && y >= top && y < top + size;
}
}  // namespace ea
