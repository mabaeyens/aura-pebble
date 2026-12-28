#include <pebble.h>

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
static GBitmap *s_shoe_bmp;  // the Essential shoe icon, extracted bit-by-bit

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

// ---- Complication icons (drawn in code, ~40px, so the face carries no PNGs) -

#define ICON_CY 49   // vertical centre of the complication icon
#define LABEL_Y 81   // top of the complication label

static void icon_heart(GContext *ctx, int cx, int cy, GColor col) {
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_circle(ctx, GPoint(cx - 10, cy - 7), 11);
  graphics_fill_circle(ctx, GPoint(cx + 10, cy - 7), 11);
  graphics_fill_rect(ctx, GRect(cx - 4, cy - 6, 9, 7), 0, GCornerNone);
  GPoint tri[3] = { { cx - 19, cy - 1 }, { cx + 19, cy - 1 }, { cx, cy + 19 } };
  GPathInfo info = { .num_points = 3, .points = tri };
  GPath *p = gpath_create(&info);
  if (!p) return;   // out of heap: skip the point, the two circles still draw
  gpath_draw_filled(ctx, p);
  gpath_destroy(p);
}

// The charge level inside the battery: fills from the bottom, empties toward it.
static void battery_level(GContext *ctx, int cx, int cy, GColor col, int pct) {
  int inner = 38 - 9;
  int fill = inner * pct / 100;
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_rect(ctx, GRect(cx - 9, cy - 12 + (inner - fill), 19, fill), 0, GCornerNone);
}

// A vertical battery, filled from the bottom by pct.
static void icon_battery(GContext *ctx, int cx, int cy, GColor col, int pct) {
  int w = 28, h = 38;   // sized to sit level with the other complication icons
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  GRect body = GRect(cx - w / 2, cy - h / 2 + 2, w, h);   // +2 to leave room for the nub above
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_rect(ctx, GRect(cx - 6, body.origin.y - 5, 12, 6), 1, GCornersTop);  // nub
  graphics_context_set_stroke_color(ctx, col);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_rect(ctx, body);
  battery_level(ctx, cx, cy, col, pct);
}

// The part of a phone reading's glyph that shows its level.
static void phone_level(GContext *ctx, int cx, int cy, GColor col, int kind, int fill) {
  if (fill < 0) return;
  graphics_context_set_fill_color(ctx, col);
  if (kind == PH_THERMOMETER) {
    int h = 22 * fill / 100;
    graphics_fill_rect(ctx, GRect(cx - 2, cy + 9 - h, 5, h), 0, GCornerNone);
  } else if (kind == PH_GAUGE) {
    graphics_fill_radial(ctx, GRect(cx - 13, cy - 13, 27, 27), GOvalScaleModeFitCircle, 13,
                         0, TRIG_MAX_ANGLE * fill / 100);
  } else {
    int h = 27 * fill / 100;
    graphics_fill_rect(ctx, GRect(cx - 7, cy + 15 - h, 15, h), 0, GCornerNone);
  }
}

static void icon_phone(GContext *ctx, int cx, int cy, GColor col, int kind, int fill) {
  graphics_context_set_stroke_color(ctx, col);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_context_set_fill_color(ctx, col);
  if (kind == PH_THERMOMETER) {
    graphics_draw_round_rect(ctx, GRect(cx - 6, cy - 20, 13, 32), 6);
    graphics_fill_circle(ctx, GPoint(cx, cy + 12), 10);
  } else if (kind == PH_GAUGE) {
    graphics_draw_circle(ctx, GPoint(cx, cy), 18);
    if (fill < 0) graphics_fill_circle(ctx, GPoint(cx, cy), 5);
  } else {
    graphics_draw_round_rect(ctx, GRect(cx - 12, cy - 20, 25, 41), 5);
    graphics_fill_rect(ctx, GRect(cx - 4, cy - 17, 9, 3), 0, GCornerNone);   // speaker
  }
  phone_level(ctx, cx, cy, col, kind, fill);
}

// The white calendar body only; the black outline comes from the draw_comp
// halo, and the black binder tabs and day number are added by calendar_detail.
static void icon_calendar(GContext *ctx, int cx, int cy, GColor col) {
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_rect(ctx, GRect(cx - 21, cy - 13, 41, 38), 5, GCornersAll);   // rounded body
}

// Black detail over the white calendar body: two binder tabs sticking up and
// the day-of-month in the segmented font, both black as on the original.
static void calendar_detail(GContext *ctx, int cx, int cy, int mday) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, GRect(cx - 13, cy - 23, 6, 14), 2, GCornersTop);   // binder tabs
  graphics_fill_rect(ctx, GRect(cx + 7,  cy - 23, 6, 14), 2, GCornersTop);
  char d[3];
  snprintf(d, sizeof(d), "%d", mday);
  graphics_context_set_text_color(ctx, content_on(palette(s_comp)));   // stays readable on a dark calendar
  GFont df = s_f_date;
  // Vertically centre the date in the readable white area. The body runs
  // cy-13..cy+25; the tabs cover the very top, so the visible white centres a
  // little below the body midpoint. Measure the glyph and place its box so the
  // digit sits on that centre (LECO's tall line box otherwise bottom-aligns it).
  GRect box = GRect(cx - 21, cy - 3, 41, 32);
  GSize sz = graphics_text_layout_get_content_size(
      d, df, box, GTextOverflowModeFill, GTextAlignmentCenter);
  box.origin.y = (cy + 3) - sz.h / 2;   // +3 (not the body midpoint): LECO sits low in its line box
  graphics_draw_text(ctx, d, df, box,
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// A puffy cloud: lumpy top lobes and a scalloped (rounded) bottom made of a row
// of overlapping bumps, so the base reads as cloud bumps rather than a flat bar.
// Only the silhouette matters (draw_comp adds the black halo, then fills once).
static void wx_cloud(GContext *ctx, int cx, int cy, GColor col) {
  graphics_context_set_fill_color(ctx, col);
  // Bottom bumps: three overlapping discs on a baseline -> two valleys between them.
  graphics_fill_circle(ctx, GPoint(cx - 13, cy + 3), 8);
  graphics_fill_circle(ctx, GPoint(cx,      cy + 5), 8);
  graphics_fill_circle(ctx, GPoint(cx + 13, cy + 3), 8);
  // Top lobes: a big centre puff and a smaller shoulder for a lumpy crown.
  graphics_fill_circle(ctx, GPoint(cx - 6, cy - 6), 12);
  graphics_fill_circle(ctx, GPoint(cx + 9, cy - 2), 9);
  // Body: bridge the lobes to the bumps without reaching the scalloped base.
  graphics_fill_rect(ctx, GRect(cx - 18, cy - 3, 37, 8), 0, GCornerNone);
}

// Outlines are the icon stamped on a ring ~3px out; the icons are solid shapes,
// so 12 stamps fill the same ~3px disc that every offset within it would.
static const int8_t RING[12][2] = {
  { 3, 1 }, { 3, -1 }, { -3, 1 }, { -3, -1 }, { 1, 3 }, { -1, 3 },
  { 1, -3 }, { -1, -3 }, { 2, 2 }, { 2, -2 }, { -2, 2 }, { -2, -2 }
};

static void wx_sun(GContext *ctx, int cx, int cy, GColor col, int r) {
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_circle(ctx, GPoint(cx, cy), r);
  graphics_context_set_stroke_color(ctx, col);
  graphics_context_set_stroke_width(ctx, 3);   // 3px rays, matching every other icon stroke
  for (int i = 0; i < 8; i++) {
    int32_t a = TRIG_MAX_ANGLE * i / 8;
    int s = sin_lookup(a), c = cos_lookup(a);
    GPoint p1 = { cx + (r + 3) * s / TRIG_MAX_RATIO, cy - (r + 3) * c / TRIG_MAX_RATIO };
    GPoint p2 = { cx + (r + 9) * s / TRIG_MAX_RATIO, cy - (r + 9) * c / TRIG_MAX_RATIO };
    graphics_draw_line(ctx, p1, p2);
  }
}

// The sun drawn on top of the cloud. In the fill pass it gets its own 3px black
// halo -- the same disc the outer halo uses -- so its ring over the cloud matches
// its outward outline and it reads as genuinely sitting on top of the cloud. In
// the outer-halo passes (fill == black) that local halo is skipped so it doesn't
// compound with the outer halo into a thicker outward outline.
static void wx_sun_outlined(GContext *ctx, int cx, int cy, GColor fill, int r) {
  if (!gcolor_equal(fill, GColorBlack)) {
    for (int i = 0; i < 12; i++) wx_sun(ctx, cx + RING[i][0], cy + RING[i][1], GColorBlack, r);
    // the thin ray tips also need the four straight offsets, or each shows a nick
    for (int i = -3; i <= 3; i += 6) {
      wx_sun(ctx, cx + i, cy, GColorBlack, r);
      wx_sun(ctx, cx, cy + i, GColorBlack, r);
    }
  }
  wx_sun(ctx, cx, cy, fill, r);
}

static void icon_weather(GContext *ctx, int cx, int cy, GColor col, int code, bool ok) {
  if (!ok) { wx_cloud(ctx, cx, cy, col); return; }
  switch (wx_category(code)) {
    case WX_CLEAR:  wx_sun(ctx, cx, cy, col, 13); break;
    // Cloud first, then the sun on top so the sun is completely visible; the sun
    // carries its own black outline (wx_sun_outlined) to separate it from the cloud.
    case WX_PARTLY: wx_cloud(ctx, cx + 5, cy + 6, col); wx_sun_outlined(ctx, cx - 9, cy - 9, col, 8); break;
    case WX_CLOUD:  wx_cloud(ctx, cx, cy, col); break;
    case WX_FOG:
      graphics_context_set_stroke_color(ctx, col);
      graphics_context_set_stroke_width(ctx, 3);
      for (int i = 0; i < 4; i++)
        graphics_draw_line(ctx, GPoint(cx - 20, cy - 12 + i * 8), GPoint(cx + 20, cy - 12 + i * 8));
      break;
    case WX_RAIN:
      wx_cloud(ctx, cx, cy - 6, col);
      graphics_context_set_stroke_color(ctx, col);
      graphics_context_set_stroke_width(ctx, 3);
      for (int i = 0; i < 3; i++)
        graphics_draw_line(ctx, GPoint(cx - 13 + i * 13, cy + 15), GPoint(cx - 13 + i * 13, cy + 25));
      break;
    case WX_SNOW:
      wx_cloud(ctx, cx, cy - 6, col);
      graphics_context_set_fill_color(ctx, col);
      for (int i = 0; i < 3; i++)
        graphics_fill_circle(ctx, GPoint(cx - 13 + i * 13, cy + 20), 3);
      break;
    case WX_STORM: {
      wx_cloud(ctx, cx, cy - 6, col);
      graphics_context_set_fill_color(ctx, col);
      GPoint bolt[6] = { { cx - 1, cy + 6 }, { cx - 9, cy + 20 }, { cx - 1, cy + 20 },
                         { cx - 6, cy + 31 }, { cx + 9, cy + 15 }, { cx + 2, cy + 15 } };
      GPathInfo info = { .num_points = 6, .points = bolt };
      GPath *p = gpath_create(&info);
      if (p) {
        gpath_draw_filled(ctx, p);
        gpath_destroy(p);
      }
      break;
    }
  }
}

// Draw one complication's ICON at a pixel offset in one colour. Called many
// times to build the black outline, then once more for the fill on top.
static void render_icon(GContext *ctx, int type, int slot, int cx, int dx, int dy, GColor col) {
  int icx = cx + dx, icy = ICON_CY + dy;
  switch (type) {
    case C_HEART:   icon_heart(ctx, icx, icy, col); break;
    case C_BATTERY: {
      BatteryChargeState b = battery_state_service_peek();
      icon_battery(ctx, icx, icy, col, b.charge_percent);
      break;
    }
    case C_DAY: icon_calendar(ctx, icx, icy, col); break;
    case C_PHONE: icon_phone(ctx, icx, icy, col, s_ph_kind[slot], phone_ok(slot) ? s_ph_fill[slot] : -1); break;
    case C_WEATHER: icon_weather(ctx, icx, icy, col, s_wx_code, weather_ok()); break;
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
    case C_HEART:   return 49;
    case C_BATTERY: return 36;
    case C_DAY:     return 47;
    case C_PHONE:   return s_ph_kind[slot] == PH_THERMOMETER ? 27 : s_ph_kind[slot] == PH_GAUGE ? 46 : 34;
    case C_WEATHER: {
      int cat = weather_ok() ? wx_category(s_wx_code) : WX_CLOUD;
      return cat == WX_PARTLY ? 60 : cat == WX_CLEAR ? 53 : 49;
    }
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
  if (type == C_STEPS && s_shoe_bmp) {
    // The shoe is a bit-by-bit bitmap copy of the original Essential icon; it
    // already carries its own black outline, so it needs no vector halo.
    GRect r = gbitmap_get_bounds(s_shoe_bmp);
    int sw = r.size.w, sh = r.size.h;   // pre-scaled asset (54x41): draw 1:1, no runtime resize distortion
    GRect dst = GRect(cx - sw / 2, ICON_CY - sh / 2, sw, sh);
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    graphics_draw_bitmap_in_rect(ctx, s_shoe_bmp, dst);
  } else {
    for (int i = 0; i < 12; i++) render_icon(ctx, type, slot, cx, RING[i][0], RING[i][1], GColorBlack);
    render_icon(ctx, type, slot, cx, 0, 0, palette(s_comp));  // fill on top of the outline
    if (type == C_DAY) {
      time_t now = time(NULL);
      struct tm *t = localtime(&now);
      calendar_detail(ctx, cx, ICON_CY, t->tm_mday);    // black tabs + day number
    }
    if (type == C_BATTERY && s_comp == 6) {   // black on a black outline: show the level in white
      int pct = battery_state_service_peek().charge_percent;
      battery_level(ctx, cx, ICON_CY, GColorWhite, pct > 100 ? 100 : pct);
    }
    if (type == C_PHONE && s_comp == 6 && phone_ok(slot)) {
      phone_level(ctx, cx, ICON_CY, GColorWhite, s_ph_kind[slot], s_ph_fill[slot]);
    }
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
  char label[3][12];
  GFont font[3];
  int width[3] = { 0, 0, 0 }, ink[3], text_w[3], left[3], used = 0, filled = 0;
  for (int i = 0; i < 3; i++) {
    if (s_slot[i] <= C_NONE || s_slot[i] > C_PHONE) continue;
    font[i] = comp_label(s_slot[i], i, label[i], sizeof(label[i]));
    memcpy(s_shown[i], label[i], sizeof(s_shown[i]));
    text_w[i] = graphics_text_layout_get_content_size(
        label[i], font[i], GRect(0, 0, w, 40), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int right;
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
                       GRect(at + (width[i] - ink[i]) / 2 - left[i], LABEL_Y, text_w[i] + 2, 32),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  }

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
  if (s_slot[0] != C_WEATHER && s_slot[1] != C_WEATHER && s_slot[2] != C_WEATHER) return;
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
  s_f_day  = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_LECO_28));
  s_f_time = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_LECO_TIME_68));
  s_shoe_bmp = gbitmap_create_with_resource(RESOURCE_ID_IMG_SHOE);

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
  if (s_shoe_bmp) gbitmap_destroy(s_shoe_bmp);
  if (s_f_day) fonts_unload_custom_font(s_f_day);
  if (s_f_time) fonts_unload_custom_font(s_f_time);
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
