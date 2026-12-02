#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""The Layout Test theme's pictures, drawn again (they are in git: run this only to change them).

    python3 tests/data/themes/make_pictures.py
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "tools", "themes"))
import png  # noqa: E402

OUT = os.path.join(HERE, "Layout Test")

# behind everything: the theme's dark, a little lighter towards the top (no transparency: 2 bytes a pixel)
W, H = 320, 212
px = []
for y in range(H):
    k = 1 - y / (H - 1)
    for x in range(W):
        px.append((int(16 + 14 * k), int(20 + 18 * k), int(24 + 24 * k)))
png.write(os.path.join(OUT, "back.png"), W, H, px)


def disc(size, rgb, soft):
    """A round dot with a soft edge, on nothing (transparency: 4 bytes a pixel)."""
    out = []
    c = (size - 1) / 2
    for y in range(size):
        for x in range(size):
            d = ((x - c) ** 2 + (y - c) ** 2) ** 0.5
            a = max(0.0, min(1.0, (c - d) / soft))
            out.append(rgb + (int(255 * a),))
    return out


png.write(os.path.join(OUT, "knob.png"), 14, 14, disc(14, (255, 209, 102), 1.5))
png.write(os.path.join(OUT, "dot-play.png"), 12, 12, disc(12, (124, 224, 195), 1.5))
png.write(os.path.join(OUT, "dot-pause.png"), 12, 12, disc(12, (156, 201, 255), 1.5))
