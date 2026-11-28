#pragma once
#include <stdint.h>

// The panel takes RGB565 with the bytes swapped (big-endian), so every buffer in
// this project stores pixels that way.

inline int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

inline uint16_t rgb(int r, int g, int b) {
  uint16_t c = ((clamp255(r) & 0xF8) << 8) | ((clamp255(g) & 0xFC) << 3) | (clamp255(b) >> 3);
  return (c >> 8) | (c << 8);
}

inline void splitRgb(uint16_t px, int &r, int &g, int &b) {
  uint16_t c = (px >> 8) | (px << 8);
  r = (c >> 8) & 0xF8;
  g = (c >> 3) & 0xFC;
  b = (c << 3) & 0xF8;
}

// amount 0 keeps a, 255 gives b
inline uint16_t blend(uint16_t a, uint16_t b, int amount) {
  int r1, g1, b1, r2, g2, b2;
  splitRgb(a, r1, g1, b1);
  splitRgb(b, r2, g2, b2);
  return rgb(r1 + ((r2 - r1) * amount >> 8), g1 + ((g2 - g1) * amount >> 8), b1 + ((b2 - b1) * amount >> 8));
}
