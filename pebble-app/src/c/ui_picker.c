#include "ui_picker.h"
#include "comm.h"
#include "palette.h"
#include "protocol.h"
#include "store.h"
#include "ui_header.h"
#include "ui_list.h"
#include <pebble.h>
#include <stdio.h>

#define REFRESH_SPIN_INTERVAL_MS 80
#define REFRESH_SPIN_MIN_STEPS 12
#define PICKER_DRAG_SLOP_PX 10

static Window *s_picker_window = NULL;
static Layer *s_header_layer = NULL;
static Layer *s_bg_layer = NULL;
static MenuLayer *s_menu_layer = NULL;
static AppTimer *s_spin_timer = NULL;
static uint8_t s_spin_step = 0;
static uint8_t s_spin_min_steps = 0;

#if PBL_API_EXISTS(touch_service_subscribe)
static bool s_touch_active = false;
static bool s_touch_dragging = false;
static bool s_touch_has_row = false;
static uint16_t s_touch_row_idx = 0;
static int16_t s_touch_start_x = 0;
static int16_t s_touch_start_y = 0;
static int16_t s_touch_start_offset_y = 0;
static int16_t s_touch_min_offset_y = 0;
static int16_t s_touch_last_offset_y = 0;
static int16_t s_touch_prev_y = 0;
static int32_t s_touch_prev_ms = 0;
static int32_t s_touch_vel_px_s = 0;
#endif

static void header_update_proc(Layer *layer, GContext *ctx) {
  KeepStore *store = store_get();
  GRect bounds = layer_get_bounds(layer);

  char badge[10];
  if (store->sync_status == STATUS_AUTH_REQUIRED) {
    snprintf(badge, sizeof(badge), "!");
  } else {
    snprintf(badge, sizeof(badge), "%u", (unsigned)store->list_count);
  }

  ui_header_draw(ctx, bounds,
                 PBL_IF_COLOR_ELSE(GColorYellow, GColorBlack),
                 PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite),
                 "Your Lists", badge);
}

static void bg_update_proc(Layer *layer, GContext *ctx) {
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorPastelYellow, GColorWhite));
  graphics_fill_rect(ctx, layer_get_bounds(layer), 0, GCornerNone);
}

static bool is_refresh_row(uint16_t row, const KeepStore *store) {
  uint16_t refresh_idx = (store->list_count > 0) ? store->list_count : 1;
  return row == refresh_idx;
}

static uint16_t picker_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  KeepStore *store = store_get();
  return (store->list_count > 0) ? (store->list_count + 1) : 2;
}

static int16_t picker_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  (void)cell_index;
  (void)context;
  return (PBL_DISPLAY_WIDTH >= 200) ? 44 : 38;
}

static void picker_draw_background(GContext *ctx, const Layer *bg_layer, bool highlight,
                                   void *context) {
  (void)context;
  if (highlight) {
    graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack));
    graphics_fill_rect(ctx, layer_get_bounds(bg_layer), 0, GCornerNone);
  }
}

static void refresh_spin_timer_cb(void *context) {
  (void)context;
  s_spin_timer = NULL;
  if (s_spin_min_steps > 0) {
    s_spin_min_steps--;
  }
  if (s_spin_min_steps == 0 && !ui_header_is_animating()) {
    s_spin_step = 0;
    if (s_menu_layer) {
      layer_mark_dirty(menu_layer_get_layer(s_menu_layer));
    }
    return;
  }
  s_spin_step = (s_spin_step + 1) & 0x07;
  if (s_menu_layer) {
    layer_mark_dirty(menu_layer_get_layer(s_menu_layer));
  }
  s_spin_timer = app_timer_register(REFRESH_SPIN_INTERVAL_MS, refresh_spin_timer_cb, NULL);
}

static void draw_refresh_glyph(GContext *ctx, GPoint center, bool selected, uint8_t spin_step) {
#ifdef PBL_COLOR
  GColor fg = selected ? GColorYellow : GColorBlack;
#else
  GColor fg = selected ? GColorWhite : GColorBlack;
#endif
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 2);

  int32_t base_angle = ((int32_t)(spin_step & 0x07) * TRIG_MAX_ANGLE) / 8;
  int32_t start_angle = base_angle + DEG_TO_TRIGANGLE(35);
  int32_t end_angle = start_angle + DEG_TO_TRIGANGLE(270);
  graphics_draw_arc(ctx, GRect(center.x - 6, center.y - 6, 13, 13),
                    GOvalScaleModeFitCircle, start_angle, end_angle);

  int16_t tip_x = center.x + (int16_t)((sin_lookup(end_angle) * 6) / TRIG_MAX_RATIO);
  int16_t tip_y = center.y - (int16_t)((cos_lookup(end_angle) * 6) / TRIG_MAX_RATIO);
  int32_t b1 = end_angle - DEG_TO_TRIGANGLE(135);
  int32_t b2 = end_angle - DEG_TO_TRIGANGLE(45);
  int16_t b1x = tip_x + (int16_t)((sin_lookup(b1) * 4) / TRIG_MAX_RATIO);
  int16_t b1y = tip_y - (int16_t)((cos_lookup(b1) * 4) / TRIG_MAX_RATIO);
  int16_t b2x = tip_x + (int16_t)((sin_lookup(b2) * 4) / TRIG_MAX_RATIO);
  int16_t b2y = tip_y - (int16_t)((cos_lookup(b2) * 4) / TRIG_MAX_RATIO);
  graphics_draw_line(ctx, GPoint(tip_x, tip_y), GPoint(b1x, b1y));
  graphics_draw_line(ctx, GPoint(tip_x, tip_y), GPoint(b2x, b2y));
}

static void picker_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                            void *context) {
  (void)context;
  KeepStore *store = store_get();
  GRect bounds = layer_get_bounds(cell_layer);
  bool selected = menu_cell_layer_is_highlighted(cell_layer);
  int16_t cy = bounds.size.h / 2;

  if (is_refresh_row(cell_index->row, store)) {
    draw_refresh_glyph(ctx, GPoint(18, cy), selected, s_spin_step);
    graphics_context_set_text_color(ctx, selected ? GColorWhite : GColorBlack);
    graphics_draw_text(ctx, "Refresh", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(34, cy - 12, bounds.size.w - 46, 24),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    return;
  }

  if (store->list_count == 0) {
    const char *msg = (store->sync_status == STATUS_SYNCING) ? "Syncing Keep..." : "No lists synced yet";
    graphics_context_set_text_color(
        ctx, selected ? GColorWhite : PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
    graphics_draw_text(ctx, msg,
                       fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(12, cy - 12, bounds.size.w - 24, 24),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    return;
  }

  KeepListMeta *meta = &store->lists[cell_index->row];

  // Colored Keep swatch dot
  GColor swatch = palette_swatch_color(meta->color_id);
  graphics_context_set_fill_color(ctx, swatch);
  graphics_fill_circle(ctx, GPoint(18, cy), 7);
  graphics_context_set_stroke_color(ctx, selected ? GColorWhite : GColorBlack);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, GPoint(18, cy), 7);

  // Unchecked count pill on right
  char count_buf[8];
  snprintf(count_buf, sizeof(count_buf), "%u", (unsigned)meta->unchecked_count);
  GRect pill = GRect(bounds.size.w - 36, cy - 10, 26, 20);
#ifdef PBL_COLOR
  if (selected) {
    graphics_context_set_fill_color(ctx, GColorYellow);
    graphics_fill_rect(ctx, pill, 6, GCornersAll);
    graphics_context_set_text_color(ctx, GColorBlack);
  } else {
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_round_rect(ctx, pill, 6);
    graphics_context_set_text_color(ctx, GColorBlack);
  }
#else
  graphics_context_set_fill_color(ctx, selected ? GColorWhite : GColorBlack);
  graphics_fill_rect(ctx, pill, 5, GCornersAll);
  graphics_context_set_text_color(ctx, selected ? GColorBlack : GColorWhite);
#endif
  graphics_draw_text(ctx, count_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pill.origin.x, pill.origin.y + 1, pill.size.w, pill.size.h),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // Uniform list title font & size
  graphics_context_set_text_color(ctx, selected ? GColorWhite : GColorBlack);
  graphics_draw_text(ctx, meta->title, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(34, cy - 12, bounds.size.w - 76, 24),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static void trigger_manual_refresh(KeepStore *store) {
  store_set_status(STATUS_SYNCING, "Syncing...");
  ui_header_start_manual_sync_anim();
  s_spin_min_steps = REFRESH_SPIN_MIN_STEPS;
  s_spin_step = 1;
  if (!s_spin_timer) {
    s_spin_timer = app_timer_register(REFRESH_SPIN_INTERVAL_MS, refresh_spin_timer_cb, NULL);
  }
  comm_send_refresh(store->active_list_hash);
  vibes_short_pulse();
  ui_picker_refresh();
}

static void activate_picker_row(uint16_t row) {
  KeepStore *store = store_get();

  if (is_refresh_row(row, store) || store->list_count == 0) {
    trigger_manual_refresh(store);
    return;
  }

  if (row >= store->list_count) return;

  uint8_t idx = (uint8_t)row;
  uint32_t hash = store->lists[idx].hash;
  store_select_list_optimistic(idx);
  comm_send_select_list(idx, hash);
  ui_list_push(true);
}

static void picker_select_cb(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  (void)context;
  if (!cell_index) return;
  activate_picker_row(cell_index->row);
}

#if PBL_API_EXISTS(touch_service_subscribe)
static int32_t picker_now_ms(void) {
  time_t s = 0;
  uint16_t ms = 0;
  time_ms(&s, &ms);
  return ((int32_t)(s & 0xFFFFF) * 1000) + (int32_t)ms;
}

static void picker_touch_handler(const TouchEvent *event, void *context) {
  (void)context;
  if (!event || !s_menu_layer) return;

  switch (event->type) {
    case TouchEvent_Touchdown: {
      s_touch_active = false;
      s_touch_dragging = false;
      s_touch_has_row = false;

      if (event->non_navigational) return;
      int16_t hdr_h = ui_header_height();
      if (event->y < hdr_h) return;

      ScrollLayer *sl = menu_layer_get_scroll_layer(s_menu_layer);
      GRect bounds = layer_get_bounds(menu_layer_get_layer(s_menu_layer));
      int16_t total_h = (int16_t)(picker_num_rows(s_menu_layer, 0, NULL) *
                                  picker_cell_height(s_menu_layer, NULL, NULL));
      s_touch_min_offset_y = (total_h > bounds.size.h) ? (bounds.size.h - total_h) : 0;

      s_touch_start_x = event->x;
      s_touch_start_y = event->y;
      s_touch_start_offset_y = scroll_layer_get_content_offset(sl).y;
      s_touch_last_offset_y = s_touch_start_offset_y;
      s_touch_prev_y = event->y;
      s_touch_prev_ms = picker_now_ms();
      s_touch_vel_px_s = 0;

      int16_t content_y = (event->y - hdr_h) - s_touch_start_offset_y;
      int16_t cell_h = picker_cell_height(s_menu_layer, NULL, NULL);
      uint16_t row_count = picker_num_rows(s_menu_layer, 0, NULL);
      if (content_y >= 0 && cell_h > 0) {
        uint16_t hit_row = (uint16_t)(content_y / cell_h);
        if (hit_row < row_count) {
          s_touch_has_row = true;
          s_touch_row_idx = hit_row;
        }
      }
      s_touch_active = true;
      break;
    }
    case TouchEvent_PositionUpdate: {
      if (!s_touch_active) return;
      int32_t now_ms = picker_now_ms();
      int32_t dt = now_ms - s_touch_prev_ms;
      if (dt >= 8 && dt <= 200) {
        int32_t inst_vel = ((int32_t)(event->y - s_touch_prev_y) * 1000) / dt;
        s_touch_vel_px_s = (s_touch_vel_px_s + (inst_vel * 2)) / 3;
      }
      s_touch_prev_y = event->y;
      s_touch_prev_ms = now_ms;

      int16_t dx = event->x - s_touch_start_x;
      int16_t dy = event->y - s_touch_start_y;
      int16_t abs_dx = dx < 0 ? -dx : dx;
      int16_t abs_dy = dy < 0 ? -dy : dy;

      if (!s_touch_dragging && (abs_dx >= PICKER_DRAG_SLOP_PX || abs_dy >= PICKER_DRAG_SLOP_PX)) {
        s_touch_dragging = true;
      }
      if (s_touch_dragging) {
        int16_t new_y = s_touch_start_offset_y + dy;
        if (new_y > 0) new_y = 0;
        if (new_y < s_touch_min_offset_y) new_y = s_touch_min_offset_y;
        if (new_y != s_touch_last_offset_y) {
          s_touch_last_offset_y = new_y;
          ScrollLayer *sl = menu_layer_get_scroll_layer(s_menu_layer);
          scroll_layer_set_content_offset(sl, GPoint(0, new_y), false);
        }
      }
      break;
    }
    case TouchEvent_Liftoff: {
      bool should_activate = (s_touch_active && !s_touch_dragging && s_touch_has_row);
      bool was_dragging = (s_touch_active && s_touch_dragging);
      uint16_t tapped_row = s_touch_row_idx;
      s_touch_active = false;
      s_touch_dragging = false;
      s_touch_has_row = false;

      if (was_dragging && s_menu_layer) {
        int32_t abs_vel = s_touch_vel_px_s < 0 ? -s_touch_vel_px_s : s_touch_vel_px_s;
        if ((picker_now_ms() - s_touch_prev_ms) < 120 && abs_vel >= 120) {
          int32_t glide_dy = (s_touch_vel_px_s * 220) / 1000;
          if (glide_dy > 260) glide_dy = 260;
          if (glide_dy < -260) glide_dy = -260;
          int16_t target_y = (int16_t)(s_touch_last_offset_y + glide_dy);
          if (target_y > 0) target_y = 0;
          if (target_y < s_touch_min_offset_y) target_y = s_touch_min_offset_y;
          if (target_y != s_touch_last_offset_y) {
            ScrollLayer *sl = menu_layer_get_scroll_layer(s_menu_layer);
            scroll_layer_set_content_offset(sl, GPoint(0, target_y), true);
          }
        }
      } else if (should_activate && s_menu_layer) {
        menu_layer_set_selected_index(s_menu_layer, MenuIndex(0, tapped_row),
                                      MenuRowAlignNone, false);
        activate_picker_row(tapped_row);
      }
      break;
    }
    default:
      s_touch_active = false;
      s_touch_dragging = false;
      s_touch_has_row = false;
      break;
  }
}

static void picker_reset_and_unsubscribe_touch(void) {
  s_touch_active = false;
  s_touch_dragging = false;
  s_touch_has_row = false;
  touch_service_unsubscribe();
}
#endif

static void picker_sync_selection(void) {
  if (!s_menu_layer) return;
  KeepStore *store = store_get();
  if (store->list_count == 0) {
    menu_layer_set_selected_index(s_menu_layer, MenuIndex(0, 0), MenuRowAlignTop, false);
    return;
  }
  for (uint8_t i = 0; i < store->list_count; i++) {
    if (store->lists[i].hash == store->active_list_hash) {
      menu_layer_set_selected_index(s_menu_layer, MenuIndex(0, i), MenuRowAlignCenter, false);
      return;
    }
  }
  menu_layer_set_selected_index(s_menu_layer, MenuIndex(0, 0), MenuRowAlignTop, false);
}

static void picker_window_load(Window *window) {
  window_set_background_color(window, GColorWhite);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  int16_t hdr_h = ui_header_height();

  s_header_layer = layer_create(GRect(0, 0, bounds.size.w, hdr_h));
  layer_set_update_proc(s_header_layer, header_update_proc);
  layer_add_child(root, s_header_layer);
  ui_header_register_layer(s_header_layer);

  s_bg_layer = layer_create(GRect(0, hdr_h, bounds.size.w, bounds.size.h - hdr_h));
  layer_set_update_proc(s_bg_layer, bg_update_proc);
  layer_add_child(root, s_bg_layer);

  s_menu_layer = menu_layer_create(GRect(0, hdr_h, bounds.size.w, bounds.size.h - hdr_h));
  menu_layer_set_callbacks(s_menu_layer, NULL, (MenuLayerCallbacks){
    .get_num_rows = picker_num_rows,
    .get_cell_height = picker_cell_height,
    .draw_row = picker_draw_row,
    .select_click = picker_select_cb,
    .draw_background = picker_draw_background,
  });
#ifdef PBL_COLOR
  menu_layer_set_normal_colors(s_menu_layer, GColorClear, GColorBlack);
  menu_layer_set_highlight_colors(s_menu_layer, GColorOxfordBlue, GColorWhite);
#else
  menu_layer_set_normal_colors(s_menu_layer, GColorClear, GColorBlack);
  menu_layer_set_highlight_colors(s_menu_layer, GColorBlack, GColorWhite);
#endif
  menu_layer_set_click_config_onto_window(s_menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(s_menu_layer));

  picker_sync_selection();
  ui_header_update_sync_anim();
}

static void picker_window_appear(Window *window) {
  (void)window;
  ui_picker_refresh();
  picker_sync_selection();
#if PBL_API_EXISTS(touch_service_subscribe)
  touch_service_subscribe(picker_touch_handler, NULL);
#endif
}

static void picker_window_disappear(Window *window) {
  (void)window;
#if PBL_API_EXISTS(touch_service_subscribe)
  picker_reset_and_unsubscribe_touch();
#endif
}

static void picker_window_unload(Window *window) {
  (void)window;
#if PBL_API_EXISTS(touch_service_subscribe)
  picker_reset_and_unsubscribe_touch();
#endif
  if (s_spin_timer) {
    app_timer_cancel(s_spin_timer);
    s_spin_timer = NULL;
  }
  s_spin_step = 0;
  s_spin_min_steps = 0;
  ui_header_unregister_layer(s_header_layer);
  menu_layer_destroy(s_menu_layer);
  s_menu_layer = NULL;
  layer_destroy(s_bg_layer);
  s_bg_layer = NULL;
  layer_destroy(s_header_layer);
  s_header_layer = NULL;
}

void ui_picker_init(void) {
  if (s_picker_window) return;
  s_picker_window = window_create();
#if PBL_API_EXISTS(window_set_touch_bridge_disabled)
  window_set_touch_bridge_disabled(s_picker_window, true);
#endif
  window_set_window_handlers(s_picker_window, (WindowHandlers){
    .load = picker_window_load,
    .appear = picker_window_appear,
    .disappear = picker_window_disappear,
    .unload = picker_window_unload,
  });
  window_stack_push(s_picker_window, false);
}

void ui_picker_deinit(void) {
  if (s_picker_window) {
    window_destroy(s_picker_window);
    s_picker_window = NULL;
  }
}

void ui_picker_refresh(void) {
  ui_header_update_sync_anim();
  if (s_menu_layer) {
    menu_layer_reload_data(s_menu_layer);
  }
}
