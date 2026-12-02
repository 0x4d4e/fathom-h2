#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""The pictures of the first three example themes with layouts (tests/data/example-themes, the tests'): drawn
here, so they are nobody else's work and can be drawn again.

    python3 tools/themes/demo_art.py

A theme can't run code or blur anything on the player: a glow, a soft shadow
or a dial is a picture made beforehand, as these are. Python alone (png.py).
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import png  # noqa: E402

OUT = os.path.join(HERE, "..", "..", "tests", "data", "example-themes")


class Canvas:
    """w x h pixels of (r, g, b, a), each 0..1; light is added to it, or laid over it."""

    def __init__(self, w, h, rgba=(0, 0, 0, 0)):
        self.w, self.h = w, h
        self.px = [list(rgba) for _ in range(w * h)]

    def over(self, x, y, rgb, a):
        """A colour laid over a pixel, a of it (0..1)."""
        if 0 <= x < self.w and 0 <= y < self.h and a > 0:
            p = self.px[y * self.w + x]
            a = min(1.0, a)
            na = a + p[3] * (1 - a)
            for i in range(3):
                p[i] = (rgb[i] * a + p[i] * p[3] * (1 - a)) / na if na else 0
            p[3] = na

    def save(self, path, alpha):
        out = []
        for p in self.px:
            c = tuple(max(0, min(255, int(round(v * 255)))) for v in p)
            out.append(c if alpha else c[:3])
        png.write(path, self.w, self.h, out)
        print("%s  %d x %d%s" % (os.path.relpath(path, os.path.join(HERE, "..", "..")), self.w, self.h,
                                 ", with transparency" if alpha else ""))


def seg_dist(px, py, ax, ay, bx, by):
    """How far a point is from the line from a to b."""
    dx, dy = bx - ax, by - ay
    t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy or 1)
    t = max(0.0, min(1.0, t))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)


def glow(d, core, reach):
    """Light at distance d from a line: full on its core, fading out over reach."""
    if d <= core:
        return 1.0
    return max(0.0, 1 - (d - core) / reach) ** 2 * 0.55


def rounded_dist(x, y, x0, y0, x1, y1, r):
    """How far outside a rounded rectangle a point is (negative: inside)."""
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return math.hypot(x - cx, y - cy) - r


# ---------------------------------------------------------------- Night Grid

def night_grid():
    out = os.path.join(OUT, "Night Grid")
    W, H = 320, 212
    c = Canvas(W, H, (0, 0, 0, 1))
    horizon, vx = 118, W / 2
    top, low = (0.035, 0.02, 0.09), (0.09, 0.02, 0.13)
    magenta, cyan = (1.0, 0.25, 0.75), (0.25, 0.9, 1.0)
    lines = []
    for i in range(-9, 10):                      # towards the vanishing point
        lines.append((vx + i * 5, horizon, vx + i * 62, H + 20))
    y, step = horizon + 3.0, 4.0
    while y < H + 4:                             # across, further apart as they come nearer
        lines.append((-10, y, W + 10, y))
        y += step
        step *= 1.32
    for py in range(H):
        for px in range(W):
            p = c.px[py * W + px]
            k = py / (H - 1)
            p[:3] = [top[i] + (low[i] - top[i]) * k for i in range(3)]
            if py >= horizon:
                near = min(seg_dist(px + 0.5, py + 0.5, *ln) for ln in lines)
                depth = 0.25 + 0.75 * (py - horizon) / (H - horizon)   # dimmer far away
                g = glow(near, 0.45, 3.0) * depth * 0.5                # (dim: the times are read over it)
                # no lines behind the bar at the foot (from y 190): the seek marker is a thin
                # white stroke there, and a line of the grid touching its top or its foot
                # read as stray pixels on the H2
                g *= max(0.0, min(1.0, (188 - py) / 10.0))
                for i in range(3):
                    p[i] = min(1.0, p[i] + magenta[i] * g)
            # a band of light along the horizon
            band = max(0.0, 1 - abs(py - horizon) / 16.0) ** 2 * 0.45
            for i in range(3):
                p[i] = min(1.0, p[i] + cyan[i] * band * 0.6 + magenta[i] * band * 0.4)
    c.save(os.path.join(out, "grid.png"), alpha=False)

    # a lit frame around the cover (120 px, at 13 px inside this picture)
    S, pad = 146, 13
    f = Canvas(S, S)
    for py in range(S):
        for px in range(S):
            d = abs(rounded_dist(px + 0.5, py + 0.5, pad - 2, pad - 2, S - pad + 2, S - pad + 2, 3))
            a = glow(d, 1.0, 11.0)
            if a > 0:
                t = (px + py) / (2.0 * S)        # cyan at the top left, magenta at the bottom right
                rgb = tuple(cyan[i] + (magenta[i] - cyan[i]) * t for i in range(3))
                f.over(px, py, rgb, a)
    f.save(os.path.join(out, "frame.png"), alpha=True)

    # behind the lists: the same grid, dimmer and lower, so rows of text read over it
    d = Canvas(W, H, (0, 0, 0, 1))
    for py in range(H):
        for px in range(W):
            src = c.px[py * W + px]
            fade = 0.35 + 0.25 * py / (H - 1)
            d.px[py * W + px][:3] = [top[i] + (src[i] - top[i]) * fade for i in range(3)]
    d.save(os.path.join(out, "grid-dim.png"), alpha=False)

    # the selection: a bar lit from within, its edges brightest (no transparency: it covers its row)
    SW, SH = 320, 38
    sel = Canvas(SW, SH, (0, 0, 0, 1))
    for py in range(SH):
        edge = min(py, SH - 1 - py)
        lit = 1.0 if edge < 1 else 0.55 if edge < 2 else 0.22 + 0.10 * abs(py - SH / 2) / (SH / 2)
        for px in range(SW):
            t = px / (SW - 1)                    # magenta at the left, towards violet at the right
            base = (1.0 - 0.45 * t, 0.42 - 0.12 * t, 0.80 + 0.15 * t)
            sel.px[py * SW + px][:3] = [min(1.0, v * (0.85 + lit * 0.5)) if edge >= 2 else min(1.0, v * 0.6 + lit * 0.5) for v in base]
    sel.save(os.path.join(out, "select.png"), alpha=False)

    # the bar's knob: a small lit dot
    k = Canvas(18, 18)
    for py in range(18):
        for px in range(18):
            d = math.hypot(px + 0.5 - 9, py + 0.5 - 9)
            k.over(px, py, (1, 1, 1) if d < 2.5 else cyan, glow(d, 2.5, 6.5))
    k.save(os.path.join(out, "knob.png"), alpha=True)


# ---------------------------------------------------------------- Dial

def dial():
    out = os.path.join(OUT, "Dial")
    # the scale: a tick every 8 px, a long one every fifth, on nothing
    W, H = 281, 30
    c = Canvas(W, H)
    ink, faint = (1.0, 0.78, 0.42), (0.74, 0.56, 0.32)
    for i in range(0, 36):
        x = i * 8
        long = i % 5 == 0
        for py in range(0 if long else 9, 22):
            c.over(x, py, ink if long else faint, 1.0 if long else 0.85)
            if long:
                c.over(x + 1, py, ink, 1.0)
    for px in range(W):                          # the line they stand on
        c.over(px, 22, faint, 0.9)
    for i in range(0, 36, 5):                    # a dot under each long tick, where a number would be
        for dy in range(2):
            for dx in range(2):
                c.over(i * 8 + dx, 26 + dy, ink, 1.0)
    c.save(os.path.join(out, "scale.png"), alpha=True)

    # the needle: a red line with a little light around it
    W, H = 11, 46
    n = Canvas(W, H)
    red = (1.0, 0.33, 0.22)
    for py in range(H):
        for px in range(W):
            d = seg_dist(px + 0.5, py + 0.5, 5.5, 3, 5.5, H - 3)
            n.over(px, py, (1.0, 0.75, 0.6) if d < 0.6 else red, glow(d, 1.0, 4.0))
    n.save(os.path.join(out, "needle.png"), alpha=True)

    # the display's glass: lighter at the top, darker at the foot (no transparency)
    W, H = 292, 58
    g = Canvas(W, H, (0, 0, 0, 1))
    for py in range(H):
        k = py / (H - 1)
        row = (0.17 - 0.07 * k, 0.115 - 0.05 * k, 0.07 - 0.035 * k)
        for px in range(W):
            edge = min(px, W - 1 - px, py, H - 1 - py)
            dim = 0.55 if edge < 1 else 0.8 if edge < 2 else 1.0
            g.px[py * W + px][:3] = [v * dim for v in row]
    g.save(os.path.join(out, "glass.png"), alpha=False)


# ---------------------------------------------------------------- Pocket Light

def pocket_light():
    out = os.path.join(OUT, "Pocket Light")
    # a soft shadow for under the cover (124 px wide, the shadow reaching 10 px past it)
    W, H = 144, 144
    s = Canvas(W, H)
    for py in range(H):
        for px in range(W):
            d = rounded_dist(px + 0.5, py + 0.5, 10, 12, W - 10, H - 6, 6)
            a = 0.30 if d <= 0 else 0.30 * max(0.0, 1 - d / 9.0) ** 2
            s.over(px, py, (0.05, 0.07, 0.12), a)
    s.save(os.path.join(out, "shadow.png"), alpha=True)

    # the bar's sheen: a strip that is lighter at its top, laid over the progress bar
    W, H = 288, 12
    b = Canvas(W, H)
    for py in range(H):
        for px in range(W):
            if rounded_dist(px + 0.5, py + 0.5, 0, 0, W, H, 6) > 0:
                continue
            a = 0.42 * max(0.0, 1 - py / 5.0) if py < 5 else 0.10 * (py - 5) / (H - 5)
            b.over(px, py, (1, 1, 1) if py < 5 else (0, 0, 0), a)
    b.save(os.path.join(out, "sheen.png"), alpha=True)


def pocket_light_bars():
    out = os.path.join(OUT, "Pocket Light")

    def bar(name, w, h, top, bottom, line):
        """A band that goes from one colour at its top to another at its foot, with a line under it."""
        c = Canvas(w, h, (0, 0, 0, 1))
        for py in range(h):
            k = py / (h - 1)
            k = k * 0.6 if k < 0.5 else 0.3 + (k - 0.5) * 1.4      # (a sheen: the upper half changes less)
            row = [top[i] + (bottom[i] - top[i]) * k for i in range(3)]
            if py == h - 1:
                row = list(line)
            for px in range(w):
                c.px[py * w + px][:3] = row
        c.save(os.path.join(out, name), alpha=False)

    bar("header.png", 320, 28, (0.97, 0.975, 0.985), (0.80, 0.825, 0.86), (0.55, 0.58, 0.63))
    blue_top, blue_foot, blue_line = (0.27, 0.52, 0.90), (0.08, 0.27, 0.62), (0.05, 0.18, 0.45)
    bar("select.png", 320, 30, blue_top, blue_foot, blue_line)       # a list's rows are 30 px
    bar("select-home.png", 320, 35, blue_top, blue_foot, blue_line)  # Home's, 35


# ---------------------------------------------------------------- Spin

def spin():
    out = os.path.join(OUT, "Spin")
    os.makedirs(out, exist_ok=True)
    # a record, 8 frames of it turning (a 4 x 2 grid of 72 px frames): grooves that
    # catch the light in two places, a label with a spot on it that goes round
    F, D, C = 8, 72, 4
    rec = Canvas(D * C, D * (F // C))
    r0 = D / 2.0
    for f in range(F):
        turn = f * 2 * math.pi / F
        ox, oy = (f % C) * D, (f // C) * D
        for py in range(D):
            for px in range(D):
                dx, dy = px + 0.5 - r0, py + 0.5 - r0
                r = math.hypot(dx, dy)
                if r > r0 - 0.5:
                    continue
                edge = min(1.0, r0 - 0.5 - r + 0.5)              # (the rim, smoothed)
                ang = math.atan2(dy, dx)
                if r < 2.2:                                      # the hole
                    continue
                if r < 13:                                       # the label: warm paper, a spot that turns
                    spot = math.hypot(dx - 8 * math.cos(turn), dy - 8 * math.sin(turn)) < 2.4
                    rgb = (0.25, 0.18, 0.12) if spot else (0.93, 0.86, 0.72)
                    rec.over(ox + px, oy + py, rgb, 1.0)
                    continue
                groove = 0.07 + 0.03 * (int(r * 1.3) % 2)        # black vinyl, fine grooves
                shine = max(0.0, math.cos(2 * (ang - turn))) ** 6 * 0.22 * (r / r0)   # light on the grooves, going round
                v = groove + shine
                rec.over(ox + px, oy + py, (v, v, v * 1.05), edge)
    rec.save(os.path.join(out, "record.png"), alpha=True)
    still = Canvas(D, D)                           # its first frame alone, for while it doesn't turn
    for py in range(D):
        for px in range(D):
            still.px[py * D + px] = list(rec.px[py * D * C + px])
    still.save(os.path.join(out, "record-still.png"), alpha=True)

    # a heart, for a favourite (14 x 13)
    W, H = 14, 13
    h = Canvas(W, H)
    for py in range(H):
        for px in range(W):
            n = 0                                    # of 16 points in the pixel, those inside the heart
            for sy in range(4):
                for sx in range(4):
                    x = (px * 4 + sx + 0.5) / (W * 4) * 2.6 - 1.3
                    y = 1.2 - (py * 4 + sy + 0.5) / (H * 4) * 2.5
                    n += (x * x + y * y - 1) ** 3 - x * x * y ** 3 <= 0
            h.over(px, py, (0.95, 0.30, 0.36), n / 16.0)
    h.save(os.path.join(out, "heart.png"), alpha=True)


if __name__ == "__main__":
    night_grid()
    dial()
    pocket_light()
    pocket_light_bars()
    spin()
