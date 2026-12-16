#include "ui_loading.h"
#include "store.h"
#include <pebble.h>
#include <string.h>

#define LOADING_FRAME_MS 120
#define LOADING_TIMEOUT_MS 4500

static Window *s_loading_window = NULL;
static Layer *s_canvas_layer = NULL;
static AppTimer *s_anim_timer = NULL;
static AppTimer *s_timeout_timer = NULL;
static LoadingCancelCallback s_on_cancel = NULL;
static uint8_t s_anim_frame = 0;

static void stop_timers(void) {
  if (s_anim_timer) {
    app_timer_cancel(s_anim_timer);
    s_anim_timer = NULL;
  }
  if (s_timeout_timer) {
    app_timer_cancel(s_timeout_timer);
    s_timeout_timer = NULL;
  }
}

static void anim_timer_cb(void *ctx) {
  (void)ctx;
  s_anim_timer = NULL;
  if (!ui_loading_is_visible()) return;
  s_anim_frame = (uint8_t)((s_anim_frame + 1) % 12);
  if (s_canvas_layer) {
    layer_mark_dirty(s_canvas_layer);
  }
  s_anim_timer = app_timer_register(LOADING_FRAME_MS, anim_timer_cb, NULL);
}

static void timeout_timer_cb(void *ctx) {
  (void)ctx;
  s_timeout_timer = NULL;
  LoadingCancelCallback cb = s_on_cancel;
  ui_loading_hide();
  if (cb) {
    cb();
  }
}

static void draw_large_keep_bulb(GContext *ctx, int16_t cx, int16_t cy,
                                 bool large, uint8_t frame) {
  // Smooth 6-step breathing wave (0 -> 3 -> 0 -> 3 ...)
  static const uint8_t s_wave[6] = { 0, 1, 2, 3, 2, 1 };
  uint8_t level = s_wave[frame % 6];

  int16_t bulb_r = large ? 18 : 13;
  int16_t bulb_cy = cy - (large ? 7 : 5);
  int16_t stroke_w = large ? 3 : 2;
  GColor ink = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite);

  // Outer pulsing aura halo
  if (level >= 1) {
    int16_t halo_r = bulb_r + (large ? (4 + level * 4) : (3 + level * 2));
#ifdef PBL_COLOR
    graphics_context_set_fill_color(ctx, (level >= 2) ? GColorWhite : GColorPastelYellow);
    graphics_fill_circle(ctx, GPoint(cx, bulb_cy), halo_r);
#else
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_circle(ctx, GPoint(cx, bulb_cy), halo_r);
#endif
  }

  // Radiating rays expanding outward with glow pulse
  static const int8_t s_ray_dx[7] = { 0, -7, 7, -10, 10, -8, 8 };
  static const int8_t s_ray_dy[7] = { -10, -7, -7, 0, 0, 6, 6 };
  int16_t inner_pad = bulb_r + (large ? 5 : 3) + level;
  int16_t ray_len = (large ? 6 : 4) + level * (large ? 2 : 1);
  int ray_count = (level >= 2) ? 7 : ((level == 1) ? 5 : 3);
  graphics_context_set_stroke_color(ctx, ink);
  graphics_context_set_stroke_width(ctx, large ? 2 : 1);
  for (int i = 0; i < ray_count; i++) {
    int16_t x0 = cx + (int16_t)((s_ray_dx[i] * inner_pad) / 10);
    int16_t y0 = bulb_cy + (int16_t)((s_ray_dy[i] * inner_pad) / 10);
    int16_t x1 = cx + (int16_t)((s_ray_dx[i] * (inner_pad + ray_len)) / 10);
    int16_t y1 = bulb_cy + (int16_t)((s_ray_dy[i] * (inner_pad + ray_len)) / 10);
    graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x1, y1));
  }

  // Bulb interior fill pulsing bright white at peak glow
#ifdef PBL_COLOR
  GColor core_color = (level >= 2) ? GColorWhite : GColorPastelYellow;
#else
  GColor core_color = (level >= 2) ? GColorWhite : GColorBlack;
#endif
  graphics_context_set_fill_color(ctx, core_color);
  graphics_fill_circle(ctx, GPoint(cx, bulb_cy), bulb_r - 1);

  // Tapered collar/neck beneath bulb dome
  int16_t neck_w = large ? 18 : 14;
  int16_t neck_top = bulb_cy + bulb_r - (large ? 4 : 3);
  int16_t neck_h = large ? 9 : 7;
  GRect neck = GRect(cx - neck_w / 2, neck_top, neck_w, neck_h);
  graphics_context_set_fill_color(ctx, core_color);
  graphics_fill_rect(ctx, neck, 2, GCornerNone);

  // Cute glowing filament inside the bulb
#ifdef PBL_COLOR
  graphics_context_set_stroke_color(ctx, (level >= 2) ? GColorOrange : GColorBlack);
#else
  graphics_context_set_stroke_color(ctx, (level >= 2) ? GColorBlack : GColorWhite);
#endif
  graphics_context_set_stroke_width(ctx, 1);
  int16_t fil_span = large ? 5 : 4;
  int16_t fil_top = bulb_cy - (large ? 4 : 3);
  int16_t fil_bot = bulb_cy + (large ? 6 : 4);
  graphics_draw_line(ctx, GPoint(cx - fil_span, fil_bot), GPoint(cx - fil_span + 2, fil_top));
  graphics_draw_line(ctx, GPoint(cx - fil_span + 2, fil_top), GPoint(cx + fil_span - 2, fil_top));
  graphics_draw_line(ctx, GPoint(cx + fil_span - 2, fil_top), GPoint(cx + fil_span, fil_bot));

  // Crisp signature Keep linework on top
  graphics_context_set_stroke_color(ctx, ink);
  graphics_context_set_stroke_width(ctx, stroke_w);
  graphics_draw_circle(ctx, GPoint(cx, bulb_cy), bulb_r);

  // Re-clear lower rim overlap neatly inside collar before drawing screw base lines
  int16_t base_y1 = neck_top + neck_h + (large ? 3 : 2);
  int16_t base_y2 = base_y1 + (large ? 5 : 4);
  int16_t bar1_half = large ? 8 : 6;
  int16_t bar2_half = large ? 5 : 4;
  graphics_draw_line(ctx, GPoint(cx - bar1_half, base_y1), GPoint(cx + bar1_half, base_y1));
  graphics_draw_line(ctx, GPoint(cx - bar2_half, base_y2), GPoint(cx + bar2_half, base_y2));
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);

  // Backdrop
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack));
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // Centered rounded card
  int16_t pad_x = (bounds.size.w >= 200) ? 12 : PBL_IF_ROUND_ELSE(20, 8);
  int16_t pad_y = (bounds.size.h >= 200) ? 14 : PBL_IF_ROUND_ELSE(20, 8);
  uint16_t corner_r = (bounds.size.w >= 200) ? 12 : 8;
  GRect card = GRect(pad_x, pad_y, bounds.size.w - pad_x * 2, bounds.size.h - pad_y * 2);

  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, card, corner_r, GCornersAll);

  bool large = (card.size.h >= 180);
  int16_t stage_h = large ? 108 : 78;
  GRect stage = GRect(card.origin.x, card.origin.y, card.size.w, stage_h);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack));
  graphics_fill_rect(ctx, stage, corner_r, GCornersTop);

#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, GRect(card.origin.x, card.origin.y + stage_h - 2, card.size.w, 2),
                     0, GCornerNone);
#endif

  int16_t cx = card.origin.x + card.size.w / 2;
  int16_t cy = card.origin.y + (stage_h - 2) / 2;
  draw_large_keep_bulb(ctx, cx, cy, large, s_anim_frame);

  // Animated dots suffix cycling every 2 ticks
  static const char *const s_titles[4] = {
    "Syncing Keep",
    "Syncing Keep.",
    "Syncing Keep..",
    "Syncing Keep...",
  };
  const char *title = s_titles[(s_anim_frame / 2) & 0x03];

  int16_t title_y = card.origin.y + stage_h + (large ? 12 : 8);
  GFont title_font = fonts_get_system_font(large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, title, title_font,
                     GRect(card.origin.x + 8, title_y, card.size.w - 16, large ? 30 : 24),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  int16_t sub_y = title_y + (large ? 32 : 24);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_text(ctx, "Updating your lists", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(card.origin.x + 10, sub_y, card.size.w - 20, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  if (store_get()->item_count > 0) {
    int16_t hint_y = card.origin.y + card.size.h - (large ? 24 : 20);
    graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
    graphics_draw_text(ctx, "Back: View cached", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(card.origin.x + 8, hint_y, card.size.w - 16, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
}

static void back_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  LoadingCancelCallback cb = s_on_cancel;
  ui_loading_hide();
  if (cb) {
    cb();
  }
}

static void noop_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
}

static void loading_click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
  window_single_click_subscribe(BUTTON_ID_SELECT, noop_click_cb);
  window_single_click_subscribe(BUTTON_ID_UP, noop_click_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, noop_click_cb);
}

static void loading_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(root, s_canvas_layer);
}

static void loading_window_unload(Window *window) {
  (void)window;
  stop_timers();
  if (s_canvas_layer) {
    layer_destroy(s_canvas_layer);
    s_canvas_layer = NULL;
  }
}

void ui_loading_show(LoadingCancelCallback on_cancel) {
  s_on_cancel = on_cancel;
  s_anim_frame = 2;

  if (!s_loading_window) {
    s_loading_window = window_create();
#if PBL_API_EXISTS(window_set_touch_bridge_disabled)
    window_set_touch_bridge_disabled(s_loading_window, true);
#endif
    window_set_click_config_provider(s_loading_window, loading_click_config_provider);
    window_set_window_handlers(s_loading_window, (WindowHandlers){
      .load = loading_window_load,
      .unload = loading_window_unload,
    });
  }

  if (!window_stack_contains_window(s_loading_window)) {
    window_stack_push(s_loading_window, false);
  } else if (s_canvas_layer) {
    layer_mark_dirty(s_canvas_layer);
  }

  stop_timers();
  s_anim_timer = app_timer_register(LOADING_FRAME_MS, anim_timer_cb, NULL);
  s_timeout_timer = app_timer_register(LOADING_TIMEOUT_MS, timeout_timer_cb, NULL);
}

void ui_loading_hide(void) {
  stop_timers();
  if (s_loading_window && window_stack_contains_window(s_loading_window)) {
    window_stack_remove(s_loading_window, true);
  }
}

bool ui_loading_is_visible(void) {
  return s_loading_window && window_stack_contains_window(s_loading_window);
}

void ui_loading_deinit(void) {
  stop_timers();
  if (s_loading_window) {
    if (window_stack_contains_window(s_loading_window)) {
      window_stack_remove(s_loading_window, false);
    }
    window_destroy(s_loading_window);
    s_loading_window = NULL;
  }
  s_on_cancel = NULL;
}
