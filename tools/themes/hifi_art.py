#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""The pictures of the theme Hifi system: the front of a 1990s hi-fi receiver, in
black brushed aluminium, with a smoked display window whose words glow cyan,
the amber brackets of its spectrum meter (the meter itself is the layout's: the
music, measured), a row of buttons and a large volume knob. Drawn
here, so they are nobody else's work and can be drawn again.

    python3 tools/themes/hifi_art.py [FOLDER]   (the theme's folder; assets/themes/Hifi system)

Python alone (png.py).
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import png  # noqa: E402
from png import clamp, disc, rounded, shade  # noqa: E402

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "..", "assets", "themes", "Hifi system")

PANEL = (24, 24, 26)          # black brushed aluminium
GLASS_TOP = (11, 16, 22)      # the display window's smoked glass
GLASS_BOT = (5, 8, 12)
CYAN = (79, 210, 255)         # a lit display segment
CYAN_DIM = (15, 42, 54)       # an unlit one, faintly seen through the glass
AMBER = (255, 162, 58)
LED_ON = (255, 104, 32)
KNOB_DOT = (255, 64, 120)

W, H = 320, 240


def mix(a, b, t):
    return tuple(clamp(a[i] + (b[i] - a[i]) * t) for i in range(3))


def hash01(x, y, seed=0):
    n = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    n = (n ^ (n >> 13)) * 1274126177 & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def brushed(x, y, seed=1):
    """Black aluminium brushed side to side: a streak per row, a little grain. (Opaque
    pictures are written without alpha: three bytes a pixel, not four.)"""
    streak = (hash01(0, y, seed) - 0.5) * 7 + (hash01(x // 37, y, seed + 1) - 0.5) * 2.5
    grain = (hash01(x, y, seed + 2) - 0.5) * 3
    return shade(PANEL, streak + grain)


def glass(x, y, y0, y1):
    t = (y - y0) / max(1, (y1 - y0))
    c = mix(GLASS_TOP, GLASS_BOT, t)
    # a faint reflection across the glass, and its grain
    g = x - (y - y0) * 1.9
    if 150 <= g <= 190:
        c = shade(c, 3)
    return shade(c, (hash01(x, y, 9) - 0.5) * 1.5)


# ------------------------------------------------------------ Now Playing's panel
WIN = (8, 6, 311, 163)                  # the display window
BRACKET = (14, 100, 92, 149)            # the equalizer's amber brackets
BUTTONS = [(8 + i * 46, 177, 8 + i * 46 + 39, 195) for i in range(5)]
KNOB = (281.5, 211.5, 24)
LEDS = [(BUTTONS[i][0] + 15, 171) for i in range(5)]   # over every button: lit by the layout


def button(x, y, b, lit=False):
    """A black push button, lit along its top edge."""
    x0, y0, x1, y1 = b
    t = rounded(x, y, x0, y0, x1, y1, 2)
    if not t:
        return None, 0
    c = shade((30, 30, 32), (hash01(x, y, 30) - 0.5) * 2)
    if y <= y0 + 1:
        c = shade(c, 22)                # the light from above on its edge
    elif y >= y1 - 1:
        c = shade(c, -14)
    if x in (x0, x1):
        c = shade(c, -8)
    return c, t


def panel_pixel(x, y):
    c = brushed(x, y)
    if y <= 1:
        c = shade(c, 16)                # the panel's top edge catching the light
    # the window: a dark bezel, then the glass
    t = rounded(x, y, WIN[0] - 2, WIN[1] - 2, WIN[2] + 2, WIN[3] + 2, 5)
    if t:
        bez = (8, 8, 9)
        if y >= WIN[3] + 1:
            bez = shade(PANEL, 18)      # the lit lower lip of the window's cut-out
        c = mix(c, bez, t)
    t = rounded(x, y, *WIN, 4)
    if t:
        c = mix(c, glass(x, y, WIN[1], WIN[3]), t)
        # the window's printed frame lines, faint, inside the glass
        if x in (WIN[0] + 3, WIN[2] - 3) and WIN[1] + 3 <= y <= WIN[3] - 3 or \
           y in (WIN[1] + 3, WIN[3] - 3) and WIN[0] + 3 <= x <= WIN[2] - 3:
            c = shade(c, 6)
        # the equalizer's amber brackets, with their ticks
        bx0, by0, bx1, by1 = BRACKET
        if by0 <= y <= by1 and (x in (bx0, bx0 + 1, bx1 - 1, bx1)):
            c = mix(c, AMBER, 0.85)
        if (y in (by0, by0 + 1) or y in (by1 - 1, by1)) and (bx0 <= x <= bx0 + 4 or bx1 - 4 <= x <= bx1):
            c = mix(c, AMBER, 0.85)
        if x == bx0 + 3 and (y - by0) % 6 == 3 and by0 + 4 < y < by1 - 2:
            c = mix(c, AMBER, 0.5)
        # the progress bar's unlit segments are the layout's; a dim rule under the indicators
        if y == 29 and WIN[0] + 8 <= x <= WIN[2] - 8:
            c = shade(c, 5)
    # under the window: the buttons, the LED's dark lens, the knob
    for b in BUTTONS:
        bc, t = button(x, y, b)
        if t:
            c = mix(c, bc, t)
    for lx, ly in LEDS:                 # their dark lenses
        t = rounded(x, y, lx, ly, lx + 9, ly + 3, 1)
        if t:
            c = mix(c, (52, 20, 12), t)
    kx, ky, kr = KNOB
    t = disc(x, y, kx, ky, kr + 2)
    if t:
        c = mix(c, (10, 10, 11), t)     # the ring the knob turns in
    t = disc(x, y, kx, ky, kr)
    if t:
        d = math.hypot(x + 0.5 - kx, y + 0.5 - ky)
        kc = (36, 36, 38)               # flat: a plain face, its edge a shade lighter
        if d > kr - 1.2:
            kc = shade(kc, 9)
        c = mix(c, kc, t)
    return c                            # (its lit mark is the layout's: a dial, turned with the volume)


def make_panel():
    png.write(os.path.join(OUT, "panel.png"), W, H, [panel_pixel(x, y) for y in range(H) for x in range(W)])


def make_led():
    w, h = 14, 8                        # the lens, 10 x 4, and its glow round it
    px = []
    for y in range(h):
        for x in range(w):
            lens = rounded(x, y, 2, 2, 11, 5, 1)
            glow = max(0.0, 1 - math.hypot((x + 0.5 - 7) / 7, (y + 0.5 - 4) / 4)) * 0.55
            a = max(lens, glow)
            c = mix(LED_ON, (255, 200, 150), 0.35 if lens and 3 <= y <= 3 else 0)
            px.append(c + (clamp(255 * a),))
    png.write(os.path.join(OUT, "led-on.png"), w, h, px)


# ------------------------------------------------------------ the header's band
def make_band():
    px = []
    for y in range(28):
        for x in range(W):
            c = brushed(x, y + 300)
            if y == 0:
                c = shade(c, 16)
            if y == 26:
                c = (8, 8, 9)
            if y == 27:
                c = shade(PANEL, 14)
            px.append(c)
    png.write(os.path.join(OUT, "band.png"), W, 28, px)


# ------------------------------------------------------------ Home: a row of buttons
HOME_BG = (24, 24, 26)                  # Home's ground: the theme's surface, #18181A


def make_home_buttons(w=296, h=37):
    for name, lit in (("button.png", False), ("button-lit.png", True)):
        px = []
        for y in range(h):
            for x in range(w):
                t = rounded(x, y, 0, 2, w - 1, h - 3, 3)
                if not t:
                    px.append(HOME_BG)
                    continue
                c = shade((30, 30, 32), (hash01(x, y, 50) - 0.5) * 2)
                if lit:
                    c = shade(c, 4)             # pressed in: a touch lighter, lit from its LED
                if y <= 3:
                    c = shade(c, 14 if not lit else 6)
                elif y >= h - 4:
                    c = shade(c, -12)
                # its LED, at the right end
                led = rounded(x, y, w - 20, h // 2 - 2, w - 11, h // 2 + 1, 1)
                if led:
                    c = mix(c, LED_ON if lit else (52, 20, 12), led)
                elif lit:
                    g = max(0.0, 1 - math.hypot((x - (w - 15.5)) / 12, (y - h / 2) / 7))
                    c = mix(c, LED_ON, g * 0.45)
                px.append(mix(HOME_BG, c, t))   # (opaque, on Home's ground: half the memory)
        png.write(os.path.join(OUT, name), w, h, px)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    make_panel()
    make_led()
    make_band()
    make_home_buttons()
    print(os.path.normpath(OUT))
