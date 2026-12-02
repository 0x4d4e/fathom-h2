/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* Single compilation unit for the vendored stb image decoder (public domain / MIT). */
#define STB_IMAGE_IMPLEMENTATION
/* JPEGs go through libjpeg where it's built in (the H2's player): it decodes
 * all that stb's decoder does (baseline and progressive) and more, scaling as
 * it goes, so there stb's copy would be 15 KB of fallback that never helps. */
#ifndef FATHOM_HAVE_LIBJPEG
#define STBI_ONLY_JPEG
#endif
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
/* Every allocation stb makes goes through these: above the thread's ceiling
 * (stb_cap.h), it fails, and the picture with it */
#include <stdlib.h>
#include "library/stb_cap.h"
_Thread_local size_t stb_cap;
static void *cap_malloc(size_t n) { return stb_cap && n > stb_cap ? NULL : malloc(n); }
static void *cap_realloc(void *p, size_t n) { return stb_cap && n > stb_cap ? NULL : realloc(p, n); }
#define STBI_MALLOC(n) cap_malloc(n)
#define STBI_REALLOC(p, n) cap_realloc(p, n)
#define STBI_FREE(p) free(p)
#include "stb/stb_image.h"
