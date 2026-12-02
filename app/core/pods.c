/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
#include "core/pods.h"

#include <stdio.h>
#include <string.h>

const uint8_t PODS_HELLO[16] = {0x00, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
const uint8_t PODS_NOTIFY[10] = {0x04, 0x00, 0x04, 0x00, 0x0f, 0x00, 0xff, 0xff, 0xff, 0xff};
const uint8_t PODS_BMAP_BATTERY[4] = {0x02, 0x02, 0x01, 0x00};

void pods_init(pods_t *p)
{
    p->ear[0] = p->ear[1] = PODS_UNKNOWN;
    for (int i = 0; i < 4; i++) { p->level[i] = -1; p->charging[i] = 0; }
}

static int ear_value(uint8_t v)
{
    return v == 0 ? PODS_IN_EAR : v == 1 ? PODS_OUT : v == 2 ? PODS_IN_CASE : PODS_UNKNOWN;
}

int pods_packet(pods_t *p, const uint8_t *b, size_t n)
{
    if (n >= 4 && b[0] == 0x01 && b[1] == 0x00 && b[2] == 0x04 && b[3] == 0x00) return PODS_GOT_HELLO;
    /* the rest: 04 00 04 00 OP 00 ... */
    if (n < 6 || b[0] != 0x04 || b[1] != 0x00 || b[2] != 0x04 || b[3] != 0x00 || b[5] != 0x00) return 0;
    switch (b[4]) {
    case 0x06:                                   /* ear: 04 00 04 00 06 00 PRIMARY OTHER */
        if (n < 8) return 0;
        p->ear[0] = ear_value(b[6]);
        p->ear[1] = ear_value(b[7]);
        return PODS_GOT_EAR;
    case 0x04: {                                 /* battery: COUNT, then (WHO 01 LEVEL STATUS 01) each */
        if (n < 7) return 0;
        int count = b[6], got = 0;
        for (int i = 0; i < count && 7 + (size_t)i * 5 + 3 < n; i++) {   /* (each needs its first four bytes) */
            const uint8_t *e = b + 7 + i * 5;
            int who = e[0] == 0x04 ? PODS_LEFT : e[0] == 0x02 ? PODS_RIGHT : e[0] == 0x08 ? PODS_CASE : -1;
            if (who < 0) continue;
            got = 1;
            if (e[3] == 0x04 || e[2] > 100) {     /* not there (a bud away, the case closed or far) */
                if (who != PODS_CASE) p->level[who] = -1;   /* (the case: kept as last known) */
                p->charging[who] = 0;
                continue;
            }
            p->level[who] = e[2];
            p->charging[who] = e[3] == 0x01;
        }
        return got ? PODS_GOT_BATTERY : 0;
    }
    default:
        return 0;                                /* (metadata, settings, ...: not kept) */
    }
}

size_t pods_bmap_frame(const uint8_t *b, size_t n)
{
    if (n < 4) return 0;
    size_t len = 4 + (size_t)b[3];
    return n >= len ? len : 0;
}

int pods_bmap_packet(pods_t *p, const uint8_t *b, size_t n)
{
    /* [2.2], STATUS (operator 3, in the flags' low four bits) */
    if (n < 4 || b[0] != 0x02 || b[1] != 0x02 || (b[2] & 0x0f) != 0x03 || n < 4 + (size_t)b[3]) return 0;
    int got = 0;
    for (size_t i = 4; i + 3 < 4 + (size_t)b[3]; i += 4) {
        int who = b[i + 3] == 0x00 ? PODS_ONE : b[i + 3] == 0x01 ? PODS_RIGHT : b[i + 3] == 0x02 ? PODS_LEFT
                : b[i + 3] == 0x03 ? PODS_CASE : -1;
        if (who < 0) continue;                   /* (04, the buds together: each bud's is shown) */
        got = 1;
        if (b[i] > 100) {                        /* (ff: not known now; the case's kept as last known) */
            if (who != PODS_CASE) p->level[who] = -1;
            continue;
        }
        p->level[who] = b[i];
    }
    return got ? PODS_GOT_BATTERY : 0;
}

void pods_format(const pods_t *p, char *out, size_t cap)
{
    snprintf(out, cap, "ear %d %d\nleft %d %d\nright %d %d\ncase %d %d\none %d %d\n", p->ear[0], p->ear[1],
             p->level[PODS_LEFT], p->charging[PODS_LEFT], p->level[PODS_RIGHT], p->charging[PODS_RIGHT],
             p->level[PODS_CASE], p->charging[PODS_CASE], p->level[PODS_ONE], p->charging[PODS_ONE]);
}

int pods_parse(pods_t *p, const char *text)
{
    pods_init(p);
    int ok = 0;
    for (const char *l = text; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
        int a, b;
        if (sscanf(l, "ear %d %d", &a, &b) == 2) {
            p->ear[0] = a >= PODS_IN_EAR && a <= PODS_IN_CASE ? a : PODS_UNKNOWN;
            p->ear[1] = b >= PODS_IN_EAR && b <= PODS_IN_CASE ? b : PODS_UNKNOWN;
            ok = 1;
            continue;
        }
        static const char *const names[4] = {"left", "right", "case", "one"};
        for (int i = 0; i < 4; i++) {
            size_t k = strlen(names[i]);
            if (!strncmp(l, names[i], k) && l[k] == ' ' && sscanf(l + k, "%d %d", &a, &b) == 2) {
                p->level[i] = a >= 0 && a <= 100 ? a : -1;
                p->charging[i] = b == 1;
                ok = 1;
            }
        }
    }
    return ok ? 0 : -1;
}

int pods_in_ear(const pods_t *p)
{
    if (p->ear[0] == PODS_UNKNOWN && p->ear[1] == PODS_UNKNOWN) return -1;
    return (p->ear[0] == PODS_IN_EAR) + (p->ear[1] == PODS_IN_EAR);
}

void pods_ear_reset(pods_ear_t *s)
{
    s->n = -1;
    s->resume_to = 0;
    s->paused = 0;
    s->paused_at = 0;
}

int pods_ear_step(pods_ear_t *s, int in_ear, int playing, uint32_t now_ms, int enabled)
{
    /* played since (after the second the pause takes to show), or too long ago */
    if (s->paused && ((playing && now_ms - s->paused_at > 1500) || now_ms - s->paused_at > PODS_RESUME_MS)) s->paused = 0;
    if (in_ear < 0) return PODS_NONE;
    int was = s->n;
    s->n = in_ear;
    if (was >= 0 && in_ear < was && playing && enabled) {   /* a bud out */
        s->paused = 1;
        s->resume_to = was;
        s->paused_at = now_ms;
        return PODS_PAUSE;
    }
    if (s->paused && !playing && in_ear >= s->resume_to && in_ear > was) {   /* back in */
        s->paused = 0;
        return enabled ? PODS_PLAY : PODS_NONE;
    }
    return PODS_NONE;
}

void pods_battery_text(const pods_t *p, int full, char *out, size_t cap)
{
    out[0] = '\0';
    int l = p->level[PODS_LEFT], r = p->level[PODS_RIGHT], c = p->level[PODS_CASE], one = p->level[PODS_ONE];
    if (l < 0 && r < 0 && one < 0) return;
    if (l < 0 && r < 0) snprintf(out, cap, "Battery: %d%%", one);
    else if (l >= 0 && r >= 0) snprintf(out, cap, "L: %d%% - R: %d%%", l, r);
    else if (l >= 0) snprintf(out, cap, "L: %d%%", l);      /* (the other bud away) */
    else snprintf(out, cap, "R: %d%%", r);
    size_t n = strlen(out);
    if (full && c >= 0 && n < cap) snprintf(out + n, cap - n, "\nCase: %d%%", c);
}
