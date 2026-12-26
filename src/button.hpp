#pragma once
#include <algorithm>

namespace r3 {
// Pre-filter all three display sizes once. A single bilinear sample per
// pixel would skip parts of the 32px originals, especially the L/R labels.
struct ButtonTile { int x, y, size; };
constexpr ButtonTile listIcon{0, 0, 18}, hintIcon{18, 18, 14}, pressedIcon{19, 0, 13};

inline void prepareButton(unsigned *pixels) {
  static_assert(sizeof(unsigned) == 4, "RGBA pixels require 32-bit words");
  unsigned output[32 * 32] = {};
  for (auto tile : {listIcon, hintIcon, pressedIcon}) {
    const int n = tile.size;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
      // Measure overlap in units of 1/n source pixels and weight RGB by alpha.
      int x0 = x * 32, y0 = y * 32;
      unsigned a = 0, r = 0, g = 0, b = 0;
      for (int j = y0 / n; j * n < y0 + 32; ++j) {
        int h = std::min((j + 1) * n, y0 + 32) - std::max(j * n, y0);
        for (int i = x0 / n; i * n < x0 + 32; ++i) {
          int w = std::min((i + 1) * n, x0 + 32) - std::max(i * n, x0);
          auto p = pixels[j * 32 + i];
          unsigned weight = (p >> 24) * w * h;
          a += weight;
          r += (p & 255) * weight;
          g += ((p >> 8) & 255) * weight;
          b += ((p >> 16) & 255) * weight;
        }
      }
      if (a) output[(tile.y + y) * 32 + tile.x + x] =
          ((a + 512) / 1024 << 24) | (b / a << 16) | (g / a << 8) | (r / a);
    }
  }
  std::copy_n(output, 32 * 32, pixels);
}
} // namespace r3
