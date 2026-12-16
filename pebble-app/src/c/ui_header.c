#include "ui_header.h"
#include "protocol.h"
#include "store.h"
#include <string.h>

#define SYNC_ANIM_INTERVAL_MS 160
#define SYNC_ANIM_MIN_TICKS 6
#define SYNC_ANIM_MAX_TICKS 50
#define MAX_HEADER_LAYERS 2

static Layer *s_layers[MAX_HEADER_LAYERS] = { NULL, NULL };
static AppTimer *s_sync_anim_timer = NULL;
static uint8_t s_sync_anim_frame = 0;
static uint8_t s_sync_anim_min_ticks = 0;
static uint8_t s_sync_anim_elapsed_ticks = 0;

static void mark_all_dirty(void) {
  for (int i = 0; i < MAX_HEADER_LAYERS; i++) {
    if (s_layers[i]) {
      layer_mark_dirty(s_layers[i]);
    }
  }
}

bool ui_header_is_animating(void) {
  return (store_get()->sync_status == STATUS_SYNCING) || (s_sync_anim_min_ticks > 0);
}

static void sync_anim_timer_cb(void *context) {
  (void)context;
  s_sync_anim_timer = NULL;

  if (s_sync_anim_min_ticks > 0) {
    s_sync_anim_min_ticks--;
  }
  s_sync_anim_elapsed_ticks++;

  if (store_get()->sync_status == STATUS_SYNCING &&
      s_sync_anim_elapsed_ticks >= SYNC_ANIM_MAX_TICKS) {
    store_set_status(STATUS_OK, "");
    s_sync_anim_min_ticks = 0;
  }

  if (!ui_header_is_animating()) {
    s_sync_anim_frame = 0;
    s_sync_anim_elapsed_ticks = 0;
    mark_all_dirty();
    return;
  }

  s_sync_anim_frame = (s_sync_anim_frame + 1) & 0x03;
  mark_all_dirty();
  s_sync_anim_timer = app_timer_register(SYNC_ANIM_INTERVAL_MS, sync_anim_timer_cb, NULL);
}

void ui_header_register_layer(Layer *layer) {
  if (!layer) return;
  for (int i = 0; i < MAX_HEADER_LAYERS; i++) {
    if (s_layers[i] == layer) return;
  }
  for (int i = 0; i < MAX_HEADER_LAYERS; i++) {
    if (!s_layers[i]) {
      s_layers[i] = layer;
      return;
    }
  }
}

void ui_header_unregister_layer(Layer *layer) {
  if (!layer) return;
  for (int i = 0; i < MAX_HEADER_LAYERS; i++) {
    if (s_layers[i] == layer) {
      s_layers[i] = NULL;
    }
  }
}

void ui_header_start_manual_sync_anim(void) {
  s_sync_anim_min_ticks = SYNC_ANIM_MIN_TICKS;
  s_sync_anim_elapsed_ticks = 0;
  s_sync_anim_frame = 2;
  if (!s_sync_anim_timer) {
    s_sync_anim_timer = app_timer_register(SYNC_ANIM_INTERVAL_MS, sync_anim_timer_cb, NULL);
  }
  mark_all_dirty();
}

void ui_header_update_sync_anim(void) {
  uint8_t status = store_get()->sync_status;
  if (status == STATUS_ERROR || status == STATUS_AUTH_REQUIRED) {
    s_sync_anim_min_ticks = 0;
  }

  if (ui_header_is_animating()) {
    if (!s_sync_anim_timer) {
      s_sync_anim_frame = 2;
      s_sync_anim_elapsed_ticks = 0;
      s_sync_anim_timer = app_timer_register(SYNC_ANIM_INTERVAL_MS, sync_anim_timer_cb, NULL);
    }
  } else if (s_sync_anim_timer) {
    app_timer_cancel(s_sync_anim_timer);
    s_sync_anim_timer = NULL;
    s_sync_anim_frame = 0;
    s_sync_anim_elapsed_ticks = 0;
  }
  mark_all_dirty();
}

void ui_header_deinit(void) {
  if (s_sync_anim_timer) {
    app_timer_cancel(s_sync_anim_timer);
    s_sync_anim_timer = NULL;
  }
  s_sync_anim_min_ticks = 0;
  s_sync_anim_elapsed_ticks = 0;
  s_sync_anim_frame = 0;
  for (int i = 0; i < MAX_HEADER_LAYERS; i++) {
    s_layers[i] = NULL;
  }
}

int16_t ui_header_height(void) {
  return (PBL_DISPLAY_WIDTH >= 200) ? 42 : 34;
}

static void draw_keep_bulb_icon(GContext *ctx, GPoint origin, GColor color,
                                bool animating, uint8_t frame) {
  int16_t cx = origin.x + 7;
  int16_t cy = origin.y + 6;

  // Animated glow behind/around the Keep lightbulb linework while syncing
  if (animating) {
    if (frame == 1 || frame == 3) {
      graphics_context_set_fill_color(ctx, GColorWhite);
      graphics_fill_circle(ctx, GPoint(cx, cy), 3);

      graphics_context_set_stroke_color(ctx, color);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_line(ctx, GPoint(cx, cy - 8), GPoint(cx, cy - 9));
      graphics_draw_line(ctx, GPoint(cx - 6, cy - 5), GPoint(cx - 7, cy - 6));
      graphics_draw_line(ctx, GPoint(cx + 6, cy - 5), GPoint(cx + 7, cy - 6));
    } else if (frame == 2) {
      graphics_context_set_fill_color(ctx, GColorWhite);
      graphics_fill_circle(ctx, GPoint(cx, cy), 4);

      graphics_context_set_stroke_color(ctx, color);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_line(ctx, GPoint(cx, cy - 8), GPoint(cx, cy - 10));
      graphics_draw_line(ctx, GPoint(cx - 6, cy - 5), GPoint(cx - 8, cy - 7));
      graphics_draw_line(ctx, GPoint(cx + 6, cy - 5), GPoint(cx + 8, cy - 7));
      graphics_draw_line(ctx, GPoint(cx - 8, cy), GPoint(cx - 10, cy));
      graphics_draw_line(ctx, GPoint(cx + 8, cy), GPoint(cx + 10, cy));
    }
  }

  // Minimalist Keep lightbulb glyph (14x18) — crisp linework on top
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 2);

  graphics_draw_circle(ctx, GPoint(cx, cy), 5);
  graphics_draw_line(ctx, GPoint(origin.x + 4, origin.y + 13), GPoint(origin.x + 10, origin.y + 13));
  graphics_draw_line(ctx, GPoint(origin.x + 5, origin.y + 16), GPoint(origin.x + 9, origin.y + 16));
}

void ui_header_draw(GContext *ctx, GRect bounds, GColor bg, GColor fg,
                    const char *title, const char *badge_text) {
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h - 2, bounds.size.w, 2), 0, GCornerNone);
#endif

  int16_t mid_y = (bounds.size.h - 2) / 2;

  // Keep lightbulb glyph (animated while syncing)
  int16_t icon_y = mid_y - 9;
  draw_keep_bulb_icon(ctx, GPoint(8, icon_y), fg, ui_header_is_animating(), s_sync_anim_frame);

  // Right status/count pill (outlined rounded rectangle)
  const char *badge = badge_text ? badge_text : "0";
  int16_t pill_w = (strlen(badge) >= 3) ? 34 : 26;
  int16_t pill_h = 22;
  GRect pill = GRect(bounds.size.w - pill_w - 8, mid_y - (pill_h / 2), pill_w, pill_h);
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_round_rect(ctx, pill, 6);
  graphics_context_set_text_color(ctx, fg);
  graphics_draw_text(ctx, badge, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pill.origin.x, pill.origin.y + 2, pill.size.w, pill.size.h - 2),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // Title
  graphics_context_set_text_color(ctx, fg);
  GFont title_font = fonts_get_system_font(
      (PBL_DISPLAY_WIDTH >= 200) ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);
  int16_t title_y = (PBL_DISPLAY_WIDTH >= 200) ? 3 : 2;
  GRect title_rect = GRect(30, title_y, bounds.size.w - 30 - pill_w - 12, 28);
  graphics_draw_text(ctx, title ? title : "", title_font, title_rect,
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}
