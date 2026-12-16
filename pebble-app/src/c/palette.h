#pragma once

#include <pebble.h>
#include <stdint.h>

typedef struct {
  GColor header_bg;
  GColor header_fg;
  GColor badge_bg;
  GColor badge_fg;
  GColor accent;
} KeepTheme;

KeepTheme palette_for_keep_color(uint8_t color_id);
GColor palette_swatch_color(uint8_t color_id);
