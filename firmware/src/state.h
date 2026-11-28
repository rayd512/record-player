#pragma once
#include <Arduino.h>

// Shared between the network side (Spotify, core 1) and the screen side (core 0).
// Always hold the lock while touching `player`.

// One track plus its ready-to-draw label.
struct Track {
  bool ready = false;
  bool liked = false;
  char id[64] = "";  // Spotify id, or the title for local files that have none
  char uri[80] = "";
  char title[160] = "";
  char artist[160] = "";
  uint16_t *label = nullptr;            // LABEL_TEX x LABEL_TEX pixels
  uint8_t tint[3] = {255, 255, 255};    // cover's main colour, used to tint the groove sheen
  uint32_t durationMs = 1;
};

struct PlayerState {
  bool hasTrack = false;  // false while a status message is shown instead
  bool playing = false;
  bool liked = false;
  uint32_t progressMs = 0;
  uint32_t progressAt = 0;  // millis() when progressMs was true
  uint32_t durationMs = 1;

  char title[160] = "";
  char artist[160] = "";
  bool textChanged = true;

  uint16_t *label = nullptr;  // label the screen should show
  uint8_t tint[3] = {255, 255, 255};
  bool labelChanged = false;
  uint16_t *labelOnScreen = nullptr;  // label the screen is showing right now
  char shownId[64] = "";

  Track next, previous;  // preloaded so a swipe can switch instantly
  uint32_t seekMs = 0;
  uint32_t gestureCount = 0;  // lets a slow poll notice the user acted while it was waiting
};

extern PlayerState player;

struct StateLock {
  StateLock();
  ~StateLock();
};

enum class Command : uint8_t { TogglePlay, Next, Previous, Seek, ToggleLike };

void stateInit();

// Both of these take the lock themselves.
void showStatus(const char *line1, const char *line2);
void sendCommand(Command c);  // updates the screen right away, then queues the API call
bool nextCommand(Command &c);

// Call with the lock held.
void showTrack(const Track &t, uint32_t now);
uint32_t progressNow(uint32_t now);
