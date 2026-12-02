/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* Text from files as UTF-8, read one way everywhere: UTF-16 (ID3 tags, CUE
 * sheets, lyrics), Windows-1252 (CUE sheets, playlists, lyrics written on
 * Windows), and whether bytes are UTF-8 at all. The tags, CUE, lyrics and
 * playlist readers each had their own copy, and each did bad text its own
 * way: half a surrogate pair joined with the next character in one, written
 * out as a surrogate (not UTF-8) in another; surrogates and overlong forms
 * taken for UTF-8 in two of them. */
#ifndef FATHOM_LIBRARY_TEXT_H
#define FATHOM_LIBRARY_TEXT_H

#include <stddef.h>
#include <stdint.h>

#include "core/utf8.h"

/* Well-formed UTF-8: no overlong forms, surrogates or values past U+10FFFF,
 * and nothing cut short. (8-bit text almost never passes by chance.) */
static inline int text_utf8_valid(const unsigned char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        unsigned c = s[i];
        if (c < 0x80) { i++; continue; }
        size_t k = c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
        if (!k || i + k >= n) return 0;          /* not a lead byte, or cut short */
        unsigned lo = 0x80, hi = 0xBF;
        if (c == 0xE0) lo = 0xA0;
        else if (c == 0xED) hi = 0x9F;
        else if (c == 0xF0) lo = 0x90;
        else if (c == 0xF4) hi = 0x8F;
        if (s[i + 1] < lo || s[i + 1] > hi) return 0;
        for (size_t j = 2; j <= k; j++)
            if ((s[i + j] & 0xC0) != 0x80) return 0;
        i += k + 1;
    }
    return 1;
}

/* A byte of Windows-1252 as a code point: its 0x80-0x9F are ’ “ ” – … € and
 * the like (Latin-1 has control codes there); the rest is Latin-1's. The
 * five it leaves undefined stay as Latin-1's. */
static inline uint32_t text_cp1252(unsigned char c)
{
    static const uint16_t HIGH[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };
    return c >= 0x80 && c < 0xA0 ? HIGH[c - 0x80] : c;
}

/* n bytes of UTF-16 (little-endian with le, else big-endian; no byte-order
 * mark: the caller has read it) as UTF-8 at out, up to its end, or to its
 * first U+0000 with stop_at_nul (without it, a U+0000 is left out). A pair's
 * two halves make one character; half a pair alone is U+FFFD and what comes
 * after it is kept. Written while 4 bytes and an ending NUL fit in cap (not
 * written here): how many bytes were. (3 bytes of UTF-8 for 2 of UTF-16 at
 * most, 4 for a pair's 4.) */
static inline size_t text_utf16(const unsigned char *b, size_t n, int le, int stop_at_nul, char *out, size_t cap)
{
    size_t w = 0;
    for (size_t i = 0; i + 1 < n && w + 4 < cap; i += 2) {
        uint32_t u = le ? (uint32_t)(b[i] | b[i + 1] << 8) : (uint32_t)(b[i] << 8 | b[i + 1]);
        if (u >= 0xD800 && u < 0xE000) {
            uint32_t lo = i + 3 < n ? (le ? (uint32_t)(b[i + 2] | b[i + 3] << 8) : (uint32_t)(b[i + 2] << 8 | b[i + 3])) : 0;
            if (u < 0xDC00 && lo >= 0xDC00 && lo < 0xE000) {
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            } else {
                u = 0xFFFD;
            }
        }
        if (u == 0) {
            if (stop_at_nul) break;
            continue;
        }
        w += utf8_encode(u, out + w);
    }
    return w;
}

#endif
