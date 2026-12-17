#pragma once

#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>

// Draws an animated left-facing Pusheen cat centered vertically around row_cy,
// with her chomping mouth aligned near mouth_x.
// progress: 0..1000 across the ~2.6s walk.
// chomping: true while her mouth is actively crossing the item's letters.
// selected: true when drawn over the dark highlight bar.
void ui_pusheen_draw(GContext *ctx, int16_t mouth_x, int16_t row_cy,
                     int16_t progress, bool chomping, bool selected);
