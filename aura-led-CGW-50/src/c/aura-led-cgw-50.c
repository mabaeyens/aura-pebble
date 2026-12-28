// Casio CGW-50 "Cosmo Phase" homage for the Pebble Time 2 (emery, 200 x 228).
// Layout: status row + daylight bar on top, the time in the middle, weather and a 12 hour
// forecast chart below. The theme turns negative after sunset. Settings and weather come
// from the phone over AppMessage (see src/pkjs). Display-only: watchfaces get no touch events.
#include <pebble.h>
#include "lcd.h"
#include "message_keys.auto.h"

#define W 200
#define H 228
#define PKEY_THEME   1
#define PKEY_DAY_BG  2
#define PKEY_DAY_FG  3
#define PKEY_NIGHT_BG 4
#define PKEY_NIGHT_FG 5
#define PKEY_ACCENT  6
#define PKEY_TIME24  7
#define PKEY_MDY     8
#define PKEY_GHOSTS  9
#define PKEY_WX_TEMP 10
#define PKEY_WX_CODE 11
#define PKEY_WX_OK   12
#define PKEY_WX_HI   13
#define PKEY_WX_LO   14
#define PKEY_SUNRISE 15
#define PKEY_SUNSET  16
#define PKEY_FC      17   // forecast blob

#define PKEY_LAYOUT 21
#define PKEY_DATESTYLE 22
#define PKEY_PRESET 23
#define PKEY_STACKSIDE 24
#define PKEY_ACCENT_AUTO 25
#define PKEY_SEG14_BOLD 27
#define PKEY_BOLD_TIME 28
#define PKEY_BOLD_SUN 29
#define PKEY_BOLD_WX 30
#define PKEY_WX_TIME 31     // when the last weather push arrived (time_t as int)
#define PKEY_STACK_SUN 32
#define PKEY_LIGHT_FROM 36
#define PKEY_DARK_FROM  37
#define PKEY_DIVIDERS 35  // separator lines, all layouts (34 was the Solar-only toggle, off by default)
#define WX_STALE_S (6 * 3600)   // older than this, weather and forecast are hidden, not shown as current
#define PKEY_COLOR_RGB 26   // set once DAY_*, NIGHT_* and ACCENT hold 0xRRGGBB instead of a palette index

// Unlit segments: 17..49% all round to the same one-step tint on the 64-colour palette (below 17% it
// vanishes), so the faintness comes from covering only GHOST_DENSITY/16 of the pixels, as a dither.
#define GHOST_MIX 28
#define GHOST_DENSITY 6
#define FC_N 18             // hours sent by the phone; 12 are shown
#define FC_SHOW 12


// Layout ids are stored on the phone and the watch, so they keep their numbers: 0 quiet, 2 timeline,
// 3 stack, 4 solar. Id 1 was the Panel layout, now retired; a stored 1 is treated as quiet.
typedef struct { int date_y, strip_base, time_y, time_w, time_h, hair_y, bot_y, mx, step, labels; } Geo;
static const Geo GEO[5] = {
  {  0,  37,  78, 32, 78, 157, 161,  8, 7, 1 },   // quiet
  { -1,  31,  71, 34, 82, 154, 158,  8, 7, 1 },   // 1: retired, never selected
  {  3, 127,  41, 32, 78, 0,   167,  8, 0, 1 },   // timeline
  {  0, 223,   6, 60, 92, 0,     0,  8, 0, 0 },   // stack
  { -1,   0,  62, 36, 74, 0,     0,  6, 0, 0 },   // 4: solar (drawn from fixed rows, see paint_solar)
};
static int s_date_style = 4;
static int s_layout;
static int s_stack_left;   // Stack: 1 puts the date and weather column on the left
static bool s_stack_sun = true;   // Stack: false hides the sun strip and centres the rest
static GColor s_body;
#define G GEO[s_layout]

typedef enum { THEME_AUTO, THEME_DAY, THEME_NIGHT, THEME_TIMES } Theme;

// Settings (defaults match src/pkjs/config.js)
static int s_theme = THEME_AUTO;
static int s_light_from = 6 * 60, s_dark_from = 23 * 60;   // THEME_TIMES
static int s_preset = 0;   // 0 = custom colours below, else a PRESETS row
// Custom colours are 0xRRGGBB from the settings page's 64-colour picker.
static bool s_fahr;
static int s_day_bg = 0xFFFFFF, s_day_fg = 0x000000, s_night_bg = 0x000000, s_night_fg = 0xFFAA00;
static int s_accent_rgb = 0xFF5500;
static bool s_accent_auto = true;
static bool s_time24 = true, s_mdy = true, s_ghosts = true;

// Weather and sun times from the phone; sun times are minutes since local midnight
static int s_wx_temp, s_wx_code, s_wx_hi, s_wx_lo;
static bool s_wx_ok;
static int s_wx_time;      // arrival time of the last weather push
static bool s_wx_show;     // s_wx_ok and fresh; recomputed at the start of every paint
static int s_sunrise = 450, s_sunset = 1170;

// Resolved colours for the current theme
static GColor s_bg, s_fg, s_accent, s_earth;
static bool s_night;

static Window *s_window;
static Layer *s_canvas;
static GFont s_f_wx, s_f_wx36, s_f_date;

static const char *DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *MONTHS[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

// ---------------------------------------------------------------------------
// Theme

static GColor palette(int i) {
  switch (i) {
    case 0:  return GColorWhite;
    case 1:  return GColorBlack;
    case 2:  return GColorLightGray;
    case 3:  return GColorDarkGray;
    case 4:  return GColorRed;
    case 5:  return GColorOrange;
    case 6:  return GColorYellow;
    case 7:  return GColorGreen;
    case 8:  return GColorCyan;
    case 9:  return GColorBlue;
    case 10: return GColorPurple;
    case 11: return GColorPastelYellow;
    default: return GColorChromeYellow;
  }
}

static int rgb_of(GColor c) { return (c.r * 85 << 16) | (c.g * 85 << 8) | c.b * 85; }

static int luma(GColor c) { return c.r * 299 + c.g * 587 + c.b * 114; }   // 0..3000

static GColor mix(GColor a, GColor b, int pct_a) {
  return (GColor){ .a = 3,
                   .r = (a.r * pct_a + b.r * (100 - pct_a) + 50) / 100,
                   .g = (a.g * pct_a + b.g * (100 - pct_a) + 50) / 100,
                   .b = (a.b * pct_a + b.b * (100 - pct_a) + 50) / 100 };
}

static void set_aa(GColor c) {   // shades for the segment renderer, from c towards the background
  s_aa[0] = mix(c, s_bg, 30).argb;
  s_aa[1] = mix(c, s_bg, 62).argb;
  s_aa[2] = c.argb;
}

// The Aura sky ramp (see docs/PALETTE.md), darkened where needed to read on white.
static GColor sky_accent(int hour) {
  if (hour < 5)  return GColorIndigo;
  if (hour < 7)  return GColorFashionMagenta;
  if (hour < 10) return GColorBlueMoon;
  if (hour < 15) return GColorCobaltBlue;
  if (hour < 18) return GColorOrange;
  if (hour < 21) return GColorFolly;
  return GColorIndigo;
}

// Pre-built themes: day bg/fg/accent then night bg/fg/accent. Row 0 is unused (custom colours).
// Ids from P_AURA up are the Aura theme: its accent follows the temperature. They also cover the
// retired mood themes (7..12) and "follow the weather" (13), so a stored one lands on Aura.
typedef struct { uint8_t dbg, dfg, dacc, nbg, nfg, nacc; } Preset;
#define P_AURA 7
static const Preset PRESETS[] = {
  { 0 },
  { GColorMintGreenARGB8,      GColorBlackARGB8,      GColorDarkGreenARGB8,       GColorDarkGreenARGB8, GColorMintGreenARGB8,   GColorSpringBudARGB8 },     // Classic LCD
  { GColorWhiteARGB8,          GColorBlackARGB8,      GColorDarkCandyAppleRedARGB8, GColorBlackARGB8,   GColorWhiteARGB8,       GColorYellowARGB8 },        // High contrast
  { GColorYellowARGB8,         GColorBlackARGB8,      GColorDukeBlueARGB8,        GColorBlackARGB8,     GColorYellowARGB8,      GColorWhiteARGB8 },         // Black on yellow
  { GColorWhiteARGB8,          GColorBlackARGB8,      GColorCobaltBlueARGB8,      GColorBlackARGB8,     GColorWhiteARGB8,       GColorVividCeruleanARGB8 }, // Paper and ink
  { GColorPastelYellowARGB8,   GColorBlackARGB8,      GColorDarkCandyAppleRedARGB8, GColorBlackARGB8,   GColorChromeYellowARGB8, GColorOrangeARGB8 },      // Sand and amber
  { GColorCelesteARGB8,        GColorOxfordBlueARGB8, GColorBlueMoonARGB8,        GColorOxfordBlueARGB8, GColorCelesteARGB8,    GColorVividCeruleanARGB8 }, // Sky
};

static bool is_aura(void) { return s_preset >= P_AURA; }

// Aura's temperature ramp in about 3 degree steps (see docs/PALETTE.md), as in Aura Pixel: bright on
// the black night face, darker on the white day face.
static GColor temp_color(int t) {
  static const int8_t UPTO[] = { -6, -1, 2, 5, 8, 11, 14, 17, 20, 23, 26, 32, 36, 40 };
  static const uint32_t NIGHT[] = { 0xAA55FF, 0xAAAAFF, 0x55AAFF, 0x55AAFF, 0x00AAFF, 0x00FFFF, 0x00FFAA,
                                    0x55FF55, 0xAAFF00, 0xFFFF00, 0xFFFF00, 0xFFAA00, 0xFF5500, 0xFF0000, 0xFF0055 };
  static const uint32_t DAY[] = { 0xAA00FF, 0x5500AA, 0x0000AA, 0x0000FF, 0x0055AA, 0x005555, 0x005555,
                                  0x005500, 0x555500, 0xAA5500, 0xAA5500, 0xFF0000, 0xAA0000, 0x550000, 0x550000 };
  if (s_fahr) t = (t - 32) * 5 / 9;
  int i = 0;
  while (i < 14 && t >= UPTO[i]) i++;
  return GColorFromHEX(s_night ? NIGHT[i] : DAY[i]);
}

static bool sun_is_down(int now_min) { return now_min < s_sunrise || now_min >= s_sunset; }

static bool sky_is_dark(void) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  return sun_is_down(t->tm_hour * 60 + t->tm_min);
}

// "HH:MM" from the settings page, as minutes after midnight
static int parse_clock(const char *s, int fallback) {
  const char *colon = strchr(s, ':');
  if (!colon) return fallback;
  int m = atoi(s) * 60 + atoi(colon + 1);
  return m >= 0 && m < 1440 ? m : fallback;
}

// the light window may run past midnight
static bool between(int now, int from, int to) {
  return from <= to ? now >= from && now < to : now >= from || now < to;
}

static void apply_theme(struct tm *t) {
  int now_min = t->tm_hour * 60 + t->tm_min;
  s_night = s_theme == THEME_NIGHT || (s_theme == THEME_AUTO && sun_is_down(now_min)) ||
            (s_theme == THEME_TIMES && !between(now_min, s_light_from, s_dark_from));
  int pid = s_preset;
  const Preset *pr = pid > 0 && pid < (int)(sizeof PRESETS / sizeof PRESETS[0]) ? &PRESETS[pid] : NULL;
  if (pr) {
    s_bg = (GColor){ .argb = s_night ? pr->nbg : pr->dbg };
    s_fg = (GColor){ .argb = s_night ? pr->nfg : pr->dfg };
  } else if (is_aura()) {
    s_bg = s_night ? GColorBlack : GColorWhite;
    s_fg = s_night ? GColorWhite : GColorBlack;
  } else {
    s_bg = GColorFromHEX(s_night ? s_night_bg : s_day_bg);
    s_fg = GColorFromHEX(s_night ? s_night_fg : s_day_fg);
  }
  // Never let a poor pick make the time unreadable: keep a minimum luminance gap
  if (abs(luma(s_fg) - luma(s_bg)) < 600) s_fg = luma(s_bg) > 1500 ? GColorBlack : GColorWhite;
  if (!s_accent_auto) s_accent = GColorFromHEX(s_accent_rgb);
  else if (pr) s_accent = (GColor){ .argb = s_night ? pr->nacc : pr->dacc };
  else if (is_aura() && s_wx_ok && (int)time(NULL) - s_wx_time < WX_STALE_S) s_accent = temp_color(s_wx_temp);
  else s_accent = s_night ? GColorOrange : sky_accent(t->tm_hour);
  // the ramp is picked to read on its background, and its yellows and blues must not collapse to fg
  if (!(is_aura() && s_accent_auto) && abs(luma(s_accent) - luma(s_bg)) < 600) s_accent = s_fg;
  s_earth = s_night ? GColorRed : GColorDarkCandyAppleRed;
  if (abs(luma(s_earth) - luma(s_bg)) < 600) s_earth = s_fg;

  s_ink = s_fg;
  s_ghost = mix(s_fg, s_bg, GHOST_MIX);
  s_ghost_density = GHOST_DENSITY;
  s_body = s_bg;
  s_aa[0] = mix(s_fg, s_bg, 30).argb;
  s_aa[1] = mix(s_fg, s_bg, 62).argb;
  s_aa[2] = s_fg.argb;
  window_set_background_color(s_window, s_body);
}

// ---------------------------------------------------------------------------
// Drawing helpers

// 1 px separators. They run to the screen edges or to another line, so that they meet.
static bool s_dividers = true;

static void rule(GContext *ctx, int x0, int x1, int y) {
  if (!s_dividers) return;
  graphics_context_set_fill_color(ctx, s_fg);
  graphics_fill_rect(ctx, GRect(x0, y, x1 - x0, 1), 0, GCornerNone);
}

static void vrule(GContext *ctx, int x, int y0, int y1) {
  if (!s_dividers) return;
  graphics_context_set_fill_color(ctx, s_fg);
  graphics_fill_rect(ctx, GRect(x, y0, 1, y1 - y0), 0, GCornerNone);
}

static void draw_text(GContext *ctx, const char *s, GFont f, GRect box, GTextAlignment al) {
  graphics_draw_text(ctx, s, f, box, GTextOverflowModeFill, al, NULL);
}

static void tri(GContext *ctx, int x, int y, bool up) {   // 7 x 6 triangle with its left edge at x
  for (int r = 0; r < 6; r++) {
    int w = 1 + (up ? r : 5 - r) * 6 / 5;
    graphics_draw_line(ctx, GPoint(x + 3 - w / 2, y + r), GPoint(x + 3 - w / 2 + w - 1, y + r));
  }
}

// Weather glyph colour: the accent, unless it is too close to the background to read.
static GColor icon_color(void) {
  return abs(luma(s_accent) - luma(s_bg)) < 1200 ? s_fg : s_accent;
}

// Centred 14-segment text (letters, digits) in colour `c`, `cx` the centre.
static void lcd14_centered(GContext *ctx, const char *t, int cx, int y, int h, int gap, GColor c) {
  int wid = (int)strlen(t) * (lcd14_w(h) + gap) - gap;
  set_aa(c);
  lcd_str14(ctx, t, cx - wid / 2, y, h, gap);
}

// Weekday in the accent colour, then the date, as large as fits in `avail` px:
// "Sat, 17 October" in 22 px, then in 18 px, then "Sat 17 Oct" in 22 px.
// 5 x 7 dot-matrix capitals and digits (the Casio calculator-watch lettering), rows top to bottom.
static const char DOT_CHARS[] = "ABCDEFGHIJLMNOPRSTUVWY0123456789";
static const uint8_t DOT_GLYPHS[][7] = {
  {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
  {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
  {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
  {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
  {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
  {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
  {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
  {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
  {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
  {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
  {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
  {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
};

// Draws `text` as dots on a `pitch` px grid (3 in Quiet, 2 in Timeline); unlit dots show as a faint tint when ghosts are on.
// Returns the x after the last character.
static bool row_col_odd(int r, int c) { return (r + c) & 1; }

static int draw_dots(GContext *ctx, const char *text, int x, int y, GColor on, int dot, int pitch) {
  // On a 2 px grid a 1 px dot covers only a quarter of its cell and reads as faint. There each lit
  // dot is a 2 x 2 block with one notched pixel (75 % coverage, still a dot) and each unlit
  // position gets a 1 px ghost in a stronger tint than the Quiet grid uses.
  const bool tight = pitch == 2 && dot == 1;
  const GColor ghost = mix(s_fg, s_bg, tight ? 48 : GHOST_MIX);
  for (const char *c = text; *c; c++) {
    const char *at = *c == ' ' ? NULL : strchr(DOT_CHARS, *c);
    if (!at) { x += 3 * pitch; continue; }
    const uint8_t *g = DOT_GLYPHS[at - DOT_CHARS];
    for (int r = 0; r < 7; r++) {
      for (int col = 0; col < 5; col++) {
        bool lit = g[r] & (0x10 >> col);
        if (!lit && (!s_ghosts || dot >= pitch || (!tight && row_col_odd(r, col)))) continue;
        const int px = x + col * pitch, py = y + r * pitch;
        graphics_context_set_fill_color(ctx, lit ? on : ghost);
        graphics_fill_rect(ctx, GRect(px, py, lit && tight ? 2 : dot, lit && tight ? 2 : dot), 0, GCornerNone);
        if (lit && tight) {
          graphics_context_set_fill_color(ctx, s_bg);
          graphics_fill_rect(ctx, GRect(px + 1, py + 1, 1, 1), 0, GCornerNone);
        }
      }
    }
    x += 6 * pitch;
  }
  return x;
}

// "SAT OCT 17" (or "SAT 17 OCT"), upper case, weekday in the accent colour.
static void draw_date(GContext *ctx, struct tm *tm, int x, int y) {
  char day[4], rest[12];
  bool dots = s_date_style >= 1 && s_date_style <= 3 && s_layout < 3;
  bool seg14 = (s_date_style == 4 && s_layout < 3) || s_layout == 4;
  for (int i = 0; i < 3; i++) day[i] = DAYS[tm->tm_wday][i] & ~0x20;
  day[3] = 0;
  char mon[4];
  for (int i = 0; i < 3; i++) mon[i] = MONTHS[tm->tm_mon][i] & ~0x20;
  mon[3] = 0;
  if (s_mdy) snprintf(rest, sizeof(rest), " %s %d", mon, tm->tm_mday);
  else snprintf(rest, sizeof(rest), " %d %s", tm->tm_mday, mon);
  if (dots) {
    // Timeline is tighter (weather sits on the same row), so its grid is 2 px instead of 3.
    const bool small = s_layout == 2;
    const int pitch = small ? 2 : 3, dot = s_date_style == 1 ? pitch - 1 : pitch;
    const int dy = small ? y + 8 : y + 7, nw = small ? 8 : 11, nh = small ? 14 : 21, ngap = small ? 2 : 3, sp = small ? 6 : 9;
    int nx = draw_dots(ctx, day, x, dy, s_accent, dot, pitch);
    if (s_date_style < 3) { draw_dots(ctx, rest, nx, dy, s_fg, dot, pitch); return; }
    // hybrid: letters in dots, the day number in the same 7-segment digits as the time
    char num[4];
    snprintf(num, sizeof(num), "%d", tm->tm_mday);
    s_ghosts_on = false;
    s_ink = s_fg;
    if (s_mdy) {
      nx = draw_dots(ctx, " ", nx, dy, s_fg, dot, pitch);
      nx = draw_dots(ctx, mon, nx, dy, s_fg, dot, pitch) + sp;
      s_bold7 = s_seg14_bold;
      lcd_str(ctx, num, nx, dy, nw, nh, ngap);
    } else {
      nx += sp;
      s_bold7 = s_seg14_bold;
      lcd_str(ctx, num, nx, dy, nw, nh, ngap);
      draw_dots(ctx, mon, nx + lcd_width(num, nw, nh, ngap) + sp, dy, s_fg, dot, pitch);
    }
    s_bold7 = 0;
    s_ghosts_on = s_ghosts;
    return;
  }
  if (seg14) {   // 14-segment LCD letters, sharp like the time
    const int h = s_layout == 4 ? 17 : s_layout == 2 ? 17 : 23, gap = 2;
    s_ghosts_on = s_ghosts && s_layout != 4;   // Solar shows lit segments only
    set_aa(s_accent);
    int nx = lcd_str14(ctx, day, x, y + 6, h, gap);
    set_aa(s_fg);
    lcd_str14(ctx, rest, nx + 2, y + 6, h, gap);
    return;
  }
  GSize wd = graphics_text_layout_get_content_size(day, s_f_date, GRect(0, 0, 200, 40), GTextOverflowModeFill, GTextAlignmentLeft);
  graphics_context_set_text_color(ctx, s_accent);
  draw_text(ctx, day, s_f_date, GRect(x, y, wd.w + 6, 32), GTextAlignmentLeft);
  graphics_context_set_text_color(ctx, s_fg);
  draw_text(ctx, rest, s_f_date, GRect(x + wd.w, y, W - x - wd.w, 32), GTextAlignmentLeft);
}

// Moon phase in the style of the Casio Tide Graph watches: a disc cut into vertical slivers by
// meridian lines. Slivers on the lit side of the terminator are filled; the rest show as unlit
// LCD segments, like the digits.
static void draw_moon(GContext *ctx, int cx, int cy, int r, time_t t) {
  const int32_t SYNODIC_S = 2551443;
  const int SLICES = 5;
  int32_t into = (int32_t)(((int64_t)t - 947182440) % SYNODIC_S);
  if (into < 0) into += SYNODIC_S;
  int32_t angle = (int32_t)((int64_t)TRIG_MAX_ANGLE * into / SYNODIC_S);
  bool waxing = into < SYNODIC_S / 2;
  for (int dy = -r; dy <= r; dy++) {
    int w = 0;
    while ((w + 1) * (w + 1) + dy * dy <= r * r) w++;
    int xt = w * cos_lookup(angle) / TRIG_MAX_RATIO;   // terminator
    int x0 = waxing ? xt : -w, x1 = waxing ? w : -xt;
    if (s_ghosts) {
      graphics_context_set_fill_color(ctx, mix(s_fg, s_bg, GHOST_MIX));
      for (int x = cx - w; x <= cx + w; x++)
        if (!((x + dy) & 1)) graphics_fill_rect(ctx, GRect(x, cy + dy, 1, 1), 0, GCornerNone);
    }
    graphics_context_set_fill_color(ctx, s_fg);
    if (x1 >= x0) graphics_fill_rect(ctx, GRect(cx + x0, cy + dy, x1 - x0 + 1, 1), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, s_bg);
    for (int k = 1; k < SLICES; k++) {   // meridians at cos(k*pi/SLICES), both sides of the centre
      int xb = w * cos_lookup(TRIG_MAX_ANGLE * k / (2 * SLICES)) / TRIG_MAX_RATIO;
      graphics_fill_rect(ctx, GRect(cx + xb, cy + dy, 1, 1), 0, GCornerNone);
    }
  }
}

// The sun (or moon) on a dotted arc standing on (cx, cy). `pct` is how far along the day (or night)
// we are, -1 for no marker; `r` is the disc radius.
static void sun_arc(GContext *ctx, int cx, int cy, int rx, int ry, int n, int r, int pct, bool night) {
  GColor lit = s_fg, unlit = mix(s_fg, s_bg, 52);
  for (int i = 0; i <= n; i++) {
    int32_t a = (TRIG_MAX_ANGLE / 2) * i / n;
    int x = cx - rx * cos_lookup(a) / TRIG_MAX_RATIO, y = cy - ry * sin_lookup(a) / TRIG_MAX_RATIO;
    graphics_context_set_fill_color(ctx, pct >= 0 && i * 100 <= pct * n ? lit : unlit);
    graphics_fill_rect(ctx, GRect(x - 1, y - 1, 2, 2), 0, GCornerNone);
  }
  if (pct < 0) return;
  int32_t a = (TRIG_MAX_ANGLE / 2) * pct / 100;
  int mx = cx - rx * cos_lookup(a) / TRIG_MAX_RATIO, my = cy - ry * sin_lookup(a) / TRIG_MAX_RATIO;
  GColor k = icon_color();
  graphics_context_set_fill_color(ctx, k);
  graphics_fill_circle(ctx, GPoint(mx, my), r);
  if (night) {   // crescent: cut a bite out of the disc
    graphics_context_set_fill_color(ctx, s_bg);
    graphics_fill_circle(ctx, GPoint(mx + r - 2, my - 1), r);
    return;
  }
  graphics_context_set_stroke_color(ctx, k);
  static const int8_t D[8][2] = { {1,0}, {-1,0}, {0,1}, {0,-1}, {1,1}, {-1,1}, {1,-1}, {-1,-1} };
  for (int i = 0; i < 8; i++) {   // rays; the diagonal ones are shortened to stay round
    int from = i < 4 ? r + 2 : r, to = i < 4 ? r + (r > 3 ? 5 : 4) : r + 2;
    graphics_draw_line(ctx, GPoint(mx + D[i][0] * from, my + D[i][1] * from), GPoint(mx + D[i][0] * to, my + D[i][1] * to));
  }
}

// How far along the day or the night we are, in percent; -1 in polar day or night.
static int sun_pct(int now_min) {
  int len = s_sunset - s_sunrise;
  if (len <= 0 || len >= 1440) return -1;
  int pct = now_min >= s_sunrise && now_min < s_sunset ? (now_min - s_sunrise) * 100 / len
                                                        : ((now_min - s_sunset + 1440) % 1440) * 100 / (1440 - len);
  return pct > 100 ? 100 : pct;
}

// Quiet and Timeline: the arc and its horizon in the cell right of the countdown.
static void draw_sun_cell(GContext *ctx, int cy, int ry, int now_min) {
  graphics_context_set_fill_color(ctx, s_fg);
  graphics_fill_rect(ctx, GRect(108, cy, W - 112, 1), 0, GCornerNone);
  sun_arc(ctx, 152, cy, 36, ry, 20, 3, sun_pct(now_min), sun_is_down(now_min));
}

// Top block: on the left the countdown to the next sunset (by day) or sunrise (at night), on the
// right the sun's path. G.strip_base is the top of the block; layouts without room draw the arch only.
static void draw_daylight(GContext *ctx, int now_min) {
  if (!G.labels) { sun_arc(ctx, W / 2, 223, 88, 9, 30, 3, sun_pct(now_min), sun_is_down(now_min)); return; }   // Stack: full width
  const int y0 = G.strip_base;
  bool day = now_min >= s_sunrise && now_min < s_sunset;
  if (s_sunset == s_sunrise || s_sunset - s_sunrise >= 1440) {   // the phone sends 0/0 (polar night) or 0/1440 (midnight sun): no countdown to show
    s_ghosts_on = false;
    graphics_context_set_text_color(ctx, s_fg);
    draw_text(ctx, day ? "MIDNIGHT SUN" : "POLAR NIGHT", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(0, y0 + 8, 103, 18), GTextAlignmentCenter);
    s_ghosts_on = s_ghosts;
    draw_sun_cell(ctx, y0 + 30, 20, now_min);
    return;
  }
  int mins = day ? s_sunset - now_min : now_min < s_sunrise ? s_sunrise - now_min : 1440 - now_min + s_sunrise;
  char cd[16];
  snprintf(cd, sizeof(cd), "%d:%02d", mins / 60, mins % 60);
  s_ghosts_on = false;
  graphics_context_set_text_color(ctx, mix(s_fg, s_bg, 62));
  draw_text(ctx, day ? "SUNSET IN" : "SUNRISE IN", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(0, y0 - 2, 103, 16), GTextAlignmentCenter);
  set_aa(s_fg);
  s_bold7 = s_bold_sun;
  lcd_str(ctx, cd, (103 - lcd_width(cd, 12, 18, 3)) / 2, y0 + 14, 12, 18, 3);
  s_bold7 = 0;
  s_ghosts_on = s_ghosts;
  draw_sun_cell(ctx, y0 + 30, 20, now_min);
}

static const char *wx_glyph(int code, bool night) {
  if (code <= 1)                       return night ? "\xEF\x80\xAE" : "\xEF\x80\x8D";   // f02e night clear / f00d sunny
  if (code == 2)                       return night ? "\xEF\x82\x86" : "\xEF\x80\x82";   // f086 / f002 partly cloudy
  if (code == 45 || code == 48)        return "\xEF\x80\x94";                            // f014 fog
  if (code == 3)                       return "\xEF\x80\x93";                            // f013 cloudy
  if (code >= 95)                      return "\xEF\x80\x9E";                            // f01e thunderstorm
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "\xEF\x80\x9B";    // f01b snow
  return "\xEF\x80\x99";                                                                 // f019 rain
}

// The glyphs sit at very different heights in the font, so each is placed by the middle of its own
// outline (font units, 2048 per em) to centre the ink on row `cy`.
static void draw_wx(GContext *ctx, GFont f, int size, int x, int w, int cy, GTextAlignment al) {
  const char *g = wx_glyph(s_wx_code, sky_is_dark());
  static const struct { uint8_t low; int16_t mid; } MID[] = {   // low byte of the glyph's UTF-8 form
    { 0x8D, 770 }, { 0xAE, 786 }, { 0x82, 1116 }, { 0x86, 880 }, { 0x93, 776 }, { 0x94, 604 }, { 0x99, 467 }, { 0x9B, 471 }, { 0x9E, 448 },
  };
  int mid = 770;
  for (int i = 0; i < 9; i++) if ((uint8_t)g[2] == MID[i].low) mid = MID[i].mid;
  draw_text(ctx, g, f, GRect(x, cy - size + (mid * size + 1024) / 2048, w, size + 12), al);
}

// ---------------------------------------------------------------------------
// Forecast chart (bottom-right): next 12 hours as segmented LCD bars, rain chance as dots

static uint8_t s_fc_t[FC_N], s_fc_p[FC_N];   // temperature + 50, rain percent
static int s_fc_hour = -1;                   // local hour of the first sample

#include "readings.h"

// The next 12 hours as segmented bars: `seg` px segments standing on `base`, rain chance under them
// with its marks `inset` px narrower on each side.
static void fc_bars(GContext *ctx, int off, int x0, int step, int bw, int base, int maxseg, int inset) {
  if (off < 0) return;
  const int seg = 4;
  int lo = 255, hi = 0;
  for (int i = 0; i < FC_SHOW; i++) {
    int v = s_fc_t[off + i];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  for (int i = 0; i < FC_SHOW; i++) {
    int n = hi == lo ? (maxseg < 6 ? 2 : 3) : 1 + (s_fc_t[off + i] - lo) * (maxseg - 1) / (hi - lo);
    int x = x0 + i * step;
    graphics_context_set_fill_color(ctx, is_aura() ? (i == 0 ? s_fg : temp_color(s_fc_t[off + i] - 50))
                                             : (i == 0 ? s_accent : mix(s_accent, s_bg, 62)));
    for (int k = 0; k < n; k++) graphics_fill_rect(ctx, GRect(x, base - (k + 1) * seg + 1, bw, seg - 1), 0, GCornerNone);
    int pop = s_fc_p[off + i];
    if (pop >= 20) {
      graphics_context_set_fill_color(ctx, pop >= 50 ? s_fg : mix(s_fg, s_bg, 35));
      graphics_fill_rect(ctx, GRect(x + inset, base + 4, bw - 2 * inset, pop >= 50 ? 4 : 2), 0, GCornerNone);
    }
  }
}

static void draw_forecast(GContext *ctx, struct tm *tm) {
  const int step = G.step, bw = step - 2, x0 = 111;
  const int maxseg = 8;
  int off = s_fc_hour < 0 ? -1 : (tm->tm_hour - s_fc_hour + 24) % 24;
  if (off > FC_N - FC_SHOW) off = -1;   // forecast too old: hide it rather than draw shifted hours
  bool rain = false;
  for (int i = 0; off >= 0 && i < FC_SHOW; i++) rain |= s_fc_p[off + i] >= 20;
  const int y = rain ? 163 : 168, base = y + 49;
  GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  graphics_context_set_text_color(ctx, mix(s_fg, s_bg, 62));
  draw_text(ctx, "NEXT 12H", f, GRect(104, y, W - 104, 16), GTextAlignmentCenter);
  if (off < 0) return;
  fc_bars(ctx, off, x0, step, bw, base, maxseg, 1);
}

// ---------------------------------------------------------------------------
// Main layer

// Quiet and Timeline: the row holding the countdown and the sun's path. One reading takes the
// countdown's cell, three take the whole row.
static void draw_sun_row(GContext *ctx, int now_min, int cy, int y0, int y1) {
  if (s_reading == RD_THREE) { draw_three(ctx, cy, 18, y0, y1); return; }
  if (s_reading) {
    draw_reading(ctx, s_reading, 0, 103, cy, 22);
    draw_sun_cell(ctx, G.strip_base + 30, 20, now_min);
  } else {
    draw_daylight(ctx, now_min);
  }
  vrule(ctx, 103, y0, y1);   // countdown | sun path
}

// Timeline layout: date and weather on top, the time, then the sun strip and the forecast
// stacked underneath as one "day timeline".
static void paint_timeline(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  const int mx = G.mx;
  draw_date(ctx, tm, mx, G.date_y);
  if (s_wx_show) {   // current temperature, top right, in the same 7-segment digits as the time
    const int tw = 8, th = 16, tg = 3, ty = G.date_y + 6;
    snprintf(buf, sizeof(buf), "%d", s_wx_temp);
    int bw7 = lcd_width(buf, tw, th, tg), tx = W - mx - bw7 - 7;
    s_ghosts_on = false;
    s_bold7 = s_bold_wx;
    set_aa(s_fg);
    lcd_str(ctx, buf, tx, ty, tw, th, tg);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_draw_circle(ctx, GPoint(tx + bw7 + 4, ty + 2), 2);
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, tx - 46, 44, 17, GTextAlignmentRight);
  }
  s_ghosts_on = s_ghosts;
  if (s_time24) snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  else snprintf(buf, sizeof(buf), "%d:%02d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12, tm->tm_min);
  s_bold7 = s_bold_time;
  lcd_centered(ctx, buf, G.time_w, G.time_h, 5, GRect(0, G.time_y, W, G.time_h));
  s_bold7 = 0;
  draw_sun_row(ctx, now_min, 145, 124, 165);
  rule(ctx, 0, W, 35);
  rule(ctx, 0, W, 124);
  rule(ctx, 0, W, 165);

  // forecast, full width
  const int step = 15, bw = 13, x0 = 11, maxseg = 7, x1 = x0 + 11 * step + bw;
  int off = s_fc_hour < 0 ? -1 : (tm->tm_hour - s_fc_hour + 24) % 24;
  if (off > FC_N - FC_SHOW) off = -1;   // forecast too old: hide it rather than draw shifted hours
  bool rain = false;
  for (int i = 0; off >= 0 && i < FC_SHOW; i++) rain |= s_fc_p[off + i] >= 20;
  const int y = rain ? 169 : 173, base = y + 46;
  graphics_context_set_text_color(ctx, mix(s_fg, s_bg, 62));
  draw_text(ctx, "NEXT 12H", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(x0 - 1, y, 90, 16), GTextAlignmentLeft);
  if (s_wx_show) {
    const int hw = 7, hh = 14, hg = 2, hy = y + 1;   // low / high, 7-segment like the countdown above
    char lo[8], hi[8];
    snprintf(lo, sizeof(lo), "%d", s_wx_lo);
    snprintf(hi, sizeof(hi), "%d", s_wx_hi);
    int lw = lcd_width(lo, hw, hh, hg), hiw = lcd_width(hi, hw, hh, hg);
    int x = x1 - (lw + 9 + hiw + 6);
    s_ghosts_on = false;
    s_bold7 = s_bold_wx;
    set_aa(s_fg);
    lcd_str(ctx, lo, x, hy, hw, hh, hg);
    lcd_str(ctx, hi, x + lw + 9, hy, hw, hh, hg);
    s_bold7 = 0;
    s_ghosts_on = s_ghosts;
    graphics_context_set_stroke_color(ctx, mix(s_fg, s_bg, 62));
    graphics_draw_line(ctx, GPoint(x + lw + 6, hy + hh), GPoint(x + lw + 9, hy));   // slash
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_draw_circle(ctx, GPoint(x + lw + 9 + hiw + 3, hy + 2), 2);
  }
  fc_bars(ctx, off, x0, step, bw, base, maxseg, 3);
}

// ---------------------------------------------------------------------------
// Solar layout: date, Bluetooth and battery on top, the sun's path as a dotted arc with the sun (or the
// moon at night) travelling along it, the time, sunrise and sunset, the current weather, and four
// forecast columns three hours apart. Rows are fixed, so it does not use the Geo table.

static bool s_bt_ok = true;
static BatteryChargeState s_batt;

// A number in Gothic with a small degree ring after it, centred on cx. Returns the total width.
static int solar_deg_text(GContext *ctx, int val, GFont f, int cx, int ty, int ring_y, GColor c) {
  char b[8];
  snprintf(b, sizeof(b), "%d", val);
  GSize sz = graphics_text_layout_get_content_size(b, f, GRect(0, 0, 80, 30), GTextOverflowModeFill, GTextAlignmentLeft);
  int tot = sz.w + 7, x = cx - tot / 2;
  graphics_context_set_text_color(ctx, c);
  draw_text(ctx, b, f, GRect(x, ty, sz.w + 4, 24), GTextAlignmentLeft);
  graphics_context_set_stroke_color(ctx, c);
  graphics_draw_circle(ctx, GPoint(x + sz.w + 3, ring_y), 2);
  return tot;
}

// Sunrise / sunset glyph: a half sun on a horizon line with an arrow above it.
static void solar_horizon(GContext *ctx, int x, int y, bool rising) {
  graphics_context_set_fill_color(ctx, icon_color());
  graphics_fill_circle(ctx, GPoint(x + 7, y + 16), 6);
  graphics_context_set_fill_color(ctx, s_bg);
  graphics_fill_rect(ctx, GRect(x, y + 17, 16, 6), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, s_fg);
  graphics_fill_rect(ctx, GRect(x - 1, y + 16, 16, 2), 0, GCornerNone);
  graphics_context_set_stroke_color(ctx, s_fg);
  tri(ctx, x + 4, y + 1, rising);
}

static void solar_bluetooth(GContext *ctx, int x, int y) {
  GColor c = s_bt_ok ? s_fg : mix(s_fg, s_bg, 35);
  graphics_context_set_stroke_color(ctx, c);
  graphics_context_set_stroke_width(ctx, 2);
  const GPoint p[6] = { {x, y + 4}, {x + 8, y + 10}, {x + 4, y + 14}, {x + 4, y}, {x + 8, y + 4}, {x, y + 10} };
  for (int i = 0; i < 5; i++) graphics_draw_line(ctx, p[i], p[i + 1]);
  if (!s_bt_ok) {
    graphics_context_set_stroke_color(ctx, s_accent);
    graphics_draw_line(ctx, GPoint(x - 1, y + 14), GPoint(x + 9, y));
  }
  graphics_context_set_stroke_width(ctx, 1);
}

static void solar_battery(GContext *ctx, int x, int y) {
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_draw_round_rect(ctx, GRect(x, y, 28, 13), 2);
  graphics_draw_round_rect(ctx, GRect(x + 1, y + 1, 26, 11), 1);
  graphics_context_set_fill_color(ctx, s_fg);
  graphics_fill_rect(ctx, GRect(x + 28, y + 3, 2, 7), 0, GCornerNone);
  int n = s_batt.charge_percent >= 67 ? 3 : s_batt.charge_percent >= 34 ? 2 : s_batt.charge_percent >= 10 ? 1 : 0;
  graphics_context_set_fill_color(ctx, s_batt.is_charging || s_batt.charge_percent <= 20 ? s_accent : s_fg);
  for (int i = 0; i < n; i++) graphics_fill_rect(ctx, GRect(x + 3 + i * 8, y + 3, 7, 7), 0, GCornerNone);
}

static void solar_clock_text(char *b, size_t n, int minutes) {
  int h = minutes / 60 % 24;
  if (s_time24) snprintf(b, n, "%02d:%02d", h, minutes % 60);
  else snprintf(b, n, "%d:%02d", h % 12 ? h % 12 : 12, minutes % 60);
}

// Solar's middle row, its text box starting at `y`: sunrise and sunset, or three readings, or the
// next of the two with one reading beside it.
static void solar_row(GContext *ctx, int now_min, int y) {
  char buf[24];
  GFont g24b = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const int len = s_sunset - s_sunrise;
  const bool polar = len <= 0 || len >= 1440;
  if (s_reading == RD_THREE) { draw_three(ctx, y + 15, 18, y + 1, y + 29); return; }
  graphics_context_set_text_color(ctx, s_fg);
  if (s_reading) {
    draw_reading(ctx, s_reading, 112, W - 112, y + 15, 20);
    vrule(ctx, 112, y + 1, y + 29);
    graphics_context_set_text_color(ctx, s_fg);
    if (polar) {
      draw_text(ctx, len <= 0 ? "POLAR NIGHT" : "MIDNIGHT SUN", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(0, y + 6, 112, 18), GTextAlignmentCenter);
      return;
    }
    const bool rising = !(now_min >= s_sunrise && now_min < s_sunset);
    solar_clock_text(buf, sizeof(buf), rising ? s_sunrise : s_sunset);
    solar_horizon(ctx, 16, y + 6, rising);
    draw_text(ctx, buf, g24b, GRect(40, y, 70, 30), GTextAlignmentLeft);
    return;
  }
  if (polar) {
    draw_text(ctx, len <= 0 ? "POLAR NIGHT" : "MIDNIGHT SUN", g24b, GRect(0, y, W, 30), GTextAlignmentCenter);
    return;
  }
  solar_clock_text(buf, sizeof(buf), s_sunrise);
  solar_horizon(ctx, 6, y + 6, true);
  draw_text(ctx, buf, g24b, GRect(26, y, 80, 30), GTextAlignmentLeft);
  solar_clock_text(buf, sizeof(buf), s_sunset);
  GSize ss = graphics_text_layout_get_content_size(buf, g24b, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft);
  solar_horizon(ctx, W - 3 - ss.w - 24, y + 6, false);
  draw_text(ctx, buf, g24b, GRect(W - 3 - ss.w - 2, y, ss.w + 6, 30), GTextAlignmentLeft);
}

static void paint_solar(GContext *ctx, struct tm *tm, int now_min) {
  char buf[24];
  GFont g14 = fonts_get_system_font(FONT_KEY_GOTHIC_14), g14b = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont g24b = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const GColor dim = mix(s_fg, s_bg, 62);
  const int len = s_sunset - s_sunrise;
  const bool polar = len <= 0 || len >= 1440;
  const bool day = now_min >= s_sunrise && now_min < s_sunset;
  s_ghosts_on = false;   // Solar shows lit segments only

  // header
  draw_date(ctx, tm, 8, -2);
  solar_bluetooth(ctx, 142, 6);
  solar_battery(ctx, 164, 7);

  // sun path, the sun on it, and how far along the day we are under the arch
  int pct = -1;
  if (!polar) pct = day ? (now_min - s_sunrise) * 100 / len : ((now_min - s_sunset + 1440) % 1440) * 100 / (1440 - len);
  if (pct > 100) pct = 100;
  if (s_dividers) {
    rule(ctx, 0, W, 57);   // the horizon
  } else {
    graphics_context_set_fill_color(ctx, s_fg);
    graphics_fill_rect(ctx, GRect(6, 56, 16, 2), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, mix(s_fg, s_bg, 52));
    graphics_fill_rect(ctx, GRect(W - 22, 56, 16, 2), 0, GCornerNone);
  }
  sun_arc(ctx, 100, 56, 78, 18, 40, 5, pct, !day);   // ry keeps the noon sun below the header line
  if (!polar) {
    snprintf(buf, sizeof(buf), "%d%%", pct);
    graphics_context_set_text_color(ctx, dim);
    draw_text(ctx, buf, g14, GRect(70, 41, 60, 18), GTextAlignmentCenter);
  }

  // time
  if (s_time24) snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  else snprintf(buf, sizeof(buf), "%d:%02d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12, tm->tm_min);
  s_bold7 = s_bold_time;
  lcd_centered(ctx, buf, G.time_w, G.time_h, 5, GRect(0, G.time_y, W, G.time_h));
  s_bold7 = 0;

  // sunrise and sunset
  rule(ctx, 0, W, 25);
  rule(ctx, 0, W, 140);
  rule(ctx, 0, W, 168);
  vrule(ctx, 56, 168, H);
  vrule(ctx, 138, 168, H);
  solar_row(ctx, now_min, 139);

  // current weather: icon | temperature | high and low, the condition underneath
  if (s_wx_show) {
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx36, 36, -14, 84, 198, GTextAlignmentCenter);   // wide box: the sun-and-cloud glyph must not wrap
    snprintf(buf, sizeof(buf), "%d", s_wx_temp);
    const int tw = strlen(buf) > 2 ? 16 : 23, th = 42;
    int bw7 = lcd_width(buf, tw, th, 3);
    int tx = 98 - (bw7 + 27) / 2;
    s_bold7 = s_bold_wx;
    set_aa(s_fg);
    lcd_str(ctx, buf, tx, 177, tw, th, 3);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(tx + bw7 + 6, 181), 2);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_context_set_text_color(ctx, s_fg);
    draw_text(ctx, s_fahr ? "F" : "C", g24b, GRect(tx + bw7 + 11, 170, 24, 30), GTextAlignmentLeft);
    graphics_context_set_text_color(ctx, dim);
    draw_text(ctx, "H", g14b, GRect(148, 177, 14, 18), GTextAlignmentLeft);
    draw_text(ctx, "L", g14b, GRect(148, 200, 14, 18), GTextAlignmentLeft);
    solar_deg_text(ctx, s_wx_hi, g24b, 180, 171, 182, s_fg);
    solar_deg_text(ctx, s_wx_lo, g24b, 180, 194, 205, s_fg);
  } else {
    lcd_str(ctx, "--", 71, 177, 23, 42, 3);
  }
}

// Stack layout: hours over minutes, huge, with a narrow column of date and weather beside them
// and the sun strip along the bottom edge. Without the strip, everything moves down to sit centred;
// the offset is fixed by the full block (digits and weather, y 5..200) so it doesn't jump when weather hides.
static void paint_stack(GContext *ctx, struct tm *tm, time_t now, int now_min) {
  const int w = G.time_w, h = G.time_h, gap = 5;
  // With the sun strip the digits and column sit between the top and its line at y 206; without it
  // they spread over the whole height. e is that extra room.
  const bool strip = s_stack_sun || s_reading == RD_THREE;
  const int e = strip ? 0 : 7;
  const int x0 = s_stack_left ? 64 : 4;   // digits
  const int line = s_stack_left ? 59 : 140;   // between the digits and the column
  const int ax = s_stack_left ? 0 : line + 1, aw = s_stack_left ? line : W - ax;   // column area
  const int cx = ax + aw / 2;   // column centre
  char hh[4], mm[4], buf[16];
  if (s_time24) snprintf(hh, sizeof(hh), "%02d", tm->tm_hour);
  else snprintf(hh, sizeof(hh), "%d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12);
  snprintf(mm, sizeof(mm), "%02d", tm->tm_min);
  s_ghosts_on = s_ghosts;
  s_bold7 = s_bold_time;
  lcd_str(ctx, hh, x0 + lcd_width("88", w, h, gap) - lcd_width(hh, w, h, gap), 8 + e, w, h, gap);
  lcd_str(ctx, mm, x0, 107 + 2 * e, w, h, gap);
  s_bold7 = 0;

  char d[4], mo[4], dd[4];
  for (int i = 0; i < 3; i++) d[i] = DAYS[tm->tm_wday][i] & ~0x20;
  d[3] = 0;
  for (int i = 0; i < 3; i++) mo[i] = MONTHS[tm->tm_mon][i] & ~0x20;
  mo[3] = 0;
  snprintf(dd, sizeof(dd), "%d", tm->tm_mday);
  s_ghosts_on = s_ghosts;
  lcd14_centered(ctx, d, cx, 8 + e, 20, 2, s_accent);
  lcd14_centered(ctx, s_mdy ? mo : dd, cx, 35 + e, 20, 2, s_fg);
  lcd14_centered(ctx, s_mdy ? dd : mo, cx, 62 + e, 20, 2, s_fg);
  if (s_reading && s_reading != RD_THREE) draw_reading(ctx, s_reading, ax, aw, 104 + (strip ? 0 : 10), 18);
  else draw_moon(ctx, cx, 104 + (strip ? 0 : 10), 10, now);
  s_ghosts_on = s_ghosts;
  vrule(ctx, line, 0, strip ? 206 : H);
  rule(ctx, s_stack_left ? 0 : line, s_stack_left ? line : W, strip ? 88 : 96);
  rule(ctx, s_stack_left ? 0 : line, s_stack_left ? line : W, strip ? 120 : 132);
  if (strip) rule(ctx, 0, W, 206);
  if (s_wx_show) {
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, ax, aw, 139 + 2 * e, GTextAlignmentCenter);
    snprintf(buf, sizeof(buf), "%d", s_wx_temp);
    s_ink = s_fg;
    int tw = lcd_width(buf, 11, 21, 3);
    int tx = cx - (tw + 9) / 2;
    s_bold7 = s_bold_wx;
    lcd_str(ctx, buf, tx, 156 + 2 * e, 11, 21, 3);
    s_bold7 = 0;
    graphics_context_set_stroke_color(ctx, s_fg);
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_circle(ctx, GPoint(tx + tw + 5, 159 + 2 * e), 3);
    graphics_context_set_stroke_width(ctx, 1);
    char lo[8], hi[8];
    snprintf(lo, sizeof(lo), "%d", s_wx_lo);
    snprintf(hi, sizeof(hi), "%d", s_wx_hi);
    GFont lf = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
    GSize sl = graphics_text_layout_get_content_size(lo, lf, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft);
    GSize sh = graphics_text_layout_get_content_size(hi, lf, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft);
    if (10 + sl.w + 6 + 10 + sh.w > aw) {   // too wide for the column: step down one size
      lf = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
      sl = graphics_text_layout_get_content_size(lo, lf, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft);
      sh = graphics_text_layout_get_content_size(hi, lf, GRect(0, 0, 100, 30), GTextOverflowModeFill, GTextAlignmentLeft);
    }
    int x = cx - (10 + sl.w + 6 + 10 + sh.w) / 2;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, 186 + 2 * e, false);
    graphics_context_set_text_color(ctx, s_fg);
    draw_text(ctx, lo, lf, GRect(x + 10, 175 + 2 * e, sl.w + 4, 28), GTextAlignmentLeft);
    x += 10 + sl.w + 6;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, 186 + 2 * e, true);
    draw_text(ctx, hi, lf, GRect(x + 10, 175 + 2 * e, sh.w + 4, 28), GTextAlignmentLeft);
  }
  if (s_reading == RD_THREE) draw_three(ctx, 218, 16, 207, H);
  else if (s_stack_sun) draw_daylight(ctx, now_min);
}

#include "quickview.h"

static void canvas_update(Layer *layer, GContext *ctx) {
  time_t now = time(NULL);
  struct tm *tm = localtime(&now);
  int now_min = tm->tm_hour * 60 + tm->tm_min;
  char buf[24];

  graphics_context_set_antialiased(ctx, false);
  graphics_context_set_fill_color(ctx, s_body);
  graphics_fill_rect(ctx, GRect(0, 0, W, H), 0, GCornerNone);
  s_ghosts_on = s_ghosts;
  s_wx_show = s_wx_ok && (int)now - s_wx_time < WX_STALE_S;
  if (layer_get_unobstructed_bounds(layer).size.h < H) { paint_quick_view(ctx, tm, now, now_min); return; }
  if (s_layout == 2) { paint_timeline(ctx, tm, now_min); return; }
  if (s_layout == 3) { paint_stack(ctx, tm, now, now_min); return; }
  if (s_layout == 4) { paint_solar(ctx, tm, now_min); return; }

  draw_date(ctx, tm, G.mx, G.date_y);
  draw_moon(ctx, W - G.mx - 9, G.date_y + 17, 9, now);
  draw_sun_row(ctx, now_min, 54, 35, 73);

  if (s_time24) snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
  else snprintf(buf, sizeof(buf), "%d:%02d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12, tm->tm_min);
  s_bold7 = s_bold_time;
  lcd_centered(ctx, buf, G.time_w, G.time_h, 5, GRect(0, G.time_y, W, G.time_h));
  s_bold7 = 0;


  // Bottom-left: weather icon, current temperature large, low / high small
  int by = G.bot_y + 2;
  if (s_wx_show) snprintf(buf, sizeof(buf), "%d", s_wx_temp);
  else snprintf(buf, sizeof(buf), "--");
  int tw = strlen(buf) > 2 ? 12 : 15;
  s_ghosts_on = s_ghosts;
  // icon (38 px), digits and degree ring (9 px), centred left of the line at x 103
  int ix = (103 - (38 + lcd_width(buf, tw, 34, 4) + 9)) / 2;
  if (ix < 1) ix = 1;
  int tx = ix + 38;
  if (s_wx_show) {
    graphics_context_set_text_color(ctx, icon_color());
    draw_wx(ctx, s_f_wx, 26, ix, 40, by + 21, GTextAlignmentLeft);
  }
  s_bold7 = s_bold_wx;
  lcd_str(ctx, buf, tx, by + 4, tw, 34, 4);
  s_bold7 = 0;
  graphics_context_set_stroke_color(ctx, s_fg);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, GPoint(tx + lcd_width(buf, tw, 34, 4) + 5, by + 8), 3);
  graphics_context_set_stroke_width(ctx, 1);
  if (s_wx_show) {
    GFont f = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
    char lo[8], hi[8];
    snprintf(lo, sizeof(lo), "%d", s_wx_lo);
    snprintf(hi, sizeof(hi), "%d", s_wx_hi);
    int lw = graphics_text_layout_get_content_size(lo, f, GRect(0, 0, 60, 28), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int hw = graphics_text_layout_get_content_size(hi, f, GRect(0, 0, 60, 28), GTextOverflowModeFill, GTextAlignmentLeft).w;
    int x = (103 - (10 + lw + 12 + 10 + hw)) / 2;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, by + 47, false);
    graphics_context_set_text_color(ctx, s_fg);
    draw_text(ctx, lo, f, GRect(x + 10, by + 36, lw + 4, 28), GTextAlignmentLeft);
    x += 10 + lw + 12;
    graphics_context_set_stroke_color(ctx, s_accent);
    tri(ctx, x, by + 47, true);
    draw_text(ctx, hi, f, GRect(x + 10, by + 36, hw + 4, 28), GTextAlignmentLeft);
  }
  draw_forecast(ctx, tm);

  rule(ctx, 0, W, 35);              // under the date
  rule(ctx, 0, W, 73);              // above the time
  rule(ctx, 0, W, 160);             // under the time
  vrule(ctx, 103, 160, H);          // weather | forecast
}

// ---------------------------------------------------------------------------
// Ticks, messages

static void refresh(void) {
  time_t now = time(NULL);
  apply_theme(localtime(&now));
  layer_mark_dirty(s_canvas);
}

static void conn_handler(bool connected) { s_bt_ok = connected; refresh(); }
static void batt_handler(BatteryChargeState st) { s_batt = st; refresh(); }

// The phone fetches every half hour, but its JS can be suspended, so the watch
// asks as a fallback once the data is a little older than that.
static time_t s_asked;

static void request_weather_if_stale(void) {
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
  refresh();
  if (t->tm_min % 5 == 0) request_weather_if_stale();
}

static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *tp;
#define GET_INT(key, var, pkey) if ((tp = dict_find(iter, MESSAGE_KEY_##key))) { var = tuple_int(tp); persist_write_int(pkey, var); }
#define GET_BOOL(key, var, pkey) if ((tp = dict_find(iter, MESSAGE_KEY_##key))) { var = tuple_int(tp) != 0; persist_write_bool(pkey, var); }
  GET_INT(THEME, s_theme, PKEY_THEME)
  GET_INT(PRESET, s_preset, PKEY_PRESET)
  if ((tp = dict_find(iter, MESSAGE_KEY_LIGHT_FROM)) && tp->type == TUPLE_CSTRING) {
    s_light_from = parse_clock(tp->value->cstring, s_light_from);
    persist_write_int(PKEY_LIGHT_FROM, s_light_from);
  }
  if ((tp = dict_find(iter, MESSAGE_KEY_DARK_FROM)) && tp->type == TUPLE_CSTRING) {
    s_dark_from = parse_clock(tp->value->cstring, s_dark_from);
    persist_write_int(PKEY_DARK_FROM, s_dark_from);
  }
  GET_INT(DAY_BG, s_day_bg, PKEY_DAY_BG)
  GET_INT(DAY_FG, s_day_fg, PKEY_DAY_FG)
  GET_INT(NIGHT_BG, s_night_bg, PKEY_NIGHT_BG)
  GET_INT(NIGHT_FG, s_night_fg, PKEY_NIGHT_FG)
  GET_INT(ACCENT, s_accent_rgb, PKEY_ACCENT)
  GET_BOOL(TIME24, s_time24, PKEY_TIME24)
  GET_BOOL(DATE_MDY, s_mdy, PKEY_MDY)
  GET_BOOL(ACCENT_AUTO, s_accent_auto, PKEY_ACCENT_AUTO)
  GET_BOOL(DATE_BOLD, s_seg14_bold, PKEY_SEG14_BOLD)
  GET_BOOL(TIME_BOLD, s_bold_time, PKEY_BOLD_TIME)
  GET_BOOL(SUN_BOLD, s_bold_sun, PKEY_BOLD_SUN)
  GET_BOOL(WX_BOLD, s_bold_wx, PKEY_BOLD_WX)
  GET_BOOL(GHOSTS, s_ghosts, PKEY_GHOSTS)
  GET_INT(WX_TEMP, s_wx_temp, PKEY_WX_TEMP)
  GET_INT(WX_CODE, s_wx_code, PKEY_WX_CODE)
  GET_INT(WX_HI, s_wx_hi, PKEY_WX_HI)
  GET_INT(WX_LO, s_wx_lo, PKEY_WX_LO)
  GET_INT(SUNRISE, s_sunrise, PKEY_SUNRISE)
  GET_INT(SUNSET, s_sunset, PKEY_SUNSET)
  GET_BOOL(UNITS, s_fahr, PKEY_FC + 3)
  GET_INT(LAYOUT, s_layout, PKEY_LAYOUT)
  GET_INT(STACK_SIDE, s_stack_left, PKEY_STACKSIDE)
  GET_BOOL(STACK_SUN, s_stack_sun, PKEY_STACK_SUN)
  GET_BOOL(DIVIDERS, s_dividers, PKEY_DIVIDERS)
  if (s_layout == 1) s_layout = 0;
  GET_INT(DATE_STYLE, s_date_style, PKEY_DATESTYLE)
  GET_INT(FC_H, s_fc_hour, PKEY_FC + 1)
  if ((tp = dict_find(iter, MESSAGE_KEY_FC_T)) && tp->length >= FC_N) { memcpy(s_fc_t, tp->value->data, FC_N); persist_write_data(PKEY_FC, s_fc_t, FC_N); }
  if ((tp = dict_find(iter, MESSAGE_KEY_FC_P)) && tp->length >= FC_N) { memcpy(s_fc_p, tp->value->data, FC_N); persist_write_data(PKEY_FC + 2, s_fc_p, FC_N); }
  if ((tp = dict_find(iter, MESSAGE_KEY_WX_OK))) {
    s_wx_ok = tp->value->int32 != 0;
    s_wx_time = (int)time(NULL);
    persist_write_bool(PKEY_WX_OK, s_wx_ok);
    persist_write_int(PKEY_WX_TIME, s_wx_time);
  }
#undef GET_INT
#undef GET_BOOL
  readings_inbox(iter);
  refresh();
}

static void load_settings(void) {
#define LOAD_INT(var, pkey) if (persist_exists(pkey)) var = persist_read_int(pkey);
#define LOAD_BOOL(var, pkey) if (persist_exists(pkey)) var = persist_read_bool(pkey);
  LOAD_INT(s_theme, PKEY_THEME)
  LOAD_INT(s_preset, PKEY_PRESET)
  LOAD_INT(s_light_from, PKEY_LIGHT_FROM)
  LOAD_INT(s_dark_from, PKEY_DARK_FROM)
  if (persist_exists(PKEY_COLOR_RGB)) {
    LOAD_INT(s_day_bg, PKEY_DAY_BG)
    LOAD_INT(s_day_fg, PKEY_DAY_FG)
    LOAD_INT(s_night_bg, PKEY_NIGHT_BG)
    LOAD_INT(s_night_fg, PKEY_NIGHT_FG)
    LOAD_INT(s_accent_rgb, PKEY_ACCENT)
    LOAD_BOOL(s_accent_auto, PKEY_ACCENT_AUTO)
  } else {   // settings saved before 1.3 hold palette indices (and -1 for the automatic accent)
#define MIGRATE(var, pkey) if (persist_exists(pkey)) { var = rgb_of(palette(persist_read_int(pkey))); persist_write_int(pkey, var); }
    MIGRATE(s_day_bg, PKEY_DAY_BG)
    MIGRATE(s_day_fg, PKEY_DAY_FG)
    MIGRATE(s_night_bg, PKEY_NIGHT_BG)
    MIGRATE(s_night_fg, PKEY_NIGHT_FG)
#undef MIGRATE
    if (persist_exists(PKEY_ACCENT)) {
      int old = persist_read_int(PKEY_ACCENT);
      s_accent_auto = old < 0;
      if (old >= 0) s_accent_rgb = rgb_of(palette(old));
      persist_write_int(PKEY_ACCENT, s_accent_rgb);
      persist_write_bool(PKEY_ACCENT_AUTO, s_accent_auto);
    }
    persist_write_bool(PKEY_COLOR_RGB, true);
  }
  LOAD_BOOL(s_time24, PKEY_TIME24)
  LOAD_BOOL(s_mdy, PKEY_MDY)
  LOAD_BOOL(s_seg14_bold, PKEY_SEG14_BOLD)
  LOAD_BOOL(s_bold_time, PKEY_BOLD_TIME)
  LOAD_BOOL(s_bold_sun, PKEY_BOLD_SUN)
  LOAD_BOOL(s_bold_wx, PKEY_BOLD_WX)
  LOAD_BOOL(s_ghosts, PKEY_GHOSTS)
  LOAD_INT(s_wx_temp, PKEY_WX_TEMP)
  LOAD_INT(s_wx_code, PKEY_WX_CODE)
  LOAD_INT(s_wx_hi, PKEY_WX_HI)
  LOAD_INT(s_wx_lo, PKEY_WX_LO)
  LOAD_INT(s_sunrise, PKEY_SUNRISE)
  LOAD_INT(s_sunset, PKEY_SUNSET)
  LOAD_BOOL(s_wx_ok, PKEY_WX_OK)
  s_wx_time = persist_exists(PKEY_WX_TIME) ? persist_read_int(PKEY_WX_TIME) : (int)time(NULL);   // pre-1.5 data: count as fresh once
  LOAD_INT(s_fc_hour, PKEY_FC + 1)
  LOAD_BOOL(s_fahr, PKEY_FC + 3)
  LOAD_INT(s_layout, PKEY_LAYOUT)
  LOAD_INT(s_stack_left, PKEY_STACKSIDE)
  LOAD_BOOL(s_stack_sun, PKEY_STACK_SUN)
  LOAD_BOOL(s_dividers, PKEY_DIVIDERS)
  LOAD_INT(s_date_style, PKEY_DATESTYLE)
  if (s_layout < 0 || s_layout > 4 || s_layout == 1) s_layout = 0;
  if (persist_exists(PKEY_FC)) persist_read_data(PKEY_FC, s_fc_t, FC_N);
  if (persist_exists(PKEY_FC + 2)) persist_read_data(PKEY_FC + 2, s_fc_p, FC_N);
#undef LOAD_INT
#undef LOAD_BOOL
  readings_load();
}

static void window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *w) {
  layer_destroy(s_canvas);
}

// Timeline Quick View slides over the bottom of the screen: redraw as it moves.
static void area_changed(AnimationProgress progress, void *context) { layer_mark_dirty(s_canvas); }
static void area_done(void *context) { layer_mark_dirty(s_canvas); }

static void init(void) {
  s_f_wx  = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_WX_26));
  s_f_wx36 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_WX_36));
  s_f_date  = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  load_settings();

  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){ .load = window_load, .unload = window_unload });
  time_t now = time(NULL);
  apply_theme(localtime(&now));
  window_stack_push(s_window, true);
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  s_bt_ok = connection_service_peek_pebble_app_connection();
  s_batt = battery_state_service_peek();
  connection_service_subscribe((ConnectionHandlers){ .pebble_app_connection_handler = conn_handler });
  battery_state_service_subscribe(batt_handler);
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers){ .change = area_changed, .did_change = area_done }, NULL);
  app_message_register_inbox_received(inbox_received_handler);
  app_message_register_outbox_failed(outbox_failed_handler);
  app_message_open(768, 64);   // Clay sends the whole settings dict (incl. search text, city, coordinates); keep headroom
  app_timer_register(3000, first_request, NULL);   // once the phone's JS has had time to start
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  connection_service_unsubscribe();
  battery_state_service_unsubscribe();
  unobstructed_area_service_unsubscribe();
  window_destroy(s_window);
  fonts_unload_custom_font(s_f_wx);
  fonts_unload_custom_font(s_f_wx36);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
