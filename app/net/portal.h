/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * A Wi-Fi network that needs a sign-in (a captive portal: hotels, cafés,
 * trains). Such a network lets the H2 join and gives it an address, then
 * answers every request with its own sign-in page until someone accepts its
 * terms in a web browser, which the H2 doesn't have: radio, podcasts and
 * updates just failed, with Wi-Fi showing "connected".
 *
 * After a join, one plain HTTP request to a page whose answer is known
 * (Mozilla's, the one Firefox asks for the same reason): the right answer is
 * the internet; a redirect, another page or "511" is a sign-in in the way;
 * no answer at all says nothing (no internet, or not yet).
 */
#ifndef FATHOM_PORTAL_H
#define FATHOM_PORTAL_H

#include <stddef.h>

#define PORTAL_HOST "detectportal.firefox.com"
#define PORTAL_PATH "/success.txt"
#define PORTAL_BODY "success"       /* the whole answer, a line break after it */

typedef enum {
    PORTAL_UNKNOWN,                 /* no answer, or one that tells nothing */
    PORTAL_OPEN,                    /* the internet, as it is */
    PORTAL_SIGNIN,                  /* a sign-in page in the way */
} portal_t;

/* What an HTTP answer (status line, headers, the body's start: n bytes, not
 * necessarily NUL-terminated) says. */
portal_t portal_verdict(const char *resp, size_t n);

/* Asks (blocking, timeout_ms at most for the whole of it: a worker's thread,
 * never the UI's) and says. */
portal_t portal_check(int timeout_ms);

#endif
