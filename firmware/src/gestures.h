#pragma once
#include <stdint.h>

// Turns raw touch reports into the record player's gestures:
//   tap            play / pause (fires after a short wait, in case a second tap comes)
//   double tap     like / unlike
//   swipe on album left = next, right = previous
//   drag grooves   scrub (the record follows your finger)

enum class Gesture { None, Tap, DoubleTap, SwipeLeft, SwipeRight, ScrubEnd };

class GestureDetector {
 public:
  // Call every frame. allowScrub is false when nothing is playing.
  Gesture update(uint32_t now, bool allowScrub);

  bool scrubbing() const { return scrubbing_; }
  float scrubDegrees() const { return scrubDegrees_; }  // clockwise is positive

 private:
  Gesture release(uint32_t now);

  bool down_ = false, onGrooves_ = false, scrubbing_ = false;
  bool tapPending_ = false, secondTap_ = false;
  uint32_t lastRead_ = 0, lastSeen_ = 0, downAt_ = 0, tapAt_ = 0;
  int startX_ = 0, startY_ = 0, x_ = 0, y_ = 0;
  float lastAngle_ = 0, scrubDegrees_ = 0;
};
