#include "ui_loading.h"
#include <pebble.h>
#include <string.h>

#define STARTUP_STEP_MS 115
#define STARTUP_FINAL_HOLD_MS 125
#define STARTUP_TIMEOUT_MS 1500

static Window *s_loading_window = NULL;
static Layer *s_canvas_layer = NULL;
static AppTimer *s_anim_timer = NULL;
static AppTimer *s_timeout_timer = NULL;
static LoadingCancelCallback s_on_cancel = NULL;
static GFont s_title_font = NULL;
static uint8_t s_rays_shown = 0;
static bool s_min_anim_done = false;
static bool s_sync_done = false;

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

  if (s_rays_shown < 5) {
    s_rays_shown++;
    if (s_canvas_layer) {
      layer_mark_dirty(s_canvas_layer);
    }
    uint32_t next_delay = (s_rays_shown == 5 && !s_min_anim_done)
                              ? STARTUP_FINAL_HOLD_MS
                              : STARTUP_STEP_MS;
    s_anim_timer = app_timer_register(next_delay, anim_timer_cb, NULL);
    return;
  }

  // Reached 5 rays + final hold (~800ms elapsed).
  s_min_anim_done = true;
  if (s_sync_done) {
    ui_loading_hide();
  }
  // Keep all 5 light lines visible and steady until sync finishes or timeout hits.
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

static void draw_filled_taper_neck(GContext *ctx, int16_t cx, int16_t top_y,
                                   int16_t bot_y, int16_t top_half, int16_t bot_half,
                                   GColor fill) {
  int16_t h = bot_y - top_y;
  if (h <= 0) return;
  graphics_context_set_fill_color(ctx, fill);
  for (int16_t i = 0; i <= h; i++) {
    int16_t half = top_half + (int16_t)(((int32_t)(bot_half - top_half) * i) / h);
    graphics_fill_rect(ctx, GRect(cx - half, top_y + i, half * 2 + 1, 1), 0, GCornerNone);
  }
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);

  // Clean fullscreen top-bar yellow backdrop (white on monochrome watches)
  GColor bg = PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite);
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  bool large = (bounds.size.w >= 200);
  int16_t cx = bounds.size.w / 2;
  int16_t bulb_cy = (bounds.size.h / 2) - (large ? 20 : 14);
  int16_t bulb_r = large ? 24 : 18;
  int16_t stroke_w = large ? 5 : 4;

  // 1. 5 radiating light lines revealed clockwise: Left -> Upper-Left -> Top -> Upper-Right -> Right
  static const int8_t s_ray_dx[5] = { -10, -7, 0, 7, 10 };
  static const int8_t s_ray_dy[5] = { 0, -7, -10, -7, 0 };
  int16_t r_inner = bulb_r + (large ? 11 : 8);
  int16_t r_outer = r_inner + (large ? 15 : 11);

  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, stroke_w);
  uint8_t count = (s_rays_shown > 5) ? 5 : s_rays_shown;
  for (uint8_t i = 0; i < count; i++) {
    int16_t x0 = cx + (int16_t)((s_ray_dx[i] * r_inner) / 10);
    int16_t y0 = bulb_cy + (int16_t)((s_ray_dy[i] * r_inner) / 10);
    int16_t x1 = cx + (int16_t)((s_ray_dx[i] * r_outer) / 10);
    int16_t y1 = bulb_cy + (int16_t)((s_ray_dy[i] * r_outer) / 10);
    graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x1, y1));
  }

  // 2. Pure black line-art continuous pear-shaped Keep lightbulb
  int16_t join_y = bulb_cy + (large ? 17 : 13);
  int16_t join_half = large ? 17 : 12;
  int16_t neck_half = large ? 11 : 8;
  int16_t neck_bot = bulb_cy + (large ? 29 : 21);

  graphics_draw_circle(ctx, GPoint(cx, bulb_cy), bulb_r);
  draw_filled_taper_neck(ctx, cx, join_y - (large ? 2 : 1), neck_bot,
                         join_half - (large ? 2 : 1), neck_half, bg);

  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, stroke_w);
  graphics_draw_line(ctx, GPoint(cx - join_half, join_y - 1), GPoint(cx - neck_half, neck_bot));
  graphics_draw_line(ctx, GPoint(cx + join_half, join_y - 1), GPoint(cx + neck_half, neck_bot));
  graphics_draw_line(ctx, GPoint(cx - neck_half, neck_bot), GPoint(cx + neck_half, neck_bot));

  // 3. Minimalist horizontal base lines below neck
  int16_t bar1_y = neck_bot + (large ? 8 : 6);
  int16_t bar2_y = bar1_y + (large ? 8 : 6);
  int16_t bar1_half = large ? 11 : 8;
  int16_t bar2_half = large ? 6 : 5;
  graphics_draw_line(ctx, GPoint(cx - bar1_half, bar1_y), GPoint(cx + bar1_half, bar1_y));
  graphics_draw_line(ctx, GPoint(cx - bar2_half, bar2_y), GPoint(cx + bar2_half, bar2_y));

  // 4. Centered "Keepebble" title below lightbulb
  int16_t title_y = bar2_y + (large ? 8 : 6);
  GFont title_font = s_title_font
                         ? s_title_font
                         : fonts_get_system_font(large ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, "Keepebble", title_font,
                     GRect(4, title_y, bounds.size.w - 8, large ? 38 : 28),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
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
  s_title_font = fonts_load_custom_font(
      resource_get_handle((bounds.size.w >= 200) ? RESOURCE_ID_FONT_TITLE_30 : RESOURCE_ID_FONT_TITLE_22));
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
  if (s_title_font) {
    fonts_unload_custom_font(s_title_font);
    s_title_font = NULL;
  }
}

void ui_loading_show(LoadingCancelCallback on_cancel) {
  s_on_cancel = on_cancel;
  s_rays_shown = 0;
  s_min_anim_done = false;
  s_sync_done = false;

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
  s_anim_timer = app_timer_register(STARTUP_STEP_MS, anim_timer_cb, NULL);
  s_timeout_timer = app_timer_register(STARTUP_TIMEOUT_MS, timeout_timer_cb, NULL);
}

void ui_loading_notify_sync_done(void) {
  s_sync_done = true;
  if (s_min_anim_done && ui_loading_is_visible()) {
    ui_loading_hide();
  }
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
