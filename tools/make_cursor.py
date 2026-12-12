#!/usr/bin/env python3
"""Draw the mouse pointer the port shows over its menus (an original design).

A slim blade-shaped arrow: off-white, a dark outline and a soft shadow so
it reads on the bright and the dark parts of the game's screens, a crimson
fuller down its middle and a crimson stone where the guard would be -- the
colours of the menus (dark panels, off-white text, the red of the cursor's
accents). Nothing comes from the game's art.

    python tools/make_cursor.py [--out src/res/cursor.png] [--preview preview.png]

Writes one PNG with the pointer at several sizes side by side (8-bit RGBA),
and a "tiles" text chunk, a line a size: its height, its rectangle in the
sheet and the point the click is at (the blade's tip), "size x y w h hx hy".
The build embeds the PNG (gen/cursor_data.h) and src/input/menu_mouse.cpp
hands the sizes to the window, which shows the one that fits its height
(32 pixels at 1080, 64 at 2160). Needs Pillow (tools/requirements.txt).
"""
import argparse
import math

from PIL import Image, ImageDraw, ImageFilter, PngImagePlugin

SIZES = (24, 32, 40, 48, 64, 80, 96, 128)
SS = 8                               # drawn this many times larger, then scaled down
IVORY = (242, 237, 226, 255)
IVORY_SHADE = (196, 188, 176, 255)   # the blade's far half, a shade darker
OUTLINE = (16, 10, 14, 235)
CRIMSON = (178, 22, 42, 255)
CRIMSON_DEEP = (104, 8, 24, 255)

# The blade, in units of the pointer's height, the tip at the origin and the
# blade along the usual arrow's slant: the left edge straight down, the right
# edge curving in to a waist, then a short guard and a grip down to the right.
BLADE = [
    (0.000, 0.000),
    (0.000, 0.660),   # down the left edge
    (0.100, 0.575),   # in to the guard
    (0.165, 0.625),
    (0.280, 0.870),   # the grip, down to the right
    (0.370, 0.830),
    (0.255, 0.585),
    (0.300, 0.550),   # the guard's right end
    (0.465, 0.530),
]
FULLER = [(0.034, 0.120), (0.044, 0.500), (0.128, 0.462)]   # a narrow groove, tip to guard
STONE = (0.192, 0.574, 0.046)                               # the stone at the guard: centre, radius


def curve(p0, p1, bulge, n=24):
    """Points from p0 to p1 along a gentle arc bowed `bulge` (units) to the
    left of the way from p0 to p1 (a concave blade edge has a negative one)."""
    (x0, y0), (x1, y1) = p0, p1
    dx, dy = x1 - x0, y1 - y0
    length = math.hypot(dx, dy) or 1.0
    nx, ny = -dy / length, dx / length
    out = []
    for i in range(1, n + 1):
        t = i / n
        b = bulge * 4 * t * (1 - t)
        out.append((x0 + dx * t + nx * b, y0 + dy * t + ny * b))
    return out


def outline_points():
    """The blade's outline: the last edge, from the guard's right end back
    up to the tip, bowed in."""
    pts = list(BLADE)
    pts += curve(BLADE[-1], BLADE[0], -0.035)[:-1]
    return pts


def draw(size):
    """The pointer `size` pixels tall on a square canvas; its tip's pixel."""
    big = size * SS
    pad = max(1.0, size * 0.045) * SS     # room for the outline and the shadow above and left of the tip
    scale = (big - pad * 1.9) / 1.0

    def at(p):
        return (pad + p[0] * scale, pad + p[1] * scale)

    shape = [at(p) for p in outline_points()]
    line = max(1.15, size / 26.0) * SS    # the outline's width
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))

    # the shadow: the silhouette, softened, a little down and right
    sh = Image.new("L", (big, big), 0)
    ImageDraw.Draw(sh).polygon([(x + line * 0.9, y + line * 1.3) for x, y in shape], fill=110)
    sh = sh.filter(ImageFilter.GaussianBlur(line * 1.1))
    img.paste(Image.new("RGBA", (big, big), (0, 0, 0, 255)), (0, 0), sh)

    d = ImageDraw.Draw(img)
    d.polygon(shape, fill=OUTLINE)        # the outline: the shape, then the fill inset by the line's width
    inner = Image.new("L", (big, big), 0)
    ImageDraw.Draw(inner).polygon(shape, fill=255)
    inner = inner.filter(ImageFilter.MinFilter(int(line) | 1))
    fill = Image.new("RGBA", (big, big), IVORY)
    # the far half of the blade a shade darker: a lit edge and a shaded one
    shade = Image.new("L", (big, big), 0)
    tip, guard = at((0.0, 0.0)), at((0.250, 0.600))
    far = at(BLADE[-1])
    ImageDraw.Draw(shade).polygon([tip, guard, far, (far[0] + big, far[1]), (tip[0] + big, tip[1])], fill=255)
    shade = shade.filter(ImageFilter.GaussianBlur(line * 0.8))
    fill.paste(Image.new("RGBA", (big, big), IVORY_SHADE), (0, 0), shade)
    img.paste(fill, (0, 0), inner)

    # the crimson fuller and the stone, each with a dark rim of its own
    if size >= 32:
        fuller = [at(p) for p in FULLER]
        d.polygon(fuller, fill=CRIMSON_DEEP)
        f_in = Image.new("L", (big, big), 0)
        ImageDraw.Draw(f_in).polygon(fuller, fill=255)
        f_in = f_in.filter(ImageFilter.MinFilter(max(3, int(line * 0.6)) | 1))
        img.paste(Image.new("RGBA", (big, big), CRIMSON), (0, 0), f_in)
    cx, cy = at(STONE[:2])
    r = STONE[2] * scale
    d.ellipse((cx - r - line * 0.7, cy - r - line * 0.7, cx + r + line * 0.7, cy + r + line * 0.7), fill=OUTLINE)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=CRIMSON)
    hl = r * 0.38
    d.ellipse((cx - r * 0.45 - hl, cy - r * 0.45 - hl, cx - r * 0.45 + hl, cy - r * 0.45 + hl),
              fill=(236, 120, 130, 255))

    small = img.resize((size, size), Image.LANCZOS)
    hot = int(round(pad / SS))           # the tip's pixel
    return small, (hot, hot)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default="src/res/cursor.png", help="the sheet to write")
    ap.add_argument("--preview", help="also a preview: each size over a dark and a light ground, 4x")
    args = ap.parse_args()

    tiles = [draw(s) for s in SIZES]
    gap = 2
    width = sum(s for s in SIZES) + gap * (len(SIZES) - 1)
    sheet = Image.new("RGBA", (width, max(SIZES)), (0, 0, 0, 0))
    index, x = [], 0
    for s, (im, (hx, hy)) in zip(SIZES, tiles):
        sheet.paste(im, (x, 0))
        index.append("%d %d %d %d %d %d %d\n" % (s, x, 0, s, s, hx, hy))
        x += s + gap
    info = PngImagePlugin.PngInfo()
    info.add_text("tiles", "".join(index))
    sheet.save(args.out, pnginfo=info, optimize=True)
    print("wrote %s (%dx%d, sizes %s)" % (args.out, sheet.width, sheet.height, " ".join(map(str, SIZES))))

    if args.preview:
        pv = Image.new("RGBA", (width + 16, max(SIZES) * 2 + 24), (0, 0, 0, 255))
        ImageDraw.Draw(pv).rectangle((0, max(SIZES) + 12, pv.width, pv.height), fill=(214, 206, 190, 255))
        ImageDraw.Draw(pv).rectangle((0, 0, pv.width, max(SIZES) + 12), fill=(28, 22, 26, 255))
        x = 8
        for s, (im, _) in zip(SIZES, tiles):
            pv.alpha_composite(im, (x, 6))
            pv.alpha_composite(im, (x, max(SIZES) + 18))
            x += s + gap
        pv = pv.resize((pv.width * 4, pv.height * 4), Image.NEAREST)
        pv.save(args.preview)
        print("wrote %s" % args.preview)


if __name__ == "__main__":
    main()
