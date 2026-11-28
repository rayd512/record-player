#pragma once
#include <Arduino.h>
#include <gfxfont.h>

// Anti-aliased text from Adafruit GFX fonts: glyphs are drawn at double size and
// averaged down, which gives 5 levels of edge smoothing.
//
// The fonts only cover ASCII, so titles go through toAscii() first. Accented
// Latin letters lose their accents; other scripts show as '?'.

void toAscii(const char *utf8, char *out, size_t outSize);

// Width in screen pixels.
int textWidth(const GFXfont *font, const char *s);

// toAscii(), then shorten with "..." until it fits in maxWidth.
void fitText(const GFXfont *font, const char *utf8, char *out, size_t outSize, int maxWidth);

// Draws centred on centerX. plot(x, y, alpha) is called for every covered pixel.
template <typename Plot>
void drawText(const GFXfont *font, const char *s, int centerX, int baseline, Plot plot);

// ---- implementation --------------------------------------------------------

inline const GFXglyph *glyphFor(const GFXfont *font, char ch) {
  uint8_t c = ch;
  if (c < font->first || c > font->last) c = '?';
  return &font->glyph[c - font->first];
}

template <typename Plot>
void drawText(const GFXfont *font, const char *s, int centerX, int baseline, Plot plot) {
  // Bounds of the string at double size.
  int top = 0, bottom = 0, width = 4;
  for (const char *p = s; *p; p++) {
    const GFXglyph *g = glyphFor(font, *p);
    top = min(top, (int)g->yOffset);
    bottom = max(bottom, g->yOffset + g->height);
    width += g->xAdvance;
  }
  if (top & 1) top--;  // keep the 2x2 blocks aligned with the baseline
  int height = bottom - top + 2;

  uint8_t *mask = (uint8_t *)calloc(width * height, 1);
  if (!mask) return;
  int pen = 1;
  for (const char *p = s; *p; p++) {
    const GFXglyph *g = glyphFor(font, *p);
    const uint8_t *bits = font->bitmap + g->bitmapOffset;
    int bit = 0;
    for (int gy = 0; gy < g->height; gy++) {
      for (int gx = 0; gx < g->width; gx++, bit++) {
        if (!(bits[bit >> 3] & (0x80 >> (bit & 7)))) continue;
        int mx = pen + g->xOffset + gx, my = g->yOffset - top + gy;
        if (mx >= 0 && mx < width && my >= 0 && my < height) mask[my * width + mx] = 1;
      }
    }
    pen += g->xAdvance;
  }

  int outW = width / 2, outH = height / 2;
  int left = centerX - outW / 2, upper = baseline + top / 2;
  for (int y = 0; y < outH; y++) {
    for (int x = 0; x < outW; x++) {
      const uint8_t *q = mask + (y * 2) * width + x * 2;
      int covered = q[0] + q[1] + q[width] + q[width + 1];
      if (covered) plot(left + x, upper + y, covered * 255 / 4);
    }
  }
  free(mask);
}
