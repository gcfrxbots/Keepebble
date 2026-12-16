#include "ui_pusheen.h"

static void fill_triangle_up(GContext *ctx, int16_t tip_x, int16_t tip_y,
                             int16_t half_base, int16_t height, GColor color) {
  if (height <= 0) return;
  graphics_context_set_fill_color(ctx, color);
  for (int16_t dy = 0; dy < height; dy++) {
    int16_t half_w = (int16_t)(((int32_t)half_base * dy) / height);
    graphics_fill_rect(ctx, GRect(tip_x - half_w, tip_y + dy, (half_w * 2) + 1, 1),
                       0, GCornerNone);
  }
}

void ui_pusheen_draw(GContext *ctx, int16_t mouth_x, int16_t row_cy,
                     int16_t progress, bool chomping, bool selected) {
#ifdef PBL_COLOR
  GColor body_c = GColorLightGray;
  GColor outline_c = GColorBlack;
  GColor stripe_c = GColorDarkGray;
  GColor cheek_c = GColorMelon;
  GColor chomp_c = GColorSunsetOrange;
  GColor spark_c = selected ? GColorWhite : GColorChromeYellow;
#else
  GColor body_c = selected ? GColorBlack : GColorWhite;
  GColor outline_c = selected ? GColorWhite : GColorBlack;
  GColor stripe_c = outline_c;
  GColor cheek_c = outline_c;
  GColor chomp_c = outline_c;
  GColor spark_c = outline_c;
#endif

  // Waddle walk cycle (~7 steps/sec over ~2.6s)
  uint8_t step = (uint8_t)((progress / 55) & 0x03);
  int16_t bob_y = (step == 1 || step == 3) ? -1 : 0;
  int16_t p1 = (step == 1) ? -1 : 0;
  int16_t p2 = (step == 3) ? -1 : 0;
  int16_t tail_dy = (step == 0) ? -1 : ((step == 2) ? 1 : 0);

  // Anchor mouth at mouth_x -> chubby loaf spans [body_x .. body_x + 25]
  int16_t body_x = mouth_x - 1;
  int16_t by = row_cy - 7 + bob_y;

  // 1. Tail outline + fill (behind loaf on right side)
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_circle(ctx, GPoint(body_x + 25, by + 11), 4);
  graphics_fill_circle(ctx, GPoint(body_x + 29, by + 10 + tail_dy), 3);
  graphics_fill_circle(ctx, GPoint(body_x + 33, by + 9 + tail_dy), 2);

  graphics_context_set_fill_color(ctx, body_c);
  graphics_fill_circle(ctx, GPoint(body_x + 25, by + 11), 3);
  graphics_fill_circle(ctx, GPoint(body_x + 29, by + 10 + tail_dy), 2);
  graphics_fill_circle(ctx, GPoint(body_x + 33, by + 9 + tail_dy), 1);

  graphics_context_set_fill_color(ctx, stripe_c);
  graphics_fill_rect(ctx, GRect(body_x + 28, by + 9 + tail_dy, 1, 3), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 31, by + 8 + tail_dy, 1, 3), 0, GCornerNone);

  // 2. Stubby little feet underneath
  const int16_t paw_dx[4] = { 5, 10, 17, 22 };
  const int16_t paw_dy[4] = { p1, p2, p2, p1 };
  for (int i = 0; i < 4; i++) {
    GPoint pt = GPoint(body_x + paw_dx[i], by + 17 + paw_dy[i]);
    graphics_context_set_fill_color(ctx, outline_c);
    graphics_fill_circle(ctx, pt, 2);
    graphics_context_set_fill_color(ctx, body_c);
    graphics_fill_circle(ctx, pt, 1);
  }

  // 3. Body & pointed cat ears outline
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_rect(ctx, GRect(body_x - 1, by - 1, 28, 19), 8, GCornersAll);
  fill_triangle_up(ctx, body_x + 4, by - 5, 4, 7, outline_c);
  fill_triangle_up(ctx, body_x + 14, by - 5, 4, 7, outline_c);

  // 4. Body & ears gray fill (merges cleanly inside outline)
  graphics_context_set_fill_color(ctx, body_c);
  graphics_fill_rect(ctx, GRect(body_x, by, 26, 17), 7, GCornersAll);
  fill_triangle_up(ctx, body_x + 4, by - 3, 2, 5, body_c);
  fill_triangle_up(ctx, body_x + 14, by - 3, 2, 5, body_c);

  // 5. Signature Pusheen tabby forehead ticks & saddle stripes
  graphics_context_set_fill_color(ctx, stripe_c);
  graphics_fill_rect(ctx, GRect(body_x + 7, by + 1, 1, 3), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 9, by + 1, 1, 4), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 11, by + 1, 1, 3), 0, GCornerNone);

  graphics_fill_rect(ctx, GRect(body_x + 17, by + 1, 2, 5), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 21, by + 2, 2, 4), 0, GCornerNone);

  // 6. Rosy cheek blush
  graphics_context_set_fill_color(ctx, cheek_c);
  graphics_fill_rect(ctx, GRect(body_x + 10, by + 9, 2, 2), 0, GCornerNone);

  // 7. Bead eyes
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_circle(ctx, GPoint(body_x + 3, by + 6), 1);
  graphics_fill_circle(ctx, GPoint(body_x + 9, by + 6), 1);

  // 8. Whiskers on both cheeks
  graphics_context_set_stroke_color(ctx, outline_c);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(body_x - 3, by + 7), GPoint(body_x, by + 7));
  graphics_draw_line(ctx, GPoint(body_x - 3, by + 10), GPoint(body_x, by + 10));
  graphics_draw_line(ctx, GPoint(body_x + 12, by + 7), GPoint(body_x + 15, by + 7));
  graphics_draw_line(ctx, GPoint(body_x + 12, by + 10), GPoint(body_x + 15, by + 10));

  // 9. Mouth: open chomp while eating text, happy :3 smile otherwise
  bool mouth_open = chomping && (((progress / 45) & 1) == 0);
  if (mouth_open) {
    graphics_context_set_fill_color(ctx, outline_c);
    graphics_fill_rect(ctx, GRect(body_x + 1, by + 8, 6, 5), 2, GCornersAll);
    graphics_context_set_fill_color(ctx, chomp_c);
    graphics_fill_rect(ctx, GRect(body_x + 2, by + 9, 4, 3), 1, GCornersAll);

    // Tiny nom-nom crumb sparks at her mouth
    graphics_context_set_fill_color(ctx, spark_c);
    graphics_fill_rect(ctx, GRect(mouth_x - 4, by + 6, 1, 1), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(mouth_x - 5, by + 11, 2, 1), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(mouth_x - 3, by + 14, 1, 1), 0, GCornerNone);
  } else {
    // Signature tiny 'w' cat smile
    graphics_draw_pixel(ctx, GPoint(body_x + 4, by + 9));
    graphics_draw_pixel(ctx, GPoint(body_x + 5, by + 10));
    graphics_draw_pixel(ctx, GPoint(body_x + 6, by + 9));
    graphics_draw_pixel(ctx, GPoint(body_x + 7, by + 10));
    graphics_draw_pixel(ctx, GPoint(body_x + 8, by + 9));
  }
}
