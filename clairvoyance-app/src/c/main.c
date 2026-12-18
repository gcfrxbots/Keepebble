#include <pebble.h>
#include "comm.h"
#include "compass_ui.h"
#include "poi_store.h"
#include "protocol.h"

static Window *s_window = NULL;
static Layer *s_canvas_layer = NULL;

static bool use_phone_heading(const ClairvoyanceState *st) {
  if (st->heading_mode == HEADING_PHONE && st->has_phone_heading) {
    return true;
  }
  if (st->heading_mode == HEADING_AUTO_CAR && st->speed_tier >= 2 && st->has_phone_heading) {
    return true;
  }
  return false;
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
  compass_ui_set_heading(true_deg, invalid);
}

static void on_phone_data_cb(void) {
  ClairvoyanceState *st = poi_store_get();
  if (use_phone_heading(st)) {
    compass_ui_set_heading(st->phone_heading_deg, false);
  }
  if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static void on_phone_heading_cb(uint16_t phone_heading_deg) {
  ClairvoyanceState *st = poi_store_get();
  if (use_phone_heading(st)) {
    compass_ui_set_heading(phone_heading_deg, false);
  }
}

static void select_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  vibes_short_pulse();
  comm_send_refresh();
}

static void back_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  comm_send_stop();
  window_stack_pop_all(true);
}

static void click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, compass_ui_draw);
  layer_add_child(root, s_canvas_layer);
  compass_ui_init(s_canvas_layer);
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

  compass_service_set_heading_filter(TRIG_MAX_ANGLE / 360);
  compass_service_subscribe(compass_heading_cb);

  s_window = window_create();
  window_set_background_color(s_window, GColorWhite);
  window_set_click_config_provider(s_window, click_config_provider);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
  comm_send_start();
}

static void deinit(void) {
  compass_service_unsubscribe();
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
