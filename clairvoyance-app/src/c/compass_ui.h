#pragma once

#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>

void compass_ui_init(Layer *view_layer);
void compass_ui_deinit(void);

void compass_ui_set_heading(int32_t target_heading_deg, bool needs_calib_hint);
void compass_ui_sync_range(uint16_t range_m);
void compass_ui_animate_range(uint16_t new_range_m, int8_t zoom_dir);
uint16_t compass_ui_get_target_range(void);
void compass_ui_draw(Layer *layer, GContext *ctx);
