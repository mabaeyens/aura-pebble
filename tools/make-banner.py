#!/usr/bin/env python3
"""Compose the 720x320 appstore banner from the real emulator screenshots.

Usage (any Python with Pillow):  python3 tools/make-banner.py
Reads  ../docs/store/essential-{classic,ocean}.png
Writes ../docs/store/essential-banner.png
The title is set in LECO 1976, the font of the face's weekday word.
"""
import os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
STORE = os.path.normpath(os.path.join(HERE, '..', '..', 'docs', 'store'))
FONT = os.path.join(HERE, '..', 'resources', 'fonts', 'LECO1976-Regular.otf')
W, H = 720, 320

bg = Image.new('RGB', (W, H))
px = bg.load()
a, b = (255, 122, 48), (214, 62, 40)      # the face's default orange, light to deep
for y in range(H):
    for x in range(W):
        t = min(1.0, (x * 0.55 + y) / (W * 0.55 + H))
        px[x, y] = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

d = ImageDraw.Draw(bg)
title = ImageFont.truetype(FONT, 42)
BODY = '/System/Library/Fonts/Helvetica.ttc'    # LECO is hard to read at text sizes
sub = ImageFont.truetype(BODY, 19, index=1)
small = ImageFont.truetype(BODY, 14, index=1)
for i, line in enumerate(('AURA', 'ESSENTIAL')):
    d.text((26, 66 + i * 50), line, font=title, fill=(255, 255, 255))
for i, line in enumerate(('Big time, three things', 'at a glance.')):
    d.text((28, 188 + i * 25), line, font=sub, fill=(255, 255, 255))
for i, line in enumerate(('For the Pebble Time 2', 'Free and open source')):
    d.text((28, 260 + i * 19), line, font=small, fill=(50, 12, 0))

# Two faces at their own size, so every pixel is the watch's. The right margin matches the left.
for name, x in (('classic', 263), ('ocean', 487)):
    shot = Image.open(os.path.join(STORE, 'essential-%s.png' % name)).convert('RGB')
    y = (H - shot.height) // 2
    frame = [x - 6, y - 6, x + shot.width + 5, y + shot.height + 5]
    shadow = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle([frame[0] + 3, frame[1] + 9, frame[2] + 3, frame[3] + 9], 14, fill=(60, 10, 0, 150))
    bg.paste(shadow, (0, 0), shadow.filter(ImageFilter.GaussianBlur(8)))
    d = ImageDraw.Draw(bg)
    d.rounded_rectangle(frame, 14, fill=(20, 24, 30))
    bg.paste(shot, (x, y))

bg.save(os.path.join(STORE, 'essential-banner.png'))
print('wrote essential-banner.png', bg.size)
