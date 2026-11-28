// Spotify record player for the Waveshare ESP32-S3-Touch-LCD-1.46.
//
// Core 0 runs the screen (record.cpp). Core 1 runs this loop: Wi-Fi and the
// Spotify API (spotify.cpp). They share state through state.h.

#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>

#include "config.h"
#include "display.h"
#include "record.h"
#include "secrets_or_example.h"
#include "spotify.h"
#include "state.h"
#include "touch.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // TLS needs more than the default 8 KB

void setup() {
  Serial.begin(115200);
  Wire.begin(pins::I2C_SDA, pins::I2C_SCL, 400000);
  ledcAttach(pins::BACKLIGHT, 20000, 10);
  ledcWrite(pins::BACKLIGHT, BACKLIGHT);

  stateInit();
  if (!displayInit()) Serial.println("Display init failed");
  touchInit();

  if (HAVE_SECRETS) showStatus("Connecting to Wi-Fi", WIFI_SSID);
  else showStatus("Setup needed", "Run install.py on your computer");
  recordStart();

  if (!HAVE_SECRETS) return;
  spotifyBegin();
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  static uint32_t wifiLostAt = millis();

  if (!HAVE_SECRETS) {
    delay(1000);
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - wifiLostAt > 20000) {
      showStatus("Can't reach Wi-Fi", WIFI_SSID);
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
      wifiLostAt = millis();
    }
    delay(200);
    return;
  }
  wifiLostAt = millis();

  spotifyLoop();
  delay(20);
}
