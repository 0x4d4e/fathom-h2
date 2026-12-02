/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * A ceiling on what stb_image may allocate at once, for the thread that sets
 * it. A picture's size in its header limits the picture, not the data packed
 * in it: a 400 KB PNG can unpack to 400 MB of nothing, and stb's buffer for
 * the unpacked data doubles until it holds it all (the player killed for want
 * of memory, at every start if it was a theme's). With a ceiling, any one
 * allocation above it fails and the picture is refused.
 *
 *   STB_CAP_BEGIN(bytes); ... stbi_load_from_memory(...) ...; STB_CAP_END();
 */
#ifndef FATHOM_STB_CAP_H
#define FATHOM_STB_CAP_H

#include <stddef.h>

extern _Thread_local size_t stb_cap;       /* 0: none */
#define STB_CAP_BEGIN(bytes) (stb_cap = (size_t)(bytes))
#define STB_CAP_END() (stb_cap = 0)

#endif
