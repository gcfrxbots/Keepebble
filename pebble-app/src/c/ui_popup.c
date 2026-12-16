#include "ui_popup.h"
#include <pebble.h>
#include <string.h>

static Window *s_popup_window = NULL;
static Layer *s_canvas_layer = NULL;
static char s_title[32];
static char s_message[80];
static PopupCallback s_on_retry = NULL;
static PopupCallback s_on_dismiss = NULL;
static bool s_action_handled = false;

static void safe_copy(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  strncpy(dst, src, dst_size - 1);
  dst[dst_size - 1] = '\0';
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);

  // Backdrop
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack));
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // Centered rounded card
  int16_t pad_x = (bounds.size.w >= 200) ? 10 : PBL_IF_ROUND_ELSE(18, 6);
  int16_t pad_y = (bounds.size.h >= 200) ? 12 : PBL_IF_ROUND_ELSE(18, 6);
  uint16_t corner_r = (bounds.size.w >= 200) ? 10 : 8;
  GRect card = GRect(pad_x, pad_y, bounds.size.w - pad_x * 2, bounds.size.h - pad_y * 2);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, card, corner_r, GCornersAll);

  // Top Keep-yellow banner inside card
  int16_t hdr_h = (card.size.h >= 180) ? 42 : 30;
  GRect banner = GRect(card.origin.x, card.origin.y, card.size.w, hdr_h);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorIcterine, GColorBlack));
  graphics_fill_rect(ctx, banner, corner_r, GCornersTop);
#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, GRect(card.origin.x, card.origin.y + hdr_h - 2, card.size.w, 2),
                     0, GCornerNone);
#endif

  // Disconnected-phone glyph centered in banner
  int16_t cx = card.origin.x + card.size.w / 2;
  int16_t cy = card.origin.y + (hdr_h - 2) / 2;
  int16_t pw = (card.size.h >= 180) ? 14 : 12;
  int16_t ph = (card.size.h >= 180) ? 20 : 16;
  GRect phone = GRect(cx - pw / 2, cy - ph / 2, pw, ph);
  GColor icon_fg = PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite);
  graphics_context_set_stroke_color(ctx, icon_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_round_rect(ctx, phone, 3);
  graphics_draw_line(ctx, GPoint(cx - 2, phone.origin.y + ph - 4),
                     GPoint(cx + 2, phone.origin.y + ph - 4));
  graphics_draw_line(ctx, GPoint(phone.origin.x - 3, phone.origin.y + ph - 2),
                     GPoint(phone.origin.x + pw + 3, phone.origin.y + 2));

  // Title
  int16_t title_y = card.origin.y + hdr_h + 6;
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, s_title, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(card.origin.x + 8, title_y, card.size.w - 16, 24),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  // Message
  int16_t msg_y = title_y + 24;
  int16_t pill_h = (card.size.h >= 180) ? 28 : 24;
  int16_t pill_y = card.origin.y + card.size.h - ((card.size.h >= 180) ? 56 : 46);
  int16_t msg_h = pill_y - msg_y - 4;
  if (msg_h < 24) msg_h = 24;
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_text(ctx, s_message, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(card.origin.x + 10, msg_y, card.size.w - 20, msg_h),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  // "Retry" pill button
  int16_t pill_w = card.size.w - 36;
  GRect pill = GRect(card.origin.x + (card.size.w - pill_w) / 2, pill_y, pill_w, pill_h);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack));
  graphics_fill_rect(ctx, pill, 7, GCornersAll);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Retry", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(pill.origin.x, pill.origin.y + ((pill_h >= 28) ? 2 : 0), pill.size.w, pill_h),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  // Footer hint
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_text(ctx, "Back: Use offline", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(card.origin.x + 8, pill_y + pill_h + 4, card.size.w - 16, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void select_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  PopupCallback cb = s_on_retry;
  s_action_handled = true;
  if (s_popup_window) {
    window_stack_remove(s_popup_window, true);
  }
  if (cb) {
    cb();
  }
}

static void back_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  PopupCallback cb = s_on_dismiss;
  s_action_handled = true;
  if (s_popup_window) {
    window_stack_remove(s_popup_window, true);
  }
  if (cb) {
    cb();
  }
}

static void noop_click_cb(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
}

static void popup_click_config_provider(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_cb);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_cb);
  window_single_click_subscribe(BUTTON_ID_UP, noop_click_cb);
  window_single_click_subscribe(BUTTON_ID_DOWN, noop_click_cb);
}

static void popup_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(root, s_canvas_layer);
  s_action_handled = false;
}

static void popup_window_unload(Window *window) {
  (void)window;
  if (s_canvas_layer) {
    layer_destroy(s_canvas_layer);
    s_canvas_layer = NULL;
  }
  s_action_handled = false;
}

void ui_popup_show(const char *title, const char *message,
                   PopupCallback on_retry, PopupCallback on_dismiss) {
  safe_copy(s_title, sizeof(s_title), title ? title : "Connection error");
  safe_copy(s_message, sizeof(s_message), message ? message : "Check phone connection.");
  s_on_retry = on_retry;
  s_on_dismiss = on_dismiss;

  if (!s_popup_window) {
    s_popup_window = window_create();
    window_set_click_config_provider(s_popup_window, popup_click_config_provider);
    window_set_window_handlers(s_popup_window, (WindowHandlers){
      .load = popup_window_load,
      .unload = popup_window_unload,
    });
  }

  if (window_stack_contains_window(s_popup_window)) {
    if (s_canvas_layer) {
      layer_mark_dirty(s_canvas_layer);
    }
  } else {
    s_action_handled = false;
    window_stack_push(s_popup_window, true);
    vibes_double_pulse();
  }
}

void ui_popup_hide(void) {
  if (s_popup_window && window_stack_contains_window(s_popup_window)) {
    s_action_handled = true;
    window_stack_remove(s_popup_window, true);
  }
}

bool ui_popup_is_visible(void) {
  return s_popup_window && window_stack_contains_window(s_popup_window);
}

void ui_popup_deinit(void) {
  if (s_popup_window) {
    if (window_stack_contains_window(s_popup_window)) {
      s_action_handled = true;
      window_stack_remove(s_popup_window, false);
    }
    window_destroy(s_popup_window);
    s_popup_window = NULL;
  }
}
