#include <pebble.h>
#include "comm.h"
#include "compass_menu.h"
#include "compass_ui.h"
#include "poi_store.h"
#include "protocol.h"

static Window *s_window = NULL;
static Layer *s_canvas_layer = NULL;

static const uint16_t k_range_steps[] = { 150, 400, 800, 1600, 3200, 6400, 12000 };
#define NUM_RANGE_STEPS ((int)(sizeof(k_range_steps) / sizeof(k_range_steps[0])))
static bool s_manual_zoom = false;
static time_t s_select_down_sec = 0;
static uint16_t s_select_down_ms = 0;
static int32_t s_raw_filt_tenth = 0;
static bool s_has_raw_filt = false;

static void trigger_soft_tick_vibe(void) {
  static const uint32_t segs[] = { 15 };
  vibes_enqueue_custom_pattern((VibePattern){ .durations = segs, .num_segments = 1 });
}

#if PBL_API_EXISTS(touch_service_subscribe)
#define TOUCH_DRAG_SLOP_PX 8
#define TOUCH_HOLD_DELAY_MS 140
static bool s_touch_active = false;
static bool s_touch_dragging = false;
static int16_t s_touch_start_x = 0;
static int16_t s_touch_start_y = 0;
static int16_t s_touch_prev_x = 0;
static AppTimer *s_touch_hold_timer = NULL;

static void cancel_touch_hold_timer(void) {
  if (s_touch_hold_timer) {
    app_timer_cancel(s_touch_hold_timer);
    s_touch_hold_timer = NULL;
  }
}

static void touch_hold_timer_cb(void *ctx) {
  (void)ctx;
  s_touch_hold_timer = NULL;
  if (!s_touch_active || s_touch_dragging) return;
  if (window_stack_get_top_window() != s_window) return;
  int16_t focused = compass_ui_get_focused_poi_index();
  if (focused >= 0) {
    const ClairvoyanceState *st = poi_store_get();
    if (focused < st->poi_count) {
      compass_ui_start_dest_hold((uint8_t)focused, st->pois[focused].is_destination);
    }
  }
}

static void compass_touch_handler(const TouchEvent *event, void *context) {
  (void)context;
  if (!event || !s_window || window_stack_get_top_window() != s_window) return;

  switch (event->type) {
    case TouchEvent_Touchdown: {
      cancel_touch_hold_timer();
      compass_ui_cancel_dest_hold();
      s_touch_active = false;
      s_touch_dragging = false;
      if (event->non_navigational) return;

      s_touch_active = true;
      s_touch_start_x = event->x;
      s_touch_start_y = event->y;
      s_touch_prev_x = event->x;

      if (compass_ui_get_focused_poi_index() >= 0) {
        s_touch_hold_timer = app_timer_register(TOUCH_HOLD_DELAY_MS, touch_hold_timer_cb, NULL);
      }
      break;
    }
    case TouchEvent_PositionUpdate: {
      if (!s_touch_active) return;
      int16_t dx_total = event->x - s_touch_start_x;
      int16_t dy_total = event->y - s_touch_start_y;
      int16_t abs_dx = (dx_total < 0) ? -dx_total : dx_total;
      int16_t abs_dy = (dy_total < 0) ? -dy_total : dy_total;

      if (!s_touch_dragging && (abs_dx >= TOUCH_DRAG_SLOP_PX || abs_dy >= TOUCH_DRAG_SLOP_PX)) {
        s_touch_dragging = true;
        cancel_touch_hold_timer();
        compass_ui_cancel_dest_hold();
        compass_ui_touch_pan_begin();
      }
      if (s_touch_dragging) {
        int16_t step_dx = event->x - s_touch_prev_x;
        s_touch_prev_x = event->x;
        if (step_dx != 0) {
          compass_ui_touch_pan_by(step_dx);
        }
      }
      break;
    }
    case TouchEvent_Liftoff:
    default: {
      bool was_active = s_touch_active;
      bool was_dragging = s_touch_dragging;
      s_touch_active = false;
      s_touch_dragging = false;
      cancel_touch_hold_timer();
      bool hold_completed = compass_ui_cancel_dest_hold();
      if (was_dragging) {
        compass_ui_touch_pan_end();
      } else if (was_active && !hold_completed && compass_ui_has_manual_offset()) {
        trigger_soft_tick_vibe();
        compass_ui_reset_manual_offset();
      }
      break;
    }
  }
}
#endif

static int find_range_index(uint16_t current_m) {
  int best_idx = 1;
  int32_t best_diff = 100000;
  for (int i = 0; i < NUM_RANGE_STEPS; i++) {
    int32_t d = (int32_t)k_range_steps[i] - (int32_t)current_m;
    if (d < 0) d = -d;
    if (d < best_diff) {
      best_diff = d;
      best_idx = i;
    }
  }
  return best_idx;
}

static bool use_phone_heading(const ClairvoyanceState *st) {
  return (st->heading_mode == HEADING_PHONE && st->has_phone_heading);
}

static void compass_heading_cb(CompassHeadingData heading) {
  ClairvoyanceState *st = poi_store_get();
  if (use_phone_heading(st)) {
    return;
  }

  // Pebble magnetic_heading is clockwise angle from Watch Top? No, it is counterclockwise
  // azimuth in TRIG_MAX_ANGLE: clockwise bearing = (360 - TRIGANGLE_TO_DEG(heading)) % 360.
  int32_t mag_deg = (360 - TRIGANGLE_TO_DEG(heading.magnetic_heading)) % 360;
  if (mag_deg < 0) mag_deg += 360;
  int32_t true_deg = (mag_deg + st->declination_deg) % 360;
  if (true_deg < 0) true_deg += 360;

  bool invalid = (heading.compass_status == CompassStatusDataInvalid);
  int32_t raw_tenth = true_deg * 10;
  if (!s_has_raw_filt) {
    s_raw_filt_tenth = raw_tenth;
    s_has_raw_filt = true;
  } else {
    int32_t diff = raw_tenth - s_raw_filt_tenth;
    if (diff > 1800) diff -= 3600;
    if (diff < -1800) diff += 3600;
    int32_t abs_diff = (diff < 0) ? -diff : diff;
    // Deeper tremor filter (1/8) for < 5 deg shakes, responsive (1/3) on deliberate turns
    int32_t step = (abs_diff >= 180) ? (diff / 3) : ((abs_diff >= 50) ? (diff / 4) : (diff / 8));
    if (step == 0 && diff != 0) step = (diff > 0) ? 1 : -1;
    s_raw_filt_tenth = (s_raw_filt_tenth + step) % 3600;
    if (s_raw_filt_tenth < 0) s_raw_filt_tenth += 3600;
  }
  compass_ui_set_heading(s_raw_filt_tenth, invalid);
}

static void on_phone_data_cb(void) {
  ClairvoyanceState *st = poi_store_get();
  light_enable(st->keep_backlight);
  if (!s_manual_zoom) {
    compass_ui_sync_range(st->range_m);
  }
  if (use_phone_heading(st)) {
    compass_ui_set_heading((int32_t)st->phone_heading_deg * 10, false);
  }
  if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static void on_phone_heading_cb(uint16_t phone_heading_deg) {
  ClairvoyanceState *st = poi_store_get();
  if (use_phone_heading(st)) {
    compass_ui_set_heading((int32_t)phone_heading_deg * 10, false);
  }
}

static void on_dest_confirmed_cb(uint8_t poi_idx) {
  comm_send_set_dest(poi_idx);
}

static void on_dest_canceled_cb(void) {
  comm_send_clear_dest();
}

static void on_menu_find_new_cb(void) {
  compass_ui_show_toast("Finding new POIs...");
  comm_send_find_new();
}

static void on_menu_refresh_cb(void) {
  compass_ui_show_toast("Refreshing map...");
  comm_send_refresh();
}

static void on_menu_save_parking_cb(void) {
  compass_ui_show_toast("Saving parking...");
  comm_send_save_parking();
}

static void on_menu_heading_mode_cb(uint8_t new_mode) {
  poi_store_set_heading_mode(new_mode);
  comm_send_set_heading_mode(new_mode);
}

static void on_menu_max_pois_cb(uint8_t new_max) {
  poi_store_set_max_pois(new_max);
  comm_send_set_max_pois(new_max);
}

static void select_down_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  time_ms(&s_select_down_sec, &s_select_down_ms);
  int16_t focused = compass_ui_get_focused_poi_index();
  if (focused >= 0) {
    const ClairvoyanceState *st = poi_store_get();
    if (focused < st->poi_count) {
      compass_ui_start_dest_hold((uint8_t)focused, st->pois[focused].is_destination);
    }
  }
}

static void select_up_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  bool completed = compass_ui_cancel_dest_hold();
  if (completed) {
    return;
  }
  time_t up_sec = 0;
  uint16_t up_ms = 0;
  time_ms(&up_sec, &up_ms);
  int32_t elapsed_ms = (int32_t)(up_sec - s_select_down_sec) * 1000 + ((int32_t)up_ms - (int32_t)s_select_down_ms);
  if (elapsed_ms < 450) {
    trigger_soft_tick_vibe();
    compass_ui_reset_manual_offset();
    compass_menu_show(on_menu_find_new_cb, on_menu_save_parking_cb,
                      on_menu_heading_mode_cb, on_menu_max_pois_cb,
                      on_menu_refresh_cb);
  }
}

static void up_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  int idx = find_range_index(compass_ui_get_target_range());
  if (idx + 1 < NUM_RANGE_STEPS) {
    idx++;
  }
  s_manual_zoom = true;
  uint16_t next_m = k_range_steps[idx];
  trigger_soft_tick_vibe();
  compass_ui_animate_range(next_m, 1);
  comm_send_set_range(next_m);
}

static void down_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  int idx = find_range_index(compass_ui_get_target_range());
  if (idx > 0) {
    idx--;
  }
  s_manual_zoom = true;
  uint16_t next_m = k_range_steps[idx];
  trigger_soft_tick_vibe();
  compass_ui_animate_range(next_m, -1);
  comm_send_set_range(next_m);
}

static void back_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  comm_send_stop();
  window_stack_pop_all(true);
}

static void click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_UP, up_click_cb);
  window_raw_click_subscribe(BUTTON_ID_SELECT, select_down_cb, select_up_cb, NULL);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, compass_ui_draw);
  layer_add_child(root, s_canvas_layer);
  compass_ui_init(s_canvas_layer);
  compass_ui_set_dest_callbacks(on_dest_confirmed_cb, on_dest_canceled_cb);
}

static void window_unload(Window *window) {
  (void)window;
  compass_ui_deinit();
  if (s_canvas_layer) {
    layer_destroy(s_canvas_layer);
    s_canvas_layer = NULL;
  }
}

static void init(void) {
  poi_store_init();
  comm_init();
  comm_set_callbacks(on_phone_data_cb, on_phone_heading_cb);

  compass_service_set_heading_filter(TRIG_MAX_ANGLE / 180);
  compass_service_subscribe(compass_heading_cb);
#if PBL_API_EXISTS(touch_service_subscribe)
  touch_service_subscribe(compass_touch_handler, NULL);
#endif

  s_window = window_create();
  window_set_background_color(s_window, GColorFromRGB(0xFF, 0xFF, 0xAA));
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
  light_enable(poi_store_get()->keep_backlight);
  comm_send_start();
}

static void deinit(void) {
  light_enable(false);
#if PBL_API_EXISTS(touch_service_subscribe)
  cancel_touch_hold_timer();
  touch_service_unsubscribe();
#endif
  compass_service_unsubscribe();
  compass_menu_deinit();
  comm_send_stop();
  comm_deinit();
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
