/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * The country the Wi-Fi networks around say they're in (their beacons'
 * country element, 802.11d), for the H2 with no time zone set: the Wi-Fi
 * chip's rules then follow where it is (fathom-wifi's country(): channels 1 to
 * 11 where routers say US, 1 to 13 elsewhere), not a guess. Many routers say
 * none: then nothing changes.
 */
#ifndef FATHOM_WIFICTRY_H
#define FATHOM_WIFICTRY_H

/* The country in a network's information elements, as wpa_supplicant's BSS
 * answer gives them (ie=, hex): its two letters into cc (with a NUL), 1; 0 if
 * it says none (or not two letters A to Z). */
int wifictry_from_ies(const char *hex, char cc[3]);

#define WIFICTRY_MAX 16
typedef struct {
    struct { char cc[3]; int votes; } c[WIFICTRY_MAX];
    int n;
} wifictry_t;

void wifictry_init(wifictry_t *t);
/* A network that says cc: `weight` votes (the one joined counts for more) */
void wifictry_vote(wifictry_t *t, const char *cc, int weight);
/* The country they say: the most votes, 2 at least and more than any other;
 * NULL if none is that clear. The network joined (3 votes) is enough by
 * itself, or two other routers that agree; a single router that isn't the one
 * joined isn't (a neighbour's saying US kept a home network on channel 12 or
 * 13 from being joined: the review's decision 1, 2026-12-01). */
const char *wifictry_pick(const wifictry_t *t);

#endif
