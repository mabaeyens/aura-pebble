"""Essential icons: the LECO 1976 "A", centred on its ink, over the Aura sky gradient.

Writes docs/store/app-icon-80.png and app-icon-144.png, plus the 25x25 white-on-transparent
launcher icon docs/store/menu-icon.png (also copied into resources).
Run: uv run --with pillow tools/make_icons.py
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

FACE = Path(__file__).resolve().parents[1]
OUT = FACE.parent / "docs" / "store"
FONT = FACE / "resources" / "fonts" / "LECO1976-Regular.otf"
GLOW, MID, DEEP = (255, 214, 92), (74, 160, 238), (0, 98, 222)


def letter_a():
    """The A as a mask cropped to its ink."""
    mask = Image.new("L", (2000, 2000))
    ImageDraw.Draw(mask).text((300, 300), "A", font=ImageFont.truetype(str(FONT), 1000), fill=255)
    return mask.crop(mask.getbbox())


def lerp(a, b, k):
    return tuple(int(a[i] + (b[i] - a[i]) * k) for i in range(3))


def app_icon(n):
    small = Image.new("RGB", (64, 64))
    for y in range(64):
        for x in range(64):
            k = (x + y) / 63
            small.putpixel((x, y), lerp(GLOW, MID, k) if k < 1 else lerp(MID, DEEP, k - 1))
    img = small.resize((n, n), Image.BILINEAR)
    a = letter_a()
    h = round(n * 0.547)
    w = round(a.width * h / a.height)
    # match the canvas parity so the gaps come out equal to the pixel
    h += (n - h) % 2
    w += (n - w) % 2
    a = a.resize((w, h), Image.LANCZOS)
    img.paste((255, 255, 255), ((n - a.width) // 2, (n - a.height) // 2), a)
    return img


def menu_icon():
    # 13x19 ink leaves equal margins in 25x25; thresholded so the pixel letter stays crisp
    a = letter_a().resize((13, 19), Image.BOX).point(lambda v: 255 if v >= 128 else 0)
    img = Image.new("RGBA", (25, 25), (0, 0, 0, 0))
    img.paste((255, 255, 255, 255), (6, 3), a)
    return img


if __name__ == "__main__":
    for size in (80, 144):
        app_icon(size).save(OUT / f"app-icon-{size}.png")
    mi = menu_icon()
    mi.save(OUT / "menu-icon.png")
    mi.save(FACE / "resources" / "images" / "menu-icon.png")
