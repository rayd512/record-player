#include "text.h"

void toAscii(const char *utf8, char *out, size_t outSize) {
  // Latin-1 letters U+00C0..U+00FF without their accents.
  static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  size_t n = 0;
  const uint8_t *p = (const uint8_t *)utf8;
  while (*p && n + 1 < outSize) {
    uint32_t cp;
    int len;
    if (*p < 0x80) { cp = *p; len = 1; }
    else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; len = 2; }
    else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; len = 3; }
    else { cp = *p & 0x07; len = 4; }
    for (int i = 1; i < len; i++) {
      if (!p[i]) { len = i; break; }
      cp = (cp << 6) | (p[i] & 0x3F);
    }
    p += len;

    char c = '?';
    if (cp < 0x80) c = cp;
    else if (cp >= 0xC0 && cp <= 0xFF) c = latin1[cp - 0xC0];
    else if (cp == 0x2018 || cp == 0x2019) c = '\'';
    else if (cp == 0x201C || cp == 0x201D) c = '"';
    else if (cp == 0x2013 || cp == 0x2014) c = '-';
    else if (cp == 0xA0) c = ' ';
    out[n++] = c;
  }
  out[n] = 0;
}

int textWidth(const GFXfont *font, const char *s) {
  int w = 0;
  for (; *s; s++) w += glyphFor(font, *s)->xAdvance;
  return w / 2;  // fonts are drawn at double size
}

void fitText(const GFXfont *font, const char *utf8, char *out, size_t outSize, int maxWidth) {
  toAscii(utf8, out, outSize);
  if (textWidth(font, out) <= maxWidth) return;
  size_t len = strlen(out);
  char tmp[200];
  while (len > 0) {
    out[--len] = 0;
    while (len > 0 && out[len - 1] == ' ') out[--len] = 0;
    snprintf(tmp, sizeof tmp, "%s...", out);
    if (textWidth(font, tmp) <= maxWidth) break;
  }
  strlcpy(out, tmp, outSize);
}
