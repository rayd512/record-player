#pragma once
#include <stdint.h>

// SPD2010 panel over QSPI. Pixels go out in horizontal strips through DMA.

constexpr int STRIP_ROWS = 16;

bool displayInit();

// Start sending a block of pixels (x1/y1 exclusive). Returns immediately; call
// displayWait() before reusing the buffer. The SPD2010 wants x0 and x1 to be
// multiples of 4.
void displaySend(int x0, int y0, int x1, int y1, const uint16_t *pixels);
void displayWait();
