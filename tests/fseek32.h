/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* fseek as the H2 has it: its offset a 32-bit long (MIPS32, musl), here on a
 * computer whose long is 64 bits. Put in front of a parser's source with
 * -include (CMakeLists.txt: the tags32 test), so a length near 4 GB from a
 * file, cast to long and passed to fseek, becomes the small backward seek it
 * is on the player. The Mac's tests and fuzzers never saw that: a FLAC's
 * lyrics were read again and again for hours (review-full-library.md F1).
 * fseeko takes an off_t, 64 bits on both, and is left alone. */
#ifndef FATHOM_TEST_FSEEK32_H
#define FATHOM_TEST_FSEEK32_H

#include <stdint.h>
#include <stdio.h>

static inline int fseek32(FILE *f, long off, int whence) { return fseek(f, (long)(int32_t)off, whence); }
#define fseek(f, off, whence) fseek32((f), (long)(off), (whence))

#endif
