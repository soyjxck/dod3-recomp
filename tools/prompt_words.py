#!/usr/bin/env python3
"""Draw the prompts the game keeps as words, for the pads that have no START.

Two prompts are not sprites of the button atlas (tools/prompt_atlas.py) but
sentences drawn into textures of their own: the title screen's "Press the
START Button" (hud_title.Texture.font_start, 512x32) and the cutscenes'
"Press START to Skip" with the two "Now loading..." lines under it
(HUD_BATTLE.Texture.demo_skip, 256x128), each in English and in French. This
draws the same sentences with the button's name on another pad -- OPTIONS,
MENU, + -- at four times the resolution, one sheet a set
(src/res/prompts/words_<set>.png, its tiles named in a "tiles" text chunk as
keys.png's are); src/patches/prompts.cpp serves a tile in place of the
game's texture. For the keyboard the sentence has a gap (a "slot_<tile>"
line) and the port lays the cap of a key bound to Start into it.

Nothing here comes from the game's art. The numbers are the layouts': where
each sprite of hud_title.menu.font_start and HUD_BATTLE.menu.demo_skip cuts
its texture, and the cap height, the base line and the edge each line of the
game's own text has, so that the words stand where the game's did.

usage: python tools/prompt_words.py --font <calligraphic .ttf> [--out DIR] [--scale 4] [SET ...]

The committed PNGs were drawn with Macondo Regular (SIL Open Font License
1.1), the nearest free face to the game's. Needs Pillow
(tools/requirements.txt).
"""
import argparse
import os

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont, PngImagePlugin

SUPER = 4          # the drawing is this many times larger than what is written

# what the Start button is called (ps: on a DualShock 4 and a DualSense); None: a gap for a key cap
SETS = {"ps": "OPTIONS", "xbox": "MENU", "switch": "+", "keys": None}

# ---- the title screen's line -------------------------------------------------
#
# hud_title.menu.font_start draws the texture's first 274 texels (204 in
# French) as a faint line, and over it three pieces of the same line whose
# brightness swells one after another. Two pieces share a column or two where
# they meet; ink there is drawn twice, so a line's words must leave those
# columns empty. The line is centred on the screen by its own middle.
TITLE = {
    "en": dict(text=("Press the {} Button", "Press {}"), keys=("Press {}",), cap=18.0, base=25.0, mid=137.0,
               lo=2.0, hi=268.0, clear=((59.0, 62.0), (191.0, 194.0))),
    "fr": dict(text=("Appuyez sur {}",), keys=("Appuyez sur {}",), cap=15.5, base=24.0, mid=102.0,
               lo=2.0, hi=204.0, clear=((84.0, 88.0), (117.0, 123.0))),
}
SHORTER = 12.0          # how much worse a line may sit before a shorter wording is taken instead
TITLE_H = 32            # the texture is 512x32; its columns from 480 are the white the title's flash is drawn with
TITLE_TILE_W = 288      # the part of it the line is in: the tile (the port paints the white beyond it)

# ---- the cutscenes' three lines ----------------------------------------------
#
# HUD_BATTLE.menu.demo_skip: the first 32 rows are the skip line, at the top
# right of the screen; rows 32 to 63 from column 80 and rows 63 to 94 from
# column 69 are the loading line, twice. Each line ends where the game's did.
SKIP = {
    "en": dict(text="Press {} to Skip", cap=18.0, base=23.0, right=233.0, left=5.0,
               loading="Now loading...", load_right=234.0),
    "en2": dict(text="Press {} to Skip", cap=18.0, base=23.0, right=233.0, left=5.0,
                loading="Now Loading...", load_right=235.0),
    "fr": dict(text="Passer en appuyant sur {}", cap=15.0, base=23.0, right=253.0, left=3.0,
               loading="Chargement...", load_right=234.0),
}
SKIP_W = 256            # the texture is 256x128
SKIP_TILE_H = 96        # the rows the three lines are in: the tile
LOAD_CAP, LOAD_BASE, LOAD_LEFT = 18.0, (55.0, 87.0), (82.0, 71.0)

KEY_ASPECT = 56 / 32    # the widest tile of keys.png: the gap is as wide as that key's cap


class Face:
    """The typeface at the size whose capitals are `cap` texels tall."""

    def __init__(self, path, cap, z):
        probe = ImageFont.truetype(path, 400)
        l, t, r, b = probe.getbbox("H", anchor="ls")
        self.font = ImageFont.truetype(path, max(4, int(round(cap * z * 400 / -t))))
        self.z = z
        self.bold = int(round(cap * z * 0.008))   # the game's face is a little heavier

    def ink(self, s):
        """A word's ink, in texels from where it is drawn: left, right."""
        l, t, r, b = self.font.getbbox(s, anchor="ls", stroke_width=self.bold)
        return l / self.z, r / self.z

    def space(self):
        return self.font.getlength(" ") / self.z

    def draw(self, d, x, base, s, fill):
        """The word with its ink's left edge at x (texels)."""
        l, _ = self.ink(s)
        d.text(((x - l) * self.z, base * self.z), s, font=self.font, fill=fill, anchor="ls",
               stroke_width=self.bold, stroke_fill=fill)


def tokens(text, name, slot_w):
    """The line's words; the button's name is a word, or (None, width) for the key's gap."""
    out = []
    for w in text.split(" "):
        out.append((None, slot_w) if w == "{}" and name is None else (w.replace("{}", name or ""), None))
    return out


def place(toks, face, mid, lo, hi, clear):
    """Where each word starts so that the line is centred on `mid`, stays in
    [lo, hi] and leaves the `clear` columns empty: the nearest such line to
    the plain one, by moving it and widening its gaps: (how far from the
    plain line, starts, widths). None if there is none."""
    widths = []
    for word, slot in toks:
        if word is None:
            widths.append(slot)
        else:
            l, r = face.ink(word)
            widths.append(r - l)
    sp = face.space()
    n = len(toks)
    best = None

    def walk(i, extras):
        nonlocal best
        if i == n - 1:
            total = sum(widths) + sp * (n - 1) + sum(extras)
            for step in range(0, 97):
                for sign in ((1,) if step == 0 else (1, -1)):
                    shift = sign * step * 0.5
                    cost = abs(shift) + 0.6 * sum(extras)
                    if best is not None and cost >= best[0]:
                        continue
                    x = mid + shift - total / 2
                    if x < lo or x + total > hi:
                        continue
                    xs, ok = [], True
                    for k in range(n):
                        xs.append(x)
                        if any(x < c1 and x + widths[k] > c0 for c0, c1 in clear):
                            ok = False
                            break
                        x += widths[k] + sp + (extras[k] if k < n - 1 else 0)
                    if ok:
                        best = (cost, xs)
            return
        for e in range(0, 17, 2):
            walk(i + 1, extras + [e])

    walk(0, [])
    return (best[0], best[1], widths) if best else None


def fit(texts, name, path, cap, z, slot_h, placer):
    """The wording that sits best, each in the largest face from the game's
    size down at which it can be placed; a later wording has to sit better
    than the one before it by SHORTER."""
    best = None
    for n, text in enumerate(texts):
        for k in range(0, 16):
            s = 1.0 - 0.02 * k
            face = Face(path, cap * s, z)
            toks = tokens(text, name, slot_h * KEY_ASPECT if slot_h else 0)
            got = placer(toks, face)
            if got:
                cost = got[0] + 300.0 * (1.0 - s) + SHORTER * n
                if best is None or cost < best[0]:
                    best = (cost, face, toks, got[1:])
                break
    if not best:
        raise SystemExit("no room for: " + texts[0].format(name or "[key]"))
    return best[1:]


def draw_line(d, face, toks, xs, widths, base, fill, slot_h, slot_mid):
    """The words; returns the key's gap (x, y, w, h in texels) if the line has one."""
    slot = None
    for (word, sw), x, w in zip(toks, xs, widths):
        if word is None:
            slot = (x, slot_mid - slot_h / 2, w, slot_h)
        else:
            face.draw(d, x, base, word, fill)
    return slot


def title(lang, name, path, z):
    T = TITLE[lang]
    slot_h = 26.0 if name is None else 0
    text = T["keys"] if name is None else T["text"]
    face, toks, (xs, widths) = fit(text, name, path, T["cap"], z, slot_h,
                                   lambda toks, face: place(toks, face, T["mid"], T["lo"], T["hi"], T["clear"]))
    im = Image.new("RGBA", (TITLE_TILE_W * z, TITLE_H * z), (0, 0, 0, 0))
    slot = draw_line(ImageDraw.Draw(im), face, toks, xs, widths, T["base"], (0, 0, 0, 255), slot_h, 16.0)
    return im, slot


def right_aligned(toks, face, right, left):
    widths = []
    for word, slot in toks:
        if word is None:
            widths.append(slot)
        else:
            l, r = face.ink(word)
            widths.append(r - l)
    sp = face.space()
    total = sum(widths) + sp * (len(toks) - 1)
    if right - total < left:
        return None
    xs, x = [], right - total
    for w in widths:
        xs.append(x)
        x += w + sp
    return 0.0, xs, widths


def skip(kind, name, path, z):
    S = SKIP[kind]
    slot_h = (26.0 if S["cap"] >= 17 else 24.0) if name is None else 0
    words = Image.new("L", (SKIP_W * z, SKIP_TILE_H * z), 0)
    d = ImageDraw.Draw(words)
    face, toks, (xs, widths) = fit((S["text"],), name, path, S["cap"], z, slot_h,
                                   lambda toks, face: right_aligned(toks, face, S["right"], S["left"]))
    slot = draw_line(d, face, toks, xs, widths, S["base"], 255, slot_h, S["base"] - S["cap"] / 2)
    first = words.copy()        # the skip line alone: it stands on a dark band
    for base, left in zip(LOAD_BASE, LOAD_LEFT):
        face, toks, (xs, widths) = fit((S["loading"],), "", path, LOAD_CAP, z, 0,
                                       lambda toks, face: right_aligned(toks, face, S["load_right"], left))
        draw_line(d, face, toks, xs, widths, base, 255, 0, 0)
    # the game's letters are white on a soft black: close round every letter,
    # and wide under the skip line
    near = ImageFilter.GaussianBlur(1.0 * z)
    wide = ImageFilter.GaussianBlur(3.4 * z)
    shade = ImageChops.lighter(words.filter(near).point(lambda v: min(215, int(v * 1.9))),
                               first.filter(wide).point(lambda v: min(160, int(v * 2.6))))
    if slot:                    # no band under the key's cap
        x, y, w, h = slot
        hole = Image.new("L", shade.size, 255)
        ImageDraw.Draw(hole).rounded_rectangle([c * z for c in (x - 1, y - 1, x + w + 1, y + h + 1)], radius=3 * z, fill=0)
        shade = ImageChops.multiply(shade, hole.filter(ImageFilter.GaussianBlur(1.5 * z)))
    im = Image.new("RGBA", words.size, (0, 0, 0, 0))
    im.putalpha(shade)
    white = Image.new("RGBA", words.size, (255, 255, 255, 255))
    white.putalpha(words)
    return Image.alpha_composite(im, white), slot


def finish(im):
    """Down to what is written, with the alpha weighted in."""
    return im.convert("RGBa").resize((im.width // SUPER, im.height // SUPER), Image.LANCZOS).convert("RGBA")


def sheet(name, path, scale):
    """One set's tiles in a column: the image and [(tile, x, y, w, h)] in its pixels."""
    z = scale * SUPER
    tiles = [("title_" + lang, title(lang, SETS[name], path, z)) for lang in ("en", "fr")]
    tiles += [("skip_" + kind, skip(kind, SETS[name], path, z)) for kind in ("en", "en2", "fr")]
    done = [(t, finish(im), slot) for t, (im, slot) in tiles]
    out = Image.new("RGBA", (max(im.width for _, im, _ in done), sum(im.height for _, im, _ in done)), (0, 0, 0, 0))
    index, y = [], 0
    for t, im, slot in done:
        out.paste(im, (0, y))
        index.append((t, 0, y, im.width, im.height))
        if slot:
            index.append(("slot_" + t, int(round(slot[0] * scale)), y + int(round(slot[1] * scale)),
                          int(round(slot[2] * scale)), int(round(slot[3] * scale))))
        y += im.height
    return out, index


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("sets", nargs="*", metavar="SET", help="default: all of " + " ".join(SETS))
    ap.add_argument("--font", required=True, help="a calligraphic TrueType font")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "res", "prompts"))
    ap.add_argument("--scale", type=int, default=4, help="times the game's textures (default 4)")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    for name in a.sets or list(SETS):
        if name not in SETS:
            ap.error("no set named " + name)
        im, index = sheet(name, a.font, a.scale)
        info = PngImagePlugin.PngInfo()
        info.add_text("tiles", "".join("%s %d %d %d %d\n" % t for t in index))
        path = os.path.join(a.out, "words_" + name + ".png")
        im.save(path, optimize=True, pnginfo=info)
        print("wrote", os.path.normpath(path))


if __name__ == "__main__":
    main()
