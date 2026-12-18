#include "compass_ui.h"
#include "poi_store.h"
#include "protocol.h"
#include <stdio.h>
#include <string.h>

#define EMERY_W            200
#define EMERY_H            228
#define CENTER_X           100
#define COMPASS_Y          98
#define ATLAS_CELL_SZ      32
#define ANIM_STEP_MS       33
#define FOV_HALF_DEG_TENTH 350  // +/- 35 deg visible span (3.0 px/deg)
#define FOCUS_THRESH_TENTH 90   // +/- 9 deg (+/- 27 px) considered "centered"

static Layer *s_layer = NULL;
static GBitmap *s_atlas = NULL;
static ClairvoyanceDestConfirmCb s_dest_cb = NULL;

static int32_t s_target_heading_tenth = 0;
static int32_t s_display_heading_tenth = 0;
static uint16_t s_target_range_m = 500;
static uint16_t s_display_range_m = 500;
static uint8_t s_zoom_anim_step = 0;
static int8_t s_zoom_dir = 0;
static uint16_t s_range_badge_ticks = 0;
static int16_t s_focused_poi_idx = -1;
static bool s_hold_active = false;
static bool s_hold_completed = false;
static uint8_t s_hold_poi_idx = 0;
static uint16_t s_hold_elapsed_ms = 0;
static uint16_t s_dest_toast_ticks = 0;
static bool s_needs_calib_hint = false;
static AppTimer *s_anim_timer = NULL;

#define DEST_HOLD_TOTAL_MS 3000

static int32_t wrap_tenth(int32_t deg_tenth) {
  int32_t m = deg_tenth % 3600;
  return (m < 0) ? (m + 3600) : m;
}

static int32_t shortest_arc_tenth(int32_t target, int32_t current) {
  int32_t diff = wrap_tenth(target) - wrap_tenth(current);
  if (diff > 1800) diff -= 3600;
  if (diff < -1800) diff += 3600;
  return diff;
}

static void anim_timer_cb(void *ctx) {
  (void)ctx;
  s_anim_timer = NULL;
  bool keep_going = false;

  int32_t diff = shortest_arc_tenth(s_target_heading_tenth, s_display_heading_tenth);
  if (diff >= -2 && diff <= 2) {
    s_display_heading_tenth = s_target_heading_tenth;
  } else {
    // Smooth exponential approach (~28% per 33ms tick)
    int32_t step = (diff * 7) / 25;
    if (step == 0) step = (diff > 0) ? 1 : -1;
    s_display_heading_tenth = wrap_tenth(s_display_heading_tenth + step);
    keep_going = true;
  }

  int32_t rdiff = (int32_t)s_target_range_m - (int32_t)s_display_range_m;
  if (rdiff >= -10 && rdiff <= 10) {
    s_display_range_m = s_target_range_m;
  } else {
    int32_t rstep = (rdiff * 3) / 10;
    if (rstep == 0) rstep = (rdiff > 0) ? 1 : -1;
    s_display_range_m = (uint16_t)((int32_t)s_display_range_m + rstep);
    keep_going = true;
  }

  if (s_zoom_anim_step > 0) {
    s_zoom_anim_step--;
    keep_going = true;
  }
  if (s_range_badge_ticks > 0) {
    s_range_badge_ticks--;
    if (s_range_badge_ticks > 0) {
      keep_going = true;
    }
  }
  if (s_dest_toast_ticks > 0) {
    s_dest_toast_ticks--;
    if (s_dest_toast_ticks > 0) {
      keep_going = true;
    }
  }
  if (s_hold_active) {
    s_hold_elapsed_ms += ANIM_STEP_MS;
    if (s_hold_elapsed_ms >= DEST_HOLD_TOTAL_MS) {
      s_hold_elapsed_ms = DEST_HOLD_TOTAL_MS;
      s_hold_active = false;
      s_hold_completed = true;
      s_dest_toast_ticks = 45;
      vibes_double_pulse();
      if (s_dest_cb) {
        s_dest_cb(s_hold_poi_idx);
      }
    }
    keep_going = true;
  }

  if (keep_going) {
    s_anim_timer = app_timer_register(ANIM_STEP_MS, anim_timer_cb, NULL);
  }
  if (s_layer) layer_mark_dirty(s_layer);
}

void compass_ui_init(Layer *view_layer) {
  s_layer = view_layer;
  s_focused_poi_idx = -1;
  s_hold_active = false;
  s_hold_completed = false;
  if (!s_atlas) {
    s_atlas = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_POI_ATLAS);
  }
}

void compass_ui_deinit(void) {
  if (s_anim_timer) {
    app_timer_cancel(s_anim_timer);
    s_anim_timer = NULL;
  }
  if (s_atlas) {
    gbitmap_destroy(s_atlas);
    s_atlas = NULL;
  }
  s_dest_cb = NULL;
  s_layer = NULL;
}

void compass_ui_set_heading(int32_t target_heading_deg, bool needs_calib_hint) {
  s_needs_calib_hint = needs_calib_hint;
  s_target_heading_tenth = wrap_tenth(target_heading_deg * 10);
  int32_t diff = shortest_arc_tenth(s_target_heading_tenth, s_display_heading_tenth);
  if (diff >= -2 && diff <= 2 && s_display_range_m == s_target_range_m &&
      s_zoom_anim_step == 0 && s_range_badge_ticks == 0 &&
      !s_hold_active && s_dest_toast_ticks == 0) {
    s_display_heading_tenth = s_target_heading_tenth;
    if (s_layer) layer_mark_dirty(s_layer);
  } else if (!s_anim_timer) {
    s_anim_timer = app_timer_register(ANIM_STEP_MS, anim_timer_cb, NULL);
  }
}

void compass_ui_sync_range(uint16_t range_m) {
  if (range_m < 50) return;
  s_target_range_m = range_m;
  if (s_display_range_m != s_target_range_m && !s_anim_timer) {
    s_anim_timer = app_timer_register(ANIM_STEP_MS, anim_timer_cb, NULL);
  }
}

void compass_ui_animate_range(uint16_t new_range_m, int8_t zoom_dir) {
  if (new_range_m < 50) return;
  s_target_range_m = new_range_m;
  s_zoom_dir = (zoom_dir >= 0) ? 1 : -1;
  s_zoom_anim_step = 12;
  s_range_badge_ticks = 45;
  if (!s_anim_timer) {
    s_anim_timer = app_timer_register(ANIM_STEP_MS, anim_timer_cb, NULL);
  }
  if (s_layer) layer_mark_dirty(s_layer);
}

uint16_t compass_ui_get_target_range(void) {
  return s_target_range_m;
}

void compass_ui_set_dest_callback(ClairvoyanceDestConfirmCb cb) {
  s_dest_cb = cb;
}

int16_t compass_ui_get_focused_poi_index(void) {
  return s_focused_poi_idx;
}

void compass_ui_start_dest_hold(uint8_t poi_idx) {
  s_hold_active = true;
  s_hold_completed = false;
  s_hold_poi_idx = poi_idx;
  s_hold_elapsed_ms = 0;
  if (!s_anim_timer) {
    s_anim_timer = app_timer_register(ANIM_STEP_MS, anim_timer_cb, NULL);
  }
  if (s_layer) layer_mark_dirty(s_layer);
}

bool compass_ui_cancel_dest_hold(void) {
  bool was_completed = s_hold_completed;
  s_hold_active = false;
  s_hold_completed = false;
  s_hold_elapsed_ms = 0;
  if (s_layer) layer_mark_dirty(s_layer);
  return was_completed;
}

static uint8_t atlas_sample_argb8(const uint8_t *src, uint16_t stride,
                                  GBitmapFormat fmt, const GColor *pal,
                                  int16_t sx, int16_t sy) {
  if (fmt == GBitmapFormat8Bit) {
    return src[sy * stride + sx];
  }
  if (!pal) return 0;
  if (fmt == GBitmapFormat4BitPalette) {
    uint8_t byte_val = src[sy * stride + (sx >> 1)];
    uint8_t idx = (sx & 1) ? (byte_val & 0x0F) : (byte_val >> 4);
    return pal[idx].argb;
  }
  if (fmt == GBitmapFormat2BitPalette) {
    uint8_t byte_val = src[sy * stride + (sx >> 2)];
    uint8_t shift = (uint8_t)((3 - (sx & 3)) * 2);
    return pal[(byte_val >> shift) & 0x03].argb;
  }
  if (fmt == GBitmapFormat1BitPalette) {
    uint8_t byte_val = src[sy * stride + (sx >> 3)];
    uint8_t shift = (uint8_t)(7 - (sx & 7));
    return pal[(byte_val >> shift) & 0x01].argb;
  }
  return 0;
}

static void blit_icon_scaled(uint8_t *fb_data, uint16_t fb_stride,
                             uint8_t icon_id, int16_t cx, int16_t cy,
                             int16_t draw_size) {
  if (!s_atlas || draw_size <= 0) return;

  const uint8_t *src_data = gbitmap_get_data(s_atlas);
  uint16_t src_stride = gbitmap_get_bytes_per_row(s_atlas);
  GBitmapFormat fmt = gbitmap_get_format(s_atlas);
  const GColor *pal = gbitmap_get_palette(s_atlas);
  if (!src_data) return;

  int16_t cell_x0 = (int16_t)((icon_id & 7) * ATLAS_CELL_SZ);
  int16_t cell_y0 = (int16_t)((icon_id >> 3) * ATLAS_CELL_SZ);

  int16_t dst_x0 = cx - (draw_size / 2);
  int16_t dst_y0 = cy - (draw_size / 2);

  for (int16_t dy = 0; dy < draw_size; dy++) {
    int16_t py = dst_y0 + dy;
    if (py < 0 || py >= EMERY_H) continue;
    int16_t sy = cell_y0 + (int16_t)((dy * ATLAS_CELL_SZ) / draw_size);
    uint8_t *dst_row = &fb_data[py * fb_stride];

    for (int16_t dx = 0; dx < draw_size; dx++) {
      int16_t px = dst_x0 + dx;
      if (px < 0 || px >= EMERY_W) continue;
      int16_t sx = cell_x0 + (int16_t)((dx * ATLAS_CELL_SZ) / draw_size);
      uint8_t argb = atlas_sample_argb8(src_data, src_stride, fmt, pal, sx, sy);
      // Skip transparent pixels (top 2 alpha bits == 0)
      if ((argb & 0xC0) == 0) continue;
      dst_row[px] = (uint8_t)(argb | 0xC0);
    }
  }
}

static void format_distance_imperial(uint16_t meters, char *buf, size_t buf_sz) {
  if (meters < 402) {
    int32_t feet = ((int32_t)meters * 3281 + 500) / 1000;
    if (feet < 10) {
      feet = (feet < 5) ? 5 : feet;
    } else if (feet < 100) {
      feet = ((feet + 2) / 5) * 5;
    } else {
      feet = ((feet + 5) / 10) * 10;
    }
    snprintf(buf, buf_sz, "%ld ft", (long)feet);
  } else {
    int32_t tenths = ((int32_t)meters * 10 + 804) / 1609;
    snprintf(buf, buf_sz, "%ld.%ld mi", (long)(tenths / 10), (long)(tenths % 10));
  }
}

static void draw_ornate_rule(GContext *ctx, int16_t y, GColor gold, GColor dim) {
  graphics_context_set_stroke_color(ctx, dim);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(14, y), GPoint(CENTER_X - 8, y));
  graphics_draw_line(ctx, GPoint(CENTER_X + 8, y), GPoint(EMERY_W - 14, y));

  graphics_context_set_fill_color(ctx, gold);
  graphics_fill_rect(ctx, GRect(CENTER_X - 2, y - 2, 5, 5), 0, GCornerNone);
}

static void draw_hold_progress_border(GContext *ctx, GColor color,
                                      uint16_t elapsed_ms, uint16_t total_ms) {
  if (elapsed_ms == 0 || total_ms == 0) return;
  if (elapsed_ms > total_ms) elapsed_ms = total_ms;

  const int16_t x0 = 10;
  const int16_t x1 = EMERY_W - 10;
  const int16_t y0 = COMPASS_Y - 25;
  const int16_t y1 = COMPASS_Y + 25;
  const int16_t top_half = CENTER_X - x0;       // 90 px
  const int16_t side_h = y1 - y0;               // 50 px
  const int16_t bot_half = CENTER_X - x0;       // 90 px
  const int32_t arm_max = top_half + side_h + bot_half; // 230 px per side

  int32_t len = (arm_max * elapsed_ms) / total_ms;
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 3);

  // Top halves extending left & right symmetrically from top-center
  int16_t top_seg = (len < top_half) ? (int16_t)len : top_half;
  if (top_seg > 0) {
    graphics_draw_line(ctx, GPoint(CENTER_X, y0), GPoint(CENTER_X + top_seg, y0));
    graphics_draw_line(ctx, GPoint(CENTER_X, y0), GPoint(CENTER_X - top_seg, y0));
  }
  if (len <= top_half) return;

  // Vertical outer edges extending downward
  int32_t rem = len - top_half;
  int16_t side_seg = (rem < side_h) ? (int16_t)rem : side_h;
  if (side_seg > 0) {
    graphics_draw_line(ctx, GPoint(x1, y0), GPoint(x1, y0 + side_seg));
    graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x0, y0 + side_seg));
  }
  if (rem <= side_h) return;

  // Bottom halves closing inward toward bottom-center
  int32_t rem2 = rem - side_h;
  int16_t bot_seg = (rem2 < bot_half) ? (int16_t)rem2 : bot_half;
  if (bot_seg > 0) {
    graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x1 - bot_seg, y1));
    graphics_draw_line(ctx, GPoint(x0, y1), GPoint(x0 + bot_seg, y1));
  }
}

void compass_ui_draw(Layer *layer, GContext *ctx) {
  (void)layer;
  ClairvoyanceState *st = poi_store_get();

  // Warm parchment background + high-contrast Pebble theme colors
  GColor bg = GColorFromRGB(0xFF, 0xFF, 0xAA);
  GColor ink = GColorBlack;
  GColor accent_north = GColorFromRGB(0xAA, 0x00, 0x00);
  GColor accent_bronze = GColorFromRGB(0xAA, 0x55, 0x00);
  GColor rail_dark = GColorFromRGB(0x55, 0x55, 0x55);
  GColor rail_light = GColorFromRGB(0xAA, 0xAA, 0x55);

  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, GRect(0, 0, EMERY_W, EMERY_H), 0, GCornerNone);

  // Subtle top & bottom ornate divider bars
  draw_ornate_rule(ctx, 8, accent_bronze, rail_light);
  draw_ornate_rule(ctx, EMERY_H - 10, accent_bronze, rail_light);

  // Compass horizontal rail + framing hairlines + end diamond finials + center tick
  graphics_context_set_stroke_color(ctx, rail_light);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(14, COMPASS_Y - 25), GPoint(EMERY_W - 14, COMPASS_Y - 25));
  graphics_draw_line(ctx, GPoint(14, COMPASS_Y + 25), GPoint(EMERY_W - 14, COMPASS_Y + 25));

  graphics_context_set_stroke_color(ctx, rail_dark);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(10, COMPASS_Y), GPoint(EMERY_W - 10, COMPASS_Y));

  graphics_context_set_fill_color(ctx, accent_bronze);
  graphics_fill_rect(ctx, GRect(7, COMPASS_Y - 2, 4, 4), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(EMERY_W - 11, COMPASS_Y - 2, 4, 4), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(CENTER_X - 1, COMPASS_Y - 5, 3, 11), 0, GCornerNone);

  // Draw compact cardinal & intercardinal markers across zoomed-in +/-35 deg span (3.0 px/deg)
  static const char *labels[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
  GFont major_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont minor_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  for (int i = 0; i < 8; i++) {
    int32_t marker_tenth = i * 450;
    int32_t delta = shortest_arc_tenth(marker_tenth, s_display_heading_tenth);
    if (delta < -FOV_HALF_DEG_TENTH || delta > FOV_HALF_DEG_TENTH) continue;

    int16_t mx = (int16_t)(CENTER_X + (delta * 3) / 10);
    bool is_north = (i == 0);
    bool is_major = ((i & 1) == 0);

    graphics_context_set_stroke_color(ctx, is_north ? accent_north : (is_major ? ink : rail_light));
    graphics_context_set_stroke_width(ctx, is_north ? 2 : 1);
    graphics_draw_line(ctx, GPoint(mx, COMPASS_Y - (is_major ? 29 : 26)), GPoint(mx, COMPASS_Y - 3));

    GColor label_color = is_north ? accent_north : (is_major ? ink : rail_dark);
    graphics_context_set_text_color(ctx, label_color);
    graphics_draw_text(ctx, labels[i], is_major ? major_font : minor_font,
                       GRect(mx - 18, COMPASS_Y - 47, 36, 16),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }

  // Collect visible candidates, enforcing destination always-on & +10% larger icon sizing (24..48 px)
  typedef struct {
    uint8_t idx;
    int16_t x;
    int16_t y;
    int16_t size;
    int32_t abs_delta;
    uint8_t rank;
    bool is_dest;
    bool is_pinned;
  } VisiblePoi;

  VisiblePoi cands[MAX_POIS];
  uint8_t cand_count = 0;

  uint16_t effective_range = (s_display_range_m >= 50) ? s_display_range_m : 500;
  int16_t anim_y_off = (int16_t)((-s_zoom_dir * (int32_t)s_zoom_anim_step) / 3);
  for (uint8_t i = 0; i < st->poi_count && i < MAX_POIS; i++) {
    const ClairvoyancePoi *poi = &st->pois[i];
    int32_t delta = shortest_arc_tenth((int32_t)poi->bearing_deg * 10, s_display_heading_tenth);
    int32_t abs_d = (delta < 0) ? -delta : delta;

    int16_t sz;
    int16_t px;
    bool pinned = false;
    if (poi->is_destination) {
      // Destination Quest Marker is ALWAYS visible on the compass (pinned at edge if off-FOV)
      int32_t capped = (poi->dist_m < effective_range) ? poi->dist_m : effective_range;
      int32_t close_pct = 100 - (capped * 100) / effective_range;
      sz = (int16_t)(28 + (close_pct * 20) / 100);
      if (delta < -FOV_HALF_DEG_TENTH) {
        px = 18;
        sz = 32;
        pinned = true;
      } else if (delta > FOV_HALF_DEG_TENTH) {
        px = EMERY_W - 18;
        sz = 32;
        pinned = true;
      } else {
        int16_t anim_dx = (s_zoom_anim_step > 0)
            ? (int16_t)((delta * (int32_t)(-s_zoom_dir) * (int32_t)s_zoom_anim_step) / 480)
            : 0;
        px = (int16_t)(CENTER_X + (delta * 3) / 10 + anim_dx);
        if (px < 18) px = 18;
        if (px > EMERY_W - 18) px = EMERY_W - 18;
      }
    } else {
      if (delta < -FOV_HALF_DEG_TENTH || delta > FOV_HALF_DEG_TENTH) continue;

      if (poi->dist_m <= effective_range) {
        int32_t closeness_pct = 100 - ((int32_t)poi->dist_m * 100) / effective_range;
        sz = (int16_t)(24 + (closeness_pct * 24) / 100);
      } else {
        int32_t fade_span = effective_range / 4;
        if (fade_span < 50) fade_span = 50;
        int32_t over = (int32_t)poi->dist_m - effective_range;
        if (over >= fade_span) continue;
        sz = (int16_t)(24 - (over * 16) / fade_span);
        if (sz < 10) continue;
      }

      int16_t anim_dx = (s_zoom_anim_step > 0)
          ? (int16_t)((delta * (int32_t)(-s_zoom_dir) * (int32_t)s_zoom_anim_step) / 480)
          : 0;
      px = (int16_t)(CENTER_X + (delta * 3) / 10 + anim_dx);
      if (px < -12 || px > EMERY_W + 12) continue;
    }

    cands[cand_count++] = (VisiblePoi){
      .idx = i,
      .x = px,
      .y = (int16_t)(COMPASS_Y + anim_y_off),
      .size = sz,
      .abs_delta = abs_d,
      .rank = poi->priority_rank,
      .is_dest = poi->is_destination,
      .is_pinned = pinned,
    };
  }

  // Sort candidates by priority for anti-overlap admission:
  // 1) Active Destination first, 2) Lower priority_rank (Food/Fuel/Store > Civic), 3) Closer distance
  for (uint8_t i = 0; i + 1 < cand_count; i++) {
    for (uint8_t j = i + 1; j < cand_count; j++) {
      const VisiblePoi *a = &cands[i];
      const VisiblePoi *b = &cands[j];
      bool swap = false;
      if (a->is_dest != b->is_dest) {
        swap = b->is_dest;
      } else if (a->rank != b->rank) {
        swap = (b->rank < a->rank);
      } else if (st->pois[a->idx].dist_m != st->pois[b->idx].dist_m) {
        swap = (st->pois[b->idx].dist_m < st->pois[a->idx].dist_m);
      }
      if (swap) {
        VisiblePoi tmp = cands[i];
        cands[i] = cands[j];
        cands[j] = tmp;
      }
    }
  }

  // Anti-overlap admission: reject icons overlapping placed ones by more than ~15%
  VisiblePoi placed[MAX_POIS];
  uint8_t vis_count = 0;
  for (uint8_t i = 0; i < cand_count; i++) {
    const VisiblePoi *cand = &cands[i];
    bool collides = false;
    if (!cand->is_dest) {
      for (uint8_t p = 0; p < vis_count; p++) {
        int16_t dx = cand->x - placed[p].x;
        if (dx < 0) dx = -dx;
        int16_t min_sep = (int16_t)(((cand->size + placed[p].size) * 85) / 200);
        if (dx < min_sep) {
          collides = true;
          break;
        }
      }
    }
    if (!collides) {
      placed[vis_count++] = *cand;
    }
  }

  // Identify centered POI among placed icons
  int16_t focused_poi_idx = -1;
  int16_t focused_x = CENTER_X;
  int16_t focused_y = COMPASS_Y;
  int16_t focused_size = 36;
  int32_t best_abs_delta = FOCUS_THRESH_TENTH + 1;
  for (uint8_t i = 0; i < vis_count; i++) {
    if (placed[i].is_pinned) continue;
    if (placed[i].abs_delta <= FOCUS_THRESH_TENTH && placed[i].abs_delta < best_abs_delta) {
      best_abs_delta = placed[i].abs_delta;
      focused_poi_idx = placed[i].idx;
      focused_x = placed[i].x;
      focused_y = placed[i].y;
      focused_size = placed[i].size;
    }
  }
  s_focused_poi_idx = focused_poi_idx;

  // Sort draw order: farthest-to-nearest so closer icons draw on top, with Destination always drawn last on top
  for (uint8_t i = 0; i + 1 < vis_count; i++) {
    for (uint8_t j = i + 1; j < vis_count; j++) {
      const VisiblePoi *a = &placed[i];
      const VisiblePoi *b = &placed[j];
      bool swap = false;
      if (a->is_dest != b->is_dest) {
        swap = a->is_dest; // destination sinks to end so it draws last
      } else if (st->pois[a->idx].dist_m < st->pois[b->idx].dist_m) {
        swap = true;
      }
      if (swap) {
        VisiblePoi tmp = placed[i];
        placed[i] = placed[j];
        placed[j] = tmp;
      }
    }
  }

  // Direct framebuffer blit for all placed icons cleanly in one capture pass
  if (vis_count > 0 && s_atlas) {
    GBitmap *fb = graphics_capture_frame_buffer(ctx);
    if (fb) {
      uint8_t *fb_data = gbitmap_get_data(fb);
      uint16_t fb_stride = gbitmap_get_bytes_per_row(fb);
      for (uint8_t i = 0; i < vis_count; i++) {
        const ClairvoyancePoi *poi = &st->pois[placed[i].idx];
        uint8_t draw_icon = poi->is_destination ? ICON_QUEST_MARKER
            : ((poi->icon_id == ICON_QUEST_MARKER) ? ICON_DEFAULT_LANDMARK : poi->icon_id);
        blit_icon_scaled(fb_data, fb_stride, draw_icon, placed[i].x, placed[i].y, placed[i].size);
      }
      graphics_release_frame_buffer(ctx, fb);
    }
  }

  // 3-second Hold-SELECT Destination Confirmation Bar wrapping around the compass
  if (s_hold_active) {
    draw_hold_progress_border(ctx, accent_north, s_hold_elapsed_ms, DEST_HOLD_TOTAL_MS);
  }

  // Highlight brackets above & below centered POI, distance ABOVE compass, wrapped name BELOW compass
  if (focused_poi_idx >= 0) {
    int16_t half = (focused_size / 2) + 2;
    graphics_context_set_stroke_color(ctx, st->pois[focused_poi_idx].is_destination ? accent_north : accent_bronze);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(focused_x - 8, focused_y - half), GPoint(focused_x + 8, focused_y - half));
    graphics_draw_line(ctx, GPoint(focused_x - 8, focused_y + half), GPoint(focused_x + 8, focused_y + half));

    const ClairvoyancePoi *focused = &st->pois[focused_poi_idx];

    char dist_buf[20];
    format_distance_imperial(focused->dist_m, dist_buf, sizeof(dist_buf));
    graphics_context_set_text_color(ctx, ink);
    graphics_draw_text(ctx, dist_buf, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       GRect(8, 16, EMERY_W - 16, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

    size_t nlen = strlen(focused->name);
    GFont title_font = fonts_get_system_font(nlen <= 22 ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);
    graphics_draw_text(ctx, focused->name, title_font,
                       GRect(8, 128, EMERY_W - 16, 76),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else if (st->status_code != STATUS_READY && st->status_text[0] != '\0') {
    graphics_context_set_text_color(ctx, rail_dark);
    graphics_draw_text(ctx, st->status_text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(8, 142, EMERY_W - 16, 48),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  }

  // Bottom transient status / range / hold hint
  if (s_hold_active) {
    graphics_context_set_text_color(ctx, accent_north);
    graphics_draw_text(ctx, "Hold for Destination...", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(8, EMERY_H - 30, EMERY_W - 16, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (s_dest_toast_ticks > 0) {
    graphics_context_set_text_color(ctx, accent_north);
    graphics_draw_text(ctx, "Destination set!", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(8, EMERY_H - 30, EMERY_W - 16, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (s_range_badge_ticks > 0) {
    char range_val[20];
    char range_msg[28];
    format_distance_imperial(s_target_range_m, range_val, sizeof(range_val));
    snprintf(range_msg, sizeof(range_msg), "Range: %s", range_val);
    graphics_context_set_text_color(ctx, accent_bronze);
    graphics_draw_text(ctx, range_msg, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(12, EMERY_H - 30, EMERY_W - 24, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (s_needs_calib_hint && st->heading_mode != HEADING_PHONE) {
    graphics_context_set_text_color(ctx, accent_bronze);
    graphics_draw_text(ctx, "Wave wrist", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(12, EMERY_H - 26, EMERY_W - 24, 16),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}
