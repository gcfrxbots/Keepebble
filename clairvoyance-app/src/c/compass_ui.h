#pragma once

#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>

void compass_ui_init(Layer *view_layer);
void compass_ui_deinit(void);

void compass_ui_set_heading(int32_t target_heading_deg, bool needs_calib_hint);
void compass_ui_draw(Layer *layer, GContext *ctx);
