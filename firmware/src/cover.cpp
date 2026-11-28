#include "cover.h"

#include <Arduino.h>
#include <JPEGDEC.h>
#include <math.h>

#include "color.h"
#include "config.h"

static JPEGDEC jpeg;
static uint16_t *target;
static int targetW, targetH;

static int onJpegBlock(JPEGDRAW *block) {
  for (int row = 0; row < block->iHeight; row++) {
    int y = block->y + row;
    if (y >= targetH) break;
    int w = min(block->iWidth, targetW - block->x);  // blocks can overhang the right edge
    if (w > 0) memcpy(target + y * targetW + block->x, block->pPixels + row * block->iWidth, w * 2);
  }
  return 1;
}

bool decodeCover(const uint8_t *data, size_t len, uint16_t *out, int &width, int &height) {
  if (!jpeg.openRAM((uint8_t *)data, len, onJpegBlock)) return false;
  width = jpeg.getWidth();
  height = jpeg.getHeight();
  int scale = 0;
  for (int shift = 1; (width > COVER_MAX || height > COVER_MAX) && shift <= 3; shift++) {
    width /= 2;
    height /= 2;
    scale = shift == 1 ? JPEG_SCALE_HALF : shift == 2 ? JPEG_SCALE_QUARTER : JPEG_SCALE_EIGHTH;
  }
  target = out;
  targetW = width;
  targetH = height;
  jpeg.setPixelType(RGB565_BIG_ENDIAN);
  bool ok = jpeg.decode(0, 0, scale) == 1;
  jpeg.close();
  return ok;
}

// Bilinear sample at a fractional pixel position.
static uint16_t sample(const uint16_t *img, int w, int h, float fx, float fy) {
  fx = fminf(fmaxf(fx, 0), w - 1.001f);
  fy = fminf(fmaxf(fy, 0), h - 1.001f);
  int x = (int)fx, y = (int)fy;
  float tx = fx - x, ty = fy - y;
  int r[4], g[4], b[4];
  splitRgb(img[y * w + x], r[0], g[0], b[0]);
  splitRgb(img[y * w + x + 1], r[1], g[1], b[1]);
  splitRgb(img[(y + 1) * w + x], r[2], g[2], b[2]);
  splitRgb(img[(y + 1) * w + x + 1], r[3], g[3], b[3]);
  auto lerp = [&](const int *c) {
    return (c[0] * (1 - tx) + c[1] * tx) * (1 - ty) + (c[2] * (1 - tx) + c[3] * tx) * ty;
  };
  return rgb(lerp(r), lerp(g), lerp(b));
}

// For each point of the label (a unit disc) find where to read the cover (a unit
// square). The elliptical grid mapping squashes the whole square into the disc;
// COVER_BEND blends between that and a plain crop, which keeps the middle of
// the art undistorted.
void makeLabel(const uint16_t *cover, int w, int h, uint16_t *label) {
  const float root2 = sqrtf(2.0f);
  for (int y = 0; y < LABEL_TEX; y++) {
    for (int x = 0; x < LABEL_TEX; x++) {
      float u = (x + 0.5f) / LABEL_TEX * 2 - 1;
      float v = (y + 0.5f) / LABEL_TEX * 2 - 1;
      float r2 = u * u + v * v;
      if (r2 > 1) {  // texture corners lie outside the label; keep them on the rim
        float r = sqrtf(r2);
        u /= r;
        v /= r;
      }
      float a = 2 + u * u - v * v, b = 2 - u * u + v * v;
      float su = 0.5f * sqrtf(fmaxf(0, a + 2 * root2 * u)) - 0.5f * sqrtf(fmaxf(0, a - 2 * root2 * u));
      float sv = 0.5f * sqrtf(fmaxf(0, b + 2 * root2 * v)) - 0.5f * sqrtf(fmaxf(0, b - 2 * root2 * v));
      u += (su - u) * COVER_BEND;
      v += (sv - v) * COVER_BEND;
      label[y * LABEL_TEX + x] = sample(cover, w, h, (u + 1) / 2 * w - 0.5f, (v + 1) / 2 * h - 0.5f);
    }
  }
}

void coverTint(const uint16_t *cover, int w, int h, uint8_t tint[3]) {
  long sum[3] = {0, 0, 0}, n = 0;
  for (int i = 0; i < w * h; i += 7) {
    int r, g, b;
    splitRgb(cover[i], r, g, b);
    sum[0] += r;
    sum[1] += g;
    sum[2] += b;
    n++;
  }
  if (!n) {
    tint[0] = tint[1] = tint[2] = 255;
    return;
  }
  long brightest = max(1L, max(sum[0], max(sum[1], sum[2])));
  for (int c = 0; c < 3; c++) tint[c] = sum[c] * 255 / brightest;
}
