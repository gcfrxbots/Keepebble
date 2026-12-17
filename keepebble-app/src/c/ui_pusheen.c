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
  GColor spark_c = selected ? GColorWhite : GColorYellow;
#else
  GColor body_c = selected ? GColorBlack : GColorWhite;
  GColor outline_c = selected ? GColorWhite : GColorBlack;
  GColor stripe_c = outline_c;
  GColor cheek_c = outline_c;
  GColor chomp_c = outline_c;
  GColor spark_c = outline_c;
#endif

  // Waddle walk cycle across ~3.4s
  uint8_t step = (uint8_t)((progress / 45) & 0x03);
  int16_t bob_y = (step == 1 || step == 3) ? -2 : 0;
  int16_t p1 = (step == 1) ? -2 : 0;
  int16_t p2 = (step == 3) ? -2 : 0;
  int16_t tail_dy = (step == 0) ? -2 : ((step == 2) ? 2 : 0);

  // ~2x giant Pusheen (~72px wide x ~46px tall), mouth anchored at mouth_x
  int16_t body_x = mouth_x - 2;
  int16_t by = row_cy - 16 + bob_y;

  // 1. Plump tapered tail with 3 tabby bands (drawn behind body on right)
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_circle(ctx, GPoint(body_x + 48, by + 22), 7);
  graphics_fill_circle(ctx, GPoint(body_x + 56, by + 20 + tail_dy), 6);
  graphics_fill_circle(ctx, GPoint(body_x + 63, by + 18 + tail_dy), 5);
  graphics_fill_circle(ctx, GPoint(body_x + 68, by + 16 + tail_dy), 3);

  graphics_context_set_fill_color(ctx, body_c);
  graphics_fill_circle(ctx, GPoint(body_x + 48, by + 22), 5);
  graphics_fill_circle(ctx, GPoint(body_x + 56, by + 20 + tail_dy), 4);
  graphics_fill_circle(ctx, GPoint(body_x + 63, by + 18 + tail_dy), 3);
  graphics_fill_circle(ctx, GPoint(body_x + 68, by + 16 + tail_dy), 1);

  graphics_context_set_fill_color(ctx, stripe_c);
  graphics_fill_rect(ctx, GRect(body_x + 53, by + 17 + tail_dy, 2, 6), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 59, by + 16 + tail_dy, 2, 5), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 64, by + 15 + tail_dy, 2, 4), 0, GCornerNone);

  // 2. Four chubby waddling paws underneath
  const int16_t paw_dx[4] = { 9, 19, 33, 43 };
  const int16_t paw_dy[4] = { p1, p2, p2, p1 };
  for (int i = 0; i < 4; i++) {
    GPoint pt = GPoint(body_x + paw_dx[i], by + 33 + paw_dy[i]);
    graphics_context_set_fill_color(ctx, outline_c);
    graphics_fill_circle(ctx, pt, 4);
    graphics_context_set_fill_color(ctx, body_c);
    graphics_fill_circle(ctx, pt, 2);
  }

  // 3. Body loaf & pointed cat ears outline (2px thick border)
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_rect(ctx, GRect(body_x - 2, by - 2, 54, 37), 16, GCornersAll);
  fill_triangle_up(ctx, body_x + 8, by - 11, 7, 12, outline_c);
  fill_triangle_up(ctx, body_x + 28, by - 11, 7, 12, outline_c);

  // 4. Body loaf & ears fill (seamless inside outline)
  graphics_context_set_fill_color(ctx, body_c);
  graphics_fill_rect(ctx, GRect(body_x, by, 50, 33), 14, GCornersAll);
  fill_triangle_up(ctx, body_x + 8, by - 7, 4, 9, body_c);
  fill_triangle_up(ctx, body_x + 28, by - 7, 4, 9, body_c);

  // 5. Forehead tabby stripes & bold back saddle stripes
  graphics_context_set_fill_color(ctx, stripe_c);
  graphics_fill_rect(ctx, GRect(body_x + 14, by + 2, 2, 6), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 18, by + 2, 2, 8), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 22, by + 2, 2, 6), 0, GCornerNone);

  graphics_fill_rect(ctx, GRect(body_x + 34, by + 2, 4, 11), 1, GCornerNone);
  graphics_fill_rect(ctx, GRect(body_x + 41, by + 4, 4, 9), 1, GCornerNone);

  // 6. Rosy cheek blush
  graphics_context_set_fill_color(ctx, cheek_c);
  graphics_fill_rect(ctx, GRect(body_x + 19, by + 17, 4, 3), 1, GCornersAll);

  // 7. Expressive bead eyes
  graphics_context_set_fill_color(ctx, outline_c);
  graphics_fill_circle(ctx, GPoint(body_x + 6, by + 13), 2);
  graphics_fill_circle(ctx, GPoint(body_x + 18, by + 13), 2);

  // 8. 2px whiskers on both cheeks
  graphics_context_set_stroke_color(ctx, outline_c);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(body_x - 6, by + 14), GPoint(body_x, by + 14));
  graphics_draw_line(ctx, GPoint(body_x - 6, by + 20), GPoint(body_x, by + 19));
  graphics_draw_line(ctx, GPoint(body_x + 24, by + 14), GPoint(body_x + 30, by + 14));
  graphics_draw_line(ctx, GPoint(body_x + 24, by + 19), GPoint(body_x + 30, by + 20));

  // 9. Mouth: big open chomp while eating text, classic :3 smile otherwise
  bool mouth_open = chomping && (((progress / 40) & 1) == 0);
  if (mouth_open) {
    graphics_context_set_fill_color(ctx, outline_c);
    graphics_fill_rect(ctx, GRect(body_x + 3, by + 16, 11, 10), 4, GCornersAll);
    graphics_context_set_fill_color(ctx, chomp_c);
    graphics_fill_rect(ctx, GRect(body_x + 5, by + 18, 7, 6), 3, GCornersAll);

    // Crumb sparks around mouth
    graphics_context_set_fill_color(ctx, spark_c);
    graphics_fill_rect(ctx, GRect(mouth_x - 6, by + 12, 2, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(mouth_x - 8, by + 20, 3, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(mouth_x - 5, by + 26, 2, 2), 0, GCornerNone);
  } else {
    graphics_context_set_stroke_color(ctx, outline_c);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(body_x + 8, by + 18), GPoint(body_x + 10, by + 20));
    graphics_draw_line(ctx, GPoint(body_x + 10, by + 20), GPoint(body_x + 12, by + 18));
    graphics_draw_line(ctx, GPoint(body_x + 12, by + 18), GPoint(body_x + 14, by + 20));
    graphics_draw_line(ctx, GPoint(body_x + 14, by + 20), GPoint(body_x + 16, by + 18));
  }
}
