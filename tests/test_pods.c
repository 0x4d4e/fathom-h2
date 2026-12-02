/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* AirPods' ears and battery (app/core/pods.c): the packets as the owner's AirPods
 * Pro 2 sent them (2026-12-01), the state file, pausing and playing again. */
#include <string.h>

#include "core/pods.h"
#include "test_util.h"

#define PKT(...) ((const uint8_t[]){__VA_ARGS__}), sizeof((const uint8_t[]){__VA_ARGS__})

int main(void)
{
    pods_t p;
    pods_init(&p);
    CHECK(pods_in_ear(&p) == -1);
    char t[64];
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, ""));

    /* the handshake's answer (18 bytes on the H2) */
    CHECK(pods_packet(&p, PKT(0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00)) == PODS_GOT_HELLO);
    /* battery: right 91 %, left 91 %, the case not there */
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x04, 0x00, 0x03, 0x02, 0x01, 0x5b, 0x02, 0x01, 0x04, 0x01, 0x5b,
                              0x02, 0x01, 0x08, 0x01, 0x00, 0x04, 0x01)) == PODS_GOT_BATTERY);
    CHECK(p.level[PODS_LEFT] == 91 && p.level[PODS_RIGHT] == 91 && p.level[PODS_CASE] == -1);
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "L: 91% - R: 91%"));
    /* ears: both in */
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00, 0x00)) == PODS_GOT_EAR);
    CHECK(pods_in_ear(&p) == 2);
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00, 0x01)) == PODS_GOT_EAR && pods_in_ear(&p) == 1);
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x02, 0x01)) == PODS_GOT_EAR && pods_in_ear(&p) == 0);
    /* in the case: the case's level (67 %), the buds' status unknown (00) */
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x04, 0x00, 0x03, 0x04, 0x01, 0x5b, 0x00, 0x01, 0x02, 0x01, 0x5b,
                              0x00, 0x01, 0x08, 0x01, 0x43, 0x02, 0x01)) == PODS_GOT_BATTERY);
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "L: 91% - R: 91%\nCase: 67%"));
    pods_battery_text(&p, 0, t, sizeof t);
    CHECK(!strcmp(t, "L: 91% - R: 91%"));
    /* out of the case again: the case "not there", its level kept as last known; one bud charging */
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x04, 0x00, 0x03, 0x04, 0x01, 0x5b, 0x02, 0x01, 0x02, 0x01, 0x5a,
                              0x01, 0x01, 0x08, 0x01, 0x00, 0x04, 0x01)) == PODS_GOT_BATTERY);
    CHECK(p.level[PODS_CASE] == 67 && p.level[PODS_RIGHT] == 90 && p.charging[PODS_RIGHT] && !p.charging[PODS_LEFT]);
    /* a bud away: its level unknown */
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x04, 0x00, 0x01, 0x04, 0x01, 0x00, 0x04, 0x01)) == PODS_GOT_BATTERY);
    pods_battery_text(&p, 0, t, sizeof t);
    CHECK(!strcmp(t, "R: 90%"));
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "R: 90%\nCase: 67%"));
    /* not kept: the settings, the metadata (serial numbers), anything cut short or unknown */
    pods_t before = p;
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x09, 0x00, 0x0d, 0x03, 0x00, 0x00, 0x00)) == 0);
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x1d, 0x00, 0x41, 0x42)) == 0);
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00)) == 0);
    CHECK(pods_packet(&p, PKT(0x04, 0x00, 0x04, 0x00, 0x04, 0x00, 0x02, 0x04, 0x01)) == 0);   /* (a count, no whole entry) */
    CHECK(pods_packet(&p, PKT(0x04, 0x00)) == 0 && pods_packet(&p, NULL, 0) == 0);
    CHECK(!memcmp(&before, &p, sizeof p));

    /* the state file, there and back */
    char f[256];
    pods_format(&p, f, sizeof f);
    pods_t q;
    CHECK(pods_parse(&q, f) == 0 && !memcmp(&q, &p, sizeof p));
    CHECK(pods_parse(&q, "") == -1 && pods_parse(&q, "junk\n") == -1);
    CHECK(pods_parse(&q, "ear 0 7\nleft 150 1\n") == 0 && q.ear[0] == PODS_IN_EAR && q.ear[1] == PODS_UNKNOWN &&
          q.level[PODS_LEFT] == -1 && q.charging[PODS_LEFT]);

    /* Bose (BMAP): the battery's reply as the owner's QuietComfort Ultra Earbuds sent it
     * (2026-12-01): right 90 %, left 90 %, the buds together 90 % */
    pods_init(&p);
    CHECK(pods_bmap_frame(PKT(0x02, 0x02, 0x03, 0x0c, 0x5a, 0xff)) == 0);          /* (not all there yet) */
    CHECK(pods_bmap_frame(PKT(0x02, 0x02, 0x03, 0x0c, 0x5a, 0xff, 0xff, 0x01, 0x5a, 0xff, 0xff, 0x02, 0x5a, 0xff, 0xff, 0x04, 0x01)) == 16);
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x03, 0x0c, 0x5a, 0xff, 0xff, 0x01, 0x5a, 0xff, 0xff, 0x02, 0x5a, 0xff, 0xff, 0x04)) == PODS_GOT_BATTERY);
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "L: 90% - R: 90%") && pods_in_ear(&p) == -1);
    /* the second generation's case (bosectl's notes): kept as last known when it's ff */
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x03, 0x08, 0x3c, 0xff, 0xff, 0x01, 0x50, 0xff, 0xff, 0x03)) == PODS_GOT_BATTERY);
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x03, 0x04, 0xff, 0xff, 0xff, 0x03)) == PODS_GOT_BATTERY);
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "L: 90% - R: 60%\nCase: 80%"));
    /* headphones with one battery (QC Ultra 2: 50ffff00) */
    pods_init(&p);
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x03, 0x04, 0x50, 0xff, 0xff, 0x00)) == PODS_GOT_BATTERY);
    pods_battery_text(&p, 1, t, sizeof t);
    CHECK(!strcmp(t, "Battery: 80%"));
    pods_format(&p, f, sizeof f);
    CHECK(pods_parse(&q, f) == 0 && !memcmp(&q, &p, sizeof p));
    /* not the battery's reply, an error, cut short */
    CHECK(pods_bmap_packet(&p, PKT(0x01, 0x18, 0x03, 0x01, 0x01)) == 0);
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x04, 0x01, 0x05)) == 0);
    CHECK(pods_bmap_packet(&p, PKT(0x02, 0x02, 0x03, 0x08, 0x50, 0xff)) == 0);

    /* pausing and playing again */
    pods_ear_t s;
    pods_ear_reset(&s);
    CHECK(pods_ear_step(&s, 2, 1, 1000, 1) == PODS_NONE);              /* (the first look: as they are) */
    CHECK(pods_ear_step(&s, 2, 1, 2000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 1, 1, 3000, 1) == PODS_PAUSE);             /* one out while playing */
    CHECK(pods_ear_step(&s, 1, 1, 3250, 1) == PODS_NONE);              /* (the pause not shown yet: still ours) */
    CHECK(pods_ear_step(&s, 1, 0, 3500, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 2, 0, 9000, 1) == PODS_PLAY);              /* back in */
    CHECK(pods_ear_step(&s, 2, 1, 9500, 1) == PODS_NONE);
    /* both out, one back: not yet; both: plays */
    CHECK(pods_ear_step(&s, 1, 1, 10000, 1) == PODS_PAUSE);
    CHECK(pods_ear_step(&s, 0, 0, 11000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 1, 0, 12000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 2, 0, 13000, 1) == PODS_PLAY);
    /* too long out: stays paused */
    CHECK(pods_ear_step(&s, 1, 1, 20000, 1) == PODS_PAUSE);
    CHECK(pods_ear_step(&s, 1, 0, 20000 + PODS_RESUME_MS + 1, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 2, 0, 20000 + PODS_RESUME_MS + 2, 1) == PODS_NONE);
    /* paused by hand, then a bud out and back: nothing (it wasn't us) */
    CHECK(pods_ear_step(&s, 1, 0, 300000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 2, 0, 301000, 1) == PODS_NONE);
    /* played again by hand in between: not played a second time */
    CHECK(pods_ear_step(&s, 1, 1, 400000, 1) == PODS_PAUSE);
    CHECK(pods_ear_step(&s, 1, 1, 405000, 1) == PODS_NONE);            /* (playing again: the user) */
    CHECK(pods_ear_step(&s, 1, 0, 406000, 1) == PODS_NONE);            /* (paused again by hand) */
    CHECK(pods_ear_step(&s, 2, 0, 407000, 1) == PODS_NONE);
    /* off in Settings: neither */
    CHECK(pods_ear_step(&s, 1, 1, 500000, 0) == PODS_NONE);
    CHECK(pods_ear_step(&s, 2, 0, 501000, 0) == PODS_NONE);
    /* unknown: nothing changes; one bud worn alone, out and back */
    pods_ear_reset(&s);
    CHECK(pods_ear_step(&s, -1, 1, 1000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 1, 1, 2000, 1) == PODS_NONE);
    CHECK(pods_ear_step(&s, 0, 1, 3000, 1) == PODS_PAUSE);
    CHECK(pods_ear_step(&s, 1, 0, 4000, 1) == PODS_PLAY);
    /* the primary bud changing places (as the AirPods do): the same count, nothing */
    CHECK(pods_ear_step(&s, 1, 1, 5000, 1) == PODS_NONE);
    return t_result();
}
