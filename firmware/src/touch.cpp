#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"

// The SPD2010 touch side is a small state machine: after reset it sits in BIOS
// mode, then needs to be started, and every report has to be acknowledged by
// clearing its interrupt. Register values follow Waveshare's demo driver.

namespace reg {
constexpr uint16_t STATUS = 0x2000;      // 4 bytes: flags, mode, report length
constexpr uint16_t REPORT = 0x0003;      // the report itself
constexpr uint16_t REPORT_STATE = 0xFC02;
}  // namespace reg

static bool sendCommand(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(a);
  Wire.write(b);
  Wire.write(c);
  Wire.write(d);
  return Wire.endTransmission() == 0;
}

static bool readRegister(uint16_t r, uint8_t *buf, size_t len) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(r >> 8);
  Wire.write(r & 0xFF);
  if (Wire.endTransmission() != 0) return false;
  size_t got = Wire.requestFrom((int)TOUCH_ADDR, (int)len);
  for (size_t i = 0; i < got; i++) buf[i] = Wire.read();
  return got == len;
}

static void clearInterrupt() { sendCommand(0x02, 0x00, 0x01, 0x00); }
static void startCpu() { sendCommand(0x04, 0x00, 0x01, 0x00); }
static void enablePointMode() {
  sendCommand(0x50, 0x00, 0x00, 0x00);
  sendCommand(0x46, 0x00, 0x00, 0x00);
}

void touchInit() { pinMode(pins::TOUCH_INT, INPUT_PULLUP); }

bool touchInterruptActive() { return digitalRead(pins::TOUCH_INT) == LOW; }

TouchReport touchRead(int &x, int &y) {
  uint8_t status[4];
  if (!readRegister(reg::STATUS, status, 4)) return TouchReport::Nothing;

  bool hasPoint = status[0] & 0x01, hasGesture = status[0] & 0x02, hasAux = status[0] & 0x08;
  bool inBios = status[1] & 0x40, inCpu = status[1] & 0x20, running = status[1] & 0x08;
  uint16_t len = status[2] | (status[3] << 8);

  if (inBios) {
    clearInterrupt();
    startCpu();
    return TouchReport::Nothing;
  }
  if (inCpu) {
    enablePointMode();
    clearInterrupt();
    return TouchReport::Nothing;
  }
  if (running && len == 0) {
    clearInterrupt();
    return TouchReport::Nothing;
  }
  if (!hasPoint && !hasGesture) {
    if (running && hasAux) clearInterrupt();
    return TouchReport::Nothing;
  }

  TouchReport result = TouchReport::Nothing;
  uint8_t buf[128];
  if (len > sizeof buf) len = sizeof buf;
  if (len >= 4 && readRegister(reg::REPORT, buf, len)) {
    result = TouchReport::Lifted;
    if (hasPoint && len >= 10 && buf[4] <= 0x0A) {
      x = ((buf[7] & 0xF0) << 4) | buf[5];
      y = ((buf[7] & 0x0F) << 8) | buf[6];
      result = TouchReport::Finger;
    }
  }

  // Long reports come in several packets; read until the chip says it's done.
  for (int i = 0; i < 4; i++) {
    uint8_t state[8];
    if (!readRegister(reg::REPORT_STATE, state, 8)) break;
    uint16_t more = state[2] | (state[3] << 8);
    if (state[5] == 0x82) {
      clearInterrupt();
      break;
    }
    if (state[5] != 0x00 || more == 0) break;
    readRegister(reg::REPORT, buf, more > sizeof buf ? sizeof buf : more);
  }
  return result;
}
