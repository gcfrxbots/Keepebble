#include "compass_menu.h"
#include "poi_store.h"
#include "protocol.h"
#include <pebble.h>
#include <stdio.h>

#define EMERY_W      200
#define EMERY_H      228
#define NUM_ITEMS    5

#define VIEW_TOP     36
#define VIEW_BOTTOM  216
#define VIEW_H       (VIEW_BOTTOM - VIEW_TOP)   // 180
#define CARD_X       10
#define CARD_W       174
#define CARD_H       44
#define CARD_STRIDE  50
#define CONTENT_PAD  6
#define CONTENT_H    (NUM_ITEMS * CARD_STRIDE - (CARD_STRIDE - CARD_H) + CONTENT_PAD * 2) // 256
#define MAX_SCROLL   (CONTENT_H - VIEW_H)       // 76

static const uint8_t k_max_poi_steps[] = {
  6, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64
};
#define NUM_MAX_STEPS ((int)(sizeof(k_max_poi_steps) / sizeof(k_max_poi_steps[0])))

static Window *s_menu_win = NULL;
static Layer *s_menu_layer = NULL;
static AppTimer *s_scroll_timer = NULL;

static CompassMenuFindNewCb s_find_new_cb = NULL;
static CompassMenuSaveParkingCb s_save_parking_cb = NULL;
static CompassMenuHeadingModeCb s_heading_mode_cb = NULL;
static CompassMenuMaxPoisCb s_max_pois_cb = NULL;
static CompassMenuRefreshCb s_refresh_cb = NULL;

static int s_selected_idx = 0;
static bool s_editing_max = false;
static uint8_t s_pending_max = 24;
static int16_t s_scroll_y = 0;
static int16_t s_target_scroll_y = 0;

static void soft_tick_vibe(void) {
  static const uint32_t segs[] = { 15 };
  vibes_enqueue_custom_pattern((VibePattern){ .durations = segs, .num_segments = 1 });
}

static void cancel_scroll_timer(void) {
  if (s_scroll_timer) {
    app_timer_cancel(s_scroll_timer);
    s_scroll_timer = NULL;
  }
}

static void scroll_timer_cb(void *ctx) {
  (void)ctx;
  s_scroll_timer = NULL;
  int16_t diff = (int16_t)(s_target_scroll_y - s_scroll_y);
  if (diff >= -2 && diff <= 2) {
    s_scroll_y = s_target_scroll_y;
  } else {
    int16_t step = (int16_t)(diff / 2);
    if (step == 0) step = (diff > 0) ? 2 : -2;
    s_scroll_y = (int16_t)(s_scroll_y + step);
    s_scroll_timer = app_timer_register(30, scroll_timer_cb, NULL);
  }
  if (s_menu_layer) layer_mark_dirty(s_menu_layer);
}

static void ensure_selected_visible(bool animate) {
  int16_t card_top = (int16_t)(CONTENT_PAD + s_selected_idx * CARD_STRIDE);
  int16_t card_bot = (int16_t)(card_top + CARD_H + 2);
  int16_t next = s_target_scroll_y;

  if (card_top - CONTENT_PAD < next) {
    next = (int16_t)(card_top - CONTENT_PAD);
  } else if (card_bot + CONTENT_PAD > next + VIEW_H) {
    next = (int16_t)(card_bot + CONTENT_PAD - VIEW_H);
  }
  if (next < 0) next = 0;
  if (next > MAX_SCROLL) next = MAX_SCROLL;
  s_target_scroll_y = next;

  if (!animate) {
    cancel_scroll_timer();
    s_scroll_y = next;
    return;
  }
  if (s_scroll_y != s_target_scroll_y && !s_scroll_timer) {
    s_scroll_timer = app_timer_register(30, scroll_timer_cb, NULL);
  }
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
    // 4-point compass star + sparkle dots ("Find New POIs")
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(cx, cy - 8), GPoint(cx, cy + 8));
    graphics_draw_line(ctx, GPoint(cx - 8, cy), GPoint(cx + 8, cy));
    draw_diamond(ctx, cx, cy, 4, accent);
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_rect(ctx, GRect(cx + 5, cy - 7, 2, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cx - 7, cy + 5, 2, 2), 0, GCornerNone);
  } else if (row_idx == 1) {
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
  } else if (row_idx == 2) {
    // Classic compass dial + N/S needle ("Compass")
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(cx, cy), 8);
    draw_diamond(ctx, cx, cy - 3, 3, accent);
    draw_diamond(ctx, cx, cy + 3, 3, fg);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, GRect(cx - 1, cy - 1, 2, 2), 0, GCornerNone);
  } else if (row_idx == 3) {
    // Three clustered Skyrim diamond pins ("Max POIs")
    draw_diamond(ctx, cx - 5, cy + 3, 4, fg);
    draw_diamond(ctx, cx + 5, cy + 3, 4, fg);
    draw_diamond(ctx, cx, cy - 3, 5, accent);
  } else {
    // Circular refresh emblem ("Refresh")
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(cx, cy), 6);
    graphics_context_set_fill_color(ctx, accent);
    graphics_fill_rect(ctx, GRect(cx + 3, cy - 7, 5, 4), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_rect(ctx, GRect(cx + 4, cy - 8, 3, 3), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cx - 7, cy + 4, 3, 3), 0, GCornerNone);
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

  static const char *titles[NUM_ITEMS] = {
    "Find New POIs",
    "Save Parking",
    "Compass",
    "Max POIs",
    "Refresh",
  };
  static const char *subtitles[NUM_ITEMS] = {
    "New unseen places",
    "Mark car right here",
    "Heading mode",
    "Icon limit (6-64)",
    "Reload nearby map",
  };

  ClairvoyanceState *st = poi_store_get();
  uint8_t cur_max = s_editing_max ? s_pending_max : st->max_pois;
  bool is_phone_mode = (st->heading_mode == HEADING_PHONE);

  // 1) Draw scrolled cards inside the viewport first
  for (int i = 0; i < NUM_ITEMS; i++) {
    int16_t x = CARD_X;
    int16_t y = (int16_t)(VIEW_TOP + CONTENT_PAD + i * CARD_STRIDE - s_scroll_y);
    int16_t w = CARD_W;
    int16_t h = CARD_H;
    if (y + h + 2 < VIEW_TOP || y > VIEW_BOTTOM) continue;

    bool sel = (i == s_selected_idx);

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
    graphics_fill_rect(ctx, GRect(x + 7, y + 8, 28, 28), 5, GCornersAll);
    graphics_context_set_stroke_color(ctx, sel ? slate : border_dim);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, GRect(x + 7, y + 8, 28, 28), 5);
    draw_row_icon(ctx, i, x + 21, y + 22, sel ? crimson : slate, sel ? gold : crimson);

    int16_t right_pill_w = 0;
    if (i == 2) {
      right_pill_w = 50;
    } else if (i == 3) {
      right_pill_w = s_editing_max ? 48 : 34;
    }
    int16_t text_w = (right_pill_w > 0) ? (w - 44 - right_pill_w - 6) : (w - 46);

    graphics_context_set_text_color(ctx, sel ? GColorWhite : slate);
    graphics_draw_text(ctx, titles[i], fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(x + 40, y + 3, text_w, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

    graphics_context_set_text_color(ctx, sel ? parchment_soft : sub_light);
    const char *sub_text = (sel && s_editing_max && i == 3) ? "Up/Dn: adjust" : subtitles[i];
    graphics_draw_text(ctx, sub_text, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(x + 40, y + 23, text_w + 4, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

    if (i == 2) {
      int16_t pw = 48;
      int16_t px = x + w - pw - 6;
      int16_t py = y + 10;
      graphics_context_set_fill_color(ctx, sel ? GColorWhite : parchment_soft);
      graphics_fill_rect(ctx, GRect(px, py, pw, 24), 5, GCornersAll);
      graphics_context_set_stroke_color(ctx, sel ? slate : border_dim);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_round_rect(ctx, GRect(px, py, pw, 24), 5);
      graphics_context_set_text_color(ctx, is_phone_mode ? crimson : slate);
      graphics_draw_text(ctx, is_phone_mode ? "Phone" : "Watch",
                         fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(px, py + 3, pw, 18),
                         GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    } else if (i == 3) {
      char pill_buf[16];
      if (s_editing_max) {
        snprintf(pill_buf, sizeof(pill_buf), "<%u>", (unsigned)cur_max);
      } else {
        snprintf(pill_buf, sizeof(pill_buf), "%u", (unsigned)cur_max);
      }
      int16_t pw = s_editing_max ? 48 : 34;
      int16_t px = x + w - pw - 6;
      int16_t py = y + 10;
      graphics_context_set_fill_color(ctx, (sel && s_editing_max) ? crimson : (sel ? GColorWhite : parchment_soft));
      graphics_fill_rect(ctx, GRect(px, py, pw, 24), 5, GCornersAll);
      graphics_context_set_stroke_color(ctx, (sel && s_editing_max) ? gold : (sel ? slate : border_dim));
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_round_rect(ctx, GRect(px, py, pw, 24), 5);
      graphics_context_set_text_color(ctx, (sel && s_editing_max) ? GColorWhite : slate);
      graphics_draw_text(ctx, pill_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                         GRect(px, py + 1, pw, 22),
                         GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    }
  }

  // 2) Subtle vertical scrollbar along right edge
  if (MAX_SCROLL > 0) {
    int16_t track_x = 189;
    int16_t track_y0 = VIEW_TOP + 6;
    int16_t track_h = VIEW_H - 12;
    int16_t thumb_h = (int16_t)((track_h * VIEW_H) / CONTENT_H);
    if (thumb_h < 22) thumb_h = 22;
    int16_t thumb_y = (int16_t)(track_y0 + ((track_h - thumb_h) * s_scroll_y) / MAX_SCROLL);

    graphics_context_set_fill_color(ctx, border_dim);
    graphics_fill_rect(ctx, GRect(track_x + 1, track_y0, 2, track_h), 1, GCornersAll);
    graphics_context_set_fill_color(ctx, gold);
    graphics_fill_rect(ctx, GRect(track_x, thumb_y, 4, thumb_h), 2, GCornersAll);
  }

  // 3) Fixed top Skyrim-esque banner drawn ON TOP to clip scrolled cards cleanly
  graphics_context_set_fill_color(ctx, slate);
  graphics_fill_rect(ctx, GRect(0, 0, EMERY_W, 34), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, gold);
  graphics_fill_rect(ctx, GRect(0, 33, EMERY_W, 3), 0, GCornerNone);

  draw_diamond(ctx, 26, 17, 4, gold);
  draw_diamond(ctx, EMERY_W - 26, 17, 4, gold);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "COMPASS", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(34, 5, EMERY_W - 68, 22),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // 4) Fixed bottom footer strip + ornate Skyrim rule drawn ON TOP to clip scrolled cards
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, GRect(0, VIEW_BOTTOM, EMERY_W, EMERY_H - VIEW_BOTTOM), 0, GCornerNone);
  graphics_context_set_stroke_color(ctx, border_dim);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(14, EMERY_H - 6), GPoint((EMERY_W / 2) - 8, EMERY_H - 6));
  graphics_draw_line(ctx, GPoint((EMERY_W / 2) + 8, EMERY_H - 6), GPoint(EMERY_W - 14, EMERY_H - 6));
  draw_diamond(ctx, EMERY_W / 2, EMERY_H - 6, 3, gold);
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
    ensure_selected_visible(true);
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
    ensure_selected_visible(true);
  }
  if (s_menu_layer) layer_mark_dirty(s_menu_layer);
}

static void menu_select_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  soft_tick_vibe();

  if (s_selected_idx == 2) {
    ClairvoyanceState *st = poi_store_get();
    uint8_t next_mode = (st->heading_mode == HEADING_PHONE) ? HEADING_WATCH : HEADING_PHONE;
    poi_store_set_heading_mode(next_mode);
    if (s_heading_mode_cb) s_heading_mode_cb(next_mode);
    if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    return;
  }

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
    if (s_save_parking_cb) s_save_parking_cb();
  } else if (action_idx == 4) {
    if (s_refresh_cb) s_refresh_cb();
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
  cancel_scroll_timer();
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
                       CompassMenuSaveParkingCb save_parking_cb,
                       CompassMenuHeadingModeCb heading_mode_cb,
                       CompassMenuMaxPoisCb max_pois_cb,
                       CompassMenuRefreshCb refresh_cb) {
  s_find_new_cb = find_new_cb;
  s_save_parking_cb = save_parking_cb;
  s_heading_mode_cb = heading_mode_cb;
  s_max_pois_cb = max_pois_cb;
  s_refresh_cb = refresh_cb;
  if (s_menu_win) {
    if (s_menu_layer) layer_mark_dirty(s_menu_layer);
    return;
  }
  s_editing_max = false;
  s_selected_idx = 0;
  s_scroll_y = 0;
  s_target_scroll_y = 0;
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
  cancel_scroll_timer();
  if (s_menu_win) {
    window_stack_remove(s_menu_win, false);
  }
  s_find_new_cb = NULL;
  s_save_parking_cb = NULL;
  s_heading_mode_cb = NULL;
  s_max_pois_cb = NULL;
  s_refresh_cb = NULL;
}
