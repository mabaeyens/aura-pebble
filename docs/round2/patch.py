"""Adapt the scratch copies of the three faces to the 260x260 round screen."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).parent


def sub(path, old, new, count=1):
    p = ROOT / path
    s = p.read_text()
    assert old in s, (path, old)
    p.write_text(s.replace(old, new, count))


for name in ("aura-essential", "aura-led-CGW-50", "aura-pixel"):
    p = ROOT / name / "package.json"
    j = json.loads(p.read_text())
    j["pebble"]["targetPlatforms"] = ["gabbro"]
    j.get("dependencies", {}).pop("pebble-clay", None)
    p.write_text(json.dumps(j, indent=2))
    js = ROOT / name / "src/pkjs/index.js"
    s = js.read_text()
    s = re.sub(r"require\(['\"]pebble-clay['\"]\)", "function () {}", s)
    js.write_text(s)

# --- Essential: complications move down and inwards ---
f = "aura-essential/src/c/aura-essential.c"
p = ROOT / f
s = p.read_text()
for d in ("ICON_CY", "LABEL_Y"):
    s, n = re.subn(rf"(#define {d}\s+)(\d+)", lambda m: m[1] + str(int(m[2]) + 22), s)
    assert n == 1, d
p.write_text(s)
sub(f, "int spare = w - used, margin = spare / (filled + 1), x = margin, n = 0;",
    "int spare = w - 36 - used, margin = spare / (filled + 1), x = 18 + margin, n = 0;")

# --- LCD Quiet: 200x228 content centred on the canvas, edge cells pulled inwards ---
f = "aura-led-CGW-50/src/c/lcd.h"
sub(f, "static GBitmap *s_fb;", "static GBitmap *s_fb;\n#define OX 30\n#define OY 18")
sub(f, "  if (y < 0 || y >= PBL_DISPLAY_HEIGHT) return;",
    "  y += OY; x0 += OX; x1 += OX;\n  if (y < 0 || y >= PBL_DISPLAY_HEIGHT) return;")
sub(f, "int yy = y + r;", "int yy = y + r + OY;")
sub(f, "int xx = x + c;", "int xx = x + c + OX;")

f = "aura-led-CGW-50/src/c/aura-led-cgw-50.c"
sub(f, "s_canvas = layer_create(layer_get_bounds(root));",
    "s_canvas = layer_create(layer_get_bounds(root));\n  layer_set_bounds(s_canvas, GRect(OX, OY, 200, 228));")
sub(f, "graphics_fill_rect(ctx, GRect(0, 0, W, H), 0, GCornerNone);\n  s_ghosts_on = s_ghosts;",
    "graphics_fill_rect(ctx, GRect(-OX, -OY, 260, 260), 0, GCornerNone);\n  s_layout = 0; s_ghosts = false;\n  s_ghosts_on = s_ghosts;")
sub(f, "draw_date(ctx, tm, G.mx, G.date_y);\n  draw_moon(ctx, W - G.mx - 9, G.date_y + 17, 9, now);",
    "draw_date(ctx, tm, 36, G.date_y);\n  draw_moon(ctx, W / 2, -6, 7, now);")
sub(f, "if (ix < 1) ix = 1;", "if (ix < 1) ix = 1;\n  ix += 10;")
sub(f, "int x = (103 - (10 + lw + 12 + 10 + hw)) / 2;", "int x = (103 - (10 + lw + 12 + 10 + hw)) / 2 + 12;")
sub(f, "const int step = G.step, bw = step - 2, x0 = 111;",
    "const int step = G.layout_step_unused, bw = step - 2, x0 = 111;".replace("G.layout_step_unused", "s_layout == 0 ? 6 : G.step"))
sub(f, 'draw_text(ctx, "NEXT 12H", f, GRect(104, y, W - 104, 16)', 'draw_text(ctx, "NEXT 12H", f, GRect(104, y, 80, 16)')
sub(f, """  rule(ctx, 0, W, 35);              // under the date
  rule(ctx, 0, W, 73);              // above the time
  rule(ctx, 0, W, 160);             // under the time""",
    """  rule(ctx, -OX, W + OX, 35);
  rule(ctx, -OX, W + OX, 73);
  rule(ctx, -OX, W + OX, 160);""")
sub(f, "vrule(ctx, 103, 160, H);          // weather | forecast", "vrule(ctx, 103, 160, H + 14);")

# --- Aura Pixel, Board: same centring, header and footer centred for the circle ---
f = "aura-pixel/src/c/aura-pixel.c"
sub(f, "s_layer = layer_create(layer_get_bounds(root));",
    "s_layer = layer_create(layer_get_bounds(root));\n  layer_set_bounds(s_layer, GRect(30, 16, 200, 228));")
sub(f, "int w = b.size.w, h = b.size.h;\n  time_t now",
    "int w = 200, h = 228;\n  s_cfg.layout = LAYOUT_BOARD; s_cfg.row = ROW_SUN; s_cfg.date = true;\n  time_t now")
sub(f, "fill(ctx, 0, 0, w, h, theme()->bg);", "fill(ctx, -30, -16, 260, 260, theme()->bg);")
sub(f, "if (s_cfg.lines) fill(ctx, x, y, w, 1, theme()->rule);",
    "if (s_cfg.lines) fill(ctx, x ? x : -30, y, w == 200 ? 260 : w, 1, theme()->rule);")
p = ROOT / f
s = p.read_text()
a = s.index("  int off = scroll_offset(w);\n  if (s_city[0]) {")
z = s.index("  rule_h(ctx, 0, HEADER_H - 1, w);", a)
s = s[:a] + """  snprintf(date, sizeof(date), "%s %d %s", day, t->tm_mday, mon);
  (void)right;
  text(ctx, (w - text_width(date, 2)) / 2, 4, date, 2, theme()->fg);
""" + s[z:]
old = """    text(ctx, 4 + off, 204, name, 2, th->dim);
    text_right(ctx, w - 4 + off, 200, value, 3, th->fg);"""
assert old in s
s = s.replace(old, """    int total = text_width(name, 2) + 10 + text_width(value, 2);
    text(ctx, (w - total) / 2 + off, 201, name, 2, th->dim);
    text(ctx, (w - total) / 2 + text_width(name, 2) + 10 + off, 201, value, 2, th->fg);""")
p.write_text(s)
print("patched")
