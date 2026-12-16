#pragma once

#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>

int16_t ui_header_height(void);
void ui_header_draw(GContext *ctx, GRect bounds, GColor bg, GColor fg,
                    const char *title, const char *badge_text);

void ui_header_register_layer(Layer *layer);
void ui_header_unregister_layer(Layer *layer);

void ui_header_start_manual_sync_anim(void);
void ui_header_update_sync_anim(void);
bool ui_header_is_animating(void);
void ui_header_deinit(void);
