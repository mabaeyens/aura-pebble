// Anti-aliased shapes for the complication symbols, on top of pebble-fctx (MIT, see
// THIRD_PARTY_NOTICES.md). Coordinates are whole pixels; lines, circles and polygons are centred on
// them, rectangles cover them. One fill per shape, so shapes that overlap never cancel out.
#pragma once
#include <pebble.h>
#include <@pblkit/pebble-fctx/fctx.h>

static FContext s_v;
static bool s_v_open;
static GColor s_v_ink;
static int s_v_width = 1;

// Open once for the area the symbols live in, and close when they are all drawn.
static void v_open(GContext *ctx, GRect area) { s_v_open = fctx_init_context_rect(&s_v, ctx, area); }
static void v_close(void) {
  if (s_v_open) fctx_deinit_context(&s_v);
  s_v_open = false;
}

static void v_color(GColor col) { s_v_ink = col; }
static void v_width(int w) { s_v_width = w; }

static bool v_begin(void) {
  if (!s_v_open) return false;
  fctx_set_fill_color(&s_v, s_v_ink);
  fctx_begin_fill(&s_v);
  return true;
}
static void v_end(void) { fctx_end_fill(&s_v); }

static FPoint v_mid(int x, int y) { return FPoint(INT_TO_FIXED(x) + 8, INT_TO_FIXED(y) + 8); }

static void v_circle(int x, int y, int r) {
  if (!v_begin()) return;
  fctx_draw_arc(&s_v, v_mid(x, y), 0, INT_TO_FIXED(r) + 8, 0, TRIG_MAX_ANGLE);
  v_end();
}

// Part of a disc or ring, clockwise from twelve o'clock.
static void v_arc(int x, int y, int inner, int outer, int32_t to) {
  if (!v_begin()) return;
  fctx_draw_arc(&s_v, v_mid(x, y), INT_TO_FIXED(inner), INT_TO_FIXED(outer) + 8, 0, to);
  v_end();
}

static void v_box(GRect r, int radius) {
  FRect box = { FPointI(r.origin.x, r.origin.y), { INT_TO_FIXED(r.size.w), INT_TO_FIXED(r.size.h) } };
  fctx_draw_round_rect(&s_v, box, INT_TO_FIXED(radius));
}

static void v_rect(GRect r, int radius) {
  if (!v_begin()) return;
  v_box(r, radius);
  v_end();
}

// A rounded frame, `t` thick: two outlines in one even-odd fill leave the middle open.
static void v_frame(GRect r, int radius, int t) {
  if (!v_begin()) return;
  v_box(r, radius);
  v_box(grect_inset(r, GEdgeInsets(t)), radius - t > 1 ? radius - t : 1);
  v_end();
}

static void v_line(int x0, int y0, int x1, int y1) {
  if (!v_begin()) return;
  fctx_draw_line(&s_v, v_mid(x0, y0), v_mid(x1, y1), INT_TO_FIXED(s_v_width), FCapRound);
  v_end();
}

// A bent line: part of a circle of radius r, in degrees clockwise from twelve o'clock.
static void v_curl(int x, int y, int r, int from, int to) {
  if (!v_begin()) return;
  fctx_draw_arc_line(&s_v, v_mid(x, y), INT_TO_FIXED(r) + 8, INT_TO_FIXED(s_v_width),
                     TRIG_MAX_ANGLE * from / 360, TRIG_MAX_ANGLE * to / 360, FCapRound);
  v_end();
}

// A straight-sided shape around (cx, cy), turned by a trig angle.
static void v_polygon(int cx, int cy, const GPoint *p, int n, int32_t angle) {
  if (!v_begin()) return;
  int32_t sn = sin_lookup(angle), cs = cos_lookup(angle);
  for (int i = 0; i < n; i++) {
    int32_t x = INT_TO_FIXED(p[i].x), y = INT_TO_FIXED(p[i].y);
    FPoint q = v_mid(cx, cy);
    q.x += (x * cs - y * sn) / TRIG_MAX_RATIO;
    q.y += (x * sn + y * cs) / TRIG_MAX_RATIO;
    if (i) fctx_line_to(&s_v, q); else fctx_move_to(&s_v, q);
  }
  fctx_close_path(&s_v);
  v_end();
}

// A closed outline of cubic curves around (cx, cy): a start point, then control, control, end.
static void v_shape(int cx, int cy, const int8_t (*p)[2], int n) {
  if (!v_begin()) return;
#define V_AT(i) v_mid(cx + p[i][0], cy + p[i][1])
  fctx_move_to(&s_v, V_AT(0));
  for (int i = 1; i + 2 < n; i += 3) fctx_curve_to(&s_v, V_AT(i), V_AT(i + 1), V_AT(i + 2));
#undef V_AT
  fctx_close_path(&s_v);
  v_end();
}
