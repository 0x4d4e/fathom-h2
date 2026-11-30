/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
#include "core/wifictry.h"

#include <string.h>

static int nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* The byte at hex[2i], or -1 past the end (or not hex) */
static int byte_at(const char *hex, size_t len, size_t i)
{
    if (2 * i + 1 >= len) return -1;
    int h = nibble(hex[2 * i]), l = nibble(hex[2 * i + 1]);
    return h < 0 || l < 0 ? -1 : h << 4 | l;
}

int wifictry_from_ies(const char *hex, char cc[3])
{
    cc[0] = '\0';
    if (!hex) return 0;
    size_t len = strcspn(hex, "\r\n");
    /* element id, length, its bytes; the country one is 7: two letters, then
     * one more (' ', 'I', 'O', or an operating class table's number) */
    for (size_t i = 0;;) {
        int id = byte_at(hex, len, i), n = byte_at(hex, len, i + 1);
        if (id < 0 || n < 0) return 0;
        if (id == 7 && n >= 2) {
            int a = byte_at(hex, len, i + 2), b = byte_at(hex, len, i + 3);
            if (a < 'A' || a > 'Z' || b < 'A' || b > 'Z') return 0;
            cc[0] = (char)a;
            cc[1] = (char)b;
            cc[2] = '\0';
            return 1;
        }
        i += 2 + (size_t)n;
    }
}

void wifictry_init(wifictry_t *t) { memset(t, 0, sizeof *t); }

void wifictry_vote(wifictry_t *t, const char *cc, int weight)
{
    if (!cc || strlen(cc) != 2 || weight <= 0) return;
    for (int i = 0; i < t->n; i++)
        if (!strcmp(t->c[i].cc, cc)) {
            t->c[i].votes += weight;
            return;
        }
    if (t->n == WIFICTRY_MAX) return;
    memcpy(t->c[t->n].cc, cc, 3);
    t->c[t->n++].votes = weight;
}

const char *wifictry_pick(const wifictry_t *t)
{
    int best = -1, second = 0;
    for (int i = 0; i < t->n; i++) {
        if (best < 0 || t->c[i].votes > t->c[best].votes) {
            if (best >= 0) second = t->c[best].votes;
            best = i;
        } else if (t->c[i].votes > second) {
            second = t->c[i].votes;
        }
    }
    if (best < 0) return NULL;
    if (t->n == 1) return t->c[best].cc;              /* (no other heard: one router is enough) */
    return t->c[best].votes >= 2 && t->c[best].votes > second ? t->c[best].cc : NULL;
}
