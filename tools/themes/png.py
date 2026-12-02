# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
"""Writing PNG pictures with nothing but Python's own library, for the scripts
that draw a theme's pictures (a glow, a dial, a cassette deck) and for the
tests; and the few sums those scripts share.

    write(path, w, h, pixels)     pixels: w*h tuples, (r, g, b) or (r, g, b, a), 0..255
    clamp(v), shade(c, k)         a channel kept in 0..255; a colour lighter or darker by k
    rounded(...), disc(...)       how much of a pixel a rounded rectangle or a disc covers

(The checker reads a picture's size itself, fathom_theme_check.png_info: it is
one file that needs no other.)
"""
import struct
import zlib


def _chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def write(path, w, h, pixels):
    alpha = len(pixels[0]) == 4
    n = 4 if alpha else 3
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for px in pixels[y * w:(y + 1) * w]:
            raw.extend(px[:n])
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if alpha else 2, 0, 0, 0)))
        f.write(_chunk(b"IDAT", zlib.compress(bytes(raw), 9)))
        f.write(_chunk(b"IEND", b""))


# ---------------------------------------------------------------- what the picture scripts share

def clamp(v):
    return max(0, min(255, int(round(v))))


def shade(c, k):
    return tuple(clamp(v + k) for v in c)


# A pixel's coverage is counted at 4 x 4 points in it, at these fractions of the pixel across and down. A pixel
# wholly outside a shape, or wholly inside it, is answered without trying its points: the answer is the same (no
# point in, or all sixteen), and most of a picture's pixels are such.
_AT = [(s + 0.5) / 4 for s in range(4)]


def rounded(x, y, x0, y0, x1, y1, r):
    """Coverage 0..1 of pixel (x, y) in a rounded rectangle (inclusive px)."""
    if x + _AT[3] < x0 or x + _AT[0] > x1 + 1 or y + _AT[3] < y0 or y + _AT[0] > y1 + 1:
        return 0.0
    if x + _AT[0] >= x0 + r and x + _AT[3] <= x1 + 1 - r and y + _AT[0] >= y0 + r and y + _AT[3] <= y1 + 1 - r:
        return 1.0                     # (clear of its corners: every point is in)
    cov = 0
    for py in (y + a for a in _AT):
        for px in (x + a for a in _AT):
            if px < x0 or px > x1 + 1 or py < y0 or py > y1 + 1:
                continue
            cx = min(max(px, x0 + r), x1 + 1 - r)
            cy = min(max(py, y0 + r), y1 + 1 - r)
            if (px - cx) ** 2 + (py - cy) ** 2 <= r * r:
                cov += 1
    return cov / 16


def disc(x, y, cx, cy, r):
    """Coverage 0..1 of pixel (x, y) in a disc of radius r round (cx, cy)."""
    # (the points are within 0.54 px of the pixel's middle: with that 0.8 px past the edge, out or in, all are)
    d2 = (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2
    if d2 > (r + 0.8) ** 2:
        return 0.0
    if r > 0.8 and d2 < (r - 0.8) ** 2:
        return 1.0
    cov = 0
    for py in (y + a for a in _AT):
        for px in (x + a for a in _AT):
            if (px - cx) ** 2 + (py - cy) ** 2 <= r * r:
                cov += 1
    return cov / 16
