#include "decoder.h"
#include "protocol.h"
#include <string.h>

static GBitmap *s_fb = NULL;
static bool s_has_frame = false;
static uint8_t s_tile_buf[HI_TILE_W * HI_TILE_H]; // 380 bytes max tile size

// 256-color 2x2 micro-dither sub-pixel pairs (GColor8 values a, b)
static uint8_t s_sub_a[256];
static uint8_t s_sub_b[256];
static bool s_lut_ready = false;

static const uint8_t s_gray_lut[4] = {
  0xC0, // Black
  0xD5, // Dark gray
  0xEA, // Light gray
  0xFF, // White
};

static void init_color256_lut(void) {
  if (s_lut_ready) return;
  static const uint8_t rb_a[6] = { 0, 1, 2, 2, 3, 3 };
  static const uint8_t rb_b[6] = { 0, 1, 1, 2, 2, 3 };
  static const uint8_t g_a[7]  = { 0, 1, 1, 2, 2, 3, 3 };
  static const uint8_t g_b[7]  = { 0, 0, 1, 1, 2, 2, 3 };

  uint16_t idx = 0;
  for (uint8_t r = 0; r < 6; r++) {
    for (uint8_t g = 0; g < 7; g++) {
      for (uint8_t b = 0; b < 6; b++) {
        s_sub_a[idx] = (uint8_t)(0xC0 | (rb_a[r] << 4) | (g_a[g] << 2) | rb_a[b]);
        s_sub_b[idx] = (uint8_t)(0xC0 | (rb_b[r] << 4) | (g_b[g] << 2) | rb_b[b]);
        idx++;
      }
    }
  }
  // Shadow entries 252..255
  s_sub_a[252] = 0xD5; s_sub_b[252] = 0xC0; // Neutral dark gray (43,43,43)
  s_sub_a[253] = 0xD4; s_sub_b[253] = 0xC0; // Dark warm brown (43,43,0)
  s_sub_a[254] = 0xC1; s_sub_b[254] = 0xC0; // Dark navy (0,0,43)
  s_sub_a[255] = 0xD0; s_sub_b[255] = 0xC0; // Dark crimson (43,0,0)
  s_lut_ready = true;
}

static uint16_t packbits_decode(const uint8_t *src, uint16_t src_len,
                                uint8_t *dst, uint16_t max_dst) {
  uint16_t si = 0;
  uint16_t di = 0;
  while (si < src_len && di < max_dst) {
    int8_t hdr = (int8_t)src[si++];
    if (hdr >= 0) {
      uint16_t count = (uint16_t)hdr + 1;
      for (uint16_t k = 0; k < count && si < src_len && di < max_dst; k++) {
        dst[di++] = src[si++];
      }
    } else if (hdr != -128) {
      uint16_t count = (uint16_t)(1 - (int16_t)hdr);
      if (si >= src_len) break;
      uint8_t val = src[si++];
      for (uint16_t k = 0; k < count && di < max_dst; k++) {
        dst[di++] = val;
      }
    }
  }
  return di;
}

static void pal2_decode(const uint8_t *src, uint16_t src_len,
                        uint8_t *dst, uint16_t expected_len) {
  if (src_len < 2) return;
  uint8_t p0 = src[0];
  uint8_t p1 = src[1];
  uint16_t si = 2;
  uint16_t di = 0;
  while (si < src_len && di < expected_len) {
    uint8_t b = src[si++];
    for (int8_t bit = 7; bit >= 0 && di < expected_len; bit--) {
      dst[di++] = ((b >> bit) & 1) ? p1 : p0;
    }
  }
}

static void pal4_decode(const uint8_t *src, uint16_t src_len,
                        uint8_t *dst, uint16_t expected_len) {
  if (src_len < 4) return;
  uint16_t si = 4;
  uint16_t di = 0;
  while (si < src_len && di < expected_len) {
    uint8_t b = src[si++];
    if (di < expected_len) dst[di++] = src[(b >> 6) & 0x03];
    if (di < expected_len) dst[di++] = src[(b >> 4) & 0x03];
    if (di < expected_len) dst[di++] = src[(b >> 2) & 0x03];
    if (di < expected_len) dst[di++] = src[b & 0x03];
  }
}

static void pal8_decode(const uint8_t *src, uint16_t src_len,
                        uint8_t *dst, uint16_t expected_len) {
  if (src_len < 8) return;
  uint32_t acc = 0;
  uint8_t bits = 0;
  uint16_t si = 8;
  uint16_t di = 0;
  while (di < expected_len) {
    while (bits < 3 && si < src_len) {
      acc = (acc << 8) | src[si++];
      bits += 8;
    }
    if (bits < 3) break;
    bits -= 3;
    dst[di++] = src[(acc >> bits) & 0x07];
    acc &= (1u << bits) - 1u;
  }
}

static void pack6_decode(const uint8_t *src, uint16_t src_len,
                         uint8_t *dst, uint16_t expected_len) {
  uint16_t si = 0;
  uint16_t di = 0;
  while (si + 2 < src_len && di < expected_len) {
    uint8_t b0 = src[si++];
    uint8_t b1 = src[si++];
    uint8_t b2 = src[si++];
    if (di < expected_len) dst[di++] = (uint8_t)(0xC0 | (b0 >> 2));
    if (di < expected_len) dst[di++] = (uint8_t)(0xC0 | ((b0 & 0x03) << 4) | (b1 >> 4));
    if (di < expected_len) dst[di++] = (uint8_t)(0xC0 | ((b1 & 0x0F) << 2) | (b2 >> 6));
    if (di < expected_len) dst[di++] = (uint8_t)(0xC0 | (b2 & 0x3F));
  }
}

static void blit_half_color256_tile(uint8_t tile_idx, const uint8_t *tile, uint8_t *fb_data,
                                    uint16_t stride) {
  uint16_t tx = tile_idx % HALF_COLS;
  uint16_t ty = tile_idx / HALF_COLS;
  uint16_t dst_x0 = tx * (HALF_TILE_W * 2);
  uint16_t dst_y0 = ty * (HALF_TILE_H * 2);

  for (uint16_t dy = 0; dy < HALF_TILE_H; dy++) {
    const uint8_t *src_row = &tile[dy * HALF_TILE_W];
    uint16_t sy = dst_y0 + (dy * 2);
    if (sy + 1 >= EMERY_HEIGHT) break;
    uint8_t *row0 = &fb_data[sy * stride + dst_x0];
    uint8_t *row1 = &fb_data[(sy + 1) * stride + dst_x0];
    for (uint16_t dx = 0; dx < HALF_TILE_W; dx++) {
      uint8_t code = src_row[dx];
      uint8_t a = s_sub_a[code];
      uint8_t b = s_sub_b[code];
      uint16_t sx = dx * 2;
      row0[sx] = a;
      row0[sx + 1] = b;
      row1[sx] = b;
      row1[sx + 1] = a;
    }
  }
}

static void blit_half_color_tile(uint8_t tile_idx, const uint8_t *tile, uint8_t *fb_data,
                                 uint16_t stride) {
  uint16_t tx = tile_idx % HALF_COLS;
  uint16_t ty = tile_idx / HALF_COLS;
  uint16_t dst_x0 = tx * (HALF_TILE_W * 2);
  uint16_t dst_y0 = ty * (HALF_TILE_H * 2);

  for (uint16_t dy = 0; dy < HALF_TILE_H; dy++) {
    const uint8_t *src_row = &tile[dy * HALF_TILE_W];
    uint16_t sy = dst_y0 + (dy * 2);
    if (sy + 1 >= EMERY_HEIGHT) break;
    uint8_t *row0 = &fb_data[sy * stride + dst_x0];
    uint8_t *row1 = &fb_data[(sy + 1) * stride + dst_x0];
    for (uint16_t dx = 0; dx < HALF_TILE_W; dx++) {
      uint8_t px = src_row[dx];
      uint16_t sx = dx * 2;
      row0[sx] = px;
      row0[sx + 1] = px;
      row1[sx] = px;
      row1[sx + 1] = px;
    }
  }
}

static void blit_half_gray2_tile(uint8_t tile_idx, const uint8_t *tile, uint8_t *fb_data,
                                 uint16_t stride) {
  uint16_t tx = tile_idx % HALF_COLS;
  uint16_t ty = tile_idx / HALF_COLS;
  uint16_t dst_x0 = tx * (HALF_TILE_W * 2);
  uint16_t dst_y0 = ty * (HALF_TILE_H * 2);

  uint16_t bit_idx = 0;
  for (uint16_t dy = 0; dy < HALF_TILE_H; dy++) {
    uint16_t sy = dst_y0 + (dy * 2);
    if (sy + 1 >= EMERY_HEIGHT) break;
    uint8_t *row0 = &fb_data[sy * stride + dst_x0];
    uint8_t *row1 = &fb_data[(sy + 1) * stride + dst_x0];
    for (uint16_t dx = 0; dx < HALF_TILE_W; dx++) {
      uint8_t byte_val = tile[bit_idx >> 2];
      uint8_t shift = (uint8_t)((3 - (bit_idx & 0x03)) * 2);
      uint8_t q = (byte_val >> shift) & 0x03;
      uint8_t px = s_gray_lut[q];
      uint16_t sx = dx * 2;
      row0[sx] = px;
      row0[sx + 1] = px;
      row1[sx] = px;
      row1[sx + 1] = px;
      bit_idx++;
    }
  }
}

static void blit_hi_color_tile(uint8_t tile_idx, const uint8_t *tile, uint8_t *fb_data,
                               uint16_t stride) {
  uint16_t tx = tile_idx % HI_COLS;
  uint16_t ty = tile_idx / HI_COLS;
  uint16_t dst_x0 = tx * HI_TILE_W;
  uint16_t dst_y0 = ty * HI_TILE_H;

  for (uint16_t dy = 0; dy < HI_TILE_H; dy++) {
    uint16_t sy = dst_y0 + dy;
    if (sy >= EMERY_HEIGHT) break;
    memcpy(&fb_data[sy * stride + dst_x0], &tile[dy * HI_TILE_W], HI_TILE_W);
  }
}

static void blit_hi_gray2_tile(uint8_t tile_idx, const uint8_t *tile, uint8_t *fb_data,
                               uint16_t stride) {
  uint16_t tx = tile_idx % HI_COLS;
  uint16_t ty = tile_idx / HI_COLS;
  uint16_t dst_x0 = tx * HI_TILE_W;
  uint16_t dst_y0 = ty * HI_TILE_H;

  uint16_t bit_idx = 0;
  for (uint16_t dy = 0; dy < HI_TILE_H; dy++) {
    uint16_t sy = dst_y0 + dy;
    if (sy >= EMERY_HEIGHT) break;
    uint8_t *row = &fb_data[sy * stride + dst_x0];
    for (uint16_t dx = 0; dx < HI_TILE_W; dx++) {
      uint8_t byte_val = tile[bit_idx >> 2];
      uint8_t shift = (uint8_t)((3 - (bit_idx & 0x03)) * 2);
      row[dx] = s_gray_lut[(byte_val >> shift) & 0x03];
      bit_idx++;
    }
  }
}

void decoder_init(void) {
  init_color256_lut();
  s_has_frame = false;
  if (!s_fb) {
    s_fb = gbitmap_create_blank(GSize(EMERY_WIDTH, EMERY_HEIGHT), GBitmapFormat8Bit);
    if (s_fb) {
      uint8_t *data = gbitmap_get_data(s_fb);
      uint16_t stride = gbitmap_get_bytes_per_row(s_fb);
      memset(data, 0xC0, (size_t)stride * EMERY_HEIGHT);
    }
  }
}

void decoder_deinit(void) {
  if (s_fb) {
    gbitmap_destroy(s_fb);
    s_fb = NULL;
  }
  s_has_frame = false;
}

GBitmap *decoder_get_bitmap(void) {
  return s_fb;
}

bool decoder_has_frame(void) {
  return s_has_frame;
}

bool decoder_apply_chunk(uint8_t flags, const uint8_t *data, uint16_t len) {
  if (!s_fb || !data || len < 4) {
    return (flags & FLAG_LAST_CHUNK) != 0;
  }

  bool hi_res = (flags & FLAG_HI_RES) != 0;
  bool gray2 = (flags & FLAG_GRAYSCALE_2BIT) != 0;
  bool color256 = (flags & FLAG_COLOR256) != 0;
  uint16_t tile_pixels = hi_res ? (HI_TILE_W * HI_TILE_H) : (HALF_TILE_W * HALF_TILE_H);
  uint16_t expected_raw = gray2 ? (uint16_t)((tile_pixels + 3) / 4) : tile_pixels;
  uint8_t max_tile = hi_res ? HI_TILE_CNT : HALF_TILE_CNT;

  uint8_t *fb_data = gbitmap_get_data(s_fb);
  uint16_t stride = gbitmap_get_bytes_per_row(s_fb);

  uint16_t pos = 0;
  while (pos + 4 <= len) {
    uint8_t tile_idx = data[pos];
    uint8_t codec = data[pos + 1];
    uint16_t payload_len = (uint16_t)data[pos + 2] | ((uint16_t)data[pos + 3] << 8);
    pos += 4;
    if (pos + payload_len > len) break;

    if (tile_idx < max_tile && expected_raw <= sizeof(s_tile_buf)) {
      const uint8_t *tile_src = &data[pos];
      bool valid = true;

      switch (codec) {
        case CODEC_SOLID: {
          if (payload_len < 1) {
            valid = false;
          } else {
            uint8_t fill = tile_src[0];
            if (gray2) {
              uint8_t q = fill & 0x03;
              fill = (uint8_t)((q << 6) | (q << 4) | (q << 2) | q);
            }
            memset(s_tile_buf, fill, expected_raw);
            tile_src = s_tile_buf;
          }
          break;
        }
        case CODEC_PAL2:
          if (payload_len < 2) {
            valid = false;
          } else {
            pal2_decode(tile_src, payload_len, s_tile_buf, expected_raw);
            tile_src = s_tile_buf;
          }
          break;
        case CODEC_PAL4:
          if (payload_len < 4) {
            valid = false;
          } else {
            pal4_decode(tile_src, payload_len, s_tile_buf, expected_raw);
            tile_src = s_tile_buf;
          }
          break;
        case CODEC_PAL8:
          if (payload_len < 8) {
            valid = false;
          } else {
            pal8_decode(tile_src, payload_len, s_tile_buf, expected_raw);
            tile_src = s_tile_buf;
          }
          break;
        case CODEC_PACK6:
          pack6_decode(tile_src, payload_len, s_tile_buf, expected_raw);
          tile_src = s_tile_buf;
          break;
        case CODEC_PACKBITS:
          packbits_decode(tile_src, payload_len, s_tile_buf, expected_raw);
          tile_src = s_tile_buf;
          break;
        case CODEC_RAW:
        default:
          if (payload_len < expected_raw) {
            valid = false;
          }
          break;
      }

      if (valid) {
        if (hi_res) {
          if (gray2) {
            blit_hi_gray2_tile(tile_idx, tile_src, fb_data, stride);
          } else {
            blit_hi_color_tile(tile_idx, tile_src, fb_data, stride);
          }
        } else {
          if (gray2) {
            blit_half_gray2_tile(tile_idx, tile_src, fb_data, stride);
          } else if (color256) {
            blit_half_color256_tile(tile_idx, tile_src, fb_data, stride);
          } else {
            blit_half_color_tile(tile_idx, tile_src, fb_data, stride);
          }
        }
        s_has_frame = true;
      }
    }

    pos += payload_len;
  }

  return (flags & FLAG_LAST_CHUNK) != 0;
}
