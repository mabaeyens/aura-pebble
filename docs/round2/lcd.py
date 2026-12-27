# /// script
# dependencies = ["pillow"]
# ///
"""Round 2 mockups for Aura LCD: builds every layout, runs the gabbro emulator and composes lcd.png.

    uv run docs/round2/lcd.py [work-dir] [layout ...]

The face is copied out of the repo and patched; the real source is never touched. Weather, forecast and sun
times are fixed sample values. Naming layouts renders only those and composes their rows.
"""
import json
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
FACE = HERE.parents[1] / "aura-led-CGW-50"
SOURCE = "src/c/aura-led-cgw-50.c"
SIGNATURE = "static void canvas_update(Layer *layer, GContext *ctx) {"   # the drawing code goes in front of this function
PATH = f"{Path.home()}/.local/bin:/opt/homebrew/bin:/usr/bin:/bin"
ENV = {"HOME": str(Path.home()), "PATH": PATH, "LANG": "en_US.UTF-8"}   # waf records the environment
EMU = ["--emulator", "gabbro", "--vnc"]

# ------------------------------------------------------------------ C shared between layouts
SHARED = {
'helpers-1': r"""
#define BW 220
#define BH 24
#define BY 118
typedef struct { uint8_t px[BW * BH]; int h; } Strip;
static Strip s_top_strip, s_bot_strip;

static void lift(GContext *ctx, Strip *s, int h) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  s->h = h;
  for (int y = 0; y < h; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, BY + y);
    memcpy(&s->px[y * BW], &row.data[130 - BW / 2], BW);
  }
  graphics_release_frame_buffer(ctx, fb);
}

static int root(int v) {
  int r = 0;
  while ((r + 1) * (r + 1) <= v) r++;
  return r;
}

// radius is the middle of the line of text; bottom text reads left to right along the lower rim
static void bend(GContext *ctx, const Strip *s, uint8_t bg, int radius, bool bottom) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  int outer = radius + s->h / 2;
  for (int y = 0; y < 260; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
    for (int x = row.min_x; x <= row.max_x; x++) {
      int dx = x - 130, dy = y - 130;
      int r = root(dx * dx + dy * dy);
      if (r > outer || r <= outer - s->h) continue;
      int32_t a = atan2_lookup(dx, -dy);   // clockwise from twelve o'clock
      int32_t d = bottom ? TRIG_MAX_ANGLE / 2 - a : (a > TRIG_MAX_ANGLE / 2 ? a - TRIG_MAX_ANGLE : a);
      int u = BW / 2 + (int)((int64_t)d * 6283 * radius / 1000 / TRIG_MAX_ANGLE);
      if (u < 0 || u >= BW) continue;
      int v = bottom ? r - (outer - s->h) - 1 : outer - r;
      uint8_t c = s->px[v * BW + u];
      if (c != bg) row.data[x] = c;
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}

static const int8_t __attribute__((unused)) RT[12] = { 9, 10, 12, 14, 15, 16, 15, 13, 11, 9, 8, 7 };   // sample forecast
static const uint8_t __attribute__((unused)) RP[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };

static GPoint polar(int deg, int r) {   // clockwise from twelve o'clock
  int32_t a = DEG_TO_TRIGANGLE(deg);
  return GPoint(130 + sin_lookup(a) * r / TRIG_MAX_RATIO, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO);
}

static void ray(GContext *ctx, int deg, int r0, int r1, int w, GColor c) {
  graphics_context_set_stroke_color(ctx, c);
  graphics_context_set_stroke_width(ctx, w);
  graphics_draw_line(ctx, polar(deg, r0), polar(deg, r1));
  graphics_context_set_stroke_width(ctx, 1);
}

static void date_str(struct tm *tm, char *buf, size_t n) {
  char day[4], mon[4];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(buf, n, "%s %d %s", day, tm->tm_mday, mon);
}


// left x that puts the lit segments, not the digit cells, in the middle of the screen
static int ink_x(const char *s, int w, int h, int gap) {
  int n = (int)strlen(s), lo = 10000, hi = 0;
  for (int end = 0; end < 2; end++) {
    uint8_t on = DIGIT_SEGS[s[end ? n - 1 : 0] - '0'];
    for (int i = 0; i < 7; i++) {
      if (!(on & (1 << i))) continue;
      for (int k = 0; k < SEG_POLY_LEN[i]; k++) {
        int px = SEG_POLYS[i][2 * k], py = SEG_POLYS[i][2 * k + 1];
        int x = (px * (w - s_bold7) + (1000 - py) * h / 1000 * LCD_SLANT + 500) / 1000;
        if (!end && x < lo) lo = x;
        if (end && x + s_bold7 > hi) hi = x + s_bold7;
      }
    }
  }
  int right = lcd_width(s, w, h, gap) - h * LCD_SLANT / 1000 - w + hi;
  return (260 - lo - right) / 2;
}
static void clock_at(GContext *ctx, struct tm *tm, int y, int w, int h) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, buf, ink_x(buf, w, h, 6), y, w, h, 6);
  s_bold7 = 0;
}

// icon, temperature and high over low, about 130 px wide from x
static int s_wx_gap = 46;
static void weather_at(GContext *ctx, int x, int y, bool range) {
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, x, 40, y + 15, GTextAlignmentLeft);
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, "12", x + s_wx_gap, y, 14, 30, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x + s_wx_gap + lcd_width("12", 14, 30, 4) + 5, y + 4), 3);
  graphics_context_set_stroke_width(ctx, 1);
  if (!range) return;
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_stroke_color(ctx, s_accent);
  tri(ctx, x + 98, y + 8, true);
  tri(ctx, x + 98, y + 23, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "16", f, GRect(x + 108, y - 3, 30, 20), GTextAlignmentLeft);
  draw_text(ctx, "7", f, GRect(x + 108, y + 13, 30, 20), GTextAlignmentLeft);
}

""",

'helpers-2': r"""
#define BW 220
#define BH 24
#define BY 118
typedef struct { uint8_t px[BW * BH]; int h; } Strip;
static Strip s_top_strip, s_bot_strip;

static __attribute__((unused)) void lift(GContext *ctx, Strip *s, int h) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  s->h = h;
  for (int y = 0; y < h; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, BY + y);
    memcpy(&s->px[y * BW], &row.data[130 - BW / 2], BW);
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) int root(int v) {
  int r = 0;
  while ((r + 1) * (r + 1) <= v) r++;
  return r;
}

// radius is the middle of the line of text; bottom text reads left to right along the lower rim
static __attribute__((unused)) void bend(GContext *ctx, const Strip *s, uint8_t bg, int radius, bool bottom) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  int outer = radius + s->h / 2;
  for (int y = 0; y < 260; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
    for (int x = row.min_x; x <= row.max_x; x++) {
      int dx = x - 130, dy = y - 130;
      int r = root(dx * dx + dy * dy);
      if (r > outer || r <= outer - s->h) continue;
      int32_t a = atan2_lookup(dx, -dy);   // clockwise from twelve o'clock
      int32_t d = bottom ? TRIG_MAX_ANGLE / 2 - a : (a > TRIG_MAX_ANGLE / 2 ? a - TRIG_MAX_ANGLE : a);
      int u = BW / 2 + (int)((int64_t)d * 6283 * radius / 1000 / TRIG_MAX_ANGLE);
      if (u < 0 || u >= BW) continue;
      int v = bottom ? r - (outer - s->h) - 1 : outer - r;
      uint8_t c = s->px[v * BW + u];
      if (c != bg) row.data[x] = c;
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) const int8_t __attribute__((unused)) RT[12] = { 9, 10, 12, 14, 15, 16, 15, 13, 11, 9, 8, 7 };   // sample forecast
static __attribute__((unused)) const uint8_t __attribute__((unused)) RP[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };

static __attribute__((unused)) GPoint polar(int deg, int r) {   // clockwise from twelve o'clock
  int32_t a = DEG_TO_TRIGANGLE(deg);
  return GPoint(130 + sin_lookup(a) * r / TRIG_MAX_RATIO, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO);
}

static __attribute__((unused)) void ray(GContext *ctx, int deg, int r0, int r1, int w, GColor c) {
  graphics_context_set_stroke_color(ctx, c);
  graphics_context_set_stroke_width(ctx, w);
  graphics_draw_line(ctx, polar(deg, r0), polar(deg, r1));
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void date_str(struct tm *tm, char *buf, size_t n) {
  char day[4], mon[4];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(buf, n, "%s %d %s", day, tm->tm_mday, mon);
}


// left x that puts the lit segments, not the digit cells, in the middle of the screen
static __attribute__((unused)) int ink_x(const char *s, int w, int h, int gap) {
  int n = (int)strlen(s), lo = 10000, hi = 0;
  for (int end = 0; end < 2; end++) {
    uint8_t on = DIGIT_SEGS[s[end ? n - 1 : 0] - '0'];
    for (int i = 0; i < 7; i++) {
      if (!(on & (1 << i))) continue;
      for (int k = 0; k < SEG_POLY_LEN[i]; k++) {
        int px = SEG_POLYS[i][2 * k], py = SEG_POLYS[i][2 * k + 1];
        int x = (px * (w - s_bold7) + (1000 - py) * h / 1000 * LCD_SLANT + 500) / 1000;
        if (!end && x < lo) lo = x;
        if (end && x + s_bold7 > hi) hi = x + s_bold7;
      }
    }
  }
  int right = lcd_width(s, w, h, gap) - h * LCD_SLANT / 1000 - w + hi;
  return (260 - lo - right) / 2;
}
static __attribute__((unused)) void clock_at(GContext *ctx, struct tm *tm, int y, int w, int h) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, buf, ink_x(buf, w, h, 6), y, w, h, 6);
  s_bold7 = 0;
}

// icon, temperature and high over low, about 130 px wide from x
static int s_wx_gap = 46;
static __attribute__((unused)) void weather_at(GContext *ctx, int x, int y, bool range) {
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, x, 40, y + 15, GTextAlignmentLeft);
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, "12", x + s_wx_gap, y, 14, 30, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x + s_wx_gap + lcd_width("12", 14, 30, 4) + 5, y + 4), 3);
  graphics_context_set_stroke_width(ctx, 1);
  if (!range) return;
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_stroke_color(ctx, s_accent);
  tri(ctx, x + 98, y + 8, true);
  tri(ctx, x + 98, y + 23, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "16", f, GRect(x + 108, y - 3, 30, 20), GTextAlignmentLeft);
  draw_text(ctx, "7", f, GRect(x + 108, y + 13, 30, 20), GTextAlignmentLeft);
}


static __attribute__((unused)) Strip s_mid_strip;

static __attribute__((unused)) void wipe(GContext *ctx) {
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 4, 260, 30), 0, GCornerNone);
}

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *tm, Strip *s) {
  char day[4], mon[4], rest[12];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
  int wid = (int)(strlen(day) + strlen(rest)) * (lcd14_w(21) + 2) - 2;
  set_aa(s_accent);
  int nx = lcd_str14(ctx, day, 130 - wid / 2, BY + 1, 21, 2);
  set_aa(s_fg);
  lcd_str14(ctx, rest, nx, BY + 1, 21, 2);
  lift(ctx, s, 23);
  wipe(ctx);
}

static __attribute__((unused)) void word_strip(GContext *ctx, const char *t, Strip *s) {
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, t, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(0, BY - 3, 260, 22), GTextAlignmentCenter);
  lift(ctx, s, 18);
  wipe(ctx);
}

static __attribute__((unused)) void degree(GContext *ctx, int x, int y, int r) {
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x, y), r);
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void seg(GContext *ctx, const char *t, int x, int y, int w, int h, int gap) {
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, t, x, y, w, h, gap);
  s_bold7 = 0;
}

static __attribute__((unused)) GColor bar_colour(int i) {
  static const uint8_t P[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };
  return P[i] >= 50 ? s_fg : i == 0 ? s_accent : mix(s_accent, s_bg, 62);
}
""",

'helpers-3': r"""
#define BW 220
#define BH 24
#define BY 118
typedef struct { uint8_t px[BW * BH]; int h; } Strip;
static Strip s_top_strip, s_bot_strip;

static __attribute__((unused)) void lift(GContext *ctx, Strip *s, int h) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  s->h = h;
  for (int y = 0; y < h; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, BY + y);
    memcpy(&s->px[y * BW], &row.data[130 - BW / 2], BW);
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) int root(int v) {
  int r = 0;
  while ((r + 1) * (r + 1) <= v) r++;
  return r;
}

// radius is the middle of the line of text; bottom text reads left to right along the lower rim
static __attribute__((unused)) void bend(GContext *ctx, const Strip *s, uint8_t bg, int radius, bool bottom) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  int outer = radius + s->h / 2;
  for (int y = 0; y < 260; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
    for (int x = row.min_x; x <= row.max_x; x++) {
      int dx = x - 130, dy = y - 130;
      int r = root(dx * dx + dy * dy);
      if (r > outer || r <= outer - s->h) continue;
      int32_t a = atan2_lookup(dx, -dy);   // clockwise from twelve o'clock
      int32_t d = bottom ? TRIG_MAX_ANGLE / 2 - a : (a > TRIG_MAX_ANGLE / 2 ? a - TRIG_MAX_ANGLE : a);
      int u = BW / 2 + (int)((int64_t)d * 6283 * radius / 1000 / TRIG_MAX_ANGLE);
      if (u < 0 || u >= BW) continue;
      int v = bottom ? r - (outer - s->h) - 1 : outer - r;
      uint8_t c = s->px[v * BW + u];
      if (c != bg) row.data[x] = c;
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) const int8_t __attribute__((unused)) RT[12] = { 9, 10, 12, 14, 15, 16, 15, 13, 11, 9, 8, 7 };   // sample forecast
static __attribute__((unused)) const uint8_t __attribute__((unused)) RP[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };

static __attribute__((unused)) GPoint polar(int deg, int r) {   // clockwise from twelve o'clock
  int32_t a = DEG_TO_TRIGANGLE(deg);
  return GPoint(130 + sin_lookup(a) * r / TRIG_MAX_RATIO, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO);
}

static __attribute__((unused)) void ray(GContext *ctx, int deg, int r0, int r1, int w, GColor c) {
  graphics_context_set_stroke_color(ctx, c);
  graphics_context_set_stroke_width(ctx, w);
  graphics_draw_line(ctx, polar(deg, r0), polar(deg, r1));
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void date_str(struct tm *tm, char *buf, size_t n) {
  char day[4], mon[4];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(buf, n, "%s %d %s", day, tm->tm_mday, mon);
}


// left x that puts the lit segments, not the digit cells, in the middle of the screen
static __attribute__((unused)) int ink_x(const char *s, int w, int h, int gap) {
  int n = (int)strlen(s), lo = 10000, hi = 0;
  for (int end = 0; end < 2; end++) {
    uint8_t on = DIGIT_SEGS[s[end ? n - 1 : 0] - '0'];
    for (int i = 0; i < 7; i++) {
      if (!(on & (1 << i))) continue;
      for (int k = 0; k < SEG_POLY_LEN[i]; k++) {
        int px = SEG_POLYS[i][2 * k], py = SEG_POLYS[i][2 * k + 1];
        int x = (px * (w - s_bold7) + (1000 - py) * h / 1000 * LCD_SLANT + 500) / 1000;
        if (!end && x < lo) lo = x;
        if (end && x + s_bold7 > hi) hi = x + s_bold7;
      }
    }
  }
  int right = lcd_width(s, w, h, gap) - h * LCD_SLANT / 1000 - w + hi;
  return (260 - lo - right) / 2;
}
static __attribute__((unused)) void clock_at(GContext *ctx, struct tm *tm, int y, int w, int h) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, buf, ink_x(buf, w, h, 6), y, w, h, 6);
  s_bold7 = 0;
}

// icon, temperature and high over low, about 130 px wide from x
static int s_wx_gap = 46;
static __attribute__((unused)) void weather_at(GContext *ctx, int x, int y, bool range) {
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, x, 40, y + 15, GTextAlignmentLeft);
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, "12", x + s_wx_gap, y, 14, 30, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x + s_wx_gap + lcd_width("12", 14, 30, 4) + 5, y + 4), 3);
  graphics_context_set_stroke_width(ctx, 1);
  if (!range) return;
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_stroke_color(ctx, s_accent);
  tri(ctx, x + 98, y + 8, true);
  tri(ctx, x + 98, y + 23, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "16", f, GRect(x + 108, y - 3, 30, 20), GTextAlignmentLeft);
  draw_text(ctx, "7", f, GRect(x + 108, y + 13, 30, 20), GTextAlignmentLeft);
}


static __attribute__((unused)) Strip s_mid_strip;

static __attribute__((unused)) void wipe(GContext *ctx) {
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 4, 260, 30), 0, GCornerNone);
}

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *tm, Strip *s) {
  char day[4], mon[4], rest[12];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
  int wid = (int)(strlen(day) + strlen(rest)) * (lcd14_w(21) + 2) - 2;
  set_aa(s_accent);
  int nx = lcd_str14(ctx, day, 130 - wid / 2, BY + 1, 21, 2);
  set_aa(s_fg);
  lcd_str14(ctx, rest, nx, BY + 1, 21, 2);
  lift(ctx, s, 23);
  wipe(ctx);
}

static __attribute__((unused)) void word_strip(GContext *ctx, const char *t, Strip *s) {
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, t, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(0, BY - 3, 260, 22), GTextAlignmentCenter);
  lift(ctx, s, 18);
  wipe(ctx);
}

static __attribute__((unused)) void degree(GContext *ctx, int x, int y, int r) {
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x, y), r);
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void seg(GContext *ctx, const char *t, int x, int y, int w, int h, int gap) {
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, t, x, y, w, h, gap);
  s_bold7 = 0;
}

static __attribute__((unused)) GColor bar_colour(int i) {
  static const uint8_t P[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };
  return P[i] >= 50 ? s_fg : i == 0 ? s_accent : mix(s_accent, s_bg, 62);
}
#define RISE 518
#define SET 1072

""",

'helpers-4': r"""
#define BW 220
#define BH 24
#define BY 118
typedef struct { uint8_t px[BW * BH]; int h; } Strip;
static Strip s_top_strip, s_bot_strip;

static __attribute__((unused)) void lift(GContext *ctx, Strip *s, int h) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  s->h = h;
  for (int y = 0; y < h; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, BY + y);
    memcpy(&s->px[y * BW], &row.data[130 - BW / 2], BW);
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) int root(int v) {
  int r = 0;
  while ((r + 1) * (r + 1) <= v) r++;
  return r;
}

// radius is the middle of the line of text; bottom text reads left to right along the lower rim
static __attribute__((unused)) void bend(GContext *ctx, const Strip *s, uint8_t bg, int radius, bool bottom) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  int outer = radius + s->h / 2;
  for (int y = 0; y < 260; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
    for (int x = row.min_x; x <= row.max_x; x++) {
      int dx = x - 130, dy = y - 130;
      int r = root(dx * dx + dy * dy);
      if (r > outer || r <= outer - s->h) continue;
      int32_t a = atan2_lookup(dx, -dy);   // clockwise from twelve o'clock
      int32_t d = bottom ? TRIG_MAX_ANGLE / 2 - a : (a > TRIG_MAX_ANGLE / 2 ? a - TRIG_MAX_ANGLE : a);
      int u = BW / 2 + (int)((int64_t)d * 6283 * radius / 1000 / TRIG_MAX_ANGLE);
      if (u < 0 || u >= BW) continue;
      int v = bottom ? r - (outer - s->h) - 1 : outer - r;
      uint8_t c = s->px[v * BW + u];
      if (c != bg) row.data[x] = c;
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}

static __attribute__((unused)) const int8_t __attribute__((unused)) RT[12] = { 9, 10, 12, 14, 15, 16, 15, 13, 11, 9, 8, 7 };   // sample forecast
static __attribute__((unused)) const uint8_t __attribute__((unused)) RP[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };

static __attribute__((unused)) GPoint polar(int deg, int r) {   // clockwise from twelve o'clock
  int32_t a = DEG_TO_TRIGANGLE(deg);
  return GPoint(130 + sin_lookup(a) * r / TRIG_MAX_RATIO, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO);
}

static __attribute__((unused)) void ray(GContext *ctx, int deg, int r0, int r1, int w, GColor c) {
  graphics_context_set_stroke_color(ctx, c);
  graphics_context_set_stroke_width(ctx, w);
  graphics_draw_line(ctx, polar(deg, r0), polar(deg, r1));
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void date_str(struct tm *tm, char *buf, size_t n) {
  char day[4], mon[4];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(buf, n, "%s %d %s", day, tm->tm_mday, mon);
}


// left x that puts the lit segments, not the digit cells, in the middle of the screen
static __attribute__((unused)) int ink_x(const char *s, int w, int h, int gap) {
  int n = (int)strlen(s), lo = 10000, hi = 0;
  for (int end = 0; end < 2; end++) {
    uint8_t on = DIGIT_SEGS[s[end ? n - 1 : 0] - '0'];
    for (int i = 0; i < 7; i++) {
      if (!(on & (1 << i))) continue;
      for (int k = 0; k < SEG_POLY_LEN[i]; k++) {
        int px = SEG_POLYS[i][2 * k], py = SEG_POLYS[i][2 * k + 1];
        int x = (px * (w - s_bold7) + (1000 - py) * h / 1000 * LCD_SLANT + 500) / 1000;
        if (!end && x < lo) lo = x;
        if (end && x + s_bold7 > hi) hi = x + s_bold7;
      }
    }
  }
  int right = lcd_width(s, w, h, gap) - h * LCD_SLANT / 1000 - w + hi;
  return (260 - lo - right) / 2;
}
static __attribute__((unused)) void clock_at(GContext *ctx, struct tm *tm, int y, int w, int h) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, buf, ink_x(buf, w, h, 6), y, w, h, 6);
  s_bold7 = 0;
}

// icon, temperature and high over low, about 130 px wide from x
static int s_wx_gap = 46;
static __attribute__((unused)) void weather_at(GContext *ctx, int x, int y, bool range) {
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, x, 40, y + 15, GTextAlignmentLeft);
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, "12", x + s_wx_gap, y, 14, 30, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x + s_wx_gap + lcd_width("12", 14, 30, 4) + 5, y + 4), 3);
  graphics_context_set_stroke_width(ctx, 1);
  if (!range) return;
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_stroke_color(ctx, s_accent);
  tri(ctx, x + 98, y + 8, true);
  tri(ctx, x + 98, y + 23, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "16", f, GRect(x + 108, y - 3, 30, 20), GTextAlignmentLeft);
  draw_text(ctx, "7", f, GRect(x + 108, y + 13, 30, 20), GTextAlignmentLeft);
}


static __attribute__((unused)) Strip s_mid_strip;

static __attribute__((unused)) void wipe(GContext *ctx) {
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 4, 260, 30), 0, GCornerNone);
}

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *tm, Strip *s) {
  char day[4], mon[4], rest[12];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mon[3] = 0;
  snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
  int wid = (int)(strlen(day) + strlen(rest)) * (lcd14_w(21) + 2) - 2;
  set_aa(s_accent);
  int nx = lcd_str14(ctx, day, 130 - wid / 2, BY + 1, 21, 2);
  set_aa(s_fg);
  lcd_str14(ctx, rest, nx, BY + 1, 21, 2);
  lift(ctx, s, 23);
  wipe(ctx);
}

static __attribute__((unused)) void word_strip(GContext *ctx, const char *t, Strip *s) {
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, t, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(0, BY - 3, 260, 22), GTextAlignmentCenter);
  lift(ctx, s, 18);
  wipe(ctx);
}

static __attribute__((unused)) void degree(GContext *ctx, int x, int y, int r) {
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(x, y), r);
  graphics_context_set_stroke_width(ctx, 1);
}

static __attribute__((unused)) void seg(GContext *ctx, const char *t, int x, int y, int w, int h, int gap) {
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, t, x, y, w, h, gap);
  s_bold7 = 0;
}

static __attribute__((unused)) GColor bar_colour(int i) {
  static const uint8_t P[12] = { 0, 0, 0, 0, 0, 30, 60, 70, 40, 0, 0, 0 };
  return P[i] >= 50 ? s_fg : i == 0 ? s_accent : mix(s_accent, s_bg, 62);
}
#define RISE 405
#define SET 1308

""",

}

# ------------------------------------------------------------------ C for each layout
BODIES = {
'quiet-a': r"""static void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  GFont small = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GColor soft = mix(s_fg, s_bg, 62);
  s_ghosts_on = false;
  int mins = now_min < s_sunset ? s_sunset - now_min : 1440 - now_min + s_sunrise;

  // flat date and sunset lines, lifted to be bent once the rest is drawn
  {
    char day[4], mon[4], rest[12];
    for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
    day[3] = mon[3] = 0;
    snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
    int wid = (int)(strlen(day) + strlen(rest)) * (lcd14_w(21) + 2) - 2;
    set_aa(s_accent);
    int nx = lcd_str14(ctx, day, 130 - wid / 2, BY + 1, 21, 2);
    set_aa(s_fg);
    lcd_str14(ctx, rest, nx, BY + 1, 21, 2);
    lift(ctx, &s_top_strip, 23);
    graphics_context_set_fill_color(ctx, s_bg);
    graphics_fill_rect(ctx, GRect(0, BY, 260, 26), 0, GCornerNone);
  }

  snprintf(buf, sizeof(buf), "SUNSET %d:%02d", mins / 60, mins % 60);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(0, BY - 3, 260, 22), GTextAlignmentCenter);
  lift(ctx, &s_bot_strip, 18);
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 3, 260, 26), 0, GCornerNone);

  for (int m = 0; m < 1440; m += 20) {
    bool day = m >= s_sunrise && m < s_sunset;
    ray(ctx, (m / 4 + 180) % 360, 121, 127, 3, day ? s_fg : soft);
  }
  GPoint sun = polar((now_min / 4 + 180) % 360, 118);
  graphics_context_set_fill_color(ctx, s_accent);
  graphics_fill_circle(ctx, sun, 7);
  clock_at(ctx, tm, 82, 41, 90);
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, 66, 40, 195, GTextAlignmentLeft);
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, "12", 112, 180, 14, 30, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(112 + lcd_width("12", 14, 30, 4) + 5, 184), 3);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_context_set_stroke_color(ctx, s_accent);
  tri(ctx, 177, 188, true);
  tri(ctx, 177, 202, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "16", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(185, 177, 30, 20), GTextAlignmentLeft);
  draw_text(ctx, "7", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(185, 191, 30, 20), GTextAlignmentLeft);
  vrule(ctx, 112, 176, 214);
  vrule(ctx, 166, 176, 214);
  rule(ctx, 32, 228, 76);
  rule(ctx, 29, 231, 176);
  rule(ctx, 57, 203, 214);
  bend(ctx, &s_top_strip, s_bg.argb, 97, false);
  bend(ctx, &s_bot_strip, s_bg.argb, 102, true);
}

""",

'quiet-b': r"""static void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  GFont small = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GColor soft = mix(s_fg, s_bg, 62);
  s_ghosts_on = false;
  int mins = now_min < s_sunset ? s_sunset - now_min : 1440 - now_min + s_sunrise;

  // flat date and sunset lines, lifted to be bent once the rest is drawn
  {
    char day[4], mon[4], rest[12];
    for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mon[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
    day[3] = mon[3] = 0;
    snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
    int wid = (int)(strlen(day) + strlen(rest)) * (lcd14_w(21) + 2) - 2;
    set_aa(s_accent);
    int nx = lcd_str14(ctx, day, 130 - wid / 2, BY + 1, 21, 2);
    set_aa(s_fg);
    lcd_str14(ctx, rest, nx, BY + 1, 21, 2);
    lift(ctx, &s_top_strip, 23);
    graphics_context_set_fill_color(ctx, s_bg);
    graphics_fill_rect(ctx, GRect(0, BY, 260, 26), 0, GCornerNone);
  }

  char line[48];
  snprintf(line, sizeof(line), "%dH 14\u00b0  %dH 16\u00b0  %dH 13\u00b0",
           (tm->tm_hour + 3) % 24, (tm->tm_hour + 6) % 24, (tm->tm_hour + 9) % 24);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, line, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(0, BY - 1, 260, 18), GTextAlignmentCenter);
  lift(ctx, &s_bot_strip, 18);
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 3, 260, 26), 0, GCornerNone);

  sun_arc(ctx, 130, 93, 64, 49, 24, 4, sun_pct(now_min), sun_is_down(now_min));
  snprintf(buf, sizeof(buf), "%d:%02d", mins / 60, mins % 60);
  set_aa(s_fg);
  lcd_str(ctx, buf, 130 - lcd_width(buf, 12, 21, 3) / 2, 62, 12, 21, 3);
  clock_at(ctx, tm, 101, 42, 76);
  rule(ctx, 0, 260, 94);
  rule(ctx, 0, 260, 184);
  s_wx_gap = 46;
  weather_at(ctx, 62, 187, true);
  rule(ctx, 40, 220, 221);
  bend(ctx, &s_bot_strip, s_bg.argb, 117, true);
  bend(ctx, &s_top_strip, s_bg.argb, 112, false);
}

""",

'timeline': r"""static __attribute__((unused)) void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  GFont small = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GColor soft = mix(s_fg, s_bg, 62);
  s_ghosts_on = false;
  int mins = now_min < s_sunset ? s_sunset - now_min : 1440 - now_min + s_sunrise;
  (void)small; (void)soft; (void)mins; (void)buf;

  date_strip(ctx, tm, &s_top_strip);
  word_strip(ctx, "7  NEXT 12H  16", &s_bot_strip);
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, 90, 40, 54, GTextAlignmentLeft);
  seg(ctx, "12", 130, 42, 12, 24, 4);
  degree(ctx, 130 + lcd_width("12", 12, 24, 4) + 5, 46, 3);
  clock_at(ctx, tm, 77, 40, 74);
  rule(ctx, 0, 260, 71);
  rule(ctx, 0, 260, 157);
  rule(ctx, 0, 260, 198);
  vrule(ctx, 130, 157, 198);
  graphics_context_set_text_color(ctx, soft);
  draw_text(ctx, "SUNSET IN", small, GRect(30, 159, 96, 16), GTextAlignmentCenter);
  snprintf(buf, sizeof(buf), "%d:%02d", mins / 60, mins % 60);
  seg(ctx, buf, 78 - lcd_width(buf, 11, 18, 3) / 2, 176, 11, 18, 3);
  sun_arc(ctx, 185, 192, 40, 26, 18, 3, sun_pct(now_min), sun_is_down(now_min));
  static const uint8_t N[12] = { 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1 };
  for (int i = 0; i < 12; i++) {
    graphics_context_set_fill_color(ctx, bar_colour(i));
    for (int k = 0; k < N[i]; k++) graphics_fill_rect(ctx, GRect(70 + i * 10, 226 - k * 4, 8, 3), 0, GCornerNone);
  }
  bend(ctx, &s_top_strip, s_bg.argb, 112, false);
  bend(ctx, &s_bot_strip, s_bg.argb, 118, true);
}

""",

'stack': r"""static __attribute__((unused)) void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  GFont small = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GColor soft = mix(s_fg, s_bg, 62);
  s_ghosts_on = false;
  int mins = now_min < s_sunset ? s_sunset - now_min : 1440 - now_min + s_sunrise;
  (void)small; (void)soft; (void)mins; (void)buf;

  snprintf(buf, sizeof(buf), "SUNSET %d:%02d", mins / 60, mins % 60);
  word_strip(ctx, buf, &s_bot_strip);
  graphics_context_set_stroke_color(ctx, s_fg);   // the line that keeps the sun path apart
  graphics_draw_arc(ctx, GRect(15, 15, 231, 231), GOvalScaleModeFitCircle, DEG_TO_TRIGANGLE(-149), DEG_TO_TRIGANGLE(149));
  {   // the sun path follows the line all the way down to the sunset line
    int pct = sun_pct(now_min);
    for (int i = 0; i <= 72; i++) {
      GPoint d = polar((360 - 145 + i * 290 / 72) % 360, 120);
      graphics_context_set_fill_color(ctx, i * 100 <= pct * 72 ? s_fg : mix(s_fg, s_bg, 52));
      graphics_fill_rect(ctx, GRect(d.x - 1, d.y - 1, 2, 2), 0, GCornerNone);
    }
    GPoint at = polar((360 - 145 + pct * 290 / 100) % 360, 120);
    graphics_context_set_fill_color(ctx, s_bg);
    graphics_fill_circle(ctx, at, 10);
    graphics_context_set_fill_color(ctx, icon_color());
    graphics_fill_circle(ctx, at, 4);
    if (sun_is_down(now_min)) {
      graphics_context_set_fill_color(ctx, s_bg);
      graphics_fill_circle(ctx, GPoint(at.x + 2, at.y - 1), 4);
    } else {
      graphics_context_set_stroke_color(ctx, icon_color());
      static const int8_t R[8][2] = { {1,0}, {-1,0}, {0,1}, {0,-1}, {1,1}, {-1,1}, {1,-1}, {-1,-1} };
      for (int i = 0; i < 8; i++) {
        int from = i < 4 ? 6 : 4, to = i < 4 ? 9 : 6;
        graphics_draw_line(ctx, GPoint(at.x + R[i][0] * from, at.y + R[i][1] * from),
                           GPoint(at.x + R[i][0] * to, at.y + R[i][1] * to));
      }
    }
  }
  char hh[4], mm[4];
  snprintf(hh, sizeof(hh), "%02d", tm->tm_hour);
  snprintf(mm, sizeof(mm), "%02d", tm->tm_min);
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, hh, ink_x(hh, 48, 88, 6), 33, 48, 88, 6);
  lcd_str(ctx, mm, ink_x(mm, 48, 88, 6), 136, 48, 88, 6);
  s_bold7 = 0;
  rule(ctx, 72, 188, 128);
  vrule(ctx, 72, 31, 229);
  vrule(ctx, 188, 31, 229);
  rule(ctx, 71, 190, 229);
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx, 26, 23, 44, 92, GTextAlignmentCenter);
  seg(ctx, "12", 37 - lcd_width("12", 12, 26, 4) / 2, 118, 12, 26, 4);
  degree(ctx, 37 - lcd_width("12", 12, 26, 4) / 2 + lcd_width("12", 12, 26, 4) + 5, 122, 3);
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "7 / 16", f, GRect(15, 147, 60, 20), GTextAlignmentCenter);
  char day[4], mo[4], dd[4];
  for (int i = 0; i < 3; i++) { day[i] = DAYS[tm->tm_wday][i] & ~0x20; mo[i] = MONTHS[tm->tm_mon][i] & ~0x20; }
  day[3] = mo[3] = 0;
  snprintf(dd, sizeof(dd), "%d", tm->tm_mday);
  lcd14_centered(ctx, day, 213, 88, 21, 2, s_accent);
  lcd14_centered(ctx, dd, 213, 117, 21, 2, s_fg);
  lcd14_centered(ctx, mo, 213, 146, 21, 2, s_fg);
  bend(ctx, &s_bot_strip, s_bg.argb, 116, true);
}

""",

'solar': r"""static __attribute__((unused)) void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  GFont small = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GColor soft = mix(s_fg, s_bg, 62);
  s_ghosts_on = false;
  int mins = now_min < s_sunset ? s_sunset - now_min : 1440 - now_min + s_sunrise;
  (void)small; (void)soft; (void)mins; (void)buf;

  date_strip(ctx, tm, &s_top_strip);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "9H 14M LIGHT", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(0, BY - 1, 260, 18),
            GTextAlignmentCenter);
  lift(ctx, &s_bot_strip, 18);
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, BY - 3, 260, 26), 0, GCornerNone);
  int pct = sun_pct(now_min);
  sun_arc(ctx, 130, 82, 78, 44, 36, 5, pct, sun_is_down(now_min));
  snprintf(buf, sizeof(buf), "%d%%", pct);
  graphics_context_set_text_color(ctx, soft);
  draw_text(ctx, buf, fonts_get_system_font(FONT_KEY_GOTHIC_24), GRect(0, 52, 260, 28), GTextAlignmentCenter);
  rule(ctx, 0, 260, 82);
  clock_at(ctx, tm, 89, 40, 64);
  rule(ctx, 0, 260, 159);
  GFont g = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  graphics_context_set_text_color(ctx, s_fg);
  solar_horizon(ctx, 40, 165, true);
  draw_text(ctx, "8:38", g, GRect(60, 159, 60, 28), GTextAlignmentLeft);
  solar_horizon(ctx, 148, 165, false);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "17:52", g, GRect(168, 159, 64, 28), GTextAlignmentLeft);
  rule(ctx, 0, 260, 188);
  vrule(ctx, 130, 159, 188);
  vrule(ctx, 101, 188, 234);
  vrule(ctx, 168, 188, 234);
  rule(ctx, 52, 208, 234);
  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx36, 36, 30, 84, 210, GTextAlignmentCenter);
  seg(ctx, "12", 134 - (23 + lcd_width("12", 19, 38, 4)) / 2, 193, 19, 38, 4);
  degree(ctx, 134 - (23 + lcd_width("12", 19, 38, 4)) / 2 + lcd_width("12", 19, 38, 4) + 6, 197, 3);
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "H 16", f, GRect(175, 191, 50, 20), GTextAlignmentLeft);
  draw_text(ctx, "L 7", f, GRect(175, 210, 50, 20), GTextAlignmentLeft);
  solar_bluetooth(ctx, 34, 55);
  solar_battery(ctx, 206, 57);
  bend(ctx, &s_bot_strip, s_bg.argb, 117, true);
  bend(ctx, &s_top_strip, s_bg.argb, 115, false);
}

""",

'crown-winter': r"""static __attribute__((unused)) void paint_round(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  const int noon = (RISE + SET) / 2, half = (SET - RISE) / 8;   // degrees either side of the top
  const bool day = now_min >= RISE && now_min < SET;
  GColor soft = mix(s_fg, s_bg, 62);
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(0, 0, 260, 260), 0, GCornerNone);
  s_ghosts_on = false;

  date_strip(ctx, tm, &s_top_strip);

  // a 24 hour ring as on a GMT bezel: pale while the sun is up, dark at night
#ifndef CR_DAY
#define CR_DAY temp_color(16)
#define CR_NIGHT temp_color(7)
#define CR_SEP 0
#endif
  const GColor DAY_RING = CR_DAY, NIGHT_RING = CR_NIGHT;
  const GRect ring = GRect(0, 0, 260, 260);
  graphics_context_set_fill_color(ctx, NIGHT_RING);
  graphics_fill_radial(ctx, ring, GOvalScaleModeFitCircle, 14, 0, TRIG_MAX_ANGLE);
  graphics_context_set_fill_color(ctx, DAY_RING);
  graphics_fill_radial(ctx, ring, GOvalScaleModeFitCircle, 14, DEG_TO_TRIGANGLE(360 - half), TRIG_MAX_ANGLE);
  graphics_fill_radial(ctx, ring, GOvalScaleModeFitCircle, 14, 0, DEG_TO_TRIGANGLE(half));
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, GPoint(130, 130), 115);
  if (CR_SEP) {
    ray(ctx, half, 116, 130, 3, gcolor_legible_over(DAY_RING));
    ray(ctx, 360 - half, 116, 130, 3, gcolor_legible_over(DAY_RING));
  }
  GPoint at = polar(((now_min - noon) / 4 + 720) % 360, 123);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_circle(ctx, at, 6);
  graphics_context_set_fill_color(ctx, day ? GColorYellow : GColorWhite);
  graphics_fill_circle(ctx, at, 5);
  if (!day) {
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_circle(ctx, GPoint(at.x + 3, at.y - 2), 4);
  }

  solar_bluetooth(ctx, 108, 221);
  solar_battery(ctx, 130, 222);
  int len = SET - RISE;
  int pct = day ? (now_min - RISE) * 100 / len : ((now_min - SET + 1440) % 1440) * 100 / (1440 - len);
  snprintf(buf, sizeof(buf), "%d%%", pct);
  graphics_context_set_text_color(ctx, soft);
  draw_text(ctx, buf, fonts_get_system_font(FONT_KEY_GOTHIC_24), GRect(0, 39, 260, 28), GTextAlignmentCenter);

  rule(ctx, 32, 228, 68);
  rule(ctx, 15, 245, 139);
  rule(ctx, 22, 238, 173);
  rule(ctx, 55, 205, 218);
  clock_at(ctx, tm, 76, 36, 60);

  GFont g = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  graphics_context_set_text_color(ctx, s_fg);
  solar_horizon(ctx, 52, 147, true);
  snprintf(buf, sizeof(buf), "%d:%02d", RISE / 60, RISE % 60);
  draw_text(ctx, buf, g, GRect(72, 141, 60, 28), GTextAlignmentLeft);
  solar_horizon(ctx, 142, 147, false);
  snprintf(buf, sizeof(buf), "%d:%02d", SET / 60, SET % 60);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, buf, g, GRect(162, 141, 64, 28), GTextAlignmentLeft);

  graphics_context_set_text_color(ctx, icon_color());
  s_wx_code = 2;
  draw_wx(ctx, s_f_wx36, 36, 44, 84, 196, GTextAlignmentCenter);
  seg(ctx, "12", 140 - (22 + lcd_width("12", 18, 36, 4)) / 2, 178, 18, 36, 4);
  degree(ctx, 140 - (22 + lcd_width("12", 18, 36, 4)) / 2 + lcd_width("12", 18, 36, 4) + 6, 182, 3);
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, "H 16", f, GRect(173, 176, 50, 20), GTextAlignmentLeft);
  draw_text(ctx, "L 7", f, GRect(173, 195, 50, 20), GTextAlignmentLeft);

  bend(ctx, &s_top_strip, s_bg.argb, 100, false);
}

""",

}

# variant: (shared block, body, extra edits to the face that route drawing to it)
VARIANTS = {'quiet-a': ('helpers-1',
             'quiet-a',
             [('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
               '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
               '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
               '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
               '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
              ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
              ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
               'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
               'degrees')]),
 'quiet-a-dark': ('helpers-1',
                  'quiet-a',
                  [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                    '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                    '  (void)now_min; s_night = true;\n'),
                   ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                    '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                   ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                   ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                    'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                    'degrees')]),
 'quiet-b': ('helpers-1',
             'quiet-b',
             [('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
               '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
               '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
               '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
               '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
              ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
              ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
               'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
               'degrees')]),
 'quiet-b-dark': ('helpers-1',
                  'quiet-b',
                  [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                    '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                    '  (void)now_min; s_night = true;\n'),
                   ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                    '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                   ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                   ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                    'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                    'degrees')]),
 'timeline': ('helpers-2',
              'timeline',
              [('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
               ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
               ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                'degrees')]),
 'timeline-dark': ('helpers-2',
                   'timeline',
                   [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                     '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                     '  (void)now_min; s_night = true;\n'),
                    ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                     '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                     '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                     '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                     '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                    ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                    ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                     'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                     'degrees')]),
 'stack': ('helpers-2',
           'stack',
           [('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
             '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
             '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
             '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
             '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
            ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
            ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
             'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 degrees')]),
 'stack-dark': ('helpers-2',
                'stack',
                [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                  '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                  '  (void)now_min; s_night = true;\n'),
                 ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                  '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                  '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                  '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                  '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                 ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                 ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                  'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                  'degrees')]),
 'solar': ('helpers-2',
           'solar',
           [('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
             '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
             '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
             '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
             '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
            ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
            ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
             'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 degrees')]),
 'solar-dark': ('helpers-2',
                'solar',
                [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                  '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                  '  (void)now_min; s_night = true;\n'),
                 ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                  '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                  '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                  '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                  '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                 ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                 ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                  'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                  'degrees')]),
 'crown-winter': ('helpers-3',
                  'crown-winter',
                  [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                    '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                    '  s_night = now_min < 518 || now_min >= 1072;\n'),
                   ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                    '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                   ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                   ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                    'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                    'degrees')]),
 'crown-summer': ('helpers-4',
                  'crown-winter',
                  [('  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||\n'
                    '            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));\n',
                    '  s_night = now_min < 405 || now_min >= 1308;\n'),
                   ('  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n',
                    '  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;\n'
                    '  s_ghosts = false; s_layout = 0; paint_round(ctx, tm, now_min); return;\n'
                    '  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }\n'),
                   ('s_night_fg = 0xFFAA00;', 's_night_fg = 0xFFFFFF;'),
                   ('else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);',
                    'else s_accent = s_night ? GColorFromHEX(0x00FFAA) : sky_accent(t->tm_hour);   // Aura at 12 '
                    'degrees')])}
# the ring settings: name -> (day, night, separators, caption)
RINGS = {
    "ring-rb": ("GColorRed", "GColorCobaltBlue", 0, "Red / blue"),
    "ring-gk": ("GColorIslamicGreen", "GColorBlack", 0, "Green / black"),
    "ring-ok": ("GColorOrange", "GColorBlack", 0, "Orange / black"),
    "ring-rb-sep": ("GColorRed", "GColorCobaltBlue", 1, "Red / blue, lines"),
    "ring-one": ("GColorCobaltBlue", "GColorCobaltBlue", 0, "One colour"),
    "ring-one-sep": ("GColorCobaltBlue", "GColorCobaltBlue", 1, "One colour, lines"),
}
CAPTIONS = {}
for name, (day_c, night_c, sep, caption) in RINGS.items():
    BODIES[name] = f"#define CR_DAY {day_c}\n#define CR_NIGHT {night_c}\n#define CR_SEP {sep}\n" + BODIES["crown-winter"]
    VARIANTS[name] = (VARIANTS["crown-winter"][0], name, VARIANTS["crown-winter"][2])
    CAPTIONS[name] = caption

# sheet rows: label, then (variant, time) per column
ROWS = [('Quiet A', [('quiet-a', '10:09'), ('quiet-a-dark', '10:09'), ('quiet-a', '23:58')]),
 ('Quiet B', [('quiet-b', '10:09'), ('quiet-b-dark', '10:09'), ('quiet-b', '23:58')]),
 ('Timeline', [('timeline', '10:09'), ('timeline-dark', '10:09'), ('timeline', '23:58')]),
 ('Stack', [('stack', '10:09'), ('stack-dark', '10:09'), ('stack', '23:58')]),
 ('Solar', [('solar', '10:09'), ('solar-dark', '10:09'), ('solar', '23:58')]),
 ('Crown, winter', [('crown-winter', '10:09'), ('crown-winter', '19:30'), ('crown-winter', '23:58')]),
 ('Crown, summer', [('crown-summer', '10:09'), ('crown-summer', '19:30'), ('crown-summer', '23:58')]),
 ('Ring colours', [('ring-rb', '10:09'), ('ring-gk', '10:09'), ('ring-ok', '23:58')]),
 ('Ring lines', [('ring-rb-sep', '10:09'), ('ring-one', '23:58'), ('ring-one-sep', '10:09')])]


def patch(folder, variant):
    shared, body, edits = VARIANTS[variant]
    package = folder / "package.json"
    meta = json.loads(package.read_text())
    meta["pebble"]["targetPlatforms"] = ["gabbro"]
    meta.get("dependencies", {}).pop("pebble-clay", None)   # no gabbro build; settings are not part of the mockup
    package.write_text(json.dumps(meta, indent=2))
    pkjs = folder / "src/pkjs/index.js"
    pkjs.write_text(re.sub(r"require\(['\"]pebble-clay['\"]\)", "function () {}", pkjs.read_text()))
    source = folder / SOURCE
    code = source.read_text()
    for old, new in edits:
        assert code.count(old) == 1, f"{variant}: the face changed around {old!r}"
        code = code.replace(old, new)
    assert code.count(SIGNATURE) == 1
    source.write_text(code.replace(SIGNATURE, SHARED[shared] + BODIES[body] + SIGNATURE))


def pebble(folder, *args, check=True):
    done = subprocess.run(["pebble", *args], cwd=folder, env=ENV, capture_output=True, text=True)
    if check and done.returncode:
        raise SystemExit(f"pebble {' '.join(args)} failed:\n{(done.stdout + done.stderr)[-2000:]}")
    return done.returncode == 0


def shot_name(variant, clock):
    return f"{variant}-{clock.replace(':', '')}.png"


def render(work, variant, clocks):
    folder = work / variant
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(FACE, folder, ignore=shutil.ignore_patterns("build", ".git", ".lock-waf*"))
    patch(folder, variant)
    pebble(folder, "build")
    if not pebble(folder, "install", *EMU, check=False):   # a cold emulator refuses the first install
        time.sleep(5)
        pebble(folder, "install", *EMU)
    time.sleep(7)
    pebble(folder, "emu-set-time", *EMU, clocks[0] + ":00", check=False)   # the first one does not always take
    time.sleep(5)
    for clock in clocks:
        pebble(folder, "emu-set-time", *EMU, clock + ":00")
        time.sleep(4)
        pebble(folder, "screenshot", "--no-open", *EMU, str(work / shot_name(variant, clock)))


def compose(work, rows, out):
    size, bezel, gap, caption = 520, 26, 40, 60
    cell = size + 2 * bezel
    sheet = Image.new("RGB", (3 * cell + 4 * gap, len(rows) * (cell + caption) + (len(rows) + 1) * gap), (232, 232, 234))
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default(size=34)
    mask = Image.new("L", (size * 4, size * 4), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size * 4 - 1, size * 4 - 1), fill=255)
    mask = mask.resize((size, size), Image.LANCZOS)
    for r, (label, shots) in enumerate(rows):
        for i, (variant, clock) in enumerate(shots):
            x, y = gap + i * (cell + gap), gap + r * (cell + caption + gap)
            draw.ellipse((x, y, x + cell, y + cell), fill=(70, 70, 74))
            face = Image.open(work / shot_name(variant, clock)).convert("RGB").resize((size, size), Image.NEAREST)
            sheet.paste(face, (x + bezel, y + bezel), mask)
            text = f"{CAPTIONS.get(variant, label)}{' dark' if variant.endswith('-dark') else ''}, {clock}"
            draw.text((x + cell / 2, y + cell + 36), text, font=font, fill=(30, 30, 30), anchor="mm")
    sheet.save(out)


def main():
    if subprocess.run(["pgrep", "-f", "qemu-pebble"], capture_output=True).returncode == 0:
        raise SystemExit("an emulator is already running; not touching it")
    work = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tempfile.mkdtemp(prefix="round2-lcd-"))
    work.mkdir(parents=True, exist_ok=True)
    only = set(sys.argv[2:])
    rows = [(label, shots) for label, shots in ROWS if not only or shots[0][0] in only]
    assert rows, f"layouts: {[shots[0][0] for _, shots in ROWS]}"
    clocks = {}
    for _, shots in rows:
        for variant, clock in shots:
            clocks.setdefault(variant, []).append(clock)
    try:
        for variant, wanted in clocks.items():
            render(work, variant, wanted)
    finally:
        pebble(work, "kill", check=False)
    out = HERE / "lcd.png" if not only else work / "lcd.png"
    compose(work, rows, out)
    print("wrote", out)


if __name__ == "__main__":
    main()
