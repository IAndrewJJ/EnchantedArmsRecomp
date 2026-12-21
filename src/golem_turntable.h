#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace ea::book {
// A single selected bind pose, independent of the live battle and field actors.
class Turntable {
  struct Reader {
    const std::vector<uint8_t>& data;
    size_t pos = 0;
    const uint8_t* take(size_t n) {
      if (n > data.size() - pos) throw std::runtime_error("Incomplete preview");
      pos += n;
      return data.data() + pos - n;
    }
    unsigned word(unsigned max) {
      uint32_t n;
      std::memcpy(&n, take(4), 4);
      if (n > max) throw std::runtime_error("Invalid preview");
      return n;
    }
  };
  struct Texture {
    unsigned fmt, w, h;
    std::vector<uint8_t> bytes;
    // Xbox tiled BC1/2/3, byte swapped within each 16-bit word.
    uint32_t sample(float s, float t, float light) const {
      unsigned u = std::min(w - 1, unsigned((s - std::floor(s)) * w)),
               v = std::min(h - 1, unsigned((t - std::floor(t)) * h));
      unsigned x = u / 4, y = v / 4, shift = fmt == 18 ? 3 : 4;
      unsigned macro = ((x >> 5) + (y >> 5) * ((w + 127) / 128)) << (shift + 7);
      unsigned micro = ((x & 7) + ((y & 14) << 2)) << shift;
      unsigned q = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 1) << 4);
      unsigned offset = ((q & ~511u) << 3) + ((y & 16) << 7) + ((q & 448) << 2) +
                        (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (q & 63);
      auto p = bytes.data() + offset + (fmt == 18 ? 0 : 8);
      unsigned a = p[0] * 256 + p[1], b = p[2] * 256 + p[3];
      unsigned k = (p[4 + ((v & 3) ^ 1)] >> (2 * (u & 3))) & 3;
      auto channel = [&](unsigned bit, unsigned mask) {
        unsigned c = (a >> bit) & mask, d = (b >> bit) & mask;
        float val = k == 0 ? c : k == 1 ? d : k == 2 ? (2 * c + d) / 3.f : (c + 2 * d) / 3.f;
        return std::min(255u, unsigned(val * (255.f / mask) * light));
      };
      return 0xff000000u | channel(11, 31) | (channel(5, 63) << 8) | (channel(0, 31) << 16);
    }
  };
  struct Vertex {
    float x, y, z, u, v;
  };
  struct Face {
    unsigned a, b, c, tex;
  };
  std::vector<Texture> textures;
  std::vector<Vertex> vertices, screen;
  std::vector<Face> faces;
  std::vector<float> depth;

 public:
  static constexpr int N = 384;
  std::vector<uint32_t> pixels;
  void load(const std::vector<uint8_t>& bytes) {
    *this = Turntable{};
    Reader r{bytes};
    if (std::memcmp(r.take(4), "G3D1", 4)) throw std::runtime_error("Invalid model");
    unsigned nt = r.word(64), nm = r.word(256);
    for (unsigned i = 0; i < nt; i++) {
      unsigned fmt = r.word(20), w = r.word(2048), h = r.word(2048);
      if (!w || !h || fmt < 18) throw std::runtime_error("Invalid texture");
      size_t n = ((w + 127) / 128) * ((h + 127) / 128) * (fmt == 18 ? 8192 : 16384);
      auto data = r.take(n);
      textures.push_back({fmt, w, h, {data, data + n}});
    }
    for (unsigned i = 0; i < nm; i++) {
      unsigned tex = r.word(64), nv = r.word(65535), ni = r.word(200000),
               base = unsigned(vertices.size());
      if (tex >= nt) throw std::runtime_error("Invalid material");
      auto indices = r.take(ni * 2);
      vertices.resize(base + nv);
      std::memcpy(vertices.data() + base, r.take(nv * sizeof(Vertex)), nv * sizeof(Vertex));
      unsigned a = 0, b = 0, count = 0;
      for (unsigned j = 0; j < ni; j++) {
        unsigned c = 256 * indices[2 * j] + indices[2 * j + 1];
        if (c == 65535) {
          count = 0;
          continue;
        }
        if (c >= nv) throw std::runtime_error("Invalid index");
        if (count >= 2 && a != b && a != c && b != c)
          faces.push_back({base + a, base + b, base + c, tex});
        a = b;
        b = c;
        count++;
      }
    }
    if (faces.empty()) throw std::runtime_error("Empty mesh");
    float lo = 1e8f, hi = -lo, minZ = lo, maxZ = hi, minX = lo, maxX = hi;
    for (auto v : vertices) {
      for (float f : {v.x, v.y, v.z, v.u, v.v})
        if (!(std::abs(f) < 1e6f)) throw std::runtime_error("Invalid vertex");
      minX = std::min(minX, v.x);
      maxX = std::max(maxX, v.x);
      lo = std::min(lo, v.y);
      hi = std::max(hi, v.y);
      minZ = std::min(minZ, v.z);
      maxZ = std::max(maxZ, v.z);
    }
    float radius = 0.01f;
    for (auto& v : vertices) {
      v.x -= (minX + maxX) * .5f;
      v.y -= (lo + hi) * .5f;
      v.z -= (minZ + maxZ) * .5f;
      radius = std::max({radius, std::sqrt(v.x * v.x + v.z * v.z), std::abs(v.y)});
    }
    for (auto& v : vertices) {
      float scale = N * .455f / radius;
      v.x *= scale;
      v.y *= scale;
      v.z *= scale;
    }
    screen = vertices;
    pixels.resize(N * N);
    depth.resize(N * N);
  }
  void render(float angle, float zoom = 1) {
    std::fill(pixels.begin(), pixels.end(), 0);
    std::fill(depth.begin(), depth.end(), -1e6f);
    float c = std::cos(angle), s = std::sin(angle);
    for (size_t i = 0; i < vertices.size(); i++) {
      auto v = vertices[i];
      auto& p = screen[i];
      float z = v.z * c - v.x * s;
      p.x = N / 2 + (v.x * c + v.z * s) * zoom;
      p.y = N / 2 + (-v.y * .9968f + z * .08f) * zoom;
      p.z = z * .9968f + v.y * .08f;
    }
    for (auto face : faces) {
      auto a = screen[face.a], b = screen[face.b], d = screen[face.c];
      float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z, X = d.x - a.x, Y = d.y - a.y,
            Z = d.z - a.z;
      float det = x * Y - y * X;
      if (std::abs(det) < .001f) continue;
      float nx = y * Z - z * Y, ny = z * X - x * Z;
      float light =
          .83f + .52f * std::max(0.f, (det < 0 ? -1 : 1) * (.76f * det - .39f * nx - .51f * ny) /
                                          std::sqrt(nx * nx + ny * ny + det * det));
      int left = std::max(0, int(std::ceil(std::min({a.x, b.x, d.x})))),
          right = std::min(N - 1, int(std::max({a.x, b.x, d.x})));
      int top = std::max(0, int(std::ceil(std::min({a.y, b.y, d.y})))),
          bottom = std::min(N - 1, int(std::max({a.y, b.y, d.y})));
      for (int j = top; j <= bottom; j++)
        for (int i = left; i <= right; i++) {
          float l = ((i - a.x) * Y - (j - a.y) * X) / det,
                m = ((j - a.y) * x - (i - a.x) * y) / det;
          if (l < 0 || m < 0 || l + m > 1) continue;
          int pos = j * N + i;
          float value = a.z + l * z + m * Z;
          if (value <= depth[pos]) continue;
          depth[pos] = value;
          pixels[pos] = textures[face.tex].sample(a.u + l * (b.u - a.u) + m * (d.u - a.u),
                                                  a.v + l * (b.v - a.v) + m * (d.v - a.v), light);
        }
    }
  }
};
}  // namespace ea::book
