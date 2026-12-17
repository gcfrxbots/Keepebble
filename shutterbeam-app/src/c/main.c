#include <pebble.h>
#include <stdio.h>
#include <string.h>
#include "comm.h"
#include "decoder.h"
#include "protocol.h"

#define PERSIST_KEY_PRESET 1
#define FLASH_DURATION_MS 220
#define BANNER_DURATION_MS 1800
#define GUIDE_DURATION_MS 7000
#define BACKLIGHT_IDLE_MS 5000

static Window *s_window = NULL;
static Layer *s_view_layer = NULL;

static uint8_t s_preset = PRESET_ADAPTIVE_CRISP;
static bool s_flash_active = false;
static bool s_camera_closed = false;
static bool s_show_guide = false;
static bool s_backlight_held = false;
static uint8_t s_countdown_sec = 0;
static char s_banner_text[44] = "";

static AppTimer *s_flash_timer = NULL;
static AppTimer *s_banner_timer = NULL;
static AppTimer *s_countdown_timer = NULL;
static AppTimer *s_guide_timer = NULL;
static AppTimer *s_backlight_timer = NULL;

static const uint32_t s_snap_vibe_seg[] = { 35, 35, 45 };
static const VibePattern s_snap_vibe = {
  .durations = s_snap_vibe_seg,
  .num_segments = ARRAY_LENGTH(s_snap_vibe_seg),
};

static const uint32_t s_tick_vibe_seg[] = { 25 };
static const VibePattern s_tick_vibe = {
  .durations = s_tick_vibe_seg,
  .num_segments = ARRAY_LENGTH(s_tick_vibe_seg),
};

static void flash_timer_cb(void *ctx) {
  (void)ctx;
  s_flash_timer = NULL;
  s_flash_active = false;
  if (s_view_layer) layer_mark_dirty(s_view_layer);
}

static void banner_timer_cb(void *ctx) {
  (void)ctx;
  s_banner_timer = NULL;
  s_banner_text[0] = '\0';
  if (s_view_layer) layer_mark_dirty(s_view_layer);
}

static void guide_timer_cb(void *ctx) {
  (void)ctx;
  s_guide_timer = NULL;
  s_show_guide = false;
  if (s_view_layer) layer_mark_dirty(s_view_layer);
}

static void backlight_timer_cb(void *ctx) {
  (void)ctx;
  s_backlight_timer = NULL;
  if (s_backlight_held) {
    light_enable(false);
    s_backlight_held = false;
  }
}

static void set_backlight_hold(bool hold) {
  if (s_backlight_timer) {
    app_timer_cancel(s_backlight_timer);
    s_backlight_timer = NULL;
  }
  if (hold != s_backlight_held) {
    light_enable(hold);
    s_backlight_held = hold;
  }
  if (hold) {
    s_backlight_timer = app_timer_register(BACKLIGHT_IDLE_MS, backlight_timer_cb, NULL);
  }
}

static void hide_guide(void) {
  s_show_guide = false;
  if (s_guide_timer) {
    app_timer_cancel(s_guide_timer);
    s_guide_timer = NULL;
  }
}

static void show_banner(const char *msg) {
  if (!msg) return;
  strncpy(s_banner_text, msg, sizeof(s_banner_text) - 1);
  s_banner_text[sizeof(s_banner_text) - 1] = '\0';
  if (s_banner_timer) app_timer_cancel(s_banner_timer);
  s_banner_timer = app_timer_register(BANNER_DURATION_MS, banner_timer_cb, NULL);
  if (s_view_layer) layer_mark_dirty(s_view_layer);
}

static void fire_immediate_shutter(void) {
  s_flash_active = true;
  if (s_flash_timer) app_timer_cancel(s_flash_timer);
  s_flash_timer = app_timer_register(FLASH_DURATION_MS, flash_timer_cb, NULL);
  vibes_enqueue_custom_pattern(s_snap_vibe);
  comm_send_shutter(0);
  show_banner("Snap!");
}

static void countdown_timer_cb(void *ctx) {
  (void)ctx;
  s_countdown_timer = NULL;
  if (s_camera_closed) {
    s_countdown_sec = 0;
    if (s_view_layer) layer_mark_dirty(s_view_layer);
    return;
  }
  if (s_countdown_sec <= 1) {
    s_countdown_sec = 0;
    fire_immediate_shutter();
    return;
  }
  s_countdown_sec--;
  vibes_enqueue_custom_pattern(s_tick_vibe);
  if (s_view_layer) layer_mark_dirty(s_view_layer);
  s_countdown_timer = app_timer_register(1000, countdown_timer_cb, NULL);
}

static void draw_camera_closed_view(GContext *ctx, GRect bounds) {
  GColor bg = GColorFromRGB(0x26, 0x26, 0x26);
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  int16_t cx = bounds.size.w / 2;
  int16_t cy = bounds.size.h / 2 - 26;

  // Viewfinder top hump
  GRect hump = GRect(cx - 14, cy - 26, 28, 10);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, hump, 3, GCornersTop);

  // Camera body
  GRect body = GRect(cx - 32, cy - 18, 64, 42);
  graphics_fill_rect(ctx, body, 7, GCornersAll);

  // Outer dark lens cut + white lens ring + dark inner lens dot
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_circle(ctx, GPoint(cx, cy + 3), 13);
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(cx, cy + 3), 8);

  // Flash dot in upper-right of camera body
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_circle(ctx, GPoint(cx + 21, cy - 9), 3);

  // Bold diagonal slash with charcoal halo separating it cleanly from the white camera icon
  GPoint slash_a = GPoint(cx - 30, cy + 28);
  GPoint slash_b = GPoint(cx + 30, cy - 28);
  graphics_context_set_stroke_color(ctx, bg);
  graphics_context_set_stroke_width(ctx, 9);
  graphics_draw_line(ctx, slash_a, slash_b);
  graphics_context_set_stroke_color(ctx, GColorRed);
  graphics_context_set_stroke_width(ctx, 5);
  graphics_draw_line(ctx, slash_a, slash_b);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Camera Closed", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(10, cy + 38, bounds.size.w - 20, 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, "SELECT to reopen camera", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(10, cy + 72, bounds.size.w - 20, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void draw_guide_pill(GContext *ctx, GRect box) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, box, 6, GCornersAll);
  graphics_context_set_stroke_color(ctx, GColorRed);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_round_rect(ctx, box, 6);
}

static void draw_button_guide(GContext *ctx, GRect bounds) {
  GFont label_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  // BACK button guide (top-left): left arrow + "Exit"
  GRect back_box = GRect(4, 24, 68, 28);
  draw_guide_pill(ctx, back_box);
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 2);
  int16_t by = back_box.origin.y + 14;
  graphics_draw_line(ctx, GPoint(13, by), GPoint(24, by));
  graphics_draw_line(ctx, GPoint(13, by), GPoint(18, by - 4));
  graphics_draw_line(ctx, GPoint(13, by), GPoint(18, by + 4));
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Exit", label_font,
                     GRect(28, back_box.origin.y + 5, 36, 18),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);

  // UP button guide (top-right): "Flip" + circular flip arrows
  GRect up_box = GRect(bounds.size.w - 82, 24, 78, 28);
  draw_guide_pill(ctx, up_box);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Flip", label_font,
                     GRect(up_box.origin.x + 8, up_box.origin.y + 5, 34, 18),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  int16_t fx = up_box.origin.x + 58;
  int16_t fy = up_box.origin.y + 14;
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(fx, fy), 6);
  graphics_draw_line(ctx, GPoint(fx + 3, fy - 7), GPoint(fx + 7, fy - 3));
  graphics_draw_line(ctx, GPoint(fx - 7, fy + 3), GPoint(fx - 3, fy + 7));

  // SELECT button guide (middle-right): "Snap / 3s" + shutter circle-in-camera icon
  GRect sel_box = GRect(bounds.size.w - 108, (bounds.size.h / 2) - 15, 104, 30);
  draw_guide_pill(ctx, sel_box);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Snap / 3s", label_font,
                     GRect(sel_box.origin.x + 8, sel_box.origin.y + 6, 66, 18),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  int16_t sx = sel_box.origin.x + 84;
  int16_t sy = sel_box.origin.y + 15;
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, GRect(sx - 9, sy - 6, 18, 13), 2, GCornersAll);
  graphics_context_set_fill_color(ctx, GColorRed);
  graphics_fill_circle(ctx, GPoint(sx, sy), 4);

  // DOWN button guide (bottom-right): "Hide" + "?" badge
  GRect dn_box = GRect(bounds.size.w - 82, bounds.size.h - 52, 78, 28);
  draw_guide_pill(ctx, dn_box);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Hide", label_font,
                     GRect(dn_box.origin.x + 10, dn_box.origin.y + 5, 36, 18),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  int16_t qx = dn_box.origin.x + 58;
  int16_t qy = dn_box.origin.y + 14;
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(qx, qy), 7);
  graphics_draw_text(ctx, "?", label_font,
                     GRect(qx - 5, qy - 9, 10, 16),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void draw_outlined_text(GContext *ctx, const char *text, GFont font, GRect rect,
                               GTextAlignment align) {
  static const int8_t dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
  static const int8_t dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

  graphics_context_set_text_color(ctx, GColorBlack);
  for (int i = 0; i < 8; i++) {
    GRect off = GRect(rect.origin.x + dx[i], rect.origin.y + dy[i], rect.size.w, rect.size.h);
    graphics_draw_text(ctx, text, font, off, GTextOverflowModeFill, align, NULL);
  }
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, text, font, rect, GTextOverflowModeFill, align, NULL);
}

static void draw_mini_hint_icon(GContext *ctx, GRect bounds) {
  int16_t cx = bounds.size.w - 13;
  int16_t cy = bounds.size.h - 14;
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_circle(ctx, GPoint(cx, cy), 7);
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, GPoint(cx, cy), 7);
  draw_outlined_text(ctx, "?", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(cx - 5, cy - 9, 10, 16), GTextAlignmentCenter);
}

static void view_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);

  if (s_camera_closed) {
    draw_camera_closed_view(ctx, bounds);
  } else if (decoder_has_frame() && decoder_get_bitmap()) {
    graphics_draw_bitmap_in_rect(ctx, decoder_get_bitmap(), bounds);
  } else {
    // Dark RX Charcoal standby viewfinder until first frame lands
    graphics_context_set_fill_color(ctx, GColorFromRGB(0x26, 0x26, 0x26));
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    // Crimson RX viewfinder corners
    graphics_context_set_stroke_color(ctx, GColorFromRGB(0xFF, 0x55, 0x55));
    graphics_context_set_stroke_width(ctx, 3);
    int16_t pad = 16;
    int16_t len = 22;
    graphics_draw_line(ctx, GPoint(pad, pad), GPoint(pad + len, pad));
    graphics_draw_line(ctx, GPoint(pad, pad), GPoint(pad, pad + len));
    graphics_draw_line(ctx, GPoint(bounds.size.w - pad, pad), GPoint(bounds.size.w - pad - len, pad));
    graphics_draw_line(ctx, GPoint(bounds.size.w - pad, pad), GPoint(bounds.size.w - pad, pad + len));
    graphics_draw_line(ctx, GPoint(pad, bounds.size.h - pad), GPoint(pad + len, bounds.size.h - pad));
    graphics_draw_line(ctx, GPoint(pad, bounds.size.h - pad), GPoint(pad, bounds.size.h - pad - len));
    graphics_draw_line(ctx, GPoint(bounds.size.w - pad, bounds.size.h - pad), GPoint(bounds.size.w - pad - len, bounds.size.h - pad));
    graphics_draw_line(ctx, GPoint(bounds.size.w - pad, bounds.size.h - pad), GPoint(bounds.size.w - pad, bounds.size.h - pad - len));

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "Shutterbeam", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       GRect(12, bounds.size.h / 2 - 28, bounds.size.w - 24, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_context_set_text_color(ctx, GColorLightGray);
    graphics_draw_text(ctx, "Opening camera...", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(12, bounds.size.h / 2 + 4, bounds.size.w - 24, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  // Transparent backgroundless countdown overlay (3, 2, 1) with crisp thin black stroke
  if (s_countdown_sec > 0 && !s_camera_closed) {
    char num[4];
    snprintf(num, sizeof(num), "%u", (unsigned)s_countdown_sec);
    GRect text_box = GRect((bounds.size.w - 80) / 2, (bounds.size.h - 54) / 2, 80, 54);
    draw_outlined_text(ctx, num, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD),
                       text_box, GTextAlignmentCenter);
  }

  // Button icon guide overlay or tiny ? corner hint
  if (s_show_guide) {
    draw_button_guide(ctx, bounds);
  } else if (!s_camera_closed) {
    draw_mini_hint_icon(ctx, bounds);
  }

  // Status overlay banner at bottom (leaves room for bottom-right ? hint)
  if (s_banner_text[0] != '\0' && !s_camera_closed) {
    GRect pill = GRect(12, bounds.size.h - 32, bounds.size.w - 40, 24);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, pill, 6, GCornersAll);
    graphics_context_set_stroke_color(ctx, GColorRed);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_round_rect(ctx, pill, 6);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, s_banner_text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(pill.origin.x + 6, pill.origin.y + 2, pill.size.w - 12, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  // Crisp shutter flash frame border
  if (s_flash_active) {
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_context_set_stroke_width(ctx, 8);
    graphics_draw_rect(ctx, bounds);
  }
}

static void select_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  hide_guide();
  if (s_camera_closed) {
    s_camera_closed = false;
    comm_send_start(s_preset);
    show_banner("Opening camera...");
    if (s_view_layer) layer_mark_dirty(s_view_layer);
    return;
  }
  if (s_countdown_timer) {
    app_timer_cancel(s_countdown_timer);
    s_countdown_timer = NULL;
    s_countdown_sec = 0;
  }
  fire_immediate_shutter();
}

static void select_long_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  if (s_camera_closed) return;
  hide_guide();
  if (s_countdown_timer) app_timer_cancel(s_countdown_timer);
  s_countdown_sec = 3;
  vibes_enqueue_custom_pattern(s_tick_vibe);
  if (s_view_layer) layer_mark_dirty(s_view_layer);
  s_countdown_timer = app_timer_register(1000, countdown_timer_cb, NULL);
}

static void up_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  hide_guide();
  if (s_camera_closed) {
    s_camera_closed = false;
    comm_send_start(s_preset);
    show_banner("Opening camera...");
    if (s_view_layer) layer_mark_dirty(s_view_layer);
    return;
  }
  vibes_enqueue_custom_pattern(s_tick_vibe);
  comm_send_switch_camera();
  show_banner("Flipping camera...");
}

static void down_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  s_show_guide = !s_show_guide;
  if (s_guide_timer) {
    app_timer_cancel(s_guide_timer);
    s_guide_timer = NULL;
  }
  if (s_show_guide) {
    s_guide_timer = app_timer_register(GUIDE_DURATION_MS, guide_timer_cb, NULL);
  }
  if (s_view_layer) layer_mark_dirty(s_view_layer);
}

static void back_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  if (s_countdown_sec > 0) {
    if (s_countdown_timer) {
      app_timer_cancel(s_countdown_timer);
      s_countdown_timer = NULL;
    }
    s_countdown_sec = 0;
    show_banner("Timer cancelled");
    return;
  }
  if (s_show_guide) {
    hide_guide();
    if (s_view_layer) layer_mark_dirty(s_view_layer);
    return;
  }
  comm_send_stop();
  window_stack_pop_all(true);
}

static void click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_cb);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, select_long_click_cb, NULL);
  window_single_click_subscribe(BUTTON_ID_UP, up_click_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
}

static void on_frame_received(bool frame_ready, bool keep_backlight) {
  (void)frame_ready;
  s_camera_closed = false;
  set_backlight_hold(keep_backlight);
  if (s_view_layer) {
    layer_mark_dirty(s_view_layer);
  }
}

static void on_status_received(uint8_t status, const char *text, bool is_shutter_ack) {
  if (status == STATUS_CAMERA_CLOSED) {
    s_camera_closed = true;
    set_backlight_hold(false);
    s_countdown_sec = 0;
    if (s_countdown_timer) {
      app_timer_cancel(s_countdown_timer);
      s_countdown_timer = NULL;
    }
    s_banner_text[0] = '\0';
    if (s_view_layer) layer_mark_dirty(s_view_layer);
    return;
  }

  if (is_shutter_ack) {
    if (status == STATUS_SNAPPED) {
      show_banner("Photo captured!");
    } else if (text && text[0] != '\0') {
      show_banner(text);
    }
  } else if (text && text[0] != '\0' && status != STATUS_STREAMING) {
    show_banner(text);
  }
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_view_layer = layer_create(bounds);
  layer_set_update_proc(s_view_layer, view_update_proc);
  layer_add_child(root, s_view_layer);
}

static void window_unload(Window *window) {
  (void)window;
  if (s_flash_timer) {
    app_timer_cancel(s_flash_timer);
    s_flash_timer = NULL;
  }
  if (s_banner_timer) {
    app_timer_cancel(s_banner_timer);
    s_banner_timer = NULL;
  }
  if (s_countdown_timer) {
    app_timer_cancel(s_countdown_timer);
    s_countdown_timer = NULL;
  }
  if (s_guide_timer) {
    app_timer_cancel(s_guide_timer);
    s_guide_timer = NULL;
  }
  set_backlight_hold(false);
  if (s_view_layer) {
    layer_destroy(s_view_layer);
    s_view_layer = NULL;
  }
}

static void init(void) {
  if (persist_exists(PERSIST_KEY_PRESET)) {
    int32_t saved = persist_read_int(PERSIST_KEY_PRESET);
    if (saved >= 0 && saved <= 3) {
      s_preset = (uint8_t)saved;
    }
  }
  decoder_init();
  comm_init();
  comm_set_callbacks(on_frame_received, on_status_received);

  s_window = window_create();
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
  comm_send_start(s_preset);
}

static void deinit(void) {
  set_backlight_hold(false);
  comm_send_stop();
  comm_deinit();
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
  decoder_deinit();
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
