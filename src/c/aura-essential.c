#include <pebble.h>
#include "vector.h"

// Aura Essential watchface
// A close homage to the "Essential" layout (Kiezel), sized natively for the
// Pebble Time 2 (200x228, 64-colour): three horizontal blocks. The top block
// carries three configurable icon + label complications (big icons, big bold
// numbers); the middle band holds a large clock; the bottom block is a clean
// empty colour strip. Everything is configurable from the phone (Clay): each of
// the three slots (steps / heart rate / battery / day of week / weather), the
// three block colours and the separator. Content colour (black
// or white) is derived from each block's luminance so text always reads.
// Weather arrives over AppMessage (Open-Meteo, no API key); the rest is
// standalone.

// ---- Complication kinds (values shared with src/pkjs/config.js) -----------
#define C_NONE    0
#define C_STEPS   1
#define C_HEART   2
#define C_BATTERY 3
#define C_DAY     4
#define C_WEATHER 5
#define C_PHONE   6
#define C_RAIN    7   // chance of rain, %
#define C_UV      8
#define C_AQI     9   // European air quality index
#define C_WIND    10
#define C_GUSTS   11
#define READINGS  5   // C_RAIN..C_GUSTS

// ---- Glyphs for a phone reading (values shared with src/pkjs/phone.js) -----
#define PH_THERMOMETER 1
#define PH_GAUGE       2

// ---- Weather categories (coarse WMO buckets) ------------------------------
#define WX_CLEAR  0
#define WX_PARTLY 1
#define WX_CLOUD  2
#define WX_FOG    3
#define WX_RAIN   4
#define WX_SNOW   5
#define WX_STORM  6

// ---- Palette (index shared with config.js COLOR_OPTIONS) ------------------
static const uint32_t COLOR_HEX[10] = {
  0xFF5500, 0x00AAFF, 0x00AA00, 0xFFFF00, 0xFF0000,
  0x5500AA, 0x000000, 0xFFFFFF, 0x555555, 0xAAAAAA
};

// ---- Persist keys (own numbering, distinct from the AppMessage keys) -------
#define PKEY_SLOT1     1
#define PKEY_SLOT2     2
#define PKEY_SLOT3     3
#define PKEY_WX_TEMP   5
#define PKEY_WX_CODE   6
#define PKEY_WX_OK     7
#define PKEY_TOPCOLOR  10
#define PKEY_BANDCOLOR 11
// 12 held the clock font, removed: do not reuse it.
#define PKEY_SEPCOLOR  13
#define PKEY_BOTCOLOR  14
#define PKEY_COMPCOLOR 15
#define PKEY_TIMECOLOR 16
#define PKEY_PH_TEXT   20   // 20..22, one per slot
#define PKEY_PH_KIND   23   // 23..25
#define PKEY_PH_FILL   26   // 26..28
#define PKEY_PH_TIME   29   // 29..31
#define PKEY_REFRESH   17   // seconds between health-driven redraws; 60 = the minute tick only
#define PKEY_WX_TIME   18   // when the last weather arrived
#define PKEY_READING   32   // 32..36, rain, UV, air quality, wind, gusts
#define PKEY_WIND_DIR  37

#define WX_STALE_S (6 * 3600)   // older than this, weather is hidden, not shown as current

// Pull in the MESSAGE_KEY_* ids from the generated header rather than declaring
// them extern by hand. pebble-tool 5.0.40 emits them as extern uint32_t globals
// (defined in message_keys.auto.c) while 5.0.39 (what CloudPebble runs) emits
// them as #define macros with no globals to link against; including the header
// works with either convention, hand-written externs only work with the former.
#include "message_keys.auto.h"

static Window *s_window;
static Layer  *s_layer;

static int  s_slot[3]  = { C_DAY, C_STEPS, C_BATTERY };  // default top row (Essential + one)
static int  s_top      = 0;   // top block colour index
static int  s_band     = 7;   // time band colour index (white)
static int  s_bot      = 0;   // bottom block colour index
static int  s_sep      = 6;   // separator colour index (black); -1 = off
static int  s_comp     = 7;   // complication fill colour index (white)
static int  s_timecol  = -1;  // time digit colour index; -1 = auto by band luminance
static int  s_refresh  = 60;  // seconds between health-driven redraws; 60 = minute tick only (best battery)
static int  s_wx_temp  = 0;
static int  s_wx_code  = 0;
static bool s_wx_ok    = false;
static int  s_wx_time  = 0;    // arrival of that weather
static int  s_reading[READINGS] = { -1, -1, -1, -1, -1 };   // -1 = not known
static int  s_wind_dir = -1;   // degrees the wind blows towards, -1 = not known

static char s_ph_text[3][8];   // phone reading per slot, as the phone formatted it
static int  s_ph_kind[3];
static int  s_ph_fill[3] = { -1, -1, -1 };   // level within its range, -1 = no range
static int  s_ph_time[3];

static bool phone_ok(int i) {
  return s_ph_text[i][0] && (int)time(NULL) - s_ph_time[i] < WX_STALE_S;
}

static bool weather_ok(void) {
  return s_wx_ok && (int)time(NULL) - s_wx_time < WX_STALE_S;
}

static GFont s_f_num;     // numeric complication labels, LECO (segmented)
static GFont s_f_date;    // larger LECO for the date inside the calendar
static GFont s_f_time;    // the clock, bundled LECO 1976: the system LECO stops at 60
static GFont s_f_day;     // weekday word, bundled LECO 1976 (letters + numbers)

static GColor palette(int i) {
  if (i < 0 || i > 9) i = 0;
  return GColorFromHEX(COLOR_HEX[i]);
}

// Black on bright backgrounds, white on dark ones. GColor8 channels are 2-bit.
static GColor content_on(GColor bg) {
  int lum = bg.r * 2 + bg.g * 3 + bg.b;   // 0..18, green weighted
  return (lum >= 9) ? GColorBlack : GColorWhite;
}

static void upcase(char *s) {
  for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32;
}

static int today_steps(void) {
#if defined(PBL_HEALTH)
  HealthServiceAccessibilityMask m =
      health_service_metric_accessible(HealthMetricStepCount, time_start_of_today(), time(NULL));
  if (m & HealthServiceAccessibilityMaskAvailable)
    return (int)health_service_sum_today(HealthMetricStepCount);
#endif
  return -1;
}

static int current_hr(void) {
#if defined(PBL_HEALTH)
  HealthValue v = health_service_peek_current_value(HealthMetricHeartRateBPM);
  if (v > 0) return (int)v;
#endif
  return -1;
}

static int wx_category(int code) {
  if (code == 0) return WX_CLEAR;
  if (code <= 2) return WX_PARTLY;         // 1 mainly clear, 2 partly cloudy: sun + cloud
  if (code == 3) return WX_CLOUD;          // 3 overcast: plain cloud, no sun
  if (code == 45 || code == 48) return WX_FOG;
  if (code >= 71 && code <= 77) return WX_SNOW;
  if (code >= 85 && code <= 86) return WX_SNOW;
  if (code >= 95) return WX_STORM;
  if (code >= 51) return WX_RAIN;   // 51-67 drizzle/rain, 80-82 showers
  return WX_CLOUD;
}

static bool shows_weather(int type) {
  return type == C_WEATHER || (type >= C_RAIN && type <= C_GUSTS);
}

// ---- Complication icons (drawn in code, ~40px, so the face carries no PNGs) -

#define ICON_CY 49   // vertical centre of the complication icon
#define LABEL_Y 81   // top of the complication label
#define LECO_26_TOP 8   // blank rows above a digit in LECO 26

static void icon_heart(int cx, int cy) {
  static const int8_t P[][2] = { { 0, -10 }, { 3, -18 }, { 20, -20 }, { 20, -6 }, { 20, 4 }, { 8, 12 }, { 0, 19 },
    { -8, 12 }, { -20, 4 }, { -20, -6 }, { -20, -20 }, { -3, -18 }, { 0, -10 } };
  v_shape(cx, cy, P, ARRAY_LENGTH(P));
}

// The steps shoe, after the original Essential icon: the outline, then its seams on top.
static void icon_shoe(int cx, int cy) {
  static const int8_t P[][2] = { { -22, -4 }, { -18, -9 }, { -14, -14 }, { -9, -17 }, { -5, -19 }, { -1, -19 }, { 0, -16 }, { 1, -12 }, { 4, -10 }, { 7, -10 }, { 11, -10 }, { 10, -7 }, { 10, -3 }, { 10, 1 }, { 9, 4 }, { 11, 5 }, { 15, 9 }, { 23, 9 }, { 23, 15 }, { 23, 18 }, { 21, 18 }, { 18, 18 }, { 11, 18 }, { 4, 18 }, { -2, 18 }, { -5, 18 }, { -20, 2 }, { -22, -1 }, { -24, -3 }, { -23, -4 }, { -22, -4 } };
  v_shape(cx, cy, P, ARRAY_LENGTH(P));
}
static void shoe_detail(int cx, int cy, GColor col) {
  v_color(col);
  v_width(3);
  v_line(cx - 18, cy - 6, cx + 0, cy + 12);
  v_line(cx + 0, cy + 12, cx + 20, cy + 12);
  v_line(cx - 9, cy - 14, cx - 9, cy - 3);
  v_line(cx + 3, cy - 4, cx + 8, cy - 4);
  v_line(cx + 3, cy + 2, cx + 8, cy + 2);
}

// The charge level inside the battery: fills from the bottom, empties toward it.
static void battery_level(int cx, int cy, GColor col, int pct) {
  int inner = 21, fill = inner * pct / 100;
  if (fill <= 0) return;
  v_color(col);
  v_rect(GRect(cx - 6, cy - 7 + (inner - fill), 13, fill), 1);
}

// A vertical battery with its pole standing clear of the case.
static void icon_battery(int cx, int cy, GColor col, int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  v_rect(GRect(cx - 5, cy - 23, 11, 9), 2);
  v_frame(GRect(cx - 14, cy - 15, 29, 37), 5, 4);
  battery_level(cx, cy, col, pct);
}

// The part of a phone reading's glyph that shows its level.
static void phone_level(int cx, int cy, GColor col, int kind, int fill) {
  if (fill < 0) return;
  v_color(col);
  if (kind == PH_THERMOMETER) {
    int h = 22 * fill / 100;
    v_rect(GRect(cx - 2, cy + 9 - h, 5, h + 3), 2);
  } else if (kind == PH_GAUGE) {
    if (fill > 0) v_arc(cx, cy, 0, 11, TRIG_MAX_ANGLE * fill / 100);
  } else if (fill > 3) {
    int h = 27 * fill / 100;
    v_rect(GRect(cx - 7, cy + 15 - h, 15, h), 3);
  }
}

static void icon_phone(int cx, int cy, GColor col, int kind, int fill) {
  if (kind == PH_THERMOMETER) {
    v_frame(GRect(cx - 7, cy - 21, 15, 36), 7, 4);
    v_circle(cx, cy + 12, 10);
  } else if (kind == PH_GAUGE) {
    v_arc(cx, cy, 15, 19, TRIG_MAX_ANGLE);
    if (fill < 0) v_circle(cx, cy, 5);
  } else {
    v_frame(GRect(cx - 13, cy - 21, 27, 43), 8, 3);
    v_rect(GRect(cx - 5, cy - 16, 11, 3), 1);   // speaker
  }
  phone_level(cx, cy, col, kind, fill);
}

// The calendar page; the black outline comes from the draw_comp halo, and the rings and day
// number are added by calendar_detail.
// An even-width number cannot centre on an odd-width page, so on those days the page and the right
// ring are 1px further right. LECO 26 advances: 16px, the 1 is 14, the 7 is 15.
static int day_is_even(int mday) {
  int tens = mday / 10, ones = mday % 10, first = tens ? tens : ones;
  int ink = -((first == 1 || first == 7) ? 1 : 2) - 1;   // the advances, less the side bearings
  for (int n = mday; n; n /= 10) ink += n % 10 == 1 ? 14 : n % 10 == 7 ? 15 : 16;
  return !(ink & 1);
}
static int today(void) {
  time_t now = time(NULL);
  return localtime(&now)->tm_mday;
}

static void icon_calendar(int cx, int cy) {
  v_rect(GRect(cx - 20, cy - 17, 41 + day_is_even(today()), 42), 4);
}

// As on the original: two rings through the top edge, each ending in a foot, and the day of the month.
static void calendar_detail(GContext *ctx, int cx, int cy, int mday) {
  GColor on = content_on(palette(s_comp));   // stays readable on a dark calendar
  v_color(on);
  int even = day_is_even(mday);
  for (int i = 0; i < 2; i++) {
    int dx = i ? 9 + even : -9;
    v_width(3);
    v_line(cx + dx, cy - 22, cx + dx, cy - 8);
    v_width(4);
    v_line(cx + dx - 4, cy - 7, cx + dx + 4, cy - 7);
  }
  char d[3];
  snprintf(d, sizeof(d), "%d", mday);
  graphics_context_set_text_color(ctx, on);
  GFont df = s_f_date;
  // Centred on its ink, both ways: across the page, and between the feet of the rings and the
  // bottom edge. The text box is not the ink: LECO has side bearings and a tall line.
  int left = (d[0] == '1' || d[0] == '7') ? 1 : 2, right = 1;
  int adv = graphics_text_layout_get_content_size(
      d, df, GRect(0, 0, 60, 40), GTextOverflowModeFill, GTextAlignmentLeft).w;
  int ink = adv - left - right;
  GRect box = GRect(cx - (ink - 1) / 2 - left, cy + 1 - LECO_26_TOP, adv + 2, 32);
  graphics_draw_text(ctx, d, df, box, GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void wx_cloud(int cx, int cy) {
  static const int8_t P[][2] = { { -14, 11 }, { -19, 11 }, { -22, 8 }, { -22, 3 }, { -22, -2 }, { -19, -5 }, { -15, -5 },
    { -17, -13 }, { -11, -18 }, { -4, -18 }, { 2, -18 }, { 7, -15 }, { 8, -9 }, { 14, -11 }, { 19, -7 }, { 18, -1 },
    { 21, 0 }, { 22, 2 }, { 22, 4 }, { 22, 9 }, { 18, 11 }, { 14, 11 }, { 6, 11 }, { -6, 11 }, { -14, 11 } };
  v_shape(cx, cy, P, ARRAY_LENGTH(P));
}

// Outlines are the icon stamped on a ring ~3px out; the icons are solid shapes,
// so 12 stamps fill the same ~3px disc that every offset within it would.
static const int8_t RING[12][2] = {
  { 3, 1 }, { 3, -1 }, { -3, 1 }, { -3, -1 }, { 1, 3 }, { -1, 3 },
  { 1, -3 }, { -1, -3 }, { 2, 2 }, { 2, -2 }, { -2, 2 }, { -2, -2 }
};

static void wx_sun(int cx, int cy, int r) {
  v_circle(cx, cy, r);
  v_width(4);
  for (int i = 0; i < 8; i++) {
    int32_t a = TRIG_MAX_ANGLE * i / 8;
    int s = sin_lookup(a), c = cos_lookup(a);
    v_line(cx + (r + 5) * s / TRIG_MAX_RATIO, cy - (r + 5) * c / TRIG_MAX_RATIO,
           cx + (r + 9) * s / TRIG_MAX_RATIO, cy - (r + 9) * c / TRIG_MAX_RATIO);
  }
}

// The sun drawn on top of the cloud. In the fill pass it gets its own 3px black
// halo -- the same disc the outer halo uses -- so its ring over the cloud matches
// its outward outline and it reads as genuinely sitting on top of the cloud. In
// the outer-halo passes (fill == black) that local halo is skipped so it doesn't
// compound with the outer halo into a thicker outward outline.
static void wx_sun_outlined(int cx, int cy, GColor fill, int r) {
  if (!gcolor_equal(fill, GColorBlack)) {
    v_color(GColorBlack);
    for (int i = 0; i < 12; i++) wx_sun(cx + RING[i][0], cy + RING[i][1], r);
    // the thin ray tips also need the four straight offsets, or each shows a nick
    for (int i = -3; i <= 3; i += 6) {
      wx_sun(cx + i, cy, r);
      wx_sun(cx, cy + i, r);
    }
  }
  v_color(fill);
  wx_sun(cx, cy, r);
}

static void icon_weather(int cx, int cy, GColor col, int code, bool ok) {
  int kind = ok ? wx_category(code) : WX_CLOUD;
  if (kind == WX_CLEAR) { wx_sun(cx, cy, 12); return; }
  if (kind == WX_PARTLY) {   // the cloud first, so the sun on top is seen whole
    wx_cloud(cx + 5, cy + 6);
    wx_sun_outlined(cx - 9, cy - 9, col, 8);
    return;
  }
  if (kind == WX_CLOUD) { wx_cloud(cx, cy); return; }
  wx_cloud(cx, cy - 7);
  v_width(4);
  if (kind == WX_FOG) {
    v_line(cx - 18, cy + 13, cx + 11, cy + 13);
    v_line(cx - 11, cy + 22, cx + 18, cy + 22);
  } else if (kind == WX_RAIN) {
    for (int x = -11; x <= 15; x += 13) v_line(cx + x, cy + 14, cx + x - 4, cy + 23);
  } else if (kind == WX_SNOW) {
    v_circle(cx - 12, cy + 15, 3);
    v_circle(cx, cy + 22, 3);
    v_circle(cx + 12, cy + 15, 3);
  } else {
    static const GPoint BOLT[] = { { 0, 1 }, { -10, 18 }, { -2, 18 }, { -6, 31 }, { 10, 11 }, { 2, 11 }, { 8, 1 } };
    v_polygon(cx, cy, BOLT, ARRAY_LENGTH(BOLT), 0);
  }
}

// Three lines of wind, the outer two curling away.
static void icon_gusts(int cx, int cy) {
  v_width(5);
  v_line(cx - 18, cy - 9, cx + 9, cy - 9);
  v_curl(cx + 9, cy - 14, 5, 300, 180);
  v_line(cx - 18, cy + 1, cx + 18, cy + 1);
  v_line(cx - 18, cy + 11, cx + 9, cy + 11);
  v_curl(cx + 9, cy + 16, 5, 0, 240);
}

// The symbols of the rain, UV, air quality, wind and gust readings.
static void icon_reading(int type, int cx, int cy) {
  if (type == C_RAIN) {   // a drop
    static const int8_t P[][2] = { { 0, -21 }, { 3, -13 }, { 13, -3 }, { 13, 7 }, { 13, 14 }, { 7, 20 }, { 0, 20 },
      { -7, 20 }, { -13, 14 }, { -13, 7 }, { -13, -3 }, { -3, -13 }, { 0, -21 } };
    v_shape(cx, cy, P, ARRAY_LENGTH(P));
  } else if (type == C_UV) {   // sunglasses
    static const int8_t L[][2] = { { -24, -7 }, { -18, -9 }, { -8, -9 }, { -3, -7 }, { -2, 3 }, { -6, 11 }, { -13, 11 },
      { -21, 11 }, { -24, 3 }, { -24, -7 } };
    static const int8_t R[][2] = { { 24, -7 }, { 18, -9 }, { 8, -9 }, { 3, -7 }, { 2, 3 }, { 6, 11 }, { 13, 11 },
      { 21, 11 }, { 24, 3 }, { 24, -7 } };
    v_shape(cx, cy, L, ARRAY_LENGTH(L));
    v_shape(cx, cy, R, ARRAY_LENGTH(R));
    v_width(4);
    v_line(cx - 4, cy - 6, cx + 4, cy - 6);
    v_line(cx - 23, cy - 6, cx - 27, cy - 10);
    v_line(cx + 23, cy - 6, cx + 27, cy - 10);
  } else if (type == C_AQI) {   // a cloud with two arrows rising into it: what is in the air
    wx_cloud(cx, cy - 9);
    static const GPoint ARROW[] = { { 0, 9 }, { 7, 17 }, { 3, 17 }, { 3, 26 }, { -3, 26 }, { -3, 17 }, { -7, 17 } };
    v_polygon(cx - 9, cy, ARROW, ARRAY_LENGTH(ARROW), 0);
    v_polygon(cx + 9, cy, ARROW, ARRAY_LENGTH(ARROW), 0);
  } else if (type == C_WIND && s_wind_dir >= 0 && weather_ok()) {   // an arrow, where it blows to
    static const GPoint ARROW[] = { { 0, -21 }, { 15, 17 }, { 0, 8 }, { -15, 17 } };
    v_polygon(cx, cy, ARROW, ARRAY_LENGTH(ARROW), TRIG_MAX_ANGLE * s_wind_dir / 360);
  } else {
    icon_gusts(cx, cy);
  }
}

// Draw one complication's ICON at a pixel offset in one colour. Called many
// times to build the black outline, then once more for the fill on top.
static void render_icon(int type, int slot, int cx, int dx, int dy, GColor col) {
  int icx = cx + dx, icy = ICON_CY + dy;
  v_color(col);
  switch (type) {
    case C_STEPS:   icon_shoe(icx, icy); break;
    case C_HEART:   icon_heart(icx, icy); break;
    case C_BATTERY: icon_battery(icx, icy, col, battery_state_service_peek().charge_percent); break;
    case C_DAY:     icon_calendar(icx, icy); break;
    case C_PHONE:   icon_phone(icx, icy, col, s_ph_kind[slot], phone_ok(slot) ? s_ph_fill[slot] : -1); break;
    case C_WEATHER: icon_weather(icx, icy, col, s_wx_code, weather_ok()); break;
    case C_RAIN: case C_UV: case C_AQI: case C_WIND: case C_GUSTS:
      icon_reading(type, icx, icy); break;
    default: break;
  }
}

// The label under an icon, and the font it uses. Empty when there is nothing to show.
static GFont comp_label(int type, int slot, char *label, size_t n) {
  label[0] = '\0';
  switch (type) {
    case C_STEPS: {
      int s = today_steps();
      int th = s / 1000;
      if (s >= 1000 && th < 10) snprintf(label, n, "%d,%02d", th, (s % 1000) / 10);   // 3,88
      else if (s >= 1000) snprintf(label, n, "%d,%d", th, (s % 1000) / 100);           // 10,1 (2-digit thousands: 1 decimal keeps it to 3 sig figs)
      else if (s >= 0) snprintf(label, n, "%d", s);
      break;
    }
    case C_HEART: {
      int hr = current_hr();
      if (hr > 0) snprintf(label, n, "%d", hr);
      break;
    }
    case C_BATTERY: {
      BatteryChargeState b = battery_state_service_peek();
      snprintf(label, n, "%d", b.charge_percent);   // LECO has no '%'
      break;
    }
    case C_DAY: {
      time_t now = time(NULL);
      struct tm *t = localtime(&now);
      strftime(label, n, "%a", t);
      upcase(label);
      return s_f_day;
    }
    case C_WEATHER:
      if (weather_ok()) snprintf(label, n, "%d", s_wx_temp);   // LECO has no degree
      else snprintf(label, n, "--");                      // no data, so the cloud isn't read as overcast
      break;
    case C_PHONE:
      snprintf(label, n, "%s", phone_ok(slot) ? s_ph_text[slot] : "--");
      break;
    case C_RAIN: case C_UV: case C_AQI: case C_WIND: case C_GUSTS:
      if (weather_ok() && s_reading[type - C_RAIN] >= 0) snprintf(label, n, "%d", s_reading[type - C_RAIN]);
      else snprintf(label, n, "--");
      break;
  }
  return s_f_num;
}

// Both fonts pad their glyphs unevenly (a few pixels, measured on emery). Spacing and
// centring use the visible ink, so these are taken off the text box's width.
static void label_bearings(int type, const char *label, int *left, int *right) {
  size_t len = strlen(label);
  if (!len) { *left = *right = 0; return; }
  char first = label[0], last = label[len - 1];
  if (type == C_DAY) {
    *left  = first == 'W' ? 0 : first == 'T' ? 1 : 2;
    *right = last == 'T' ? 1 : 2;
  } else {
    *left  = (first == '1' || first == '7') ? 1 : 2;
    *right = last == '-' ? 2 : 1;
  }
}

// Outlined width of each icon, used to space the row.
static int icon_width(int type, int slot) {
  switch (type) {
    case C_STEPS:   return 54;
    case C_HEART:   return 47;
    case C_BATTERY: return 35;
    case C_DAY:     return 47;
    case C_PHONE:   return s_ph_kind[slot] == PH_THERMOMETER ? 27 : s_ph_kind[slot] == PH_GAUGE ? 45 : 33;
    case C_WEATHER: {
      int cat = weather_ok() ? wx_category(s_wx_code) : WX_CLOUD;
      return cat == WX_PARTLY ? 61 : 51;
    }
    case C_RAIN:    return 33;
    case C_UV:      return 63;
    case C_AQI:     return 51;
    case C_WIND:    return s_wind_dir >= 0 && weather_ok() ? 36 : 47;
    case C_GUSTS:   return 47;
    default: return 0;
  }
}

// White labels vanish on the light blocks (yellow, white, light grey): draw them black there.
static GColor label_color(void) {
  bool light_top  = s_top == 3 || s_top == 7 || s_top == 9;
  bool light_comp = s_comp == 3 || s_comp == 7 || s_comp == 9;
  return (light_top && light_comp) ? GColorBlack : palette(s_comp);
}

// The icon gets a thick, rounded black outline (a ~3px halo) so it reads on any
// coloured top block; the fill goes on top. The label is drawn flat underneath,
// no outline, in the complication colour (white by default).
static void draw_comp(GContext *ctx, int type, int slot, int cx) {
  for (int i = 0; i < 12; i++) render_icon(type, slot, cx, RING[i][0], RING[i][1], GColorBlack);
  render_icon(type, slot, cx, 0, 0, palette(s_comp));  // fill on top of the outline
  if (type == C_STEPS) shoe_detail(cx, ICON_CY, s_comp == 6 ? GColorWhite : GColorBlack);
  if (type == C_DAY) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    calendar_detail(ctx, cx, ICON_CY, t->tm_mday);
  }
  if (type == C_BATTERY && s_comp == 6) {   // black on a black outline: show the level in white
    int pct = battery_state_service_peek().charge_percent;
    battery_level(cx, ICON_CY, GColorWhite, pct > 100 ? 100 : pct);
  }
  if (type == C_UV && s_comp == 6) {   // black lenses on a black outline: a glint on each
    v_color(GColorWhite);
    v_width(3);
    for (int dx = -13; dx <= 13; dx += 26) v_line(cx + dx - 5, ICON_CY + 5, cx + dx, ICON_CY);
  }
  if (type == C_PHONE && s_comp == 6 && phone_ok(slot)) {
    phone_level(cx, ICON_CY, GColorWhite, s_ph_kind[slot], s_ph_fill[slot]);
  }
}

static time_t s_last_draw;   // when the face was last painted, for throttling health redraws
static char s_shown[3][12];  // the labels on screen, to skip health redraws that change nothing

static void face_update_proc(Layer *layer, GContext *ctx) {
  s_last_draw = time(NULL);
  GRect b = layer_get_bounds(layer);
  int w = b.size.w, h = b.size.h;

  GColor top_bg  = palette(s_top);
  GColor band_bg = palette(s_band);
  GColor bot_bg  = palette(s_bot);
  GColor band_fg = (s_timecol >= 0) ? palette(s_timecol) : content_on(band_bg);

  int band_y = h * 57 / 100;   // top block ~57%, matching the original Essential
  int bot_h  = h * 11 / 100;   // short colour strip at the bottom (~11% as in the original)
  int bot_y  = h - bot_h;
  int band_h = bot_y - band_y; // time band gets the middle ~30%

  // Top block: solid colour + three complications.
  graphics_context_set_fill_color(ctx, top_bg);
  graphics_fill_rect(ctx, GRect(0, 0, w, band_y), 0, GCornerNone);
  // Each filled slot is as wide as its icon or its label's ink, whichever is wider. The
  // space left over is shared so that both outer margins are the same, and a slot set
  // to Nothing gives its room to the others.
  v_open(ctx, GRect(0, 0, w, band_y));
  char label[3][12];
  GFont font[3];
  int width[3] = { 0, 0, 0 }, ink[3], text_w[3], left[3], used = 0, filled = 0;
  for (int i = 0; i < 3; i++) {
    if (s_slot[i] <= C_NONE || s_slot[i] > C_GUSTS) continue;
    font[i] = comp_label(s_slot[i], i, label[i], sizeof(label[i]));
    memcpy(s_shown[i], label[i], sizeof(s_shown[i]));
    text_w[i] = graphics_text_layout_get_content_size(
        label[i], font[i], GRect(0, 0, w, 40), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int right;
    if (s_slot[i] == C_DAY) text_w[i] += 1;   // drawn twice, a pixel apart
    label_bearings(s_slot[i], label[i], &left[i], &right);
    ink[i] = text_w[i] - left[i] - right;
    int icon_w = icon_width(s_slot[i], i);
    width[i] = ink[i] > icon_w ? ink[i] : icon_w;
    used += width[i];
    filled++;
  }
  int spare = w - used, margin = spare / (filled + 1), x = margin, n = 0;
  for (int i = 0; i < 3; i++) {
    if (!width[i]) continue;
    int at = x + (filled > 1 ? (spare - 2 * margin) * n / (filled - 1) : 0);
    n++;
    x += width[i];
    draw_comp(ctx, s_slot[i], i, at + width[i] / 2);
    graphics_context_set_text_color(ctx, label_color());
    graphics_draw_text(ctx, label[i], font[i],
                       GRect(at + (width[i] - ink[i]) / 2 - left[i], LABEL_Y + (s_slot[i] == C_DAY), text_w[i] + 2, 32),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    // At the numbers' height the bundled font's strokes are a pixel thinner than theirs.
    if (s_slot[i] == C_DAY) {
      graphics_draw_text(ctx, label[i], font[i],
                         GRect(at + (width[i] - ink[i]) / 2 - left[i] + 1, LABEL_Y + (s_slot[i] == C_DAY), text_w[i] + 2, 32),
                         GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    }
  }

  v_close();

  // Middle time band.
  graphics_context_set_fill_color(ctx, band_bg);
  graphics_fill_rect(ctx, GRect(0, band_y, w, band_h), 0, GCornerNone);

  // Bottom block: an empty colour strip.
  graphics_context_set_fill_color(ctx, bot_bg);
  graphics_fill_rect(ctx, GRect(0, bot_y, w, h - bot_y), 0, GCornerNone);

  // Separators bounding the time band.
  if (s_sep >= 0) {
    graphics_context_set_fill_color(ctx, palette(s_sep));
    graphics_fill_rect(ctx, GRect(0, band_y - 3, w, 6), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(0, bot_y - 3,  w, 6), 0, GCornerNone);
  }

  // The time, vertically centred in the band by its measured height.
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  char tbuf[8];
  if (clock_is_24h_style()) {
    snprintf(tbuf, sizeof(tbuf), "%02d:%02d", t->tm_hour, t->tm_min);
  } else {
    int h12 = t->tm_hour % 12; if (h12 == 0) h12 = 12;
    snprintf(tbuf, sizeof(tbuf), "%d:%02d", h12, t->tm_min);
  }
  GFont tf = s_f_time;
  GRect band = GRect(0, band_y, w, band_h);
  GSize sz = graphics_text_layout_get_content_size(tbuf, tf, band, GTextOverflowModeFill, GTextAlignmentCenter);
  int ty = band_y + (band_h - sz.h) / 2 - 10;   // equal ink above and below, measured on emery
  graphics_context_set_text_color(ctx, band_fg);
  graphics_draw_text(ctx, tbuf, tf, GRect(0, ty, w, sz.h + 8),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void apply_refresh(void);

// A Clay select may arrive as an int or a numeric string; accept both.
static int tuple_int(Tuple *tp) {
  return (tp->type == TUPLE_CSTRING) ? atoi(tp->value->cstring) : (int)tp->value->int32;
}

static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *tp;
  if ((tp = dict_find(iter, MESSAGE_KEY_SLOT1)))     { s_slot[0] = tuple_int(tp); persist_write_int(PKEY_SLOT1, s_slot[0]); }
  if ((tp = dict_find(iter, MESSAGE_KEY_SLOT2)))     { s_slot[1] = tuple_int(tp); persist_write_int(PKEY_SLOT2, s_slot[1]); }
  if ((tp = dict_find(iter, MESSAGE_KEY_SLOT3)))     { s_slot[2] = tuple_int(tp); persist_write_int(PKEY_SLOT3, s_slot[2]); }
  if ((tp = dict_find(iter, MESSAGE_KEY_TOPCOLOR)))  { s_top  = tuple_int(tp); persist_write_int(PKEY_TOPCOLOR, s_top); }
  if ((tp = dict_find(iter, MESSAGE_KEY_BANDCOLOR))) { s_band = tuple_int(tp); persist_write_int(PKEY_BANDCOLOR, s_band); }
  if ((tp = dict_find(iter, MESSAGE_KEY_BOTCOLOR)))  { s_bot  = tuple_int(tp); persist_write_int(PKEY_BOTCOLOR, s_bot); }
  if ((tp = dict_find(iter, MESSAGE_KEY_SEPCOLOR)))  { s_sep  = tuple_int(tp); persist_write_int(PKEY_SEPCOLOR, s_sep); }
  if ((tp = dict_find(iter, MESSAGE_KEY_COMPCOLOR))) { s_comp    = tuple_int(tp); persist_write_int(PKEY_COMPCOLOR, s_comp); }
  if ((tp = dict_find(iter, MESSAGE_KEY_TIMECOLOR))) { s_timecol = tuple_int(tp); persist_write_int(PKEY_TIMECOLOR, s_timecol); }
  if ((tp = dict_find(iter, MESSAGE_KEY_REFRESH)))   { s_refresh = tuple_int(tp); if (s_refresh < 5 || s_refresh > 60) s_refresh = 60; persist_write_int(PKEY_REFRESH, s_refresh); apply_refresh(); }
  const uint32_t reading_keys[READINGS] = { MESSAGE_KEY_WX_RAIN, MESSAGE_KEY_WX_UV, MESSAGE_KEY_WX_AQI,
                                            MESSAGE_KEY_WX_WIND, MESSAGE_KEY_WX_GUSTS };
  for (int i = 0; i < READINGS; i++) {
    if ((tp = dict_find(iter, reading_keys[i]))) { s_reading[i] = tp->value->int32; persist_write_int(PKEY_READING + i, s_reading[i]); }
  }
  if ((tp = dict_find(iter, MESSAGE_KEY_WX_DIR)))    { s_wind_dir = tp->value->int32; persist_write_int(PKEY_WIND_DIR, s_wind_dir); }
  if ((tp = dict_find(iter, MESSAGE_KEY_WX_OK)))     { s_wx_ok   = tp->value->int32; persist_write_bool(PKEY_WX_OK, s_wx_ok); }
  if ((tp = dict_find(iter, MESSAGE_KEY_WX_TEMP)))   { s_wx_temp = tp->value->int32; persist_write_int(PKEY_WX_TEMP, s_wx_temp); }
  if ((tp = dict_find(iter, MESSAGE_KEY_WX_CODE)))   { s_wx_code = tp->value->int32; persist_write_int(PKEY_WX_CODE, s_wx_code); }
  if (dict_find(iter, MESSAGE_KEY_WX_OK))            { s_wx_time = (int)time(NULL); persist_write_int(PKEY_WX_TIME, s_wx_time); }
  const uint32_t text_keys[3] = { MESSAGE_KEY_PH1, MESSAGE_KEY_PH2, MESSAGE_KEY_PH3 };
  const uint32_t kind_keys[3] = { MESSAGE_KEY_PH_KIND1, MESSAGE_KEY_PH_KIND2, MESSAGE_KEY_PH_KIND3 };
  const uint32_t fill_keys[3] = { MESSAGE_KEY_PH_FILL1, MESSAGE_KEY_PH_FILL2, MESSAGE_KEY_PH_FILL3 };
  for (int i = 0; i < 3; i++) {
    if (!(tp = dict_find(iter, text_keys[i]))) continue;
    snprintf(s_ph_text[i], sizeof(s_ph_text[i]), "%s", tp->value->cstring);
    if ((tp = dict_find(iter, kind_keys[i]))) s_ph_kind[i] = tuple_int(tp);
    if ((tp = dict_find(iter, fill_keys[i]))) s_ph_fill[i] = tuple_int(tp);
    s_ph_time[i] = (int)time(NULL);
    persist_write_string(PKEY_PH_TEXT + i, s_ph_text[i]);
    persist_write_int(PKEY_PH_KIND + i, s_ph_kind[i]);
    persist_write_int(PKEY_PH_FILL + i, s_ph_fill[i]);
    persist_write_int(PKEY_PH_TIME + i, s_ph_time[i]);
  }
  layer_mark_dirty(s_layer);
}

static void load_settings(void) {
  for (int i = 0; i < 3; i++) {
    if (!persist_exists(PKEY_PH_TEXT + i)) continue;
    persist_read_string(PKEY_PH_TEXT + i, s_ph_text[i], sizeof(s_ph_text[i]));
    s_ph_kind[i] = persist_read_int(PKEY_PH_KIND + i);
    s_ph_fill[i] = persist_read_int(PKEY_PH_FILL + i);
    s_ph_time[i] = persist_read_int(PKEY_PH_TIME + i);
  }
  if (persist_exists(PKEY_SLOT1))     s_slot[0] = persist_read_int(PKEY_SLOT1);
  if (persist_exists(PKEY_SLOT2))     s_slot[1] = persist_read_int(PKEY_SLOT2);
  if (persist_exists(PKEY_SLOT3))     s_slot[2] = persist_read_int(PKEY_SLOT3);
  if (persist_exists(PKEY_TOPCOLOR))  s_top     = persist_read_int(PKEY_TOPCOLOR);
  if (persist_exists(PKEY_BANDCOLOR)) s_band    = persist_read_int(PKEY_BANDCOLOR);
  if (persist_exists(PKEY_BOTCOLOR))  s_bot     = persist_read_int(PKEY_BOTCOLOR);
  if (persist_exists(PKEY_SEPCOLOR))  s_sep     = persist_read_int(PKEY_SEPCOLOR);
  if (persist_exists(PKEY_COMPCOLOR)) s_comp    = persist_read_int(PKEY_COMPCOLOR);
  if (persist_exists(PKEY_TIMECOLOR)) s_timecol = persist_read_int(PKEY_TIMECOLOR);
  if (persist_exists(PKEY_REFRESH))   { s_refresh = persist_read_int(PKEY_REFRESH); if (s_refresh < 5 || s_refresh > 60) s_refresh = 60; }
  for (int i = 0; i < READINGS; i++) {
    if (persist_exists(PKEY_READING + i)) s_reading[i] = persist_read_int(PKEY_READING + i);
  }
  if (persist_exists(PKEY_WIND_DIR))  s_wind_dir = persist_read_int(PKEY_WIND_DIR);
  if (persist_exists(PKEY_WX_TEMP))   s_wx_temp = persist_read_int(PKEY_WX_TEMP);
  if (persist_exists(PKEY_WX_CODE))   s_wx_code = persist_read_int(PKEY_WX_CODE);
  if (persist_exists(PKEY_WX_OK))     s_wx_ok   = persist_read_bool(PKEY_WX_OK);
  s_wx_time = persist_exists(PKEY_WX_TIME) ? persist_read_int(PKEY_WX_TIME) : (int)time(NULL);   // older saves: count as fresh once
}

#define INBOX_SIZE  1024   // a full Clay settings frame is ~350 B; headroom for long city names
#define OUTBOX_SIZE 64

#if defined(PBL_HEALTH)
// Redraw when the heart-rate sensor or the step count reports something new, but never more
// often than every s_refresh seconds. At the default (60) the health service isn't subscribed
// at all and the minute tick does the work. A shorter period is for workouts.
static AppTimer *s_health_timer;

// Repaint only if a steps or heart rate label would now read differently.
static void redraw_if_changed(void) {
  for (int i = 0; i < 3; i++) {
    if (s_slot[i] != C_STEPS && s_slot[i] != C_HEART) continue;
    char label[12];
    comp_label(s_slot[i], i, label, sizeof(label));
    if (strcmp(label, s_shown[i])) {
      layer_mark_dirty(s_layer);
      return;
    }
  }
}

static void health_redraw(void *data) {
  s_health_timer = NULL;
  redraw_if_changed();
}

static void health_handler(HealthEventType event, void *context) {
  if (event != HealthEventHeartRateUpdate && event != HealthEventMovementUpdate &&
      event != HealthEventSignificantUpdate) return;
  int wait = s_refresh - (int)(time(NULL) - s_last_draw);
  if (wait <= 0) {
    redraw_if_changed();
  } else if (!s_health_timer) {
    s_health_timer = app_timer_register(wait * 1000, health_redraw, NULL);   // trailing update, so the last event isn't lost
  }
}
#endif

static void apply_refresh(void) {
#if defined(PBL_HEALTH)
  health_service_events_unsubscribe();
  if (s_health_timer) { app_timer_cancel(s_health_timer); s_health_timer = NULL; }
  if (s_refresh < 60) health_service_events_subscribe(health_handler, NULL);
#endif
}

// The phone fetches every half hour, but its JS can be suspended, so the watch
// asks as a fallback once the data is a little older than that.
static time_t s_asked;

static void request_weather_if_stale(void) {
  if (!shows_weather(s_slot[0]) && !shows_weather(s_slot[1]) && !shows_weather(s_slot[2])) return;
  time_t now = time(NULL);
  if ((s_wx_ok && (int)now - s_wx_time < 35 * 60) || now - s_asked < 10 * 60) return;
  if (!connection_service_peek_pebble_app_connection()) return;   // nobody to ask
  DictionaryIterator *out;
  if (app_message_outbox_begin(&out) != APP_MSG_OK) return;
  dict_write_uint8(out, MESSAGE_KEY_REQUEST, 1);
  if (app_message_outbox_send() == APP_MSG_OK) s_asked = now;
}

// A request the phone never got is asked again at the next check.
static void outbox_failed_handler(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  s_asked = 0;
}

static void first_request(void *data) { request_weather_if_stale(); }

static void tick_handler(struct tm *t, TimeUnits units) {
  layer_mark_dirty(s_layer);
  if (t->tm_min % 5 == 0) request_weather_if_stale();
}
static void battery_handler(BatteryChargeState state)   { layer_mark_dirty(s_layer); }

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_layer, face_update_proc);
  layer_add_child(root, s_layer);
}

static void window_unload(Window *window) {
  layer_destroy(s_layer);
}

static void init(void) {
  s_f_num  = fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM);
  s_f_date = fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM);
  s_f_day  = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_LECO_25));
  s_f_time = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_LECO_TIME_68));

  load_settings();

  s_window = window_create();
  window_set_background_color(s_window, GColorClear);   // the face paints every pixel itself
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  apply_refresh();

  app_message_register_inbox_received(inbox_received_handler);
  app_message_register_outbox_failed(outbox_failed_handler);
  // The watch receives Clay settings (incl. the city strings) and the weather, and
  // sends only a one byte weather request, so the maximum buffers just waste heap.
  app_message_open(INBOX_SIZE, OUTBOX_SIZE);
  app_timer_register(3000, first_request, NULL);   // once the phone's JS has had time to start
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
#if defined(PBL_HEALTH)
  health_service_events_unsubscribe();
  if (s_health_timer) app_timer_cancel(s_health_timer);
#endif
  if (s_f_day) fonts_unload_custom_font(s_f_day);
  if (s_f_time) fonts_unload_custom_font(s_f_time);
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
