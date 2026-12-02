/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* btconv-table OUT: writes app/audio/btconv_48k.inc, the 48 -> 44.1 kHz
 * polyphase table the Bluetooth converter keeps in the program instead of
 * designing it at the first 48 kHz track (0.3 s on the H2, floats emulated).
 * Run again after a change to btconv.c's filters (PASS_HZ, ATTEN_DB): the
 * btconv test fails until the stored table is the one they design. */
#include <stdio.h>
#include <stdlib.h>

#include "audio/btconv.h"

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s app/audio/btconv_48k.inc\n", argv[0]);
        return 2;
    }
    int L, M, K;
    int32_t *t = btconv_design(48000, 44100, &L, &M, &K);
    if (!t) return 1;
    FILE *f = fopen(argv[1], "w");
    if (!f) return 1;
    fprintf(f, "/* SPDX-License-Identifier: GPL-3.0-or-later */\n"
               "/* Additional terms under GPLv3 section 7: see LICENSE. */\n"
               "/* Written by tools/btconv-table: the 48 -> 44.1 kHz polyphase table\n"
               " * (btconv.c's filters), %d phases of %d taps, Q30. Not to be edited. */\n"
               "#define BTCONV_48K_L %d\n#define BTCONV_48K_M %d\n#define BTCONV_48K_K %d\n"
               "static const int32_t btconv_48k[%d] = {\n", L, K, L, M, K, L * K);
    for (int i = 0; i < L * K; i++) fprintf(f, "%s%d,%s", i % 8 ? " " : "    ", t[i], i % 8 == 7 || i == L * K - 1 ? "\n" : "");
    fprintf(f, "};\n");
    fclose(f);
    free(t);
    return 0;
}
