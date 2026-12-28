// Optional weather readings: chance of rain, UV index, European air quality, wind and gusts.
// One on its own, or three side by side. Each is a symbol and a value in the face's own dots
// and 7-segment digits. Included by the face's .c, after the theme and forecast declarations.
#pragma once

#define PKEY_READING    40
#define PKEY_SLOT       41   // 41..43: left, middle, right
#define PKEY_WIND_UNIT  44
#define PKEY_READ_DATA  45

enum { RD_NONE, RD_RAIN, RD_UV, RD_AQI, RD_WIND, RD_GUSTS, RD_THREE };

static int s_reading = RD_NONE;
static int s_slot[3] = { RD_RAIN, RD_WIND, RD_UV };
static int s_wind_unit;   // 0 km/h, 1 mph, 2 m/s

// Hourly values on the same hours as the forecast, 255 = unknown. Wind direction is 1..8 (where it
// blows, clockwise from north), 0 = unknown.
static struct {
  uint8_t uv[FC_N], wind[FC_N], gusts[FC_N], dir[FC_N];
  int16_t aqi;     // -1 = unknown
  uint8_t unit;    // the wind unit the values are in
} s_rd;

static int tuple_int(Tuple *tp) {
  return (tp->type == TUPLE_CSTRING) ? atoi(tp->value->cstring) : (int)tp->value->int32;
}

static void readings_clear(void) {
  memset(&s_rd, 255, sizeof(s_rd));
  memset(s_rd.dir, 0, sizeof(s_rd.dir));
  s_rd.aqi = -1;
}

static void readings_load(void) {
  readings_clear();
  if (persist_exists(PKEY_READING)) s_reading = persist_read_int(PKEY_READING);
  for (int i = 0; i < 3; i++) if (persist_exists(PKEY_SLOT + i)) s_slot[i] = persist_read_int(PKEY_SLOT + i);
  if (persist_exists(PKEY_WIND_UNIT)) s_wind_unit = persist_read_int(PKEY_WIND_UNIT);
  if (persist_exists(PKEY_READ_DATA)) persist_read_data(PKEY_READ_DATA, &s_rd, sizeof(s_rd));
}

static void read_hours(DictionaryIterator *iter, uint32_t key, uint8_t *into) {
  Tuple *tp = dict_find(iter, key);
  if (tp && tp->length >= FC_N) memcpy(into, tp->value->data, FC_N);
}

static void readings_inbox(DictionaryIterator *iter) {
  Tuple *tp;
  if ((tp = dict_find(iter, MESSAGE_KEY_READING))) { s_reading = tuple_int(tp); persist_write_int(PKEY_READING, s_reading); }
  const uint32_t slots[3] = { MESSAGE_KEY_SLOT1, MESSAGE_KEY_SLOT2, MESSAGE_KEY_SLOT3 };
  for (int i = 0; i < 3; i++) {
    if ((tp = dict_find(iter, slots[i]))) { s_slot[i] = tuple_int(tp); persist_write_int(PKEY_SLOT + i, s_slot[i]); }
  }
  if ((tp = dict_find(iter, MESSAGE_KEY_WIND_UNIT))) { s_wind_unit = tuple_int(tp); persist_write_int(PKEY_WIND_UNIT, s_wind_unit); }
  if (!dict_find(iter, MESSAGE_KEY_WX_OK)) return;   // only a weather push carries readings
  readings_clear();   // whatever this push leaves out is no longer current
  read_hours(iter, MESSAGE_KEY_R_UV, s_rd.uv);
  read_hours(iter, MESSAGE_KEY_R_WIND, s_rd.wind);
  read_hours(iter, MESSAGE_KEY_R_GUSTS, s_rd.gusts);
  read_hours(iter, MESSAGE_KEY_R_DIR, s_rd.dir);
  if ((tp = dict_find(iter, MESSAGE_KEY_R_AQI))) s_rd.aqi = tuple_int(tp);
  if ((tp = dict_find(iter, MESSAGE_KEY_R_UNIT))) s_rd.unit = tuple_int(tp);
  persist_write_data(PKEY_READ_DATA, &s_rd, sizeof(s_rd));
}

// How many hours past the first forecast sample it is now; -1 without a usable forecast.
static int fc_offset(void) {
  if (s_fc_hour < 0) return -1;
  time_t now = time(NULL);
  int off = (localtime(&now)->tm_hour - s_fc_hour + 24) % 24;
  return off > FC_N - FC_SHOW ? -1 : off;
}

// The value of a reading now, -1 when unknown. Rain is the highest of this hour and the next two.
static int reading_value(int kind) {
  int at = fc_offset();
  if (!s_wx_show || at < 0) return -1;
  if (kind == RD_AQI) return s_rd.aqi;
  if (kind == RD_RAIN) {
    int most = 0;
    for (int i = at; i < at + 3 && i < FC_N; i++) if (s_fc_p[i] > most) most = s_fc_p[i];
    return most;
  }
  if ((kind == RD_WIND || kind == RD_GUSTS) && s_rd.unit != s_wind_unit) return -1;
  int v = kind == RD_UV ? s_rd.uv[at] : kind == RD_WIND ? s_rd.wind[at] : s_rd.gusts[at];
  return v == 255 ? -1 : v;
}

// Aura's ramps (docs/PALETTE.md), darkened on a light background: chance of rain in deepening
// blues, UV by the WHO bands, the European air quality bands with blue as best, wind by Beaufort.
// The six two-colour schemes keep their own accent instead.
static GColor reading_colour(int kind, int v) {
  if (v < 0) return mix(s_fg, s_bg, 62);
  if (s_preset > 0 && !is_aura()) return icon_color();
  const bool light = luma(s_bg) > 1500;
  const uint32_t yellow = light ? 0xAA5500 : 0xFFFF00, green = light ? 0x005500 : 0x00FF00,
                 orange = 0xFF5500, red = light ? 0xAA0000 : 0xFF0000, violet = light ? 0x5500AA : 0xAA55FF;
  uint32_t c;
  if (kind == RD_RAIN) {
    c = v < 20 ? (light ? 0x0055AA : 0xAAFFFF) : v < 50 ? (light ? 0x0055AA : 0x55AAFF)
        : v < 80 ? 0x0055FF : (light ? 0x0000AA : 0x5555FF);
  } else if (kind == RD_UV) {
    c = v < 3 ? green : v < 6 ? yellow : v < 8 ? orange : v < 11 ? red : violet;
  } else if (kind == RD_AQI) {
    c = v < 20 ? (light ? 0x0055AA : 0x00AAFF) : v < 40 ? green : v < 60 ? yellow : v < 80 ? red
        : v < 100 ? 0xAA0000 : violet;
  } else {
    int kmh = s_wind_unit == 1 ? v * 161 / 100 : s_wind_unit == 2 ? v * 36 / 10 : v;
    c = kmh < 12 ? (light ? 0x0055AA : 0xAAFFFF) : kmh < 20 ? (light ? 0x00AA55 : 0x55FFAA) : kmh < 29 ? green
        : kmh < 39 ? yellow : kmh < 50 ? orange : kmh < 62 ? 0xFF5555 : kmh < 89 ? red : violet;
  }
  GColor out = GColorFromHEX(c);
  return abs(luma(out) - luma(s_bg)) < 600 ? s_fg : out;
}

// Symbols, 7 x 6 dots: drop, sun, leaf, wind, windsock, and the arrows for where the wind blows.
static const uint8_t RD_ICONS[5][6] = {
  { 0x08, 0x08, 0x1C, 0x3E, 0x3E, 0x1C },
  { 0x49, 0x1C, 0x7F, 0x1C, 0x49, 0x00 },
  { 0x03, 0x0F, 0x1E, 0x3E, 0x2C, 0x40 },
  { 0x0C, 0x02, 0x7C, 0x00, 0x7E, 0x01 },
  { 0x70, 0x7C, 0x7F, 0x7C, 0x40, 0x40 },
};
static const uint8_t RD_ARROWS[8][6] = {
  { 0x18, 0x3C, 0x7E, 0x18, 0x18, 0x18 },
  { 0x1F, 0x07, 0x0F, 0x1D, 0x38, 0x70 },
  { 0x04, 0x06, 0x7F, 0x7F, 0x06, 0x04 },
  { 0x70, 0x38, 0x1D, 0x0F, 0x07, 0x1F },
  { 0x18, 0x18, 0x18, 0x7E, 0x3C, 0x18 },
  { 0x07, 0x0E, 0x5C, 0x78, 0x70, 0x7C },
  { 0x10, 0x30, 0x7F, 0x7F, 0x30, 0x10 },
  { 0x7C, 0x70, 0x78, 0x5C, 0x0E, 0x07 },
};

// The symbol in 2 px dots, solid so that its colour carries at a glance.
static void draw_symbol(GContext *ctx, int kind, int x, int y, GColor c) {
  const uint8_t *g = RD_ICONS[kind - RD_RAIN];
  int at = fc_offset();
  if (kind == RD_WIND && at >= 0 && s_wx_show && s_rd.dir[at] >= 1 && s_rd.dir[at] <= 8) g = RD_ARROWS[s_rd.dir[at] - 1];
  for (int r = 0; r < 6; r++) {
    for (int i = 0; i < 7; i++) {
      if (!(g[r] & (0x40 >> i))) continue;
      graphics_context_set_fill_color(ctx, c);
      graphics_fill_rect(ctx, GRect(x + i * 2, y + r * 2, 2, 2), 0, GCornerNone);
    }
  }
}

// One reading centred in [x, x + w) on row `cy`, its digits `dh` px tall.
static void draw_reading(GContext *ctx, int kind, int x, int w, int cy, int dh) {
  if (kind < RD_RAIN || kind > RD_GUSTS) return;
  int v = reading_value(kind);
  char b[8];
  if (v < 0) snprintf(b, sizeof(b), "--");
  else snprintf(b, sizeof(b), "%d", v);
  const int gap = 2, pw = kind == RD_RAIN && v >= 0 ? 9 : 0;
  int dw = dh * 56 / 100;
  while (dw > 7 && 14 + 5 + lcd_width(b, dw, dh, gap) + pw > w - 2) dw--;
  const int bw = lcd_width(b, dw, dh, gap), x0 = x + (w - (14 + 5 + bw + pw)) / 2, y = cy - dh / 2;
  draw_symbol(ctx, kind, x0, cy - 6, reading_colour(kind, v));
  s_ghosts_on = false;
  s_ink = s_fg;
  s_bold7 = s_bold_wx;
  set_aa(s_fg);
  lcd_str(ctx, b, x0 + 19, y, dw, dh, gap);
  s_bold7 = 0;
  s_ghosts_on = s_ghosts;
  if (pw) {   // a small percent sign standing on the digits' baseline
    const int px = x0 + 19 + bw + 2, py = y + dh - 8;
    graphics_context_set_fill_color(ctx, s_fg);
    graphics_fill_rect(ctx, GRect(px, py, 2, 2), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(px + 5, py + 6, 2, 2), 0, GCornerNone);
    for (int i = 0; i < 8; i++) graphics_fill_rect(ctx, GRect(px + 6 - i * 6 / 7, py + i, 1, 1), 0, GCornerNone);
  }
}

// The three chosen readings across the width, with a separator between each from y0 to y1.
static void draw_three(GContext *ctx, int cy, int dh, int y0, int y1) {
  for (int i = 0; i < 3; i++) draw_reading(ctx, s_slot[i], i * 200 / 3, 200 / 3, cy, dh);
  vrule(ctx, 66, y0, y1);
  vrule(ctx, 133, y0, y1);
}
