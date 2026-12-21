#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace ea {
struct MenuRows {
  int count = 0, current = -1;
  float ys[16]{}, end = 210;
  bool menu = false;
  int hit(float x, float y) const {
    if (x >= 50 && x <= end)
      for (int i = 0; i < count; i++)
        if (std::abs(ys[i] - y) <= 12) return i;
    return -1;
  }
};
// Work in the original 640x360 layout, independent of render scale.
template <class Image>
MenuRows InspectMenu(const Image& im) {
  MenuRows m;
  if (im.width < 640 || im.height < 360 || im.data.empty()) return m;
  auto pixel = [&](int x, int y) {
    return im.data.data() + im.stride * (y * im.height / 360) + 4 * (x * im.width / 640);
  };
  auto bronze = [](auto p) {
    return p[0] > 43 && p[0] > p[1] + 5 && p[1] > p[2] + 2 && p[0] < 235;
  };
  int edge = 0, runner = 0, edgeRow = -1;
  int peak = 0, second = 0, bright = -1;
  int band = 0, wide = 0, best = 0;
  for (int y = 35; y <= 306; ++y) {
    int score = 0;
    for (int x = 62; x <= 80; x++) score += bronze(pixel(x, y));
    if (score >= 11 && y < 306) {
      ++band;
      continue;
    }
    int cy = y - band / 2;
    if (band >= 10 && band <= 26 && m.count < 16) {
      int gold = 0, arrow = 0, ext = 0;
      for (int j = cy - 7; j <= cy + 7; j++)
        for (int i = 45; i < 83; i++) {
          auto p = pixel(i, j);
          gold += p[0] > 135 && p[0] > p[2] + 35 && p[1] > 110;
          arrow += p[0] > 160 && p[1] > 125 && p[2] < 85 && p[0] > p[2] + 92;
        }
      for (int i = 218; i < 305; i += 2) ext += bronze(pixel(i, cy + 4));
      if (gold > 45) {
        int glow = 0;
        for (int x = 170; x < 182; x++)
          for (int yy = cy - 8; yy <= cy + 8; yy++) glow += pixel(x, yy)[1];
        if (glow > edge) {
          runner = edge;
          edge = glow;
          edgeRow = m.count;
        } else
          runner = std::max(runner, glow);
        int light = 0;
        for (int x = 93; x < 191; x++)
          for (int yy = cy - 5; yy <= cy + 6; yy++) {
            auto p = pixel(x, yy);
            if (bronze(p) && p[1] > 102) light++;
          }
        if (light > peak) {
          second = peak;
          peak = light;
          bright = m.count;
        } else
          second = std::max(second, light);
        if (arrow > best) {
          best = arrow;
          m.current = m.count;
        }
        wide += ext > 20;
        m.ys[m.count++] = cy;
      }
    }
    band = 0;
  }
  if (best < 8) m.current = peak > second + 170 ? bright : -1;
  if (wide > m.count / 2)
    m.end = 313;
  else if (m.current < 0 && m.count >= 4 && edge > runner + 600 && edge < 15000)
    m.current = edgeRow;
  int green = 0, red = 0;
  for (int y = 324; y < 348; y += 2)
    for (int x = 120; x < 520; x += 2) {
      auto p = pixel(x, y);
      green += p[1] > 75 && p[1] > p[0] + 10 && p[1] > p[2] + 35;
      red += p[0] > 110 && p[0] > p[1] * 2 && p[0] > p[2] * 2;
    }
  m.menu = (m.count >= 2 && m.current >= 0) || (green >= 4 && red >= 4);
  return m;
}
}  // namespace ea
