#pragma once

// SPD2010 touch controller (same chip as the display, separate I2C address).

enum class TouchReport { Nothing, Finger, Lifted };

void touchInit();
bool touchInterruptActive();
TouchReport touchRead(int &x, int &y);
