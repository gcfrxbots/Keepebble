#include "palette.h"
#include "protocol.h"

KeepTheme palette_for_keep_color(uint8_t color_id) {
#ifdef PBL_COLOR
  switch (color_id) {
    case KEEP_COLOR_RED:
      return (KeepTheme){
        .header_bg = GColorSunsetOrange,
        .header_fg = GColorWhite,
        .badge_bg = GColorBulgarianRose,
        .badge_fg = GColorWhite,
        .accent = GColorSunsetOrange,
      };
    case KEEP_COLOR_ORANGE:
      return (KeepTheme){
        .header_bg = GColorOrange,
        .header_fg = GColorBlack,
        .badge_bg = GColorBlack,
        .badge_fg = GColorOrange,
        .accent = GColorOrange,
      };
    case KEEP_COLOR_GREEN:
      return (KeepTheme){
        .header_bg = GColorMintGreen,
        .header_fg = GColorBlack,
        .badge_bg = GColorDarkGreen,
        .badge_fg = GColorWhite,
        .accent = GColorJaegerGreen,
      };
    case KEEP_COLOR_TEAL:
      return (KeepTheme){
        .header_bg = GColorCadetBlue,
        .header_fg = GColorWhite,
        .badge_bg = GColorMidnightGreen,
        .badge_fg = GColorWhite,
        .accent = GColorTiffanyBlue,
      };
    case KEEP_COLOR_BLUE:
      return (KeepTheme){
        .header_bg = GColorPictonBlue,
        .header_fg = GColorBlack,
        .badge_bg = GColorOxfordBlue,
        .badge_fg = GColorWhite,
        .accent = GColorCobaltBlue,
      };
    case KEEP_COLOR_CERULEAN:
      return (KeepTheme){
        .header_bg = GColorCobaltBlue,
        .header_fg = GColorWhite,
        .badge_bg = GColorOxfordBlue,
        .badge_fg = GColorWhite,
        .accent = GColorCobaltBlue,
      };
    case KEEP_COLOR_PURPLE:
      return (KeepTheme){
        .header_bg = GColorVividViolet,
        .header_fg = GColorWhite,
        .badge_bg = GColorImperialPurple,
        .badge_fg = GColorWhite,
        .accent = GColorVividViolet,
      };
    case KEEP_COLOR_PINK:
      return (KeepTheme){
        .header_bg = GColorBrilliantRose,
        .header_fg = GColorWhite,
        .badge_bg = GColorJazzberryJam,
        .badge_fg = GColorWhite,
        .accent = GColorBrilliantRose,
      };
    case KEEP_COLOR_BROWN:
      return (KeepTheme){
        .header_bg = GColorWindsorTan,
        .header_fg = GColorWhite,
        .badge_bg = GColorBulgarianRose,
        .badge_fg = GColorWhite,
        .accent = GColorWindsorTan,
      };
    case KEEP_COLOR_GRAY:
      return (KeepTheme){
        .header_bg = GColorDarkGray,
        .header_fg = GColorWhite,
        .badge_bg = GColorBlack,
        .badge_fg = GColorWhite,
        .accent = GColorDarkGray,
      };
    case KEEP_COLOR_YELLOW:
    case KEEP_COLOR_DEFAULT:
    default:
      return (KeepTheme){
        .header_bg = GColorIcterine,
        .header_fg = GColorBlack,
        .badge_bg = GColorBlack,
        .badge_fg = GColorIcterine,
        .accent = GColorIcterine,
      };
  }
#else
  (void)color_id;
  return (KeepTheme){
    .header_bg = GColorBlack,
    .header_fg = GColorWhite,
    .badge_bg = GColorWhite,
    .badge_fg = GColorBlack,
    .accent = GColorBlack,
  };
#endif
}

GColor palette_swatch_color(uint8_t color_id) {
  return palette_for_keep_color(color_id).header_bg;
}
