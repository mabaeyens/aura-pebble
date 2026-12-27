# /// script
# dependencies = ["pillow"]
# ///
"""Round 2 mockups for Aura Essential: builds them, runs the gabbro emulator and composes essential.png.

    uv run docs/round2/essential.py [work-dir]

The face is copied out of the repo and patched; the real source is never touched.
A is the arc layout (complications along the top), C is the tower (hours over minutes).
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
FACE = HERE.parents[1] / "aura-essential"
WORK = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tempfile.mkdtemp(prefix="round2-essential-"))
TIMES = ("10:09", "23:58")
PATH = f"{Path.home()}/.local/bin:/opt/homebrew/bin:/usr/bin:/bin"
ENV = {"HOME": str(Path.home()), "PATH": PATH, "LANG": "en_US.UTF-8"}   # waf records the environment
EMU = ["--emulator", "gabbro", "--vnc"]

HELPERS = r"""
static void block(GContext *ctx, GColor c, GRect r) {
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, r, 0, GCornerNone);
}

// On the dark theme the icons' black outlines would vanish into the background. They are drawn on a
// marker colour first; then black within three pixels of it turns dark grey and the marker black.
static void lift_outlines(GContext *ctx) {
  static const int8_t NEAR[][2] = { {-3,0}, {3,0}, {0,-3}, {0,3}, {-2,-2}, {2,-2}, {-2,2}, {2,2}, {-1,0}, {1,0}, {0,-1}, {0,1} };
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  uint8_t marker = GColorMagenta.argb, black = GColorBlack.argb;
  for (int pass = 0; pass < 2; pass++) {
    for (int y = 0; y < 260; y++) {
      GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
      for (int x = row.min_x; x <= row.max_x; x++) {
        if (pass) {
          GColor8 c = { .argb = row.data[x] };
          if (row.data[x] == marker) row.data[x] = black;
          else if (c.r == c.b && c.r > c.g) row.data[x] = GColorDarkGray.argb;   // marker blended into a soft edge
          continue;
        }
        if (row.data[x] != black) continue;
        for (unsigned i = 0; i < sizeof(NEAR) / sizeof(NEAR[0]); i++) {
          int nx = x + NEAR[i][0], ny = y + NEAR[i][1];
          if (ny < 0 || ny >= 260) continue;
          GBitmapDataRowInfo other = gbitmap_get_data_row_info(fb, ny);
          if (nx < other.min_x || nx > other.max_x || other.data[nx] != marker) continue;
          row.data[x] = GColorDarkGray.argb;
          break;
        }
      }
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}

static void comp_icon(GContext *ctx, int i, int cx, int cy) {
  if (s_slot[i] <= C_NONE || s_slot[i] > C_WEATHER) return;
  ICON_CY = cy;
  draw_comp(ctx, s_slot[i], cx);
}

static void comp_text(GContext *ctx, int i, int cx, int y, GColor ink) {
  if (s_slot[i] <= C_NONE || s_slot[i] > C_WEATHER) return;
  char label[12];
  GFont font = comp_label(s_slot[i], label, sizeof(label));
  graphics_context_set_text_color(ctx, ink);
  graphics_draw_text(ctx, label, font, GRect(cx - 45, y, 90, 32), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void digits(GContext *ctx, const char *s, int mid) {
  GSize sz = graphics_text_layout_get_content_size(s, s_f_time, GRect(0, 0, 260, 100), GTextOverflowModeFill, GTextAlignmentCenter);
  graphics_context_set_text_color(ctx, content_on(palette(s_band)));
  graphics_draw_text(ctx, s, s_f_time, GRect(0, mid - sz.h / 2 - 12, 260, sz.h + 8), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}
"""

# Each layout: where the three complications sit (icon x, icon y, label y) and what is drawn around them.
LAYOUTS = {
    "a": {"spots": [(58, 74, 97), (130, 38, 56), (202, 74, 97)], "bands": r"""
  block(ctx, palette(s_band), GRect(0, 138, 260, 76));
  block(ctx, palette(s_bot), GRect(0, 214, 260, 46));
  block(ctx, palette(s_sep), GRect(0, 135, 260, 6));
  block(ctx, palette(s_sep), GRect(0, 211, 260, 6));
  digits(ctx, clock, 176);
"""},
    "c": {"spots": [(40, 112, 137), (130, 194, 214), (220, 112, 137)], "bands": r"""
  block(ctx, palette(s_band), GRect(80, 0, 100, 260));
  block(ctx, palette(s_sep), GRect(77, 0, 6, 260));
  block(ctx, palette(s_sep), GRect(177, 0, 6, 260));
  digits(ctx, hh, 60);
  digits(ctx, mm, 128);
"""},
}


# Layouts drawn whole. B follows the original round Essential (date on top, time between two rules, weather
# with low and high below), its two rows following the curve of the screen.
WORDS = r"""
static __attribute__((unused)) void word(GContext *ctx, const char *s, GFont f, int cx, int y, GColor ink) {
  graphics_context_set_text_color(ctx, ink);
  graphics_draw_text(ctx, s, f, GRect(cx - 80, y, 160, 34), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}
"""

CUSTOM = {
    "b": r"""
  const GColor bg = dark ? GColorBlack : palette(s_top), ink = dark ? GColorWhite : GColorBlack;
  block(ctx, dark ? GColorMagenta : bg, GRect(0, 0, 260, 260));
  if (!dark) block(ctx, palette(s_band), GRect(0, 91, 260, 78));
  block(ctx, palette(dark ? 0 : s_sep), GRect(0, 87, 260, 5));
  block(ctx, palette(dark ? 0 : s_sep), GRect(0, 168, 260, 5));
  s_slot[0] = C_DAY; s_slot[1] = C_WEATHER;
  s_wx_ok = true; s_wx_code = 2;
  comp_icon(ctx, 0, 130, 40);
  comp_icon(ctx, 1, 130, 220);
  if (dark) lift_outlines(ctx);
  GColor words = dark ? GColorWhite : label_color();
  word(ctx, "SUN", s_f_day, 66, 40, words);
  word(ctx, "DEC", s_f_day, 194, 40, words);
  word(ctx, "7\u00b0", fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM), 78, 189, words);
  word(ctx, "16\u00b0", fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM), 187, 189, words);
  if (dark) graphics_context_set_text_color(ctx, ink);
  s_band = dark ? 6 : s_band;
  digits(ctx, clock, 130);
""",
}


def custom_function(key, dark):
    return ("static void face_update_proc(Layer *layer, GContext *ctx) {\n"
            "  s_last_draw = time(NULL);\n"
            "  time_t now = time(NULL);\n"
            "  struct tm *t = localtime(&now);\n"
            "  char clock[8];\n"
            "  snprintf(clock, sizeof(clock), \"%02d:%02d\", t->tm_hour, t->tm_min);\n"
            f"  const bool dark = {'true' if dark else 'false'};\n"
            "  s_top = 0; s_band = 7; s_sep = 6; s_comp = 7; s_timecol = -1;\n"
            + CUSTOM[key] + "}\n")


def draw_function(key, dark):
    if key in CUSTOM:
        return custom_function(key, dark)
    spots = LAYOUTS[key]["spots"]
    theme = "  s_top = 6; s_band = 6; s_bot = 0; s_sep = 0; s_comp = 7; s_timecol = -1;\n" if dark else ""
    icons = "".join(f"  comp_icon(ctx, {i}, {x}, {y});\n" for i, (x, y, _) in enumerate(spots))
    # in C the step counter sits on the white band, so its label is black in both themes
    labels = "".join(
        f"  comp_text(ctx, {i}, {x}, {ly}, {'content_on(palette(s_band))' if key == 'c' and i == 1 else 'label_color()'});\n"
        for i, (x, _, ly) in enumerate(spots))
    bands = LAYOUTS[key]["bands"]
    if dark:
        # the band is black here, so only the separators, the cap and the digits are left to draw
        lines = [line for line in bands.splitlines(True) if "s_sep" in line or "s_bot" in line]
        text = "".join(line for line in bands.splitlines(True) if "digits(" in line)
        body = ("  graphics_context_set_antialiased(ctx, false);\n"
                "  block(ctx, GColorMagenta, GRect(0, 0, 260, 260));\n"
                + "".join(lines) + icons + "  lift_outlines(ctx);\n" + text)
    else:
        body = "  block(ctx, palette(s_top), GRect(0, 0, 260, 260));\n" + bands + icons
    return ("static void face_update_proc(Layer *layer, GContext *ctx) {\n"
            "  s_last_draw = time(NULL);\n"
            "  time_t now = time(NULL);\n"
            "  struct tm *t = localtime(&now);\n"
            "  char clock[8], hh[4], mm[4];\n"
            "  snprintf(clock, sizeof(clock), \"%02d:%02d\", t->tm_hour, t->tm_min);\n"
            "  snprintf(hh, sizeof(hh), \"%02d\", t->tm_hour);\n"
            "  snprintf(mm, sizeof(mm), \"%02d\", t->tm_min);\n"
            "  (void)clock; (void)hh; (void)mm;\n" + theme + body + labels + "}\n")


ORDER = ("b", "a", "c")


def patch(folder, key, dark):
    package = folder / "package.json"
    meta = json.loads(package.read_text())
    meta["pebble"]["targetPlatforms"] = ["gabbro"]
    meta.get("dependencies", {}).pop("pebble-clay", None)   # no gabbro build; settings are not part of the mockup
    package.write_text(json.dumps(meta, indent=2).replace("FONT_LECO_TIME_68", "FONT_LECO_TIME_76"))
    pkjs = folder / "src/pkjs/index.js"
    pkjs.write_text(re.sub(r"require\(['\"]pebble-clay['\"]\)", "function () {}", pkjs.read_text()))

    source = folder / "src/c/aura-essential.c"
    code = source.read_text().replace("FONT_LECO_TIME_68", "FONT_LECO_TIME_76")
    for name in ("ICON_CY", "LABEL_Y"):
        code, found = re.subn(rf"#define {name}\s+(\d+).*", rf"static int __attribute__((unused)) {name} = \1;", code)
        assert found == 1, name
    start = code.index("static void face_update_proc(")
    end = code.index("static void apply_refresh(void);", start)
    helpers = re.sub(r"^static (?!__attribute__)", "static __attribute__((unused)) ", HELPERS.replace("static const", "const"), flags=re.M)
    helpers += WORDS
    source.write_text(code[:start] + helpers + "\n" + draw_function(key, dark) + "\n" + code[end:])


def pebble(folder, *args, check=True):
    done = subprocess.run(["pebble", *args], cwd=folder, env=ENV, capture_output=True, text=True)
    if check and done.returncode:
        raise SystemExit(f"pebble {' '.join(args)} failed:\n{(done.stdout + done.stderr)[-2000:]}")
    return done.returncode == 0


def render(name, key, dark):
    folder = WORK / name
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree(FACE, folder, ignore=shutil.ignore_patterns("build", ".git", ".lock-waf*"))
    patch(folder, key, dark)
    pebble(folder, "build")
    if not pebble(folder, "install", *EMU, check=False):   # a cold emulator refuses the first install
        time.sleep(5)
        pebble(folder, "install", *EMU)
    time.sleep(7)
    pebble(folder, "emu-steps", *EMU, "3880", check=False)
    pebble(folder, "emu-set-time", *EMU, TIMES[0] + ":00", check=False)
    time.sleep(5)
    for clock in TIMES:
        pebble(folder, "emu-set-time", *EMU, clock + ":00")
        time.sleep(4)
        pebble(folder, "screenshot", "--no-open", *EMU, str(WORK / f"{name}-{clock[:2]}.png"))


def compose(rows, out):
    size, bezel, gap, caption = 520, 26, 40, 60
    cell = size + 2 * bezel
    sheet = Image.new("RGB", (len(rows[0]) * cell + (len(rows[0]) + 1) * gap,
                              len(rows) * (cell + caption) + (len(rows) + 1) * gap), (232, 232, 234))
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default(size=34)
    mask = Image.new("L", (size * 4, size * 4), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size * 4 - 1, size * 4 - 1), fill=255)
    mask = mask.resize((size, size), Image.LANCZOS)
    for r, row in enumerate(rows):
        for i, (shot, label) in enumerate(row):
            x, y = gap + i * (cell + gap), gap + r * (cell + caption + gap)
            draw.ellipse((x, y, x + cell, y + cell), fill=(70, 70, 74))
            face = Image.open(WORK / shot).convert("RGB").resize((size, size), Image.NEAREST)
            sheet.paste(face, (x + bezel, y + bezel), mask)
            draw.text((x + cell / 2, y + cell + 36), label, font=font, fill=(30, 30, 30), anchor="mm")
    sheet.save(out)


def main():
    if subprocess.run(["pgrep", "-f", "qemu-pebble"], capture_output=True).returncode == 0:
        raise SystemExit("an emulator is already running; not touching it")
    WORK.mkdir(parents=True, exist_ok=True)
    try:
        for key in ORDER:
            render(key, key, False)
            render(key + "-dark", key, True)
    finally:
        pebble(WORK, "kill", check=False)
    compose([[(f"{key}{suffix}-{clock[:2]}.png", f"{key.upper()}{' dark' if suffix else ''}, {clock}")
              for suffix in ("", "-dark") for clock in TIMES] for key in ORDER], HERE / "essential.png")
    print("wrote", HERE / "essential.png", "from", WORK)


if __name__ == "__main__":
    main()
