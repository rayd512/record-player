#include "gestures.h"

#include <Arduino.h>

#include "config.h"
#include "touch.h"

// Tuned by hand on the 1.46" screen.
constexpr uint32_t LIFT_TIMEOUT_MS = 70;      // no report for this long = finger lifted
constexpr uint32_t DOUBLE_TAP_MS = 350;       // max gap between first tap's release and second press
constexpr uint32_t TAP_CONFIRM_MS = 300;      // wait this long before treating a tap as single
constexpr uint32_t TAP_MAX_MS = 450;
constexpr int TAP_MAX_MOVE = 30;
constexpr uint32_t SWIPE_MAX_MS = 800;
constexpr int SWIPE_MIN_DX = 45;
constexpr uint32_t SCRUB_START_MS = 150;      // hold-and-move this long on the grooves to scrub
constexpr int SCRUB_START_MOVE = 12;
constexpr uint32_t FLICK_MAX_MS = 400;        // a fast straight flick on the grooves is still a swipe
constexpr int FLICK_MIN_DX = 80;

static bool isHorizontal(int dx, int dy, float ratio) { return abs(dx) > abs(dy) * ratio; }

Gesture GestureDetector::update(uint32_t now, bool allowScrub) {
  // Poll fast while a finger is down, otherwise only when the controller asks.
  uint32_t interval = down_ ? 15 : touchInterruptActive() ? 12 : 60;
  if (now - lastRead_ >= interval) {
    lastRead_ = now;
    int x, y;
    TouchReport report = touchRead(x, y);

    if (report == TouchReport::Lifted && down_) return release(now);

    if (report == TouchReport::Finger) {
      float dx = x - CENTER, dy = y - CENTER;
      float angle = atan2f(dy, dx);
      if (!down_) {
        down_ = true;
        scrubbing_ = false;
        downAt_ = now;
        startX_ = x;
        startY_ = y;
        onGrooves_ = dx * dx + dy * dy > (LABEL_RADIUS + 8) * (LABEL_RADIUS + 8);
        secondTap_ = tapPending_ && now - tapAt_ < DOUBLE_TAP_MS;
        if (secondTap_) tapPending_ = false;
      }
      x_ = x;
      y_ = y;
      lastSeen_ = now;

      int moved = abs(x - startX_) + abs(y - startY_);
      if (!scrubbing_ && onGrooves_ && allowScrub && now - downAt_ > SCRUB_START_MS && moved > SCRUB_START_MOVE) {
        scrubbing_ = true;
        scrubDegrees_ = 0;
        lastAngle_ = angle;
        tapPending_ = false;
      } else if (scrubbing_) {
        float step = angle - lastAngle_;
        if (step > PI) step -= 2 * PI;
        if (step < -PI) step += 2 * PI;
        scrubDegrees_ += step * 180 / PI;
        lastAngle_ = angle;
      }
    }
  }

  if (down_ && now - lastSeen_ > LIFT_TIMEOUT_MS) return release(now);

  if (tapPending_ && !down_ && now - tapAt_ >= TAP_CONFIRM_MS) {
    tapPending_ = false;
    return Gesture::Tap;
  }
  return Gesture::None;
}

Gesture GestureDetector::release(uint32_t now) {
  down_ = false;
  bool wasSecondTap = secondTap_;
  secondTap_ = false;
  uint32_t held = now - downAt_;
  int dx = x_ - startX_, dy = y_ - startY_;

  if (scrubbing_) {
    scrubbing_ = false;
    if (held < FLICK_MAX_MS && abs(dx) > FLICK_MIN_DX && isHorizontal(dx, dy, 2.0f))
      return dx < 0 ? Gesture::SwipeLeft : Gesture::SwipeRight;
    return Gesture::ScrubEnd;
  }
  if (held < SWIPE_MAX_MS && abs(dx) > SWIPE_MIN_DX && isHorizontal(dx, dy, 1.3f))
    return dx < 0 ? Gesture::SwipeLeft : Gesture::SwipeRight;

  if (held < TAP_MAX_MS && abs(dx) + abs(dy) < TAP_MAX_MOVE) {
    if (wasSecondTap) return Gesture::DoubleTap;
    tapPending_ = true;
    tapAt_ = now;
  }
  return Gesture::None;
}
