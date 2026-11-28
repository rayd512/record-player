#include "record.h"

#include <Arduino.h>
#include <Fonts/FreeSans18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

#include "color.h"
#include "config.h"
#include "display.h"
#include "gestures.h"
#include "state.h"
#include "text.h"

// The picture is built in two layers:
//   background  grooves, title, artist and progress ring. Redrawn only when they change.
//   label       the cover, rotated on the fly as each strip is sent to the panel.
// Most frames only resend the square around the label, which keeps the spin smooth.
// A small icon (play, pause, heart...) can be laid on top for a moment after a gesture.

namespace {

struct Rect {
  int x0, y0, x1, y1;
};

const Rect LABEL_BOX = {CENTER - LABEL_RADIUS - 2, CENTER - LABEL_RADIUS - 2,
                        CENTER + LABEL_RADIUS + 2, CENTER + LABEL_RADIUS + 2};
constexpr int ICON_HALF = 50;  // icons fit in a 100x100 box in the middle
constexpr uint32_t ICON_MS = 700;
constexpr uint32_t FRAME_MS = 25;
const uint16_t GREEN = rgb(30, 215, 96);

uint16_t *background;
uint8_t *grooveLevel, *sheenLevel;  // per-pixel, worked out once at boot
uint16_t *strips[2];                // DMA buffers, filled one while the other is sent

uint16_t *iconColor;
uint8_t *iconAlpha;
bool iconVisible = false;

const uint16_t *label = nullptr;  // null: show a blank grey label
uint8_t tint[3] = {255, 255, 255};
int32_t rotCos = 1 << 16, rotSin = 0;  // label rotation, 16.16 fixed point

// ---- background -------------------------------------------------------------

float rimLevel(float d) { return 24 - (d - 192) * 0.6f; }

void buildGrooves() {
  grooveLevel = (uint8_t *)heap_caps_malloc(SCREEN * SCREEN, MALLOC_CAP_SPIRAM);
  sheenLevel = (uint8_t *)heap_caps_malloc(SCREEN * SCREEN, MALLOC_CAP_SPIRAM);
  for (int y = 0; y < SCREEN; y++) {
    for (int x = 0; x < SCREEN; x++) {
      int dx = x - CENTER, dy = y - CENTER, i = y * SCREEN + x;
      float d = sqrtf(dx * dx + dy * dy), level = 0, sheen = 0;
      if (d <= 205.5f) {
        if (d < LABEL_RADIUS + 7) level = 11;  // smooth run-out around the label
        else if (d > 192) level = rimLevel(d);
        else {
          level = 17 + 3 * sinf(d * 2.7f) + 1.5f * sinf(d * 0.41f);
          if (fabsf(d - 152) < 1.6f || fabsf(d - 174) < 1.6f) level = 10;  // gaps between "songs"
        }
        // Light catches the grooves in two opposite wedges, like a real record.
        float c = cosf(2 * (atan2f(dy, dx) - 0.7f));
        if (c > 0) sheen = powf(c, 8) * d / 206;
      }
      grooveLevel[i] = level;
      sheenLevel[i] = sheen * 255;
    }
  }
}

void drawRing(float progress, Rect area) {
  const uint16_t off = rgb(48, 48, 48);
  float end = progress * 2 * PI;
  for (int y = area.y0; y < area.y1; y++) {
    for (int x = area.x0; x < area.x1; x++) {
      int dx = x - CENTER, dy = y - CENTER, d2 = dx * dx + dy * dy;
      if (d2 < (RING_INNER - 1) * (RING_INNER - 1) || d2 > (RING_OUTER + 1) * (RING_OUTER + 1)) continue;
      float d = sqrtf(d2);
      float coverage = fminf(fminf(d - (RING_INNER - 0.5f), (RING_OUTER + 0.5f) - d), 1);
      if (coverage <= 0) continue;
      float angle = atan2f(dx, -dy);  // clockwise from 12 o'clock
      if (angle < 0) angle += 2 * PI;
      uint16_t under = d > 205.5f ? 0 : rgb(rimLevel(d), rimLevel(d), rimLevel(d));
      background[y * SCREEN + x] = blend(under, angle <= end ? GREEN : off, coverage * 255);
    }
  }
}

// Usable text width at a given row, staying clear of the ring.
int widthAt(int y) {
  int dy = y - CENTER;
  return 2 * sqrtf(190.0f * 190 - dy * dy) - 20;
}

void drawBackground(const char *title, const char *artist, float progress) {
  int kr = tint[0] * 0.22f + 26, kg = tint[1] * 0.22f + 26, kb = tint[2] * 0.22f + 26;
  for (int i = 0; i < SCREEN * SCREEN; i++) {
    int level = grooveLevel[i], sheen = sheenLevel[i];
    background[i] = rgb(level + (sheen * kr >> 8), level + (sheen * kg >> 8), level + (sheen * kb >> 8));
  }

  auto plotIn = [](uint16_t color) {
    return [color](int x, int y, int alpha) {
      if (x < 0 || x >= SCREEN || y < 0 || y >= SCREEN) return;
      uint16_t &px = background[y * SCREEN + x];
      px = blend(px, color, alpha);
    };
  };
  char line[200];
  fitText(&FreeSansBold24pt7b, title, line, sizeof line, widthAt(TITLE_BASELINE - 18));
  drawText(&FreeSansBold24pt7b, line, CENTER, TITLE_BASELINE, plotIn(rgb(245, 245, 245)));
  fitText(&FreeSans18pt7b, artist, line, sizeof line, widthAt(ARTIST_BASELINE + 5));
  drawText(&FreeSans18pt7b, line, CENTER, ARTIST_BASELINE, plotIn(rgb(170, 170, 170)));

  drawRing(progress, {0, 0, SCREEN, SCREEN});
}

// ---- feedback icons ---------------------------------------------------------

enum class Icon { Play, Pause, Next, Previous, Liked, Unliked };

// Fills a shape into the icon layer with 4x4 supersampled edges.
template <typename Inside>
void iconShape(int x0, int y0, int x1, int y1, uint16_t color, int opacity, Inside inside) {
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      int hits = 0;
      for (int sy = 0; sy < 4; sy++)
        for (int sx = 0; sx < 4; sx++) hits += inside(x + (sx + 0.5f) / 4, y + (sy + 0.5f) / 4);
      if (!hits) continue;
      int a = hits * opacity / 16, i = y * SCREEN + x;
      iconColor[i] = iconAlpha[i] ? blend(iconColor[i], color, a) : color;
      iconAlpha[i] += a * (255 - iconAlpha[i]) >> 8;
    }
  }
}

bool inTriangle(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
  float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
  float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
  float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
  bool hasNeg = d1 < 0 || d2 < 0 || d3 < 0, hasPos = d1 > 0 || d2 > 0 || d3 > 0;
  return !(hasNeg && hasPos);
}

bool inHeart(float x, float y, float size) {
  float hx = (x - CENTER) / size, hy = -(y - CENTER) / size + 0.15f;
  float q = hx * hx + hy * hy - 1;
  return q * q * q - hx * hx * hy * hy * hy <= 0;
}

void buildIcon(Icon icon) {
  memset(iconAlpha, 0, SCREEN * SCREEN);
  const uint16_t white = rgb(255, 255, 255), black = 0;
  const int c = CENTER, lo = c - ICON_HALF, hi = c + ICON_HALF;
  iconShape(lo, lo, hi, hi, black, 175, [c](float x, float y) { return (x - c) * (x - c) + (y - c) * (y - c) < 46 * 46; });

  switch (icon) {
    case Icon::Pause:
      iconShape(lo, lo, hi, hi, white, 255, [](float x, float y) {
        return y >= 189 && y < 224 && ((x >= 192 && x < 202) || (x >= 211 && x < 221));
      });
      break;
    case Icon::Play:
      iconShape(lo, lo, hi, hi, white, 255, [](float x, float y) { return inTriangle(x, y, 197, 187, 197, 225, 229, 206); });
      break;
    case Icon::Next:
      iconShape(lo, lo, hi, hi, white, 255, [](float x, float y) {
        return inTriangle(x, y, 184, 190, 184, 222, 207, 206) || inTriangle(x, y, 205, 190, 205, 222, 228, 206);
      });
      break;
    case Icon::Previous:
      iconShape(lo, lo, hi, hi, white, 255, [](float x, float y) {
        return inTriangle(x, y, 228, 190, 228, 222, 205, 206) || inTriangle(x, y, 207, 190, 207, 222, 184, 206);
      });
      break;
    case Icon::Liked:
      iconShape(lo, lo, hi, hi, GREEN, 255, [](float x, float y) { return inHeart(x, y, 18); });
      break;
    case Icon::Unliked:  // outline heart
      iconShape(lo, lo, hi, hi, white, 255, [](float x, float y) { return inHeart(x, y, 18); });
      iconShape(lo, lo, hi, hi, black, 255, [](float x, float y) { return inHeart(x, y + 1.5f, 14); });
      break;
  }
}

// ---- composing and sending ----------------------------------------------------

uint16_t labelPixel(int dx, int dy, int d2) {
  if (d2 < 25) return rgb(6, 6, 6);  // spindle hole
  if (!label) return d2 < 40 * 40 ? rgb(60, 60, 60) : rgb(44, 44, 44);
  int u = ((rotCos * dx + rotSin * dy) >> 16) + LABEL_RADIUS;
  int v = ((-rotSin * dx + rotCos * dy) >> 16) + LABEL_RADIUS;
  u = constrain(u, 0, LABEL_TEX - 1);
  v = constrain(v, 0, LABEL_TEX - 1);
  return label[v * LABEL_TEX + u];
}

void composeRow(int y, int x0, int x1, uint16_t *out) {
  memcpy(out, background + y * SCREEN + x0, (x1 - x0) * 2);
  int dy = y - CENTER;
  const int r = LABEL_RADIUS;
  if (dy > -r && dy < r) {
    int half = sqrtf(r * r - dy * dy) + 1;
    for (int x = max(x0, CENTER - half); x < min(x1, CENTER + half + 1); x++) {
      int dx = x - CENTER, d2 = dx * dx + dy * dy;
      if (d2 >= r * r) continue;
      uint16_t px = labelPixel(dx, dy, d2);
      out[x - x0] = d2 > (r - 1) * (r - 1) ? blend(out[x - x0], px, 128) : px;  // soften the edge
    }
  }
  if (iconVisible && dy >= -ICON_HALF && dy < ICON_HALF) {
    for (int x = max(x0, CENTER - ICON_HALF); x < min(x1, CENTER + ICON_HALF); x++) {
      int i = y * SCREEN + x;
      if (iconAlpha[i]) out[x - x0] = blend(out[x - x0], iconColor[i], iconAlpha[i]);
    }
  }
}

void send(Rect r) {
  // The panel wants windows aligned to 4 pixels.
  r.x0 = max(0, r.x0 & ~3);
  r.x1 = min(SCREEN, (r.x1 + 3) & ~3);
  r.y0 = max(0, r.y0 & ~3);
  r.y1 = min(SCREEN, (r.y1 + 3) & ~3);
  if (r.x0 >= r.x1 || r.y0 >= r.y1) return;
  int w = r.x1 - r.x0, buf = 0;
  bool inFlight = false;
  for (int y = r.y0; y < r.y1; y += STRIP_ROWS) {
    int rows = min(STRIP_ROWS, r.y1 - y);
    for (int i = 0; i < rows; i++) composeRow(y + i, r.x0, r.x1, strips[buf] + i * w);
    if (inFlight) displayWait();
    displaySend(r.x0, y, r.x1, y + rows, strips[buf]);
    inFlight = true;
    buf ^= 1;
  }
  if (inFlight) displayWait();
}

// Bounding box of the bit of ring between two progress values.
Rect ringSlice(float from, float to) {
  Rect box = {SCREEN, SCREEN, 0, 0};
  for (float a = fminf(from, to) * 2 * PI; a <= fmaxf(from, to) * 2 * PI + 0.02f; a += 0.02f) {
    int x = CENTER + sinf(a) * 202, y = CENTER - cosf(a) * 202;
    box = {min(box.x0, x - 6), min(box.y0, y - 6), max(box.x1, x + 7), max(box.y1, y + 7)};
  }
  return {max(0, box.x0), max(0, box.y0), min(SCREEN, box.x1), min(SCREEN, box.y1)};
}

// ---- the loop -----------------------------------------------------------------

void renderTask(void *) {
  GestureDetector gestures;
  float angle = 0, speed = 0, ringShown = -1, scrubStartAngle = 0;
  uint32_t lastFrame = millis(), iconUntil = 0, scrubStartMs = 0, scrubMs = 0;
  bool wasScrubbing = false;

  auto flash = [&](Icon icon) {
    buildIcon(icon);
    iconVisible = true;
    iconUntil = millis() + ICON_MS;
  };

  for (;;) {
    uint32_t now = millis();
    float dt = (now - lastFrame) / 1000.0f;
    lastFrame = now;

    bool playing, hasTrack, textChanged, iconChanged = false;
    uint32_t progress, duration;
    char title[160], artist[160];
    {
      StateLock lock;
      playing = player.playing;
      hasTrack = player.hasTrack;
      progress = progressNow(now);
      duration = player.durationMs;
      textChanged = player.textChanged || player.labelChanged;
      if (player.labelChanged) {
        label = player.label;
        memcpy(tint, player.tint, 3);
        player.labelChanged = false;
      } else if (!hasTrack && label) {
        label = nullptr;
        memset(tint, 255, 3);
        textChanged = true;
      }
      player.labelOnScreen = (uint16_t *)label;
      if (textChanged) {
        strcpy(title, player.title);
        strcpy(artist, player.artist);
        player.textChanged = false;
      }
    }

    switch (gestures.update(now, hasTrack)) {
      case Gesture::Tap:
        sendCommand(Command::TogglePlay);
        flash(playing ? Icon::Pause : Icon::Play);
        playing = !playing;
        iconChanged = true;
        break;
      case Gesture::DoubleTap: {
        sendCommand(Command::ToggleLike);
        StateLock lock;
        flash(player.liked ? Icon::Liked : Icon::Unliked);
        iconChanged = true;
        break;
      }
      case Gesture::SwipeLeft:
        sendCommand(Command::Next);
        flash(Icon::Next);
        iconChanged = true;
        break;
      case Gesture::SwipeRight:
        sendCommand(Command::Previous);
        flash(Icon::Previous);
        iconChanged = true;
        break;
      case Gesture::ScrubEnd: {
        StateLock lock;
        player.seekMs = scrubMs;
      }
        sendCommand(Command::Seek);
        break;
      case Gesture::None:
        break;
    }
    if (iconVisible && now > iconUntil) {
      iconVisible = false;
      iconChanged = true;
    }

    // While scrubbing the record follows the finger; otherwise it eases up to
    // speed when playing and coasts to a stop when paused.
    bool scrubbing = gestures.scrubbing();
    if (scrubbing && !wasScrubbing) {
      scrubStartAngle = angle;
      scrubStartMs = progress;
    }
    wasScrubbing = scrubbing;
    if (scrubbing) {
      speed = 0;
      angle = scrubStartAngle + gestures.scrubDegrees();
      long ms = scrubStartMs + (long)(gestures.scrubDegrees() / 360 * SCRUB_SECONDS_PER_TURN * 1000);
      scrubMs = constrain(ms, 0L, (long)duration - 1000);
    } else {
      float target = playing ? SPIN_DEG_PER_SEC : 0;
      speed += (target - speed) * fminf(1, dt * 2.5f);
      if (!playing && speed < 0.5f) speed = 0;
      angle = fmodf(angle + speed * dt, 360);
    }
    float rad = angle * PI / 180;
    rotCos = cosf(rad) * 65536;
    rotSin = sinf(rad) * 65536;

    float ring = hasTrack && duration ? fminf(1, (float)(scrubbing ? scrubMs : progress) / duration) : 0;
    if (textChanged) {
      drawBackground(title, artist, ring);
      ringShown = ring;
      send({0, 0, SCREEN, SCREEN});
    } else {
      if (fabsf(ring - ringShown) * 2 * PI * 202 >= 1) {  // moved at least a pixel
        Rect area = fabsf(ring - ringShown) > 0.08f ? Rect{0, 0, SCREEN, SCREEN} : ringSlice(ringShown, ring);
        drawRing(ring, area);
        send(area);
        ringShown = ring;
      }
      if (speed > 0 || scrubbing || iconChanged) send(LABEL_BOX);
    }

    uint32_t spent = millis() - now;
    vTaskDelay(pdMS_TO_TICKS(spent < FRAME_MS ? FRAME_MS - spent : 1));
  }
}

}  // namespace

void recordStart() {
  background = (uint16_t *)heap_caps_malloc(SCREEN * SCREEN * 2, MALLOC_CAP_SPIRAM);
  iconColor = (uint16_t *)heap_caps_malloc(SCREEN * SCREEN * 2, MALLOC_CAP_SPIRAM);
  iconAlpha = (uint8_t *)heap_caps_calloc(SCREEN * SCREEN, 1, MALLOC_CAP_SPIRAM);
  for (auto &s : strips) s = (uint16_t *)heap_caps_malloc(SCREEN * STRIP_ROWS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  buildGrooves();
  xTaskCreatePinnedToCore(renderTask, "record", 10240, nullptr, 2, nullptr, 0);
}
