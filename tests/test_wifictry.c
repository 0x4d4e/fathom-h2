/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* The country Wi-Fi networks say they're in (app/core/wifictry.c): their
 * information elements as wpa_supplicant gives them, and the vote. */
#include <string.h>

#include "core/wifictry.h"
#include "test_util.h"

int main(void)
{
    char cc[3];
    /* SSID "Home", rates, DS channel 6, then the country: "DE " and a channel triplet */
    CHECK(wifictry_from_ies("0004486f6d65010882848b960c12182403010607064445200101" "0d", cc) == 1 && !strcmp(cc, "DE"));
    /* as the H2 saw it: "US" and an operating class table's number (4) */
    CHECK(wifictry_from_ies("00034142430301010706555304010b1e", cc) == 1 && !strcmp(cc, "US"));
    /* none said; cut short; not letters; nothing */
    CHECK(wifictry_from_ies("0004486f6d65030106", cc) == 0 && !cc[0]);
    CHECK(wifictry_from_ies("000a486f", cc) == 0);
    CHECK(wifictry_from_ies("0706303020", cc) == 0);                      /* "00 " */
    CHECK(wifictry_from_ies("", cc) == 0 && wifictry_from_ies(NULL, cc) == 0);
    CHECK(wifictry_from_ies("07015a", cc) == 0);                          /* (one byte: not a country) */
    CHECK(wifictry_from_ies("07064445200101\n", cc) == 1 && !strcmp(cc, "DE"));

    /* the vote: two votes at least and more than any other: the one joined (3), or two
     * routers that agree; never one stranger alone */
    wifictry_t t;
    wifictry_init(&t);
    CHECK(wifictry_pick(&t) == NULL);
    wifictry_vote(&t, "US", 1);
    CHECK(wifictry_pick(&t) == NULL);                                    /* (one neighbour's router: not enough) */
    wifictry_vote(&t, "CA", 1);
    CHECK(wifictry_pick(&t) == NULL);                                    /* (one each: neither) */
    wifictry_vote(&t, "US", 1);
    CHECK(wifictry_pick(&t) && !strcmp(wifictry_pick(&t), "US"));
    wifictry_init(&t);
    wifictry_vote(&t, "US", 1);
    wifictry_vote(&t, "US", 1);
    wifictry_vote(&t, "DE", 2);
    CHECK(wifictry_pick(&t) == NULL);                                    /* (a tie: neither) */
    wifictry_vote(&t, "DE", 3);                                          /* (the one joined) */
    CHECK(!strcmp(wifictry_pick(&t), "DE"));
    wifictry_init(&t);
    wifictry_vote(&t, "FR", 3);                                          /* the one joined alone is enough */
    CHECK(!strcmp(wifictry_pick(&t), "FR"));
    wifictry_vote(&t, "F", 5);
    wifictry_vote(&t, NULL, 5);
    wifictry_vote(&t, "GB", 0);
    CHECK(t.n == 1);
    for (int i = 0; i < 40; i++) {                                        /* (more countries than it keeps) */
        char c[3] = {(char)('A' + i % 26), (char)('A' + i / 26), 0};
        wifictry_vote(&t, c, 1);
    }
    CHECK(t.n == WIFICTRY_MAX && !strcmp(wifictry_pick(&t), "FR"));
    return t_result();
}
