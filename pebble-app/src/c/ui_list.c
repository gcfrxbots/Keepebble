#include "ui_list.h"
#include "comm.h"
#include "palette.h"
#include "protocol.h"
#include "store.h"
#include "ui_header.h"
#include "ui_picker.h"
#include <pebble.h>
#include <stdio.h>
#include <string.h>

enum {
  SECTION_ACTIONS = 0,
  SECTION_UNCHECKED = 1,
  SECTION_CHECKED = 2,
};

static Window *s_window = NULL;
static Layer *s_header_layer = NULL;
static MenuLayer *s_menu_layer = NULL;

#define TOGGLE_ANIM_DURATION_MS 340

static int s_anim_item_idx = -1;
static uint32_t s_anim_item_hash = 0;
static bool s_anim_checking = true;
static int16_t s_anim_progress = 0;
static Animation *s_toggle_anim = NULL;
static bool s_window_alive = false;
static uint32_t s_last_rendered_list_hash = 0;
static uint8_t s_last_rendered_item_count = 0;

#ifdef PBL_MICROPHONE
static DictationSession *s_dictation_session = NULL;
#endif

static const uint32_t s_add_vibe_segments[] = { 35, 45, 35 };
static const VibePattern s_add_vibe_pattern = {
  .durations = s_add_vibe_segments,
  .num_segments = ARRAY_LENGTH(s_add_vibe_segments),
};

static const uint32_t s_check_vibe_segments[] = { 30 };
static const VibePattern s_check_vibe_pattern = {
  .durations = s_check_vibe_segments,
  .num_segments = ARRAY_LENGTH(s_check_vibe_segments),
};

static bool is_auth_or_empty_error_state(void) {
  KeepStore *store = store_get();
  return (store->sync_status == STATUS_AUTH_REQUIRED) ||
         (store->sync_status == STATUS_ERROR && store->item_count == 0);
}

#ifdef PBL_MICROPHONE
static void dictation_cb(DictationSession *session, DictationSessionStatus status,
                         char *transcription, void *context) {
  (void)session;
  (void)context;

  if (status == DictationSessionStatusSuccess && transcription && transcription[0] != '\0') {
    // Trim leading/trailing whitespace
    char *clean = transcription;
    while (*clean == ' ' || *clean == '\t') clean++;
    size_t len = strlen(clean);
    while (len > 0 && (clean[len - 1] == ' ' || clean[len - 1] == '\t')) {
      clean[--len] = '\0';
    }
    if (len > 0) {
      KeepStore *store = store_get();
      store_insert_optimistic_item(clean);
      store_set_status(STATUS_SYNCING, "Adding...");
      comm_send_add_item(store->active_list_hash, clean);
      vibes_enqueue_custom_pattern(s_add_vibe_pattern);
      ui_list_refresh();
    }
  } else if (status != DictationSessionStatusFailureTranscriptionRejected &&
             status != DictationSessionStatusFailureSystemAborted) {
    vibes_double_pulse();
  }
}
#endif

static void start_voice_add(void) {
#ifdef PBL_MICROPHONE
  if (!s_dictation_session) {
    s_dictation_session = dictation_session_create(MAX_TEXT_LEN, dictation_cb, NULL);
    if (s_dictation_session) {
      dictation_session_enable_confirmation(s_dictation_session, true);
    }
  }
  if (s_dictation_session) {
    dictation_session_start(s_dictation_session);
  }
#else
  vibes_double_pulse();
#endif
}

static void draw_checkbox(GContext *ctx, GRect box, bool checked, bool selected, KeepTheme theme) {
  if (checked) {
#ifdef PBL_COLOR
    graphics_context_set_fill_color(ctx, GColorJaegerGreen);
#else
    graphics_context_set_fill_color(ctx, selected ? GColorWhite : GColorBlack);
#endif
    graphics_fill_rect(ctx, box, 4, GCornersAll);

    // Crisp hand-drawn checkmark
#ifdef PBL_COLOR
    graphics_context_set_stroke_color(ctx, GColorWhite);
#else
    graphics_context_set_stroke_color(ctx, selected ? GColorBlack : GColorWhite);
#endif
    graphics_context_set_stroke_width(ctx, 2);
    GPoint p1 = GPoint(box.origin.x + 4, box.origin.y + box.size.h / 2);
    GPoint p2 = GPoint(box.origin.x + box.size.w / 2 - 1, box.origin.y + box.size.h - 5);
    GPoint p3 = GPoint(box.origin.x + box.size.w - 4, box.origin.y + 4);
    graphics_draw_line(ctx, p1, p2);
    graphics_draw_line(ctx, p2, p3);
  } else {
#ifdef PBL_COLOR
    GColor stroke = selected ? theme.header_bg : GColorDarkGray;
#else
    (void)theme;
    GColor stroke = selected ? GColorWhite : GColorBlack;
#endif
    graphics_context_set_stroke_color(ctx, stroke);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_round_rect(ctx, box, 4);
  }
}

static void draw_animated_checkbox(GContext *ctx, GRect box, bool checking, int16_t progress,
                                   bool selected, KeepTheme theme) {
  GRect anim_box = box;
  if (checking && progress < 220) {
    anim_box = GRect(box.origin.x - 1, box.origin.y - 1, box.size.w + 2, box.size.h + 2);
  } else if (!checking && progress >= 550 && progress < 780) {
    anim_box = GRect(box.origin.x - 1, box.origin.y - 1, box.size.w + 2, box.size.h + 2);
  }

  bool show_filled = checking ? (progress >= 150) : (progress < 550);
  if (!show_filled) {
    draw_checkbox(ctx, anim_box, false, selected, theme);
    return;
  }

#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, GColorJaegerGreen);
#else
  graphics_context_set_fill_color(ctx, selected ? GColorWhite : GColorBlack);
#endif
  graphics_fill_rect(ctx, anim_box, 4, GCornersAll);

#ifdef PBL_COLOR
  graphics_context_set_stroke_color(ctx, GColorWhite);
#else
  graphics_context_set_stroke_color(ctx, selected ? GColorBlack : GColorWhite);
#endif
  graphics_context_set_stroke_width(ctx, 2);

  GPoint p1 = GPoint(anim_box.origin.x + 4, anim_box.origin.y + anim_box.size.h / 2);
  GPoint p2 = GPoint(anim_box.origin.x + anim_box.size.w / 2 - 1,
                     anim_box.origin.y + anim_box.size.h - 5);
  GPoint p3 = GPoint(anim_box.origin.x + anim_box.size.w - 4, anim_box.origin.y + 4);

  if (!checking || progress >= 620) {
    graphics_draw_line(ctx, p1, p2);
    graphics_draw_line(ctx, p2, p3);
  } else if (progress >= 380) {
    int32_t t = ((int32_t)(progress - 380) * 1000) / 240;
    GPoint cur = GPoint(p2.x + (int16_t)(((p3.x - p2.x) * t) / 1000),
                        p2.y + (int16_t)(((p3.y - p2.y) * t) / 1000));
    graphics_draw_line(ctx, p1, p2);
    graphics_draw_line(ctx, p2, cur);
  } else {
    int32_t t = ((int32_t)(progress - 150) * 1000) / 230;
    GPoint cur = GPoint(p1.x + (int16_t)(((p2.x - p1.x) * t) / 1000),
                        p1.y + (int16_t)(((p2.y - p1.y) * t) / 1000));
    graphics_draw_line(ctx, p1, cur);
  }
}

static void draw_plus_badge(GContext *ctx, GPoint center, bool selected, KeepTheme theme) {
#ifdef PBL_COLOR
  GColor bg = selected ? theme.header_bg : GColorOxfordBlue;
  GColor fg = selected ? theme.header_fg : GColorWhite;
#else
  (void)theme;
  GColor bg = selected ? GColorWhite : GColorBlack;
  GColor fg = selected ? GColorBlack : GColorWhite;
#endif
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_circle(ctx, center, 9);

  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(center.x - 4, center.y), GPoint(center.x + 4, center.y));
  graphics_draw_line(ctx, GPoint(center.x, center.y - 4), GPoint(center.x, center.y + 4));
}

static void header_update_proc(Layer *layer, GContext *ctx) {
  KeepStore *store = store_get();
  KeepTheme theme = palette_for_keep_color(store->active_color_id);
  GRect bounds = layer_get_bounds(layer);

  char badge[10];
  uint8_t remaining = store_count_items(false);
  if (store->sync_status == STATUS_AUTH_REQUIRED) {
    snprintf(badge, sizeof(badge), "!");
  } else {
    snprintf(badge, sizeof(badge), "%u", (unsigned)remaining);
  }

  ui_header_draw(ctx, bounds, theme.header_bg, theme.header_fg, store->active_title, badge);
}

static uint16_t menu_num_sections(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  if (is_auth_or_empty_error_state()) {
    return 1;
  }
  uint8_t checked_count = store_count_items(true);
  return checked_count > 0 ? 3 : 2;
}

static uint16_t menu_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)context;
  if (is_auth_or_empty_error_state()) {
    return 1;
  }
  switch (section_index) {
    case SECTION_ACTIONS:
      return 1;
    case SECTION_UNCHECKED: {
      uint8_t n = store_count_items(false);
      return n > 0 ? n : 1;  // Show friendly empty/done row when 0 unchecked
    }
    case SECTION_CHECKED:
      return store_count_items(true);
    default:
      return 0;
  }
}

static int16_t menu_header_height(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)context;
  if (is_auth_or_empty_error_state()) return 0;
  if (section_index == SECTION_CHECKED && store_count_items(true) > 0) {
    return 22;
  }
  return 0;
}

static void menu_draw_header(GContext *ctx, const Layer *cell_layer, uint16_t section_index,
                             void *context) {
  (void)context;
  if (section_index != SECTION_CHECKED) return;

  GRect bounds = layer_get_bounds(cell_layer);
#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, GColorLightGray);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorBlack);
#else
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorBlack);
#endif

  char hdr[24];
  snprintf(hdr, sizeof(hdr), "Checked (%u)", (unsigned)store_count_items(true));
  graphics_draw_text(ctx, hdr, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(10, 2, bounds.size.w - 20, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static int16_t menu_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)context;
  GRect layer_bounds = layer_get_bounds(menu_layer_get_layer(menu_layer));

  if (is_auth_or_empty_error_state()) {
    return layer_bounds.size.h;
  }

  if (cell_index->section == SECTION_ACTIONS) {
    return (PBL_DISPLAY_WIDTH >= 200) ? 40 : 34;
  }

  if (cell_index->section == SECTION_UNCHECKED && store_count_items(false) == 0) {
    return 64;
  }

  bool checked_filter = (cell_index->section == SECTION_CHECKED);
  int idx = store_find_nth_item_index(checked_filter, (uint8_t)cell_index->row);
  if (idx < 0) return 40;

  KeepItem *item = &store_get()->items[idx];
  GFont font = fonts_get_system_font(
      checked_filter ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_18_BOLD);
  int16_t text_w = layer_bounds.size.w - 44;
  GSize text_size = graphics_text_layout_get_content_size(
      item->text, font, GRect(0, 0, text_w, 60),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  int16_t h = text_size.h + 18;
  if (h < 40) h = 40;
  if (h > 62) h = 62;
  return h;
}

static void menu_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                          void *context) {
  (void)context;
  KeepStore *store = store_get();
  KeepTheme theme = palette_for_keep_color(store->active_color_id);
  GRect bounds = layer_get_bounds(cell_layer);
  bool selected = menu_cell_layer_is_highlighted(cell_layer);

  if (is_auth_or_empty_error_state()) {
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_text_color(ctx, GColorBlack);

    const char *headline = (store->sync_status == STATUS_AUTH_REQUIRED)
                               ? "Sign in on phone"
                               : "Sync error";
    const char *subline = (store->sync_status == STATUS_AUTH_REQUIRED)
                              ? "Open Keepebble app to connect Google Keep"
                              : (store->status_message[0] ? store->status_message
                                                          : "Press Select to retry");
    int16_t mid_y = bounds.size.h / 2 - 26;
    graphics_draw_text(ctx, headline, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       GRect(10, mid_y, bounds.size.w - 20, 28),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, subline, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                       GRect(12, mid_y + 32, bounds.size.w - 24, 54),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }

  // Section 0: Voice Add
  if (cell_index->section == SECTION_ACTIONS) {
    int16_t cy = bounds.size.h / 2;
    draw_plus_badge(ctx, GPoint(20, cy), selected, theme);
    graphics_context_set_text_color(ctx, selected ? GColorWhite : GColorBlack);
    graphics_draw_text(ctx, "Add by voice", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(38, cy - 12, bounds.size.w - 46, 24),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    return;
  }

  // Empty Unchecked Section
  if (cell_index->section == SECTION_UNCHECKED && store_count_items(false) == 0) {
    int16_t cy = bounds.size.h / 2;
    const char *msg = (store->sync_status == STATUS_SYNCING && store->item_count == 0)
                          ? "Syncing Keep..."
                          : "All done!";
    const char *hint = (store->sync_status == STATUS_SYNCING && store->item_count == 0)
                           ? "Fetching your list"
                           : "Hold Select to add";
    graphics_context_set_text_color(ctx, selected ? GColorWhite : GColorBlack);
    graphics_draw_text(ctx, msg, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       GRect(10, cy - 22, bounds.size.w - 20, 26),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_context_set_text_color(
        ctx, selected ? PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite)
                      : PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
    graphics_draw_text(ctx, hint, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(10, cy + 6, bounds.size.w - 20, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    return;
  }

  bool checked_filter = (cell_index->section == SECTION_CHECKED);
  int idx = store_find_nth_item_index(checked_filter, (uint8_t)cell_index->row);
  if (idx < 0) return;

  KeepItem *item = &store->items[idx];
  bool is_checked = item->checked != 0;
  bool is_animating = (s_anim_item_idx == idx && item->hash == s_anim_item_hash);

  // Custom rounded checkbox on left
  int16_t box_size = 18;
  GRect box = GRect(10, (bounds.size.h - box_size) / 2, box_size, box_size);
  if (is_animating) {
    draw_animated_checkbox(ctx, box, s_anim_checking, s_anim_progress, selected, theme);
  } else {
    draw_checkbox(ctx, box, is_checked, selected, theme);
  }

  // Item text
  GFont font = fonts_get_system_font(
      is_checked ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_18_BOLD);
#ifdef PBL_COLOR
  GColor text_color = selected
                          ? (is_checked ? GColorLightGray : GColorWhite)
                          : (is_checked ? GColorDarkGray : GColorBlack);
#else
  GColor text_color = selected ? GColorWhite : GColorBlack;
#endif
  graphics_context_set_text_color(ctx, text_color);

  int16_t text_x = 36;
  int16_t text_w = bounds.size.w - text_x - 8;
  GSize text_size = graphics_text_layout_get_content_size(
      item->text, font, GRect(0, 0, text_w, bounds.size.h - 4),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  int16_t text_y = (bounds.size.h - text_size.h) / 2 - 2;
  if (text_y < 4) text_y = 4;

  graphics_draw_text(ctx, item->text, font,
                     GRect(text_x, text_y, text_w, bounds.size.h - text_y - 2),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

  int16_t strike_y = text_y + 12;
  int16_t strike_w = text_size.w < text_w ? text_size.w : text_w;

  if (is_animating) {
    if (s_anim_checking) {
      int32_t lp = (s_anim_progress <= 140)
                       ? 0
                       : ((s_anim_progress >= 860)
                              ? 1000
                              : (((int32_t)(s_anim_progress - 140) * 1000) / 720));
      int16_t cur_w = (int16_t)((strike_w * lp) / 1000);
#ifdef PBL_COLOR
      GColor strike_color = selected ? theme.header_bg : GColorJaegerGreen;
      GColor spark_color = selected ? GColorWhite : GColorChromeYellow;
#else
      GColor strike_color = text_color;
      GColor spark_color = text_color;
#endif
      if (cur_w > 0) {
        graphics_context_set_stroke_color(ctx, strike_color);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, GPoint(text_x, strike_y), GPoint(text_x + cur_w, strike_y));
      }
      if (lp > 40 && lp < 980) {
        int16_t tip_x = text_x + cur_w;
        graphics_context_set_fill_color(ctx, spark_color);
        graphics_fill_circle(ctx, GPoint(tip_x, strike_y), 2);
        graphics_context_set_stroke_color(ctx, spark_color);
        graphics_context_set_stroke_width(ctx, 1);
        graphics_draw_line(ctx, GPoint(tip_x + 1, strike_y - 2), GPoint(tip_x + 3, strike_y - 4));
        graphics_draw_line(ctx, GPoint(tip_x + 1, strike_y + 2), GPoint(tip_x + 3, strike_y + 4));
      } else if (lp >= 950) {
        int16_t end_x = text_x + strike_w;
        graphics_context_set_fill_color(ctx, spark_color);
        graphics_fill_circle(ctx, GPoint(end_x + 2, strike_y), 1);
        graphics_fill_circle(ctx, GPoint(end_x - 1, strike_y - 4), 1);
        graphics_fill_circle(ctx, GPoint(end_x - 1, strike_y + 4), 1);
      }
    } else {
      int32_t lp = (s_anim_progress >= 800)
                       ? 0
                       : (1000 - (((int32_t)s_anim_progress * 1000) / 800));
      int16_t cur_w = (int16_t)((strike_w * lp) / 1000);
      if (cur_w > 0) {
        graphics_context_set_stroke_color(ctx, text_color);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, GPoint(text_x, strike_y), GPoint(text_x + cur_w, strike_y));
      }
      if (lp > 40 && lp < 960) {
        graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(theme.header_bg, text_color));
        graphics_fill_circle(ctx, GPoint(text_x + cur_w, strike_y), 2);
      }
    }
  } else if (is_checked) {
    // Crisp strikethrough for checked items (first line)
    graphics_context_set_stroke_color(ctx, text_color);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_line(ctx, GPoint(text_x, strike_y), GPoint(text_x + strike_w, strike_y));
  }
}

static void commit_pending_toggle_anim(void) {
  if (s_anim_item_idx < 0) return;
  int idx = s_anim_item_idx;
  uint32_t hash = s_anim_item_hash;
  s_anim_item_idx = -1;
  s_anim_item_hash = 0;
  s_anim_progress = 0;

  KeepStore *store = store_get();
  if (idx >= 0 && idx < (int)store->item_count && store->items[idx].hash == hash) {
    bool now_checked = store_toggle_item_at(idx);
    comm_send_toggle_item(store->active_list_hash, hash, now_checked);
  }
  if (s_window_alive) {
    ui_list_refresh();
  }
}

static void toggle_anim_update(Animation *anim, AnimationProgress progress) {
  (void)anim;
  s_anim_progress = (int16_t)(((int32_t)progress * 1000) / ANIMATION_NORMALIZED_MAX);
  if (s_menu_layer) {
    layer_mark_dirty(menu_layer_get_layer(s_menu_layer));
  }
}

static void toggle_anim_teardown(Animation *anim) {
  animation_destroy(anim);
  s_toggle_anim = NULL;
  commit_pending_toggle_anim();
}

static const AnimationImplementation s_toggle_anim_impl = {
  .update = toggle_anim_update,
  .teardown = toggle_anim_teardown,
};

static void menu_select_cb(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  (void)context;
  KeepStore *store = store_get();

  if (is_auth_or_empty_error_state()) {
    store_set_status(STATUS_SYNCING, "Retrying...");
    comm_send_init(store->active_list_hash);
    ui_list_refresh();
    return;
  }

  if (cell_index->section == SECTION_ACTIONS) {
    start_voice_add();
    return;
  }

  if (cell_index->section == SECTION_UNCHECKED && store_count_items(false) == 0) {
    start_voice_add();
    return;
  }

  bool checked_filter = (cell_index->section == SECTION_CHECKED);
  int idx = store_find_nth_item_index(checked_filter, (uint8_t)cell_index->row);
  if (idx < 0) return;

  if (s_toggle_anim) {
    animation_unschedule(s_toggle_anim);
    idx = store_find_nth_item_index(checked_filter, (uint8_t)cell_index->row);
    if (idx < 0) return;
  }

  s_anim_item_idx = idx;
  s_anim_item_hash = store->items[idx].hash;
  s_anim_checking = (store->items[idx].checked == 0);
  s_anim_progress = 0;

  if (s_anim_checking) {
    vibes_enqueue_custom_pattern(s_check_vibe_pattern);
  }

  s_toggle_anim = animation_create();
  if (s_toggle_anim) {
    animation_set_duration(s_toggle_anim, TOGGLE_ANIM_DURATION_MS);
    animation_set_curve(s_toggle_anim, AnimationCurveEaseInOut);
    animation_set_implementation(s_toggle_anim, &s_toggle_anim_impl);
    animation_schedule(s_toggle_anim);
  } else {
    commit_pending_toggle_anim();
  }
}

static void menu_select_long_cb(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  (void)cell_index;
  (void)context;
  start_voice_add();
}

static void window_load(Window *window) {
  window_set_background_color(window, GColorWhite);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  int16_t hdr_h = ui_header_height();

  s_header_layer = layer_create(GRect(0, 0, bounds.size.w, hdr_h));
  layer_set_update_proc(s_header_layer, header_update_proc);
  layer_add_child(root, s_header_layer);
  ui_header_register_layer(s_header_layer);

  s_menu_layer = menu_layer_create(GRect(0, hdr_h, bounds.size.w, bounds.size.h - hdr_h));
  menu_layer_set_callbacks(s_menu_layer, NULL, (MenuLayerCallbacks){
    .get_num_sections = menu_num_sections,
    .get_num_rows = menu_num_rows,
    .get_header_height = menu_header_height,
    .draw_header = menu_draw_header,
    .get_cell_height = menu_cell_height,
    .draw_row = menu_draw_row,
    .select_click = menu_select_cb,
    .select_long_click = menu_select_long_cb,
  });
#ifdef PBL_COLOR
  menu_layer_set_normal_colors(s_menu_layer, GColorWhite, GColorBlack);
  menu_layer_set_highlight_colors(s_menu_layer, GColorOxfordBlue, GColorWhite);
#endif

  menu_layer_set_click_config_onto_window(s_menu_layer, window);

  layer_add_child(root, menu_layer_get_layer(s_menu_layer));

  // If we already have cached unchecked items, jump cursor straight to the first item!
  if (store_count_items(false) > 0) {
    menu_layer_set_selected_index(s_menu_layer, MenuIndex(SECTION_UNCHECKED, 0),
                                  MenuRowAlignTop, false);
  }

#ifdef PBL_MICROPHONE
  s_dictation_session = dictation_session_create(MAX_TEXT_LEN, dictation_cb, NULL);
  if (s_dictation_session) {
    dictation_session_enable_confirmation(s_dictation_session, true);
  }
#endif
  s_window_alive = true;
  s_last_rendered_list_hash = store_get()->active_list_hash;
  s_last_rendered_item_count = store_get()->item_count;
  ui_header_update_sync_anim();
}

static void window_unload(Window *window) {
  (void)window;
  s_window_alive = false;
  if (s_toggle_anim) {
    animation_unschedule(s_toggle_anim);
  }
  ui_header_unregister_layer(s_header_layer);
#ifdef PBL_MICROPHONE
  if (s_dictation_session) {
    dictation_session_destroy(s_dictation_session);
    s_dictation_session = NULL;
  }
#endif
  menu_layer_destroy(s_menu_layer);
  s_menu_layer = NULL;
  layer_destroy(s_header_layer);
  s_header_layer = NULL;
}

void ui_list_push(bool animated) {
  if (!s_window) {
    s_window = window_create();
    window_set_window_handlers(s_window, (WindowHandlers){
      .load = window_load,
      .unload = window_unload,
    });
  }
  if (window_stack_contains_window(s_window)) {
    ui_list_refresh();
  } else {
    window_stack_push(s_window, animated);
  }
}

void ui_list_deinit(void) {
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
}

void ui_list_refresh(void) {
  ui_header_update_sync_anim();
  if (s_menu_layer && !s_toggle_anim) {
    KeepStore *store = store_get();
    MenuIndex prev = menu_layer_get_selected_index(s_menu_layer);
    bool list_changed = (store->active_list_hash != s_last_rendered_list_hash);
    bool loaded_first_items = (s_last_rendered_item_count == 0 && store->item_count > 0);
    menu_layer_reload_data(s_menu_layer);
    if ((list_changed || (loaded_first_items && prev.section == SECTION_ACTIONS && prev.row == 0)) &&
        store_count_items(false) > 0) {
      menu_layer_set_selected_index(s_menu_layer, MenuIndex(SECTION_UNCHECKED, 0),
                                    MenuRowAlignTop, false);
    }
    s_last_rendered_list_hash = store->active_list_hash;
    s_last_rendered_item_count = store->item_count;
  }
  ui_picker_refresh();
}
