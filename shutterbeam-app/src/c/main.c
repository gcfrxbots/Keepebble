#include <pebble.h>
#include <stdio.h>
#include <string.h>
#include "comm.h"
#include "decoder.h"
#include "protocol.h"

#define PERSIST_KEY_PRESET 1
#define FLASH_DURATION_MS 220
#define BANNER_DURATION_MS 1800

static Window *s_window = NULL;
static Layer *s_view_layer = NULL;

static uint8_t s_preset = PRESET_ADAPTIVE_CRISP;
static bool s_flash_active = false;
static uint8_t s_countdown_sec = 0;
static char s_banner_text[44] = "";

static AppTimer *s_flash_timer = NULL;
static AppTimer *s_banner_timer = NULL;
static AppTimer *s_countdown_timer = NULL;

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

static const char *preset_name(uint8_t preset) {
  switch (preset) {
    case PRESET_TURBO_GRAY: return "Turbo Gray";
    case PRESET_SMOOTH_COLOR: return "Smooth Color";
    case PRESET_MAX_DETAIL: return "Max Detail";
    case PRESET_ADAPTIVE_CRISP:
    default: return "Adaptive Crisp";
  }
}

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

static void view_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);

  if (decoder_has_frame() && decoder_get_bitmap()) {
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
    graphics_draw_text(ctx, "SELECT: Snap | HOLD: 3s", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(8, bounds.size.h - 38, bounds.size.w - 16, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  // Countdown overlay
  if (s_countdown_sec > 0) {
    char num[4];
    snprintf(num, sizeof(num), "%u", (unsigned)s_countdown_sec);
    GRect box = GRect((bounds.size.w - 76) / 2, (bounds.size.h - 76) / 2, 76, 76);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, box, 12, GCornersAll);
    graphics_context_set_stroke_color(ctx, GColorRed);
    graphics_context_set_stroke_width(ctx, 3);
    graphics_draw_round_rect(ctx, box, 12);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, num, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD),
                       GRect(box.origin.x, box.origin.y + 12, box.size.w, 50),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }

  // Status / preset overlay banner at bottom
  if (s_banner_text[0] != '\0') {
    GRect pill = GRect(16, bounds.size.h - 34, bounds.size.w - 32, 24);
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
  if (s_countdown_timer) app_timer_cancel(s_countdown_timer);
  s_countdown_sec = 3;
  vibes_enqueue_custom_pattern(s_tick_vibe);
  if (s_view_layer) layer_mark_dirty(s_view_layer);
  s_countdown_timer = app_timer_register(1000, countdown_timer_cb, NULL);
}

static void cycle_preset(int8_t delta) {
  int16_t next = ((int16_t)s_preset + delta + 4) % 4;
  s_preset = (uint8_t)next;
  persist_write_int(PERSIST_KEY_PRESET, s_preset);
  comm_send_set_preset(s_preset);
  show_banner(preset_name(s_preset));
}

static void up_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  cycle_preset(-1);
}

static void down_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  cycle_preset(1);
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
  comm_send_stop();
  window_stack_pop_all(true);
}

static void click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_cb);
  window_long_click_subscribe(BUTTON_ID_SELECT, 550, select_long_click_cb, NULL);
  window_single_click_subscribe(BUTTON_ID_UP, up_click_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
}

static void on_frame_received(bool frame_ready) {
  (void)frame_ready;
  if (s_view_layer) {
    layer_mark_dirty(s_view_layer);
  }
}

static void on_status_received(uint8_t status, const char *text, bool is_shutter_ack) {
  if (is_shutter_ack) {
    if (status == STATUS_SNAPPED) {
      show_banner("Photo captured!");
    } else if (text && text[0] != '\0') {
      show_banner(text);
    }
  } else if (status == STATUS_SETUP_REQUIRED || status == STATUS_ERROR) {
    if (text && text[0] != '\0') {
      show_banner(text);
    }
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
