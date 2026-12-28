// Timeline Quick View: the bottom 57 px are covered, so each layout has a shorter arrangement of
// its own in the 171 px that are left. Included by the face's .c, before canvas_update.
#pragma once

#define QV_H 171

static void qv_time(GContext *ctx, struct tm *tm, int y, int w, int h) {
  char buf[12];
  if (s_time24) snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  else snprintf(buf, sizeof(buf), "%d:%02d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12, tm->tm_min);
  s_ghosts_on = s_ghosts && s_layout != 4;
  s_ink = s_fg;
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_centered(ctx, buf, w, h, 5, GRect(0, y, W, h));
  s_bold7 = 0;
}

// Quiet: weather icon and temperature in the bottom left cell, digits `h` px tall from `y`.
static void qv_weather(GContext *ctx, int y, int w, int h) {
  char buf[8];
  if (s_wx_show) snprintf(buf, sizeof(buf), "%d", s_wx_temp);
  else snprintf(buf, sizeof(buf), "--");
  if (strlen(buf) > 2) w -= 2;
  int ix = (103 - (38 + lcd_width(buf, w, h, 4) + 9)) / 2;
  if (ix < 1) ix = 1;
  const int tx = ix + 38;
  if (s_wx_show) {
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, ix, 40, y + h / 2 - (h < 30 ? 3 : 0), GTextAlignmentLeft);
  }
  s_ghosts_on = s_ghosts;
  s_ink = s_fg;
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, buf, tx, y, w, h, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(tx + lcd_width(buf, w, h, 4) + 5, y + 4), 3);
  graphics_context_set_stroke_width(ctx, 1);
}

// Quiet and Timeline: one reading centred, or three, in their own row between the time and the bottom.
static void qv_readings(GContext *ctx) {
  if (s_reading == RD_THREE) draw_three(ctx, 125, 18, 113, 138);
  else draw_reading(ctx, s_reading, 0, W, 125, 18);
  rule(ctx, 0, W, 138);
}

// Drops the countdown, the sun's path, the low and high and the forecast's title.
static void qv_quiet(GContext *ctx, struct tm *tm, time_t now) {
  draw_date(ctx, tm, G.mx, 0);
  draw_moon(ctx, W - G.mx - 9, 17, 9, now);
  rule(ctx, 0, W, 34);
  if (s_reading) {
    qv_time(ctx, tm, 37, 32, 72);
    rule(ctx, 0, W, 112);
    qv_readings(ctx);
    qv_weather(ctx, 144, 12, 24);
    fc_bars(ctx, fc_offset(), 111, G.step, G.step - 2, 162, 5, 1);
    vrule(ctx, 103, 138, QV_H);
  } else {
    qv_time(ctx, tm, 39, 32, 78);
    rule(ctx, 0, W, 121);
    qv_weather(ctx, 129, 15, 34);
    fc_bars(ctx, fc_offset(), 111, G.step, G.step - 2, 160, 8, 1);
    vrule(ctx, 103, 121, QV_H);
  }
}

// Drops the countdown and the sun's path; with readings, the low and high and the title too.
static void qv_timeline(GContext *ctx, struct tm *tm) {
  char buf[8];
  draw_date(ctx, tm, G.mx, G.date_y);
  if (s_wx_show) {
    const int tw = 8, th = 16, tg = 3, ty = G.date_y + 6;
    snprintf(buf, sizeof(buf), "%d", s_wx_temp);
    int bw = lcd_width(buf, tw, th, tg), tx = W - G.mx - bw - 7;
    s_ghosts_on = false;
    s_ink = s_fg;
    s_bold7 = s_bold_wx;
    set_aa(s_fg);
    lcd_str(ctx, buf, tx, ty, tw, th, tg);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_draw_circle(ctx, GPoint(tx + bw + 4, ty + 2), 2);
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, tx - 46, 44, 17, GTextAlignmentRight);
  }
  rule(ctx, 0, W, 35);
  if (s_reading) {
    qv_time(ctx, tm, 38, 32, 72);
    rule(ctx, 0, W, 112);
    qv_readings(ctx);
    fc_bars(ctx, fc_offset(), 11, 15, 13, 162, 5, 3);
    return;
  }
  qv_time(ctx, tm, 39, 32, 78);
  rule(ctx, 0, W, 120);
  graphics_context_set_text_color(ctx, mix(s_fg, s_bg, 62));
  draw_text(ctx, "NEXT 12H", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(10, 120, 90, 16), GTextAlignmentLeft);
  if (s_wx_show) {   // low / high
    const int hw = 7, hh = 14, hg = 2, hy = 123;
    char lo[8], hi[8];
    snprintf(lo, sizeof(lo), "%d", s_wx_lo);
    snprintf(hi, sizeof(hi), "%d", s_wx_hi);
    int lw = lcd_width(lo, hw, hh, hg), hiw = lcd_width(hi, hw, hh, hg);
    int x = 189 - (lw + 9 + hiw + 6);
    s_ghosts_on = false;
    s_ink = s_fg;
    set_aa(s_fg);
    s_bold7 = s_bold_wx;
    lcd_str(ctx, lo, x, hy, hw, hh, hg);
    lcd_str(ctx, hi, x + lw + 9, hy, hw, hh, hg);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, mix(s_fg, s_bg, 62));
    graphics_draw_line(ctx, GPoint(x + lw + 6, hy + hh), GPoint(x + lw + 9, hy));
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_draw_circle(ctx, GPoint(x + lw + 9 + hiw + 3, hy + 2), 2);
  }
  fc_bars(ctx, fc_offset(), 11, 15, 13, 162, 6, 3);
}

// Smaller digits. Drops the moon and the sun line; one reading takes the low and high's place,
// three take a strip along the bottom.
static void qv_stack(GContext *ctx, struct tm *tm) {
  const bool three = s_reading == RD_THREE;
  const int w = three ? 44 : 50, h = three ? 66 : 74, gap = 5;
  const int line = s_stack_left ? 59 : 140, ax = s_stack_left ? 0 : line + 1, aw = s_stack_left ? line : W - ax;
  const int cx = ax + aw / 2, bottom = three ? 148 : QV_H;
  const int room = s_stack_left ? W - line - 1 : line, x0 = (s_stack_left ? line + 1 : 0) + (room - lcd_width("88", w, h, gap)) / 2;
  char hh[4], mm[4], buf[16];
  if (s_time24) snprintf(hh, sizeof(hh), "%02d", tm->tm_hour);
  else snprintf(hh, sizeof(hh), "%d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12);
  snprintf(mm, sizeof(mm), "%02d", tm->tm_min);
  s_ghosts_on = s_ghosts;
  s_ink = s_fg;
  set_aa(s_fg);
  s_bold7 = s_bold_time;
  lcd_str(ctx, hh, x0 + lcd_width("88", w, h, gap) - lcd_width(hh, w, h, gap), three ? 4 : 7, w, h, gap);
  lcd_str(ctx, mm, x0, three ? 78 : 90, w, h, gap);
  s_bold7 = 0;

  char d[4], mo[4], dd[4];
  for (int i = 0; i < 3; i++) d[i] = DAYS[tm->tm_wday][i] & ~0x20;
  d[3] = 0;
  for (int i = 0; i < 3; i++) mo[i] = MONTHS[tm->tm_mon][i] & ~0x20;
  mo[3] = 0;
  snprintf(dd, sizeof(dd), "%d", tm->tm_mday);
  const int top = three ? 3 : 5, step = three ? 23 : 25;
  lcd14_centered(ctx, d, cx, top, 20, 2, s_accent);
  lcd14_centered(ctx, s_mdy ? mo : dd, cx, top + step, 20, 2, s_fg);
  lcd14_centered(ctx, s_mdy ? dd : mo, cx, top + 2 * step, 20, 2, s_fg);
  const int r1 = three ? 74 : 82;
  vrule(ctx, line, 0, bottom);
  rule(ctx, s_stack_left ? 0 : line, s_stack_left ? line : W, r1);
  if (s_wx_show) {
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, ax, aw, r1 + 15, GTextAlignmentCenter);
    snprintf(buf, sizeof(buf), "%d", s_wx_temp);
    s_ink = s_fg;
    set_aa(s_fg);
    int tw = lcd_width(buf, 11, 21, 3), tx = cx - (tw + 9) / 2, ty = three ? 102 : 112;
    s_bold7 = s_bold_wx;
    lcd_str(ctx, buf, tx, ty, 11, 21, 3);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(tx + tw + 5, ty + 3), 3);
    graphics_context_set_stroke_width(ctx, 1);
  }
  if (!three) rule(ctx, s_stack_left ? 0 : line, s_stack_left ? line : W, 140);
  if (s_reading && !three) {
    draw_reading(ctx, s_reading, ax, aw, 156, 18);
  } else if (s_wx_show) {   // low and high
    char lo[8], hi[8];
    snprintf(lo, sizeof(lo), "%d", s_wx_lo);
    snprintf(hi, sizeof(hi), "%d", s_wx_hi);
    GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    int lw = graphics_text_layout_get_content_size(lo, f, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int hw = graphics_text_layout_get_content_size(hi, f, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int x = cx - (9 + lw + 4 + 9 + hw) / 2, y = three ? 124 : 144;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, y + 9, false);
    graphics_context_set_text_color(ctx, s_fg);
    draw_text(ctx, lo, f, GRect(x + 9, y, lw + 4, 22), GTextAlignmentLeft);
    x += 9 + lw + 4;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, y + 9, true);
    draw_text(ctx, hi, f, GRect(x + 9, y, hw + 4, 22), GTextAlignmentLeft);
  }
  if (three) {
    rule(ctx, 0, W, 148);
    draw_three(ctx, 160, 16, 149, QV_H);
  }
}

// Drops the sun's path and the unit letter.
static void qv_solar(GContext *ctx, struct tm *tm, int now_min) {
  char buf[8];
  s_ghosts_on = false;
  draw_date(ctx, tm, 8, -2);
  solar_bluetooth(ctx, 142, 6);
  solar_battery(ctx, 164, 7);
  rule(ctx, 0, W, 25);
  qv_time(ctx, tm, 29, G.time_w, G.time_h);
  rule(ctx, 0, W, 106);
  solar_row(ctx, now_min, 106);
  rule(ctx, 0, W, 135);
  vrule(ctx, 56, 135, QV_H);
  vrule(ctx, 138, 135, QV_H);
  s_ghosts_on = false;
  s_ink = s_fg;
  if (!s_wx_show) { set_aa(s_fg); lcd_str(ctx, "--", 77, 139, 16, 28, 3); return; }
  graphics_context_set_text_color(ctx, icon_color());
  draw_wx(ctx, s_f_wx, 26, -14, 84, 153, GTextAlignmentCenter);
  snprintf(buf, sizeof(buf), "%d", s_wx_temp);
  const int tw = strlen(buf) > 2 ? 13 : 17, th = 28;
  int bw = lcd_width(buf, tw, th, 3), tx = 98 - (bw + 9) / 2;
  set_aa(s_fg);
  s_bold7 = s_bold_wx;
  lcd_str(ctx, buf, tx, 139, tw, th, 3);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(tx + bw + 6, 142), 2);
  graphics_context_set_stroke_width(ctx, 1);
  GFont g14b = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), g18b = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  graphics_context_set_text_color(ctx, mix(s_fg, s_bg, 62));
  draw_text(ctx, "H", g14b, GRect(148, 136, 14, 18), GTextAlignmentLeft);
  draw_text(ctx, "L", g14b, GRect(148, 153, 14, 18), GTextAlignmentLeft);
  solar_deg_text(ctx, s_wx_hi, g18b, 180, 133, 143, s_fg);
  solar_deg_text(ctx, s_wx_lo, g18b, 180, 150, 160, s_fg);
}

static void paint_quick_view(GContext *ctx, struct tm *tm, time_t now, int now_min) {
  if (s_layout == 2) qv_timeline(ctx, tm);
  else if (s_layout == 3) qv_stack(ctx, tm);
  else if (s_layout == 4) qv_solar(ctx, tm, now_min);
  else qv_quiet(ctx, tm, now);
}
