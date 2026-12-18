#include "compass_menu.h"
#include "poi_store.h"
#include "protocol.h"
#include <pebble.h>
#include <stdio.h>

#define EMERY_W 200
#define EMERY_H 228
#define NUM_ITEMS 4

static const uint8_t k_max_poi_steps[] = {
  6, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64
};
#define NUM_MAX_STEPS ((int)(sizeof(k_max_poi_steps) / sizeof(k_max_poi_steps[0])))

static Window *s_menu_win = NULL;
static Layer *s_menu_layer = NULL;
static CompassMenuFindNewCb s_find_new_cb = NULL;
static CompassMenuRefreshCb s_refresh_cb = NULL;
static CompassMenuSaveParkingCb s_save_parking_cb = NULL;
static CompassMenuMaxPoisCb s_max_pois_cb = NULL;

static int s_selected_idx = 0;
static bool s_editing_max = false;
static uint8_t s_pending_max = 24;

static void soft_tick_vibe(void) {
  static const uint32_t segs[] = { 15 };
  vibes_enqueue_custom_pattern((VibePattern){ .durations = segs, .num_segments = 1 });
}

static int find_max_step_idx(uint8_t val) {
  int best = 5;
  int best_diff = 999;
  for (int i = 0; i < NUM_MAX_STEPS; i++) {
    int d = (int)k_max_poi_steps[i] - (int)val;
    if (d < 0) d = -d;
    if (d < best_diff) {
      best_diff = d;
      best = i;
    }
  }
  return best;
}

static void draw_diamond(GContext *ctx, int16_t cx, int16_t cy, int16_t r, GColor fill) {
  GPoint pts[4] = {
    { 0, -r },
    { r, 0 },
    { 0, r },
    { -r, 0 },
  };
  GPathInfo info = { .num_points = 4, .points = pts };
  GPath *path = gpath_create(&info);
  if (path) {
    gpath_move_to(path, GPoint(cx, cy));
    graphics_context_set_fill_color(ctx, fill);
    gpath_draw_filled(ctx, path);
    gpath_destroy(path);
  }
}

static void draw_row_icon(GContext *ctx, int row_idx, int16_t cx, int16_t cy,
                          GColor fg, GColor accent) {
  if (row_idx == 0) {
    // 4-point compass star + cute sparkle dots ("Find New POIs")
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(cx, cy - 7), GPoint(cx, cy + 7));
    graphics_draw_line(ctx, GPoint(cx - 7, cy), GPoint(cx + 7, cy));
    draw_diamond(ctx, cx, cy, 4, accent);
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_rect(ctx, GRect(cx + 4, cy - 6, 2, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cx - 6, cy + 4, 2, 2), 0, GCornerNone);
  } else if (row_idx == 1) {
    // Circular refresh emblem ("Refresh")
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(cx, cy), 6);
    graphics_context_set_fill_color(ctx, accent);
    graphics_fill_rect(ctx, GRect(cx + 3, cy - 6, 5, 4), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_rect(ctx, GRect(cx + 3, cy - 7, 3, 3), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cx - 6, cy + 4, 3, 3), 0, GCornerNone);
  } else if (row_idx == 2) {
    // Cute mini car icon ("Save Parking")
    graphics_context_set_fill_color(ctx, accent);
    graphics_fill_rect(ctx, GRect(cx - 5, cy - 6, 10, 5), 2, GCornersTop);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, GRect(cx - 3, cy - 4, 6, 2), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_rect(ctx, GRect(cx - 8, cy - 1, 16, 6), 2, GCornersAll);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_circle(ctx, GPoint(cx - 4, cy + 5), 2);
    graphics_fill_circle(ctx, GPoint(cx + 4, cy + 5), 2);
  } else {
    // Three clustered Skyrim diamond pins ("Max POIs")
    draw_diamond(ctx, cx - 5, cy + 3, 4, fg);
    draw_diamond(ctx, cx + 5, cy + 3, 4, fg);
    draw_diamond(ctx, cx, cy - 3, 5, accent);
  }
}

static void menu_draw(Layer *layer, GContext *ctx) {
  (void)layer;
  GColor bg = GColorFromRGB(0xFF, 0xFF, 0xAA);
  GColor slate = GColorBlack;
  GColor gold = GColorFromRGB(0xAA, 0x55, 0x00);
  GColor crimson = GColorFromRGB(0xAA, 0x00, 0x00);
  GColor border_dim = GColorFromRGB(0xAA, 0xAA, 0x55);
  GColor sub_light = GColorFromRGB(0x55, 0x55, 0x55);
  GColor parchment_soft = GColorFromRGB(0xFF, 0xFF, 0xAA);

  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, GRect(0, 0, EMERY_W, EMERY_H), 0, GCornerNone);

  // Cute Skyrim-esque compact top banner
  graphics_context_set_fill_color(ctx, slate);
  graphics_fill_rect(ctx, GRect(0, 0, EMERY_W, 33), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, gold);
  graphics_fill_rect(ctx, GRect(0, 31, EMERY_W, 3), 0, GCornerNone);

  draw_diamond(ctx, 26, 16, 4, gold);
  draw_diamond(ctx, EMERY_W - 26, 16, 4, gold);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "COMPASS", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(34, 4, EMERY_W - 68, 22),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  static const char *titles[NUM_ITEMS] = {
    "Find New POIs",
    "Refresh",
    "Save Parking",
    "Max POIs",
  };
  static const char *subtitles[NUM_ITEMS] = {
    "New unseen places",
    "Reload nearby map",
    "Mark car right here",
    "Icon limit (6-64)",
  };

  uint8_t cur_max = s_editing_max ? s_pending_max : poi_store_get()->max_pois;

  for (int i = 0; i < NUM_ITEMS; i++) {
    int16_t x = 10;
    int16_t y = (int16_t)(40 + i * 44);
    int16_t w = EMERY_W - 20;
    int16_t h = 39;
    bool sel = (i == s_selected_idx);

    // Classic Pebble crisp drop-shadow under each rounded card
    graphics_context_set_fill_color(ctx, sel ? slate : border_dim);
    graphics_fill_rect(ctx, GRect(x + 2, y + 2, w, h), 6, GCornersAll);

    GColor card_bg = sel ? ((s_editing_max && i == 3) ? slate : crimson) : GColorWhite;
    graphics_context_set_fill_color(ctx, card_bg);
    graphics_fill_rect(ctx, GRect(x, y, w, h), 6, GCornersAll);

    graphics_context_set_stroke_color(ctx, sel ? ((s_editing_max && i == 3) ? gold : slate) : border_dim);
    graphics_context_set_stroke_width(ctx, sel ? 2 : 1);
    graphics_draw_round_rect(ctx, GRect(x, y, w, h), 6);

    // Left icon medallion
    GColor badge_bg = sel ? GColorWhite : parchment_soft;
    graphics_context_set_fill_color(ctx, badge_bg);
    graphics_fill_rect(ctx, GRect(x + 8, y + 6, 26, 26), 5, GCornersAll);
    graphics_context_set_stroke_color(ctx, sel ? slate : border_dim);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, GRect(x + 8, y + 6, 26, 26), 5);
    draw_row_icon(ctx, i, x + 21, y + 19, sel ? crimson : slate, sel ? gold : crimson);

    int16_t text_w = (i == 3) ? 88 : (w - 48);
    graphics_context_set_text_color(ctx, sel ? GColorWhite : slate);
    graphics_draw_text(ctx, titles[i], fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(x + 40, y + 1, text_w, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

    graphics_context_set_text_color(ctx, sel ? parchment_soft : sub_light);
    int16_t sub_w = (i == 3) ? (s_editing_max ? (w - 98) : (w - 86)) : (w - 46);
    graphics_draw_text(ctx, (sel && s_editing_max && i == 3) ? "Up/Dn: adjust" : subtitles[i],
                       fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(x + 40, y + 20, sub_w, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

    if (i == 3) {
      char pill_buf[16];
      if (s_editing_max) {
        snprintf(pill_buf, sizeof(pill_buf), "<%u>", (unsigned)cur_max);
      } else {
        snprintf(pill_buf, sizeof(pill_buf), "%u", (unsigned)cur_max);
      }
      int16_t pw = s_editing_max ? 48 : 34;
      int16_t px = x + w - pw - 8;
      int16_t py = y + 8;
      graphics_context_set_fill_color(ctx, (sel && s_editing_max) ? crimson : (sel ? GColorWhite : parchment_soft));
      graphics_fill_rect(ctx, GRect(px, py, pw, 23), 5, GCornersAll);
      graphics_context_set_stroke_color(ctx, (sel && s_editing_max) ? gold : (sel ? slate : border_dim));
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_round_rect(ctx, GRect(px, py, pw, 23), 5);
      graphics_context_set_text_color(ctx, (sel && s_editing_max) ? GColorWhite : slate);
      graphics_draw_text(ctx, pill_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                         GRect(px, py, pw, 22),
                         GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    }
  }

  // Bottom ornate Skyrim divider rule matching compass screen
  graphics_context_set_stroke_color(ctx, border_dim);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(14, EMERY_H - 7), GPoint((EMERY_W / 2) - 8, EMERY_H - 7));
  graphics_draw_line(ctx, GPoint((EMERY_W / 2) + 8, EMERY_H - 7), GPoint(EMERY_W - 14, EMERY_H - 7));
  draw_diamond(ctx, EMERY_W / 2, EMERY_H - 7, 3, gold);
}

static void menu_up_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  soft_tick_vibe();
  if (s_editing_max) {
    int idx = find_max_step_idx(s_pending_max);
    if (idx + 1 < NUM_MAX_STEPS) {
      s_pending_max = k_max_poi_steps[idx + 1];
    }
  } else {
    s_selected_idx = (s_selected_idx + NUM_ITEMS - 1) % NUM_ITEMS;
  }
  if (s_menu_layer) layer_mark_dirty(s_menu_layer);
}

static void menu_down_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  soft_tick_vibe();
  if (s_editing_max) {
    int idx = find_max_step_idx(s_pending_max);
    if (idx > 0) {
      s_pending_max = k_max_poi_steps[idx - 1];
    }
  } else {
    s_selected_idx = (s_selected_idx + 1) % NUM_ITEMS;
  }
  if (s_menu_layer) layer_mark_dirty(s_menu_layer);
}

static void menu_select_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  soft_tick_vibe();
  if (s_selected_idx == 3) {
    if (!s_editing_max) {
      s_editing_max = true;
      s_pending_max = poi_store_get()->max_pois;
      if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    } else {
      uint8_t chosen = s_pending_max;
      s_editing_max = false;
      poi_store_set_max_pois(chosen);
      if (s_max_pois_cb) s_max_pois_cb(chosen);
      if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    }
    return;
  }

  int action_idx = s_selected_idx;
  if (s_menu_win) {
    window_stack_remove(s_menu_win, true);
  }
  if (action_idx == 0) {
    if (s_find_new_cb) s_find_new_cb();
  } else if (action_idx == 1) {
    if (s_refresh_cb) s_refresh_cb();
  } else if (action_idx == 2) {
    if (s_save_parking_cb) s_save_parking_cb();
  }
}

static void menu_back_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  if (s_editing_max) {
    uint8_t chosen = s_pending_max;
    s_editing_max = false;
    poi_store_set_max_pois(chosen);
    if (s_max_pois_cb) s_max_pois_cb(chosen);
    if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    return;
  }
  if (s_menu_win) {
    window_stack_remove(s_menu_win, true);
  }
}

static void menu_click_config(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_UP, menu_up_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, menu_down_cb);
  window_single_click_subscribe(BUTTON_ID_SELECT, menu_select_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, menu_back_cb);
}

static void menu_win_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_menu_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_menu_layer, menu_draw);
  layer_add_child(root, s_menu_layer);
}

static void menu_win_unload(Window *window) {
  (void)window;
  if (s_menu_layer) {
    layer_destroy(s_menu_layer);
    s_menu_layer = NULL;
  }
  if (s_menu_win) {
    window_destroy(s_menu_win);
    s_menu_win = NULL;
  }
  s_editing_max = false;
}

void compass_menu_show(CompassMenuFindNewCb find_new_cb,
                       CompassMenuRefreshCb refresh_cb,
                       CompassMenuSaveParkingCb save_parking_cb,
                       CompassMenuMaxPoisCb max_pois_cb) {
  s_find_new_cb = find_new_cb;
  s_refresh_cb = refresh_cb;
  s_save_parking_cb = save_parking_cb;
  s_max_pois_cb = max_pois_cb;
  if (s_menu_win) {
    if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    return;
  }
  s_editing_max = false;
  s_selected_idx = 0;
  s_pending_max = poi_store_get()->max_pois;

  s_menu_win = window_create();
  window_set_background_color(s_menu_win, GColorFromRGB(0xFF, 0xFF, 0xAA));
  window_set_click_config_provider(s_menu_win, menu_click_config);
  window_set_window_handlers(s_menu_win, (WindowHandlers){
    .load = menu_win_load,
    .unload = menu_win_unload,
  });
  window_stack_push(s_menu_win, true);
}

void compass_menu_deinit(void) {
  if (s_menu_win) {
    window_stack_remove(s_menu_win, false);
  }
  s_find_new_cb = NULL;
  s_refresh_cb = NULL;
  s_save_parking_cb = NULL;
  s_max_pois_cb = NULL;
}
