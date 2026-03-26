/**
 * Casio AnaDigi - Pebble Watchface
 *
 * A Casio AQ-230A inspired hybrid analog-digital watchface.
 * Rounded-rectangle marker ring spans the full screen edge.
 * Sunburst shimmer effect on the teal dial.
 * LCD window embedded in the lower portion of the dial.
 *
 * Target platform: Emery (200x228)
 */

#include <pebble.h>

// ============================================================
// Colors
// ============================================================
#ifdef PBL_COLOR
  #define COLOR_DIAL        GColorTiffanyBlue
  #define COLOR_DIAL_DARK   GColorCadetBlue
  #define COLOR_BEZEL       GColorLightGray
  #define COLOR_BEZEL_DARK  GColorDarkGray
  #define COLOR_HAND        GColorWhite
  #define COLOR_HAND_EDGE   GColorDarkGray
  #define COLOR_SECOND      GColorWhite
  #define COLOR_MARKER      GColorWhite
  #define COLOR_MARKER_DIM  GColorLightGray
  #define COLOR_TEXT         GColorWhite
  #define COLOR_LCD_BG      GColorWhite
  #define COLOR_LCD_TEXT     GColorBlack
  #define COLOR_CENTER      GColorLightGray
  #define COLOR_CENTER_DOT  GColorDarkGray
#else
  #define COLOR_DIAL        GColorWhite
  #define COLOR_DIAL_DARK   GColorLightGray
  #define COLOR_BEZEL       GColorLightGray
  #define COLOR_BEZEL_DARK  GColorDarkGray
  #define COLOR_HAND        GColorBlack
  #define COLOR_HAND_EDGE   GColorBlack
  #define COLOR_SECOND      GColorBlack
  #define COLOR_MARKER      GColorBlack
  #define COLOR_MARKER_DIM  GColorDarkGray
  #define COLOR_TEXT         GColorBlack
  #define COLOR_LCD_BG      GColorWhite
  #define COLOR_LCD_TEXT     GColorBlack
  #define COLOR_CENTER      GColorBlack
  #define COLOR_CENTER_DOT  GColorWhite
#endif

// ============================================================
// Globals
// ============================================================
static Window *s_window;
static Layer *s_canvas;
static TextLayer *s_day_layer;

static GPath *s_hour_path;
static GPath *s_min_path;

static struct tm s_time;

// Hand paths (Y negative = toward 12 o'clock)
#ifdef PBL_ROUND
  // 20% longer for larger round display
  static const GPathInfo HOUR_HAND_INFO = {
    .num_points = 5,
    .points = (GPoint[]) {
      {-5, 14}, {-3, -52}, {0, -56}, {3, -52}, {5, 14}
    }
  };
  static const GPathInfo MIN_HAND_INFO = {
    .num_points = 5,
    .points = (GPoint[]) {
      {-4, 17}, {-2, -82}, {0, -88}, {2, -82}, {4, 17}
    }
  };
#else
  static const GPathInfo HOUR_HAND_INFO = {
    .num_points = 5,
    .points = (GPoint[]) {
      {-5, 12}, {-3, -43}, {0, -47}, {3, -43}, {5, 12}
    }
  };
  static const GPathInfo MIN_HAND_INFO = {
    .num_points = 5,
    .points = (GPoint[]) {
      {-4, 14}, {-2, -68}, {0, -73}, {2, -68}, {4, 14}
    }
  };
#endif

// ============================================================
// Rounded-rectangle math
// ============================================================

static int32_t isqrt(int32_t n) {
  if (n <= 0) return 0;
  int32_t x = n;
  int32_t y = (x + 1) / 2;
  while (y < x) {
    x = y;
    y = (x + n / x) / 2;
  }
  return x;
}

// Distance from clock center to rounded-rectangle boundary at angle.
// Asymmetric: hh_top = distance up, hh_bot = distance down from center.
// Selects which half-height based on ray direction.
static int16_t rounded_rect_r(int32_t angle, int16_t hw,
                               int16_t hh_top, int16_t hh_bot, int16_t cr) {
  int32_t dx = sin_lookup(angle);
  int32_t dy = -cos_lookup(angle);  // negative = upward toward 12

  int32_t adx = dx < 0 ? -dx : dx;
  int32_t ady = dy < 0 ? -dy : dy;
  if (adx < 200) adx = 200;
  if (ady < 200) ady = 200;

  // Pick half-height based on vertical direction
  int16_t hh = dy <= 0 ? hh_top : hh_bot;

  int32_t tv = (int32_t)hw * TRIG_MAX_RATIO / adx;
  int32_t th = (int32_t)hh * TRIG_MAX_RATIO / ady;
  int32_t t = tv < th ? tv : th;

  int32_t px = t * adx / TRIG_MAX_RATIO;
  int32_t py = t * ady / TRIG_MAX_RATIO;

  if (px > hw - cr && py > hh - cr) {
    int32_t cx = hw - cr;
    int32_t cy = hh - cr;
    int32_t D = (adx * cx + ady * cy) / TRIG_MAX_RATIO;
    int32_t E = (int32_t)cx * cx + (int32_t)cy * cy - (int32_t)cr * cr;
    int32_t disc = D * D - E;
    if (disc >= 0) {
      t = D + isqrt(disc);
    }
  }

  return (int16_t)t;
}

// ============================================================
// Layout helpers
// ============================================================

// Clock geometry for the full-screen marker ring
static void get_clock_geometry(GRect bounds, GPoint *center,
                               int16_t *hw, int16_t *hh_top,
                               int16_t *hh_bot, int16_t *cr) {
  int16_t w = bounds.size.w;
  int16_t h = bounds.size.h;

#ifdef PBL_ROUND
  // Round display: center on screen, markers follow circle edge
  center->x = w / 2;
  center->y = h / 2;

  // Circular markers at screen edge minus margin
  int16_t margin = 8;
  int16_t r = w / 2 - margin;
  *hw     = r;
  *hh_top = r;
  *hh_bot = r;   // symmetric = circle
  *cr     = r;   // full rounding = circle
#else
  // Rectangular display: clock center above screen center (Casio layout)
  center->x = w / 2;
  center->y = h * 41 / 100;

  // Marker rectangle spans full screen within bezel+margin
  int16_t edge = 10;
  *hw     = w / 2 - edge;
  *hh_top = center->y - edge;
  *hh_bot = h - edge - center->y;
  *cr     = 24;
#endif
}

static GRect get_lcd_rect(GRect bounds) {
  int16_t w = bounds.size.w;
  int16_t h = bounds.size.h;
#ifdef PBL_ROUND
  int16_t lcd_w = w * 55 / 100;  // narrower to fit inside circular clip
  int16_t lcd_h = h * 14 / 100;
  int16_t lcd_y = h * 72 / 100;
#else
  int16_t lcd_w = w * 68 / 100;
  int16_t lcd_h = h * 16 / 100;
  int16_t lcd_y = h * 74 / 100;
#endif
  int16_t lcd_x = (w - lcd_w) / 2;
  return GRect(lcd_x, lcd_y, lcd_w, lcd_h);
}

// ============================================================
// Drawing functions
// ============================================================

static void draw_background(GContext *ctx, GRect bounds) {
  int16_t w = bounds.size.w;
  int16_t h = bounds.size.h;

#ifdef PBL_ROUND
  GPoint screen_center = GPoint(w / 2, h / 2);
  int16_t screen_r = w / 2;

  // Chrome bezel (outer circle)
  graphics_context_set_fill_color(ctx, COLOR_BEZEL);
  graphics_fill_circle(ctx, screen_center, screen_r);

  // Teal dial
  graphics_context_set_fill_color(ctx, COLOR_DIAL);
  graphics_fill_circle(ctx, screen_center, screen_r - 4);

  // Inner shadow for depth
  graphics_context_set_stroke_color(ctx, COLOR_BEZEL_DARK);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, screen_center, screen_r - 3);
#else
  // Chrome bezel
  graphics_context_set_fill_color(ctx, COLOR_BEZEL);
  graphics_fill_rect(ctx, bounds, 8, GCornersAll);

  // Teal dial
  GRect dial = GRect(4, 4, w - 8, h - 8);
  graphics_context_set_fill_color(ctx, COLOR_DIAL);
  graphics_fill_rect(ctx, dial, 5, GCornersAll);

  // Inner shadow for depth
  graphics_context_set_stroke_color(ctx, COLOR_BEZEL_DARK);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_round_rect(ctx, GRect(3, 3, w - 6, h - 6), 6);
#endif
}

static void draw_shimmer(GContext *ctx, GPoint center) {
#ifdef PBL_COLOR
  // Sunburst radial lines: subtle brushed-metal effect
  graphics_context_set_stroke_width(ctx, 1);
  graphics_context_set_stroke_color(ctx, COLOR_DIAL_DARK);

  int16_t r0 = 18;   // Start away from center (hands cover it)
  int16_t r1 = 180;  // Past screen edge (auto-clipped)

  // 72 lines every 5 degrees - doesn't align with 60 tick marks
  for (int i = 0; i < 72; i++) {
    int32_t angle = TRIG_MAX_ANGLE * i / 72;

    GPoint start = {
      .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * r0 / TRIG_MAX_RATIO),
      .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * r0 / TRIG_MAX_RATIO)
    };
    GPoint end = {
      .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * r1 / TRIG_MAX_RATIO),
      .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * r1 / TRIG_MAX_RATIO)
    };

    graphics_draw_line(ctx, start, end);
  }
#endif
}

// ============================================================
// 7-segment LCD display
// ============================================================

// Segment flags: bit 0=a(top), 1=b(TR), 2=c(BR), 3=d(bot), 4=e(BL), 5=f(TL), 6=g(mid)
static const uint8_t SEG_MAP[10] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static void draw_7seg(GContext *ctx, int16_t x, int16_t y,
                      int digit, int16_t dw, int16_t dh, int16_t st) {
  if (digit < 0 || digit > 9) return;
  uint8_t s = SEG_MAP[digit];
  int16_t hh = dh / 2;
  int16_t g = 1;  // corner gap for authentic LCD look

  // a: top horizontal (shifted down 2px to align with vertical tops)
  if (s & 0x01)
    graphics_fill_rect(ctx, GRect(x+st+g, y+2, dw-2*st-2*g, st), 0, GCornerNone);
  // b: top-right vertical
  if (s & 0x02)
    graphics_fill_rect(ctx, GRect(x+dw-st, y+st+g, st, hh-st-2*g), 0, GCornerNone);
  // c: bottom-right vertical
  if (s & 0x04)
    graphics_fill_rect(ctx, GRect(x+dw-st, y+hh+g, st, hh-st-2*g), 0, GCornerNone);
  // d: bottom horizontal (shifted up 2px to align with vertical bottoms)
  if (s & 0x08)
    graphics_fill_rect(ctx, GRect(x+st+g, y+dh-st-2, dw-2*st-2*g, st), 0, GCornerNone);
  // e: bottom-left vertical
  if (s & 0x10)
    graphics_fill_rect(ctx, GRect(x, y+hh+g, st, hh-st-2*g), 0, GCornerNone);
  // f: top-left vertical
  if (s & 0x20)
    graphics_fill_rect(ctx, GRect(x, y+st+g, st, hh-st-2*g), 0, GCornerNone);
  // g: middle horizontal
  if (s & 0x40)
    graphics_fill_rect(ctx, GRect(x+st+g, y+hh-st/2, dw-2*st-2*g, st), 0, GCornerNone);
}

static void draw_digital_time(GContext *ctx, GRect lcd) {
  int16_t dw = 18;  // digit width
  int16_t dh = 28;  // digit height
  int16_t st = 3;   // segment thickness
  int16_t sp = 3;   // digit spacing
  int16_t col_w = 8; // colon gap

  // Vertical center in LCD
  int16_t dy = lcd.origin.y + (lcd.size.h - dh) / 2;

  // Time digits
  int hour = s_time.tm_hour;
  if (!clock_is_24h_style()) {
    hour = hour % 12;
    if (hour == 0) hour = 12;
  }

  graphics_context_set_fill_color(ctx, COLOR_LCD_TEXT);

  // Starting X: left portion of LCD with margin
  int16_t dx = lcd.origin.x + 6;

  // H1 (skip leading zero in 12h mode)
  int h1 = hour / 10;
  if (clock_is_24h_style() || h1 > 0)
    draw_7seg(ctx, dx, dy, h1, dw, dh, st);
  dx += dw + sp;

  // H2
  draw_7seg(ctx, dx, dy, hour % 10, dw, dh, st);
  dx += dw + sp;

  // Colon (two dots)
  int16_t dot = st;
  int16_t col_x = dx + col_w / 2 - dot / 2 - 2;
  graphics_fill_rect(ctx, GRect(col_x, dy + dh / 4 - dot / 2, dot, dot), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(col_x, dy + 3 * dh / 4 - dot / 2, dot, dot), 0, GCornerNone);
  dx += col_w;

  // M1
  draw_7seg(ctx, dx, dy, s_time.tm_min / 10, dw, dh, st);
  dx += dw + sp;

  // M2
  draw_7seg(ctx, dx, dy, s_time.tm_min % 10, dw, dh, st);
}

static void draw_lcd(GContext *ctx, GRect bounds) {
  GRect lcd = get_lcd_rect(bounds);

  graphics_context_set_fill_color(ctx, COLOR_LCD_BG);
  graphics_fill_rect(ctx, lcd, 4, GCornersAll);

  graphics_context_set_stroke_color(ctx, COLOR_BEZEL_DARK);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_round_rect(ctx, lcd, 4);
}

static void draw_markers(GContext *ctx, GPoint center,
                         int16_t hw, int16_t hh_top,
                         int16_t hh_bot, int16_t cr) {
  for (int i = 0; i < 60; i++) {
    int32_t angle = TRIG_MAX_ANGLE * i / 60;

    int16_t outer_r = rounded_rect_r(angle, hw, hh_top, hh_bot, cr);
    int16_t inset;
    int16_t stroke_w;
    GColor color;

    if (i == 0) {
      // 12 o'clock: double line - draw both bars here, then continue
      int16_t outer_12 = rounded_rect_r(angle, hw, hh_top, hh_bot, cr);
      int16_t inner_12 = outer_12 - 18;
      int16_t gap = 3;  // half-gap between the two bars

      // Perpendicular offset: rotate direction 90 degrees
      int32_t px_dir = cos_lookup(angle);   // perp x = cos(angle)
      int32_t py_dir = sin_lookup(angle);   // perp y = sin(angle)

      for (int side = -1; side <= 1; side += 2) {
        GPoint o = {
          .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * outer_12 / TRIG_MAX_RATIO)
                        + (int16_t)(px_dir * side * gap / TRIG_MAX_RATIO),
          .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * outer_12 / TRIG_MAX_RATIO)
                        + (int16_t)(py_dir * side * gap / TRIG_MAX_RATIO)
        };
        GPoint in = {
          .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * inner_12 / TRIG_MAX_RATIO)
                        + (int16_t)(px_dir * side * gap / TRIG_MAX_RATIO),
          .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * inner_12 / TRIG_MAX_RATIO)
                        + (int16_t)(py_dir * side * gap / TRIG_MAX_RATIO)
        };
        graphics_context_set_stroke_color(ctx, COLOR_MARKER);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, in, o);
      }
      continue;
    } else if (i % 15 == 0) {
      inset = 18;
      stroke_w = 3;
      color = COLOR_MARKER;
    } else if (i % 5 == 0) {
      inset = 13;
      stroke_w = 2;
      color = COLOR_MARKER;
    } else {
      inset = 6;
      stroke_w = 1;
      color = COLOR_MARKER_DIM;
    }

    int16_t inner_r = outer_r - inset;

    GPoint outer = {
      .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * outer_r / TRIG_MAX_RATIO),
      .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * outer_r / TRIG_MAX_RATIO)
    };
    GPoint inner = {
      .x = center.x + (int16_t)((int32_t)sin_lookup(angle) * inner_r / TRIG_MAX_RATIO),
      .y = center.y - (int16_t)((int32_t)cos_lookup(angle) * inner_r / TRIG_MAX_RATIO)
    };

    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, stroke_w);
    graphics_draw_line(ctx, inner, outer);
  }
}

static void draw_labels(GContext *ctx, GPoint center) {
  graphics_context_set_text_color(ctx, COLOR_TEXT);

  // "PEBBLE" and "VIBEZ" - on round, center the pair between top and middle
#ifdef PBL_ROUND
  int16_t pebble_y = center.y - 77;
  int16_t vibez_y  = center.y - 50;
#else
  int16_t pebble_y = center.y - 55;
  int16_t vibez_y  = center.y - 28;
#endif
  GRect r1 = GRect(center.x - 65, pebble_y, 130, 30);
  graphics_draw_text(ctx, "PEBBLE",
    fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
    r1, GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  GRect r2 = GRect(center.x - 55, vibez_y, 110, 16);
  graphics_draw_text(ctx, "VIBEZ",
    fonts_get_system_font(FONT_KEY_GOTHIC_14),
    r2, GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  // "WATER RESIST"
#ifdef PBL_ROUND
  int16_t wr_offset = 20;
  int16_t badge_offset = 36;
#else
  int16_t wr_offset = 30;
  int16_t badge_offset = 46;
#endif
  GRect r3 = GRect(center.x - 55, center.y + wr_offset, 110, 16);
  graphics_draw_text(ctx, "WATER RESIST",
    fonts_get_system_font(FONT_KEY_GOTHIC_14),
    r3, GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  // "WR" badge
  int16_t bw = 26, bh = 16;
  GRect badge = GRect(center.x - bw / 2, center.y + badge_offset, bw, bh);
  graphics_context_set_stroke_color(ctx, COLOR_TEXT);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_round_rect(ctx, badge, 3);

  GRect r4 = GRect(center.x - bw / 2, center.y + badge_offset - 1, bw, bh);
  graphics_draw_text(ctx, "WR",
    fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
    r4, GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void draw_hands(GContext *ctx, GPoint center) {
  // Hour hand
  int32_t h_angle = TRIG_MAX_ANGLE * (s_time.tm_hour % 12) / 12
                  + TRIG_MAX_ANGLE * s_time.tm_min / (12 * 60);
  gpath_rotate_to(s_hour_path, h_angle);
  gpath_move_to(s_hour_path, center);
  graphics_context_set_fill_color(ctx, COLOR_HAND);
  gpath_draw_filled(ctx, s_hour_path);
  graphics_context_set_stroke_color(ctx, COLOR_HAND_EDGE);
  graphics_context_set_stroke_width(ctx, 1);
  gpath_draw_outline(ctx, s_hour_path);

  // Minute hand
  int32_t m_angle = TRIG_MAX_ANGLE * s_time.tm_min / 60
                  + TRIG_MAX_ANGLE * s_time.tm_sec / (60 * 60);
  gpath_rotate_to(s_min_path, m_angle);
  gpath_move_to(s_min_path, center);
  gpath_draw_filled(ctx, s_min_path);
  gpath_draw_outline(ctx, s_min_path);

  // Second hand (disabled)
  // int32_t s_angle = TRIG_MAX_ANGLE * s_time.tm_sec / 60;
  // int16_t tip_len = 72;
  // int16_t tail_len = 18;
  // GPoint tip = {
  //   .x = center.x + (int16_t)((int32_t)sin_lookup(s_angle) * tip_len / TRIG_MAX_RATIO),
  //   .y = center.y - (int16_t)((int32_t)cos_lookup(s_angle) * tip_len / TRIG_MAX_RATIO)
  // };
  // GPoint tail = {
  //   .x = center.x - (int16_t)((int32_t)sin_lookup(s_angle) * tail_len / TRIG_MAX_RATIO),
  //   .y = center.y + (int16_t)((int32_t)cos_lookup(s_angle) * tail_len / TRIG_MAX_RATIO)
  // };
  // graphics_context_set_stroke_color(ctx, COLOR_SECOND);
  // graphics_context_set_stroke_width(ctx, 1);
  // graphics_draw_line(ctx, tail, tip);

  // Center pinion
  graphics_context_set_fill_color(ctx, COLOR_CENTER);
  graphics_fill_circle(ctx, center, 5);
  graphics_context_set_fill_color(ctx, COLOR_CENTER_DOT);
  graphics_fill_circle(ctx, center, 2);
}

// ============================================================
// Canvas update
// ============================================================

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  GPoint center;
  int16_t hw, hh_top, hh_bot, cr;
  get_clock_geometry(bounds, &center, &hw, &hh_top, &hh_bot, &cr);

  // Painter's algorithm: back to front
  draw_background(ctx, bounds);
  draw_shimmer(ctx, center);
  draw_markers(ctx, center, hw, hh_top, hh_bot, cr);
  draw_lcd(ctx, bounds);       // LCD covers bottom markers + shimmer
  draw_digital_time(ctx, get_lcd_rect(bounds));
  draw_labels(ctx, center);
  draw_hands(ctx, center);
}

// ============================================================
// Time handling
// ============================================================

static void update_time(void) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  s_time = *t;

  static char day_buf[4];
  strftime(day_buf, sizeof(day_buf), "%a", t);
  for (int i = 0; day_buf[i]; i++) {
    if (day_buf[i] >= 'a' && day_buf[i] <= 'z') day_buf[i] -= 32;
  }
  text_layer_set_text(s_day_layer, day_buf);

  layer_mark_dirty(s_canvas);
}

static void tick_handler(struct tm *tick_time, TimeUnits changed) {
  update_time();
}

// ============================================================
// Window handlers
// ============================================================

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  s_canvas = layer_create(bounds);
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);

  s_hour_path = gpath_create(&HOUR_HAND_INFO);
  s_min_path = gpath_create(&MIN_HAND_INFO);

  GRect lcd = get_lcd_rect(bounds);

  // Day label: right portion of LCD, vertically centered
  // Time digits (left portion) drawn on canvas via 7-segment renderer
  int16_t day_font_h = 20;
  int16_t day_y = lcd.origin.y + (lcd.size.h - day_font_h) / 2 - 2;
  int16_t day_x = lcd.origin.x + lcd.size.w - 40;

  s_day_layer = text_layer_create(
    GRect(day_x, day_y, 38, day_font_h));
  text_layer_set_background_color(s_day_layer, GColorClear);
  text_layer_set_text_color(s_day_layer, COLOR_LCD_TEXT);
  text_layer_set_font(s_day_layer,
    fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(s_day_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(s_day_layer));

  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
  update_time();
}

static void window_unload(Window *window) {
  tick_timer_service_unsubscribe();
  text_layer_destroy(s_day_layer);
  gpath_destroy(s_hour_path);
  gpath_destroy(s_min_path);
  layer_destroy(s_canvas);
}

// ============================================================
// App lifecycle
// ============================================================

static void init(void) {
  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload
  });
  window_stack_push(s_window, true);
}

static void deinit(void) {
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
