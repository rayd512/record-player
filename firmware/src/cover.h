#pragma once
#include <stddef.h>
#include <stdint.h>

// Album covers: JPEG in, round record label out.

constexpr int COVER_MAX = 320;  // decoded covers are scaled down to fit this

// Decodes into `out` (COVER_MAX x COVER_MAX buffer). Returns false on bad data.
bool decodeCover(const uint8_t *jpeg, size_t len, uint16_t *out, int &width, int &height);

// Bends the square cover into a LABEL_TEX x LABEL_TEX circle (see COVER_BEND).
void makeLabel(const uint16_t *cover, int width, int height, uint16_t *label);

// The cover's average colour with its brightest channel pushed to 255.
void coverTint(const uint16_t *cover, int width, int height, uint8_t tint[3]);
