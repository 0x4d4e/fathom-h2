/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * Why joining a Wi-Fi network failed, from what wpa_supplicant tells a
 * listener on its control socket while it tries ("<3>CTRL-EVENT-ASSOC-REJECT
 * bssid=... status_code=17", "Trying to associate with ... freq=2472 MHz"):
 * each line folded in, the most telling reason kept, and the channel it tried.
 */
#ifndef FATHOM_WIFIWHY_H
#define FATHOM_WIFIWHY_H

typedef enum {
    WIFIWHY_NONE,          /* nothing said */
    WIFIWHY_NOT_FOUND,     /* not heard in the scan: out of range */
    WIFIWHY_NO_ANSWER,     /* heard, but it didn't answer the H2 (too far, or a channel the H2 can't use) */
    WIFIWHY_REFUSED,       /* it said no (code) */
    WIFIWHY_SECURITY,      /* it said no to the H2's security (code): WPA3 only, an unusual cipher */
    WIFIWHY_FULL,          /* it said no: too many devices on it */
    WIFIWHY_WRONG_KEY,     /* the password */
} wifiwhy_t;

typedef struct {
    wifiwhy_t why;
    int code;              /* the network's status code (REFUSED, SECURITY, FULL), else 0 */
    int channel;           /* the channel it tried (0: not known) */
} wifiwhy_info_t;

void wifiwhy_init(wifiwhy_info_t *w);
/* One message from the control socket ("<N>" first, or not) */
void wifiwhy_line(wifiwhy_info_t *w, const char *line);
/* The channel of a frequency in MHz (2412: 1 ... 2484: 14; 5 GHz too), 0 if none */
int wifiwhy_channel(int mhz);

#endif
