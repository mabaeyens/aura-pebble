#!/usr/bin/env python3
"""Compose the 720x320 appstore banner: the Aura icon and the plugin's name, no watch screens.

The screens the plugin feeds belong to Pebble's Weather app, so the banner does not show them.

Usage (any Python with Pillow):  python3 tools/make-banner.py
Reads  ../docs/store/aura-brand-icon.png
Writes ../docs/store/aemet-banner.png
The text is set in Atkinson Hyperlegible Next Bold (SIL OFL), borrowed from aura-cityscape.
"""
import os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
STORE = os.path.join(ROOT, 'docs', 'store')
FONT = os.path.join(ROOT, 'aura-cityscape', 'resources', 'fonts', 'AtkinsonHyperlegibleNext-Bold.otf')
W, H = 720, 320
ICON, GAP = 168, 40

bg = Image.new('RGB', (W, H))
px = bg.load()
a, b = (0, 66, 160), (0, 28, 84)          # deeper than the icon's blue, so the icon stands out
for y in range(H):
    for x in range(W):
        t = min(1.0, (x * 0.55 + y) / (W * 0.55 + H))
        px[x, y] = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

# Icon and text are drawn on their own layer, then centred by what is visible.
layer = Image.new('RGBA', (W * 2, H * 2), (0, 0, 0, 0))
icon = Image.open(os.path.join(STORE, 'aura-brand-icon.png')).convert('RGBA').resize((ICON, ICON), Image.LANCZOS)
corners = Image.new('L', (ICON * 4, ICON * 4), 0)
ImageDraw.Draw(corners).rounded_rectangle([0, 0, ICON * 4 - 1, ICON * 4 - 1], radius=36 * 4, fill=255)
icon.putalpha(corners.resize((ICON, ICON), Image.LANCZOS))

text = Image.new('RGBA', (W, H), (0, 0, 0, 0))
d = ImageDraw.Draw(text)
y = 40
for line, size, colour, after in (('Aura AEMET', 52, (255, 255, 255), 20),
                                  ('Weather in Spain from AEMET,', 22, (255, 255, 255), 8),
                                  ('a provider plugin for Pebble.', 22, (255, 255, 255), 22),
                                  ('Independent. Source: AEMET.', 16, (176, 206, 250), 0)):
    font = ImageFont.truetype(FONT, size)
    box = d.textbbox((0, 0), line, font=font)
    d.text((40 - box[0], y - box[1]), line, font=font, fill=colour)
    y += box[3] - box[1] + after
text = text.crop(text.getbbox())

tall = max(ICON, text.height)
layer.paste(icon, (100, 100 + (tall - ICON) // 2), icon)
layer.alpha_composite(text, (100 + ICON + GAP, 100 + (tall - text.height) // 2))
group = layer.crop(layer.getbbox())
left, top = (W - group.width) // 2, (H - group.height) // 2
bg.paste(group, (left, top), group)

bg.save(os.path.join(STORE, 'aemet-banner.png'))
print('gaps left %d right %d top %d bottom %d' % (left, W - group.width - left, top, H - group.height - top))
