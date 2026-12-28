#!/usr/bin/env python3
"""Compose the 720x320 appstore banner from screenshots of the watch's Weather app.

Usage (any Python with Pillow):  python3 tools/make-banner.py
Reads  ../docs/store/aemet-today.png and aemet-hourly.png (taken on a real watch)
Writes ../docs/store/aemet-banner.png
The title is set in Atkinson Hyperlegible Next Bold (SIL OFL), borrowed from aura-cityscape.
"""
import os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
STORE = os.path.join(ROOT, 'docs', 'store')
FONT = os.path.join(ROOT, 'aura-cityscape', 'resources', 'fonts', 'AtkinsonHyperlegibleNext-Bold.otf')
W, H = 720, 320

bg = Image.new('RGB', (W, H))
px = bg.load()
a, b = (30, 128, 236), (0, 72, 190)       # Aura brand blue, light to deep
for y in range(H):
    for x in range(W):
        t = min(1.0, (x * 0.55 + y) / (W * 0.55 + H))
        px[x, y] = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))
glow = Image.new('RGB', (W, H), (254, 217, 105))
mask = Image.new('L', (W, H), 0)
ImageDraw.Draw(mask).ellipse([-210, -230, 150, 110], fill=200)
bg.paste(glow, (0, 0), mask.filter(ImageFilter.GaussianBlur(90)))

d = ImageDraw.Draw(bg)
title = ImageFont.truetype(FONT, 42)
sub = ImageFont.truetype(FONT, 18)
for i, line in enumerate(('Aura', 'AEMET')):
    d.text((34, 72 + i * 48), line, font=title, fill=(255, 255, 255))
for i, line in enumerate(('Weather in Spain from', 'the Spanish met office,', 'in your Weather app.')):
    d.text((36, 196 + i * 26), line, font=sub, fill=(255, 255, 255))
d.text((36, 282), 'Independent. Source: AEMET.', font=ImageFont.truetype(FONT, 14), fill=(214, 234, 255))

for name, x in (('today', 278), ('hourly', 500)):
    shot = Image.open(os.path.join(STORE, 'aemet-%s.png' % name)).convert('RGB')
    y = (H - shot.height) // 2
    shadow = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rectangle([x + 3, y + 7, x + shot.width + 3, y + shot.height + 7], fill=(0, 20, 70, 140))
    bg.paste(shadow, (0, 0), shadow.filter(ImageFilter.GaussianBlur(6)))
    d = ImageDraw.Draw(bg)
    d.rectangle([x - 3, y - 3, x + shot.width + 2, y + shot.height + 2], fill=(255, 255, 255))
    bg.paste(shot, (x, y))

bg.save(os.path.join(STORE, 'aemet-banner.png'))
print('wrote aemet-banner.png', bg.size)
