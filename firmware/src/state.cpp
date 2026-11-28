#include "state.h"

PlayerState player;

static SemaphoreHandle_t mutex;
static QueueHandle_t commands;

StateLock::StateLock() { xSemaphoreTake(mutex, portMAX_DELAY); }
StateLock::~StateLock() { xSemaphoreGive(mutex); }

void stateInit() {
  mutex = xSemaphoreCreateMutex();
  commands = xQueueCreate(8, sizeof(Command));
}

void showTrack(const Track &t, uint32_t now) {
  strlcpy(player.title, t.title, sizeof player.title);
  strlcpy(player.artist, t.artist, sizeof player.artist);
  strlcpy(player.shownId, t.id, sizeof player.shownId);
  player.textChanged = true;
  player.label = t.label;
  memcpy(player.tint, t.tint, 3);
  player.labelChanged = true;
  player.hasTrack = true;
  player.liked = t.liked;
  player.progressMs = 0;
  player.progressAt = now;
  player.durationMs = t.durationMs;
}

void showStatus(const char *line1, const char *line2) {
  StateLock lock;
  if (!player.hasTrack && !strcmp(player.title, line1) && !strcmp(player.artist, line2)) return;
  player.hasTrack = false;
  player.playing = false;
  player.shownId[0] = 0;
  strlcpy(player.title, line1, sizeof player.title);
  strlcpy(player.artist, line2, sizeof player.artist);
  player.textChanged = true;
}

uint32_t progressNow(uint32_t now) {
  uint32_t p = player.progressMs + (player.playing ? now - player.progressAt : 0);
  return p < player.durationMs ? p : player.durationMs;
}

void sendCommand(Command c) {
  {
    StateLock lock;
    uint32_t now = millis();
    player.gestureCount++;
    switch (c) {
      case Command::TogglePlay:
        player.progressMs = progressNow(now);
        player.progressAt = now;
        player.playing = !player.playing;
        break;
      case Command::Next:
      case Command::Previous: {
        Track &t = c == Command::Next ? player.next : player.previous;
        if (t.ready && t.label) {
          showTrack(t, now);
          player.playing = true;
          t.ready = false;
        }
        break;
      }
      case Command::Seek:
        player.progressMs = player.seekMs;
        player.progressAt = now;
        break;
      case Command::ToggleLike:
        player.liked = !player.liked;
        break;
    }
  }
  xQueueSend(commands, &c, 0);
}

bool nextCommand(Command &c) { return xQueueReceive(commands, &c, 0) == pdTRUE; }
