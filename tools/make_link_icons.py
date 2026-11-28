#!/usr/bin/env python3
"""The launcher's link icons (GitHub, Ko-fi), from their SVG paths to outlines the launcher fills.

    python tools/make_link_icons.py [preview.ppm]

Reads src/res/icons/github.svg (GitHub's mark, from Octicons) and src/res/icons/kofi.svg (Ko-fi's, from Simple
Icons) and writes src/ui/link_icons.h: each icon's path as closed polylines in a unit square, its curves and arcs
cut into short lines. The launcher fills them at the size it draws them (look::outline_texture, non-zero winding),
so they are sharp at any window size. With a file name, both are also drawn into that picture, to look at.
"""
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICONS = [("Github", "src/res/icons/github.svg"), ("Kofi", "src/res/icons/kofi.svg")]
STEPS = 12   # lines per curve


def tokens(d):
    """The path's commands, each with its numbers; an arc's two flags are single digits, even run together."""
    out = []
    i, n = 0, len(d)
    num = re.compile(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")
    while i < n:
        c = d[i]
        if c.isspace() or c == ",":
            i += 1
            continue
        if c.isalpha():
            out.append([c, []])
            i += 1
            continue
        cmd, args = out[-1]
        if cmd in "aA" and len(args) % 7 in (3, 4):   # large-arc and sweep
            args.append(float(c))
            i += 1
            continue
        m = num.match(d, i)
        args.append(float(m.group(0)))
        i = m.end()
    return out


def arc(p0, rx, ry, rot, large, sweep, p1):
    """An SVG arc from p0 to p1 as points (the end included), by its centre."""
    if rx == 0 or ry == 0 or p0 == p1:
        return [p1]
    phi = math.radians(rot)
    cp, sp = math.cos(phi), math.sin(phi)
    dx, dy = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1, y1 = cp * dx + sp * dy, -sp * dx + cp * dy
    rx, ry = abs(rx), abs(ry)
    lam = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = max(0.0, rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1)
    k = math.sqrt(num / (rx * rx * y1 * y1 + ry * ry * x1 * x1)) * (-1 if large == sweep else 1)
    cx1, cy1 = k * rx * y1 / ry, -k * ry * x1 / rx
    cx = cp * cx1 - sp * cy1 + (p0[0] + p1[0]) / 2
    cy = sp * cx1 + cp * cy1 + (p0[1] + p1[1]) / 2
    a0 = math.atan2((y1 - cy1) / ry, (x1 - cx1) / rx)
    a1 = math.atan2((-y1 - cy1) / ry, (-x1 - cx1) / rx)
    da = a1 - a0
    if sweep and da < 0:
        da += 2 * math.pi
    if not sweep and da > 0:
        da -= 2 * math.pi
    steps = max(2, int(abs(da) / (math.pi / 16)))
    pts = []
    for s in range(1, steps + 1):
        a = a0 + da * s / steps
        x, y = rx * math.cos(a), ry * math.sin(a)
        pts.append((cp * x - sp * y + cx, sp * x + cp * y + cy))
    pts[-1] = p1
    return pts


def cubic(p0, c1, c2, p1):
    pts = []
    for s in range(1, STEPS + 1):
        t = s / STEPS
        u = 1 - t
        pts.append((u * u * u * p0[0] + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t * t * t * p1[0],
                    u * u * u * p0[1] + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t * t * t * p1[1]))
    return pts


def outline(d):
    """The path as closed polylines."""
    subs, cur = [], []
    pos = start = (0.0, 0.0)
    last_c2 = None
    for cmd, a in tokens(d):
        rel = cmd.islower()
        c = cmd.lower()
        per = {"m": 2, "l": 2, "h": 1, "v": 1, "c": 6, "s": 4, "a": 7, "z": 0}[c]
        groups = [a[i:i + per] for i in range(0, len(a), per)] if per else [[]]
        for gi, g in enumerate(groups):
            ox, oy = pos if rel else (0.0, 0.0)
            if c == "m" and gi == 0:
                if cur:
                    subs.append(cur)
                pos = start = (ox + g[0], oy + g[1])
                cur = [pos]
                last_c2 = None
            elif c in "ml":
                pos = (ox + g[0], oy + g[1])
                cur.append(pos)
                last_c2 = None
            elif c == "h":
                pos = ((pos[0] if rel else 0.0) + g[0], pos[1])
                cur.append(pos)
                last_c2 = None
            elif c == "v":
                pos = (pos[0], (pos[1] if rel else 0.0) + g[0])
                cur.append(pos)
                last_c2 = None
            elif c in "cs":
                if c == "c":
                    c1 = (ox + g[0], oy + g[1])
                    c2 = (ox + g[2], oy + g[3])
                    end = (ox + g[4], oy + g[5])
                else:
                    c1 = (2 * pos[0] - last_c2[0], 2 * pos[1] - last_c2[1]) if last_c2 else pos
                    c2 = (ox + g[0], oy + g[1])
                    end = (ox + g[2], oy + g[3])
                cur += cubic(pos, c1, c2, end)
                pos, last_c2 = end, c2
            elif c == "a":
                end = (ox + g[5], oy + g[6])
                cur += arc(pos, g[0], g[1], g[2], g[3] != 0, g[4] != 0, end)
                pos, last_c2 = end, None
            elif c == "z":
                pos, last_c2 = start, None
    if cur:
        subs.append(cur)
    return subs


def read_icon(rel):
    svg = open(os.path.join(ROOT, rel), encoding="utf-8").read()
    box = [float(v) for v in re.search(r'viewBox="([^"]+)"', svg).group(1).split()]
    d = re.search(r'<path d="([^"]+)"', svg).group(1)
    subs = []
    for sub in outline(d):
        pts = [((x - box[0]) / box[2], (y - box[1]) / box[3]) for x, y in sub]
        if len(pts) > 1 and pts[0] == pts[-1]:
            pts.pop()
        subs.append(pts)
    return subs


def coverage(subs, size, ss=4):
    """How much of each pixel the outline covers (0..1), non-zero winding, ss x ss samples a pixel: what the
    launcher's own fill does."""
    n = size * ss
    acc = [[0] * size for _ in range(size)]
    for row in range(n):
        y = (row + 0.5) / n
        hits = []
        for pts in subs:
            for i in range(len(pts)):
                (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % len(pts)]
                if (y0 <= y) != (y1 <= y):
                    hits.append((x0 + (y - y0) / (y1 - y0) * (x1 - x0), 1 if y1 > y0 else -1))
        hits.sort()
        wind = 0
        for k in range(len(hits) - 1):
            wind += hits[k][1]
            if wind == 0:
                continue
            a = max(0, math.ceil(hits[k][0] * n - 0.5))
            b = min(n - 1, math.ceil(hits[k + 1][0] * n - 0.5) - 1)
            for col in range(a, b + 1):
                acc[row // ss][col // ss] += 1
    return [[v / (ss * ss) for v in line] for line in acc]


def main(argv):
    icons = [(name, read_icon(rel)) for name, rel in ICONS]
    out = ["/* Generated by tools/make_link_icons.py from src/res/icons: the launcher's link icons, each as closed",
           " * polylines in a unit square (x, y, ...), with the number of points of each. Not to be edited. */"]
    for name, subs in icons:
        flat = ["%.4ff" % v for pts in subs for p in pts for v in p]
        out.append("static const float kIcon%sXY[] = {" % name)
        for i in range(0, len(flat), 12):
            out.append("    " + ", ".join(flat[i:i + 12]) + ",")
        out.append("};")
        out.append("static const int kIcon%sCounts[] = { %s };" % (name, ", ".join(str(len(p)) for p in subs)))
    path = os.path.join(ROOT, "src", "ui", "link_icons.h")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("src/ui/link_icons.h: " + ", ".join("%s %d points in %d outlines" % (n, sum(len(p) for p in s), len(s))
                                               for n, s in icons))
    if len(argv) > 1:   # a picture of both, large and at the size the launcher draws them
        big, small = 192, 18
        w, h = (big + 16) * len(icons) + 16, big + 32 + small + 16
        px = [[18] * w for _ in range(h)]
        for k, (_, subs) in enumerate(icons):
            for size, ox, oy in ((big, 16 + k * (big + 16), 16), (small, 16 + k * (big + 16), big + 32)):
                cov = coverage(subs, size)
                for y in range(size):
                    for x in range(size):
                        px[oy + y][ox + x] = int(18 + (235 - 18) * cov[y][x])
        with open(argv[1], "wb") as f:
            f.write(b"P6\n%d %d\n255\n" % (w, h))
            f.write(bytes(v for line in px for g in line for v in (g, g, g)))
        print(argv[1])


if __name__ == "__main__":
    main(sys.argv)
