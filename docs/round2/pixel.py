# /// script
# dependencies = ["pillow"]
# ///
"""Round 2 mockups for Aura Pixel: builds every layout, runs the gabbro emulator and composes pixel.png.

    uv run docs/round2/pixel.py [work-dir] [layout ...]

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
FACE = HERE.parents[1] / "aura-pixel"
SOURCE = "src/c/aura-pixel.c"
SIGNATURE = "static void face_update_proc(Layer *layer, GContext *ctx) {"   # the drawing code goes in front of this function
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

// one time, for whichever comes next: arrow up and sunrise, or arrow down and sunset
static void draw_next(GContext *ctx, int top, int rise, int set) {
  static const uint16_t UP[3] = { 0x020, 0x070, 0x0F8 }, SUN[3] = { 0x070, 0x1FC, 0x3FE };
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int m = t->tm_hour * 60 + t->tm_min;
  bool up = m < rise || m >= set;
  int at = up ? rise : set;
  char buf[8];
  snprintf(buf, sizeof(buf), "%d:%02d", at / 60, at % 60);
  int x = 130 - (22 + 6 + text_width(buf, 2)) / 2;
  uint32_t sun = s_light ? 0xFF5500 : theme()->sun;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 11; c++) {
      if (UP[up ? r : 2 - r] & (0x400 >> c)) fill(ctx, x + c * 2, top + r * 2, 2, 2, theme()->fg);
      if (SUN[r] & (0x400 >> c)) fill(ctx, x + c * 2, top + 8 + r * 2, 2, 2, sun);
    }
  fill(ctx, x, top + 14, 22, 2, theme()->fg);
  text(ctx, x + 28, top + 1, buf, 2, theme()->fg);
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

static __attribute__((unused)) void flat_wipe(GContext *ctx) { fill(ctx, 0, BY - 4, 260, 30, theme()->bg); }

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *t, Strip *s, int k) {
  char day[4], mon[4], buf[20];
  strftime(day, sizeof(day), "%a", t);
  strftime(mon, sizeof(mon), "%b", t);
  upcase(day);
  upcase(mon);
  snprintf(buf, sizeof(buf), "%s %d %s", day, t->tm_mday, mon);
  text(ctx, 130 - text_width(buf, k) / 2, BY + 1, buf, k, theme()->fg);
  lift(ctx, s, 7 * k + 2);
  flat_wipe(ctx);
}


// one time, for whichever comes next: arrow up and sunrise, or arrow down and sunset
static __attribute__((unused)) void draw_next(GContext *ctx, int top, int rise, int set) {
  static const uint16_t UP[3] = { 0x020, 0x070, 0x0F8 }, SUN[3] = { 0x070, 0x1FC, 0x3FE };
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int m = t->tm_hour * 60 + t->tm_min;
  bool up = m < rise || m >= set;
  int at = up ? rise : set;
  char buf[8];
  snprintf(buf, sizeof(buf), "%d:%02d", at / 60, at % 60);
  int x = 130 - (22 + 6 + text_width(buf, 2)) / 2;
  uint32_t sun = s_light ? 0xFF5500 : theme()->sun;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 11; c++) {
      if (UP[up ? r : 2 - r] & (0x400 >> c)) fill(ctx, x + c * 2, top + r * 2, 2, 2, theme()->fg);
      if (SUN[r] & (0x400 >> c)) fill(ctx, x + c * 2, top + 8 + r * 2, 2, 2, sun);
    }
  fill(ctx, x, top + 14, 22, 2, theme()->fg);
  text(ctx, x + 28, top + 1, buf, 2, theme()->fg);
}
static __attribute__((unused)) void sunset_strip(GContext *ctx, Strip *s) {
  draw_next(ctx, BY + 1, 518, 1072);
  lift(ctx, s, 18);
  flat_wipe(ctx);
}

static __attribute__((unused)) void rim_dot(GContext *ctx, int deg, int r, int size, uint32_t c) {
  int32_t a = DEG_TO_TRIGANGLE(deg);
  round_dot(ctx, 130 + sin_lookup(a) * r / TRIG_MAX_RATIO - size / 2, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO - size / 2,
            size, size, c);
}

static __attribute__((unused)) const int TEMP[4] = { 12, 14, 15, 16 }, CODE[4] = { 2, 2, 1, 61 };   // sample forecast

static __attribute__((unused)) void hours(GContext *ctx, struct tm *t, int top, int n, int pitch, bool brief) {
  char buf[12];
  for (int i = 0; i < n; i++) {
    int cx = 130 + (2 * i - (n - 1)) * pitch / 2;
    snprintf(buf, sizeof(buf), brief ? "%dH" : "%d:00", (t->tm_hour + i + 1) % 24);
    text(ctx, cx - text_width(buf, 2) / 2, top, buf, 2, theme()->dim);
    draw_icon(ctx, cx - 11, top + 17, CODE[i + 1], 2, false);
    number(buf, sizeof(buf), true, TEMP[i + 1]);
    text(ctx, cx - text_width(buf, 2) / 2, top + 37, buf, 2, temp_color(TEMP[i + 1]));
  }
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

static __attribute__((unused)) void flat_wipe(GContext *ctx) { fill(ctx, 0, BY - 4, 260, 30, theme()->bg); }

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *t, Strip *s, int k) {
  char day[4], mon[4], buf[20];
  strftime(day, sizeof(day), "%a", t);
  strftime(mon, sizeof(mon), "%b", t);
  upcase(day);
  upcase(mon);
  snprintf(buf, sizeof(buf), "%s %d %s", day, t->tm_mday, mon);
  text(ctx, 130 - text_width(buf, k) / 2, BY + 1, buf, k, theme()->fg);
  lift(ctx, s, 7 * k + 2);
  flat_wipe(ctx);
}


// one time, for whichever comes next: arrow up and sunrise, or arrow down and sunset
static __attribute__((unused)) void draw_next(GContext *ctx, int top, int rise, int set) {
  static const uint16_t UP[3] = { 0x020, 0x070, 0x0F8 }, SUN[3] = { 0x070, 0x1FC, 0x3FE };
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int m = t->tm_hour * 60 + t->tm_min;
  bool up = m < rise || m >= set;
  int at = up ? rise : set;
  char buf[8];
  snprintf(buf, sizeof(buf), "%d:%02d", at / 60, at % 60);
  int x = 130 - (22 + 6 + text_width(buf, 2)) / 2;
  uint32_t sun = s_light ? 0xFF5500 : theme()->sun;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 11; c++) {
      if (UP[up ? r : 2 - r] & (0x400 >> c)) fill(ctx, x + c * 2, top + r * 2, 2, 2, theme()->fg);
      if (SUN[r] & (0x400 >> c)) fill(ctx, x + c * 2, top + 8 + r * 2, 2, 2, sun);
    }
  fill(ctx, x, top + 14, 22, 2, theme()->fg);
  text(ctx, x + 28, top + 1, buf, 2, theme()->fg);
}
static __attribute__((unused)) void sunset_strip(GContext *ctx, Strip *s) {
  draw_next(ctx, BY + 1, 518, 1072);
  lift(ctx, s, 18);
  flat_wipe(ctx);
}

static __attribute__((unused)) void rim_dot(GContext *ctx, int deg, int r, int size, uint32_t c) {
  int32_t a = DEG_TO_TRIGANGLE(deg);
  round_dot(ctx, 130 + sin_lookup(a) * r / TRIG_MAX_RATIO - size / 2, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO - size / 2,
            size, size, c);
}

static __attribute__((unused)) const int TEMP[4] = { 12, 14, 15, 16 }, CODE[4] = { 2, 2, 1, 61 };   // sample forecast

static __attribute__((unused)) void hours(GContext *ctx, struct tm *t, int top, int n, int pitch, bool brief) {
  char buf[12];
  for (int i = 0; i < n; i++) {
    int cx = 130 + (2 * i - (n - 1)) * pitch / 2;
    snprintf(buf, sizeof(buf), brief ? "%dH" : "%d:00", (t->tm_hour + i + 1) % 24);
    text(ctx, cx - text_width(buf, 2) / 2, top, buf, 2, theme()->dim);
    draw_icon(ctx, cx - 11, top + 17, CODE[i + 1], 2, false);
    number(buf, sizeof(buf), true, TEMP[i + 1]);
    text(ctx, cx - text_width(buf, 2) / 2, top + 37, buf, 2, temp_color(TEMP[i + 1]));
  }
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

static __attribute__((unused)) void flat_wipe(GContext *ctx) { fill(ctx, 0, BY - 4, 260, 30, theme()->bg); }

static __attribute__((unused)) void date_strip(GContext *ctx, struct tm *t, Strip *s, int k) {
  char day[4], mon[4], buf[20];
  strftime(day, sizeof(day), "%a", t);
  strftime(mon, sizeof(mon), "%b", t);
  upcase(day);
  upcase(mon);
  snprintf(buf, sizeof(buf), "%s %d %s", day, t->tm_mday, mon);
  text(ctx, 130 - text_width(buf, k) / 2, BY + 1, buf, k, theme()->fg);
  lift(ctx, s, 7 * k + 2);
  flat_wipe(ctx);
}


// one time, for whichever comes next: arrow up and sunrise, or arrow down and sunset
static __attribute__((unused)) void draw_next(GContext *ctx, int top, int rise, int set) {
  static const uint16_t UP[3] = { 0x020, 0x070, 0x0F8 }, SUN[3] = { 0x070, 0x1FC, 0x3FE };
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  int m = t->tm_hour * 60 + t->tm_min;
  bool up = m < rise || m >= set;
  int at = up ? rise : set;
  char buf[8];
  snprintf(buf, sizeof(buf), "%d:%02d", at / 60, at % 60);
  int x = 130 - (22 + 6 + text_width(buf, 2)) / 2;
  uint32_t sun = s_light ? 0xFF5500 : theme()->sun;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 11; c++) {
      if (UP[up ? r : 2 - r] & (0x400 >> c)) fill(ctx, x + c * 2, top + r * 2, 2, 2, theme()->fg);
      if (SUN[r] & (0x400 >> c)) fill(ctx, x + c * 2, top + 8 + r * 2, 2, 2, sun);
    }
  fill(ctx, x, top + 14, 22, 2, theme()->fg);
  text(ctx, x + 28, top + 1, buf, 2, theme()->fg);
}
static __attribute__((unused)) void sunset_strip(GContext *ctx, Strip *s) {
  draw_next(ctx, BY + 1, 518, 1072);
  lift(ctx, s, 18);
  flat_wipe(ctx);
}

static __attribute__((unused)) void rim_dot(GContext *ctx, int deg, int r, int size, uint32_t c) {
  int32_t a = DEG_TO_TRIGANGLE(deg);
  round_dot(ctx, 130 + sin_lookup(a) * r / TRIG_MAX_RATIO - size / 2, 130 - cos_lookup(a) * r / TRIG_MAX_RATIO - size / 2,
            size, size, c);
}

static __attribute__((unused)) const int TEMP[4] = { 12, 14, 15, 16 }, CODE[4] = { 2, 2, 1, 61 };   // sample forecast

static __attribute__((unused)) void hours(GContext *ctx, struct tm *t, int top, int n, int pitch, bool brief) {
  char buf[12];
  for (int i = 0; i < n; i++) {
    int cx = 130 + (2 * i - (n - 1)) * pitch / 2;
    snprintf(buf, sizeof(buf), brief ? "%dH" : "%d:00", (t->tm_hour + i + 1) % 24);
    text(ctx, cx - text_width(buf, 2) / 2, top, buf, 2, theme()->dim);
    draw_icon(ctx, cx - 11, top + 17, CODE[i + 1], 2, false);
    number(buf, sizeof(buf), true, TEMP[i + 1]);
    text(ctx, cx - text_width(buf, 2) / 2, top + 37, buf, 2, temp_color(TEMP[i + 1]));
  }
}
#define RISE 405
#define SET 1308

""",

}

# ------------------------------------------------------------------ C for each layout
BODIES = {
'board': r"""static void draw_round_board(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  char day[4], mon[4], buf[20];
  strftime(day, sizeof(day), "%a", t);
  strftime(mon, sizeof(mon), "%b", t);
  upcase(day);
  upcase(mon);
  uint8_t bg = GColorFromHEX(th->bg).argb;

  snprintf(buf, sizeof(buf), "%s %d %s", day, t->tm_mday, mon);
  text(ctx, 130 - text_width(buf, 3) / 2, BY + 1, buf, 3, th->fg);
  lift(ctx, &s_top_strip, 23);
  fill(ctx, 0, BY, 260, 26, th->bg);
  draw_next(ctx, BY + 1, 518, 1072);
  lift(ctx, &s_bot_strip, 18);
  fill(ctx, 0, BY, 260, 26, th->bg);

  draw_icon(ctx, 88, 39, 2, 3, false);
  text(ctx, 134, 42, "12", 4, temp_color(12));

  rule_h(ctx, 0, 73, 260);
  draw_clock(ctx, 260, 81, 7, 8);
  rule_h(ctx, 0, 174, 260);

  static const int TEMP[3] = { 14, 15, 16 }, CODE[3] = { 2, 1, 61 };   // sample forecast
  for (int i = 0; i < 3; i++) {
    int cx = 130 + (i - 1) * 66;
    snprintf(buf, sizeof(buf), "%d:00", (t->tm_hour + i + 1) % 24);
    text(ctx, cx - text_width(buf, 2) / 2, 178, buf, 2, th->dim);
    draw_icon(ctx, cx - 11, 192, CODE[i], 2, false);
    number(buf, sizeof(buf), true, TEMP[i]);
    text(ctx, cx - text_width(buf, 2) / 2, 210, buf, 2, temp_color(TEMP[i]));
  }
  if (s_cfg.lines) {
    fill(ctx, 97, 175, 1, 53, th->rule);
    fill(ctx, 163, 175, 1, 53, th->rule);
  }
  rule_h(ctx, 0, 228, 260);
  bend(ctx, &s_top_strip, bg, 111, false);
  bend(ctx, &s_bot_strip, bg, 115, true);
}

""",

'classic': r"""static __attribute__((unused)) void draw_round(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  uint8_t bg = GColorFromHEX(th->bg).argb;

  date_strip(ctx, t, &s_top_strip, 3);
  sunset_strip(ctx, &s_bot_strip);
  rule_h(ctx, 0, 61, 260);
  draw_clock(ctx, 260, 65, 6, 7);
  fill(ctx, 0, 146, 100, 80, sky_colour(true, 2));
  draw_weather_dots(ctx, 26, 148, 76 / ART_N, 2);
  rule_h(ctx, 0, 145, 260);
  rule_h(ctx, 0, 226, 260);
  text(ctx, 108, 153, "NOW", 2, th->fg);
  text(ctx, 187, 149, "12", 3, temp_color(12));
  for (int i = 1; i < 3; i++) {
    int y = 146 + i * 27;
    rule_h(ctx, 100, y - 1, 160);
    char buf[12];
    snprintf(buf, sizeof(buf), "%d:00", (t->tm_hour + i) % 24);
    text(ctx, 106, y + 6, buf, 2, th->dim);
    draw_icon(ctx, 175, y + 3, CODE[i + 1], 2, false);
    number(buf, sizeof(buf), true, TEMP[i]);
    text(ctx, 199, y + 6, buf, 2, temp_color(TEMP[i]));
  }
  bend(ctx, &s_top_strip, bg, 114, false);
  bend(ctx, &s_bot_strip, bg, 116, true);
}

""",

'sun': r"""static __attribute__((unused)) void draw_round(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  uint8_t bg = GColorFromHEX(th->bg).argb;

  date_strip(ctx, t, &s_top_strip, 2);
  sunset_strip(ctx, &s_bot_strip);
  if (s_cfg.lines) {   // the line that protects the sun path
    graphics_context_set_stroke_color(ctx, GColorFromHEX(th->rule));
    graphics_draw_arc(ctx, GRect(17, 17, 227, 227), GOvalScaleModeFitCircle, DEG_TO_TRIGANGLE(-108), DEG_TO_TRIGANGLE(108));
  }
  for (int i = 0; i <= 32; i++) {   // down to the hours line on both sides
    rim_dot(ctx, -104 + i * 13 / 2, 122, 4, i <= 11 ? (s_light ? 0xFF5500 : th->sun) : 0xAAAAAA);
  }
  rim_dot(ctx, -104 + 11 * 13 / 2, 119, 15, s_light ? 0xFF5500 : th->sun);
  rule_h(ctx, 37, 66, 186);
  draw_clock(ctx, 260, 74, 6, 8);
  rule_h(ctx, 0, 165, 260);
  hours(ctx, t, 171, 3, 70, false);
  rule_h(ctx, 0, 227, 260);
  rule_v(ctx, 95, 166, 61);
  rule_v(ctx, 165, 166, 61);
  bend(ctx, &s_top_strip, bg, 101, false);
  bend(ctx, &s_bot_strip, bg, 116, true);
}

""",

'ramp': r"""static __attribute__((unused)) void draw_round(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  uint8_t bg = GColorFromHEX(th->bg).argb;

  date_strip(ctx, t, &s_top_strip, 3);
  sunset_strip(ctx, &s_bot_strip);
  rule_h(ctx, 0, 60, 260);
  draw_clock(ctx, 260, 64, 6, 7);
  rule_h(ctx, 0, 144, 260);
  for (int i = 0; i < 4; i++) {
    int mid = 130 + (2 * i - 3) * 22;
    char buf[8];
    draw_icon(ctx, mid - ICON_W, 148, CODE[i], 2, false);
    number(buf, sizeof(buf), true, TEMP[i]);
    text(ctx, mid - text_width(buf, 2) / 2, 167, buf, 2, temp_color(TEMP[i]));
    int rows = 2 + (TEMP[i] - 12);
    for (int r = 0; r < rows; r++) {
      uint32_t dot = r == rows - 1 ? temp_color(TEMP[i]) : ramp_color(TEMP[i] - 2 * (rows - 1 - r));
      for (int col = 0; col < 6; col++) round_dot(ctx, mid - 18 + col * 6, 221 - (r + 1) * 6, 5, 5, dot);
    }
  }
  rule_h(ctx, 0, 224, 260);
  bend(ctx, &s_top_strip, bg, 114, false);
  bend(ctx, &s_bot_strip, bg, 116, true);
}

""",

'station': r"""static __attribute__((unused)) void draw_round(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  uint8_t bg = GColorFromHEX(th->bg).argb;

  date_strip(ctx, t, &s_top_strip, 3);
  sunset_strip(ctx, &s_bot_strip);
  draw_icon(ctx, 84, 43, 2, 3, false);
  text(ctx, 134, 45, "12", 4, temp_color(12));
  rule_h(ctx, 0, 78, 260);
  draw_clock(ctx, 260, 83, 6, 7);
  rule_h(ctx, 0, 164, 260);
  hours(ctx, t, 170, 3, 54, true);
  rule_h(ctx, 0, 225, 260);
  rule_v(ctx, 103, 165, 60);
  rule_v(ctx, 157, 165, 60);
  bend(ctx, &s_top_strip, bg, 111, false);
  bend(ctx, &s_bot_strip, bg, 116, true);
}

""",

'crown-winter': r"""static __attribute__((unused)) void draw_round(GContext *ctx, struct tm *t) {
  const Theme *th = theme();
  uint8_t bg = GColorFromHEX(th->bg).argb;
  char buf[24];
  const int now_min = t->tm_hour * 60 + t->tm_min;
  const int noon = (RISE + SET) / 2, half = (SET - RISE) / 8;
  const bool day = now_min >= RISE && now_min < SET;
  uint32_t sun = s_light ? 0xFF5500 : th->sun, night = s_light ? 0xAAAAAA : th->rule;

  date_strip(ctx, t, &s_top_strip, 2);

  for (int m = 0; m < 1440; m += 30) {
    bool lit = m >= RISE && m <= SET;
    rim_dot(ctx, ((m - noon) / 4 + 720) % 360, 122, lit ? 8 : 4, lit ? sun : night);
  }
  for (int side = -1; side <= 1; side += 2) {   // the horizon, a mark along the radius
    int d = (360 + side * half) % 360;
    rim_dot(ctx, d, 123, 11, th->bg);
    rim_dot(ctx, d, 124, 7, th->fg);
    rim_dot(ctx, d, 116, 7, th->fg);
  }
  if (s_cfg.lines) {   // the line that protects the sun path
    graphics_context_set_stroke_color(ctx, GColorFromHEX(th->rule));
    graphics_draw_circle(ctx, GPoint(130, 130), 113);
  }
  int deg = ((now_min - noon) / 4 + 720) % 360;
  rim_dot(ctx, deg, 119, 21, th->bg);
  rim_dot(ctx, deg, 119, 15, sun);
  if (!day) {   // a pixel crescent in place of the sun
    static const uint8_t MOON[7] = { 0x1C, 0x38, 0x70, 0x70, 0x71, 0x3F, 0x1C };
    int32_t a = DEG_TO_TRIGANGLE(deg);
    int mx = 130 + sin_lookup(a) * 119 / TRIG_MAX_RATIO - 10, my = 130 - cos_lookup(a) * 119 / TRIG_MAX_RATIO - 10;
    rim_dot(ctx, deg, 119, 23, th->bg);
    for (int r = 0; r < 7; r++)
      for (int col = 0; col < 7; col++)
        if (MOON[r] & (0x40 >> col)) fill(ctx, mx + col * 3, my + r * 3, 3, 3, sun);
  }

  rule_h(ctx, 42, 59, 176);
  rule_h(ctx, 18, 146, 224);
  rule_h(ctx, 47, 206, 166);
  rule_v(ctx, 96, 147, 59);
  rule_v(ctx, 164, 147, 59);
  draw_clock(ctx, 260, 66, 6, 7);
  static const int T[3] = { 14, 15, 16 }, C[3] = { 2, 1, 61 };
  for (int i = 0; i < 3; i++) {
    int cx = 130 + (i - 1) * 68;
    snprintf(buf, sizeof(buf), "%d:00", (t->tm_hour + i + 1) % 24);
    text(ctx, cx - text_width(buf, 2) / 2, 150, buf, 2, th->dim);
    draw_icon(ctx, cx - 11, 167, C[i], 2, false);
    number(buf, sizeof(buf), true, T[i]);
    text(ctx, cx - text_width(buf, 2) / 2, 188, buf, 2, temp_color(T[i]));
  }
  draw_next(ctx, 214, RISE, SET);

  bend(ctx, &s_top_strip, bg, 100, false);
}

""",

}

# variant: (shared block, body, extra edits to the face that route drawing to it)
VARIANTS = {'board': ('helpers-1',
           'board',
           [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
             '    fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
             '  s_cfg.layout = LAYOUT_BOARD; draw_round_board(ctx, &t); return;\n')]),
 'board-dark': ('helpers-1',
                'board',
                [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                  '    s_light = false;\n'
                  '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                  '  s_cfg.layout = LAYOUT_BOARD; draw_round_board(ctx, &t); return;\n')]),
 'classic': ('helpers-2',
             'classic',
             [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
               '    fill(ctx, 0, 0, 260, 260, theme()->bg);\n  draw_round(ctx, &t); return;\n')]),
 'classic-dark': ('helpers-2',
                  'classic',
                  [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                    '    s_light = false;\n'
                    '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                    '  draw_round(ctx, &t); return;\n')]),
 'sun': ('helpers-2',
         'sun',
         [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
           '    fill(ctx, 0, 0, 260, 260, theme()->bg);\n  draw_round(ctx, &t); return;\n')]),
 'sun-dark': ('helpers-2',
              'sun',
              [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                '    s_light = false;\n'
                '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                '  draw_round(ctx, &t); return;\n')]),
 'ramp': ('helpers-2',
          'ramp',
          [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
            '    fill(ctx, 0, 0, 260, 260, theme()->bg);\n  draw_round(ctx, &t); return;\n')]),
 'ramp-dark': ('helpers-2',
               'ramp',
               [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                 '    s_light = false;\n'
                 '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                 '  draw_round(ctx, &t); return;\n')]),
 'station': ('helpers-2',
             'station',
             [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
               '    fill(ctx, 0, 0, 260, 260, theme()->bg);\n  draw_round(ctx, &t); return;\n')]),
 'station-dark': ('helpers-2',
                  'station',
                  [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                    '    s_light = false;\n'
                    '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                    '  draw_round(ctx, &t); return;\n')]),
 'crown-winter': ('helpers-3',
                  'crown-winter',
                  [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                    '    s_light = t.tm_hour * 60 + t.tm_min >= 518 && t.tm_hour * 60 + t.tm_min < 1072;\n'
                    '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                    '  draw_round(ctx, &t); return;\n')]),
 'crown-summer': ('helpers-4',
                  'crown-winter',
                  [('  fill(ctx, 0, 0, w, h, theme()->bg);\n',
                    '    s_light = t.tm_hour * 60 + t.tm_min >= 405 && t.tm_hour * 60 + t.tm_min < 1308;\n'
                    '  fill(ctx, 0, 0, 260, 260, theme()->bg);\n'
                    '  draw_round(ctx, &t); return;\n')])}

# sheet rows: label, then (variant, time) per column
ROWS = [('Board', [('board', '10:09'), ('board-dark', '10:09'), ('board', '23:58')]),
 ('Classic', [('classic', '10:09'), ('classic-dark', '10:09'), ('classic', '23:58')]),
 ('Sun', [('sun', '10:09'), ('sun-dark', '10:09'), ('sun', '23:58')]),
 ('Ramp', [('ramp', '10:09'), ('ramp-dark', '10:09'), ('ramp', '23:58')]),
 ('Station', [('station', '10:09'), ('station-dark', '10:09'), ('station', '23:58')]),
 ('Crown, winter', [('crown-winter', '10:09'), ('crown-winter', '19:30'), ('crown-winter', '23:58')]),
 ('Crown, summer', [('crown-summer', '10:09'), ('crown-summer', '19:30'), ('crown-summer', '23:58')])]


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
            text = f"{label}{' dark' if variant.endswith('-dark') else ''}, {clock}"
            draw.text((x + cell / 2, y + cell + 36), text, font=font, fill=(30, 30, 30), anchor="mm")
    sheet.save(out)


def main():
    if subprocess.run(["pgrep", "-f", "qemu-pebble"], capture_output=True).returncode == 0:
        raise SystemExit("an emulator is already running; not touching it")
    work = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tempfile.mkdtemp(prefix="round2-pixel-"))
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
    out = HERE / "pixel.png" if not only else work / "pixel.png"
    compose(work, rows, out)
    print("wrote", out)


if __name__ == "__main__":
    main()
