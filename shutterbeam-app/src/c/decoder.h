#pragma once

#include <pebble.h>
#include <stdbool.h>
#include <stdint.h>

void decoder_init(void);
void decoder_deinit(void);
GBitmap *decoder_get_bitmap(void);
bool decoder_has_frame(void);

// Applies a tile chunk payload. Returns true when FLAG_LAST_CHUNK finishes a frame.
bool decoder_apply_chunk(uint8_t flags, const uint8_t *data, uint16_t len);
