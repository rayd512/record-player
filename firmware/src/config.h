#pragma once
#include <stdint.h>

// ---- Things you might want to tweak --------------------------------------

constexpr float SPIN_DEG_PER_SEC = 90.0f;        // 200 is a real 33 1/3 rpm record
constexpr float COVER_BEND = 0.5f;               // 0 crops the cover's corners, 1 bends the whole cover into the circle
constexpr float SCRUB_SECONDS_PER_TURN = 30.0f;  // how far one full turn of the record seeks
constexpr int BACKLIGHT = 800;                   // 0-1023

// ---- Board: Waveshare ESP32-S3-Touch-LCD-1.46 -----------------------------

namespace pins {
constexpr int LCD_SCK = 40, LCD_D0 = 46, LCD_D1 = 45, LCD_D2 = 42, LCD_D3 = 41, LCD_CS = 21;
constexpr int BACKLIGHT = 5;
constexpr int I2C_SDA = 11, I2C_SCL = 10;
constexpr int TOUCH_INT = 4;
}  // namespace pins

constexpr uint8_t IO_EXPANDER_ADDR = 0x20;  // TCA9554, drives the LCD and touch reset lines
constexpr uint8_t TOUCH_ADDR = 0x53;

// ---- Screen layout --------------------------------------------------------

constexpr int SCREEN = 412;
constexpr int CENTER = SCREEN / 2;
constexpr int LABEL_RADIUS = 128;
constexpr int LABEL_TEX = 2 * LABEL_RADIUS;  // the label is drawn from a square texture this size
constexpr int RING_INNER = 199, RING_OUTER = 205;
constexpr int TITLE_BASELINE = 72;    // above the label
constexpr int ARTIST_BASELINE = 352;  // below the label
