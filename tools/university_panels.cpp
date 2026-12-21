// Offline artwork for the six animated displays in the university atrium.
// Emit DXT1 blocks in linear mip order for the local XPR packer.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
using namespace std;
namespace {
constexpr int W = 512, H = 128;
using Layer = array<float, W * H>;
Layer pixels;
void line(float x, float y, float u, float v, float strength, float width = 1) {
  float dx = u - x, dy = v - y;
  for (int j = max(0, int(min(y, v) - width - 1)); j <= min(H - 1, int(max(y, v) + width + 1)); j++)
    for (int i = max(0, int(min(x, u) - width - 1)); i <= min(W - 1, int(max(x, u) + width + 1));
         i++) {
      float t = clamp(((i - x) * dx + (j - y) * dy) / max(.001f, dx * dx + dy * dy), 0.f, 1.f);
      float a = width + .5f - hypot(i - x - dx * t, j - y - dy * t);
      pixels[j * W + i] = max(pixels[j * W + i], strength * min(1.f, a));
    }
}
void seal(int x, int y, float r, float light) {
  for (int i = 0; i < 4; i++) {
    float a = i * 1.57079633f;
    line(x + r * cos(a), y + r * sin(a), x - r * sin(a), y + r * cos(a), light, 1.15f);
  }
  line(x, y - r * .55f, x, y + r * .55f, light, 1.35f);
}
void runes(int x, int y, int count, unsigned seed, float intensity, int step) {
  for (int n = 0; n < count; n++, x += step) {
    seed = seed * 1664525u + 1013904223u;
    auto mark = [&](float a, float b, float c, float d) {
      line(x + step * a, y + step * b * .44f, x + step * c, y + step * d * .44f, intensity,
           step * .052f);
    };
    switch (seed >> 29) {
      case 0:
        mark(.1, 1, .42, 0);
        mark(.42, 0, .72, 1);
        mark(.2, .7, .58, .7);
        break;
      case 1:
        mark(.12, 0, .12, 1);
        mark(.12, .5, .68, 0);
        mark(.12, .5, .64, 1);
        break;
      case 2:
        mark(.15, .1, .6, .1);
        mark(.36, .1, .36, 1);
        break;
      case 3:
        mark(.1, 0, .42, 1);
        mark(.42, 1, .75, 0);
        break;
      case 4:
        mark(.12, 0, .12, 1);
        mark(.12, .9, .67, .9);
        mark(.12, .4, .54, .4);
        break;
      case 5:
        mark(.1, .5, .46, 0);
        mark(.46, 0, .64, .5);
        mark(.64, .5, .28, 1);
        break;
      case 6:
        mark(.1, 0, .66, .95);
        mark(.66, 0, .1, .95);
        break;
      default:
        mark(.14, 0, .14, 1);
        mark(.14, 0, .65, 0);
        mark(.14, .55, .56, .55);
    }
  }
}
void frame(int k) {
  pixels.fill(.035f);
  for (int n = 0; n < 6; n++) {
    int x = 5 + 170 * (n % 3), y = 3 + 64 * (n / 3);
    float phase = k * 6.2831853f / 32 + n * 1.7f;
    float light = .65f + .055f * cos(phase);
    for (int j = 0; j < 58; j++)
      for (int i = 0; i < 161; i++) {
        float shine = exp(-pow((i - 80 - 64 * sin(phase)) / 23, 2));
        pixels[(y + j) * W + x + i] = .046f + .052f * shine + .052f * exp(-j * .06f);
      }
    for (int i : {0, 57}) line(x, y + i, x + 160, y + i, .35f, .6f);
    for (int i : {0, 160}) line(x + i, y, x + i, y + 57, .45f, .95f);
    for (int i : {0, 1})
      for (int j : {0, 1}) {
        int a = x + 160 * i, b = y + 57 * j;
        line(a, b, a + (i ? -17 : 17), b, .74f, 1);
        line(a, b, a, b + (j ? -6 : 6), .67f, 1);
      }
    if (n == 4) {
      for (int i = 0; i < 76; i++) {
        float t = i * .0826735f;
        if (i % 19 < 3) continue;
        line(x + 80 + 55 * cos(t), y + 28 + 21 * sin(t), x + 80 + 55 * cos(t + .083f),
             y + 28 + 21 * sin(t + .083f), light, .85f);
      }
      seal(x + 80, y + 28, 16, light);
      for (int side : {-1, 1}) line(x + 80 + 21 * side, y + 28, x + 80 + 62 * side, y + 28, .48f);
    } else {
      seal(x + 15, y + 13, 7, .75f);
      runes(x + 30, y + 9, 7, 33 + n, light + .09f, 17);
      line(x + 9, y + 23, x + 151, y + 23, .4f, .65f);
      for (int j = 0; j < 3; j++) {
        int len = j == 2 ? 7 + n % 5 : 13;
        runes(x + 12, y + 28 + 9 * j, len, 81 + n * 71 + j * 3, .48f + .08f * cos(phase + j), 11);
      }
    }
  }
}
unsigned color(float v) {
  return (unsigned(round(v * 31)) << 11) | (unsigned(round(v * 54)) << 5) |
         unsigned(round(v * (5 + 9 * v)));
}
void encode(const vector<float>& src, int w, int h, FILE* f) {
  for (int y = 0; y < h; y += 4)
    for (int x = 0; x < w; x += 4) {
      float a = 0, b = 1;
      for (int j = 0; j < 16; j++) {
        float c = src[(y + j / 4) * w + x + j % 4];
        a = max(c, a);
        b = min(c, b);
      }
      unsigned idx = 0;
      constexpr unsigned ranks[] = {1, 3, 2, 0};
      for (int j = 0; j < 16; j++) {
        float c = src[(y + j / 4) * w + x + j % 4];
        idx |= ranks[int(round(3 * (c - b) / max(.001f, a - b)))] << (2 * j);
      }
      uint16_t block[] = {uint16_t(color(a)), uint16_t(color(b)), uint16_t(idx),
                          uint16_t(idx >> 16)};
      fwrite(block, 2, 4, f);
    }
}
}  // namespace
int main() {
  auto* f = fopen(".local/atrium.dxt", "wb");
  if (!f) return 1;
  vector<float> buf;
  for (int i = 0; i < 32; i++) {
    frame(i);
    buf.insert(buf.end(), pixels.begin(), pixels.end());
  }
  for (int w = W, h = 32 * H; w >= 4; w /= 2, h /= 2) {
    encode(buf, w, h, f);
    for (int j = 0; j < h; j += 2)
      for (int i = 0; i < w; i += 2) {
        int p = j * w + i;
        buf[(j / 2) * (w / 2) + i / 2] = (buf[p] + buf[p + 1] + buf[p + w] + buf[p + w + 1]) * .25f;
      }
  }
  return fclose(f) != 0;
}