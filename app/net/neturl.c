/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* Addresses and names from network answers, checked (neturl.h). */
#include "net/neturl.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* The host part's start, after "http://" or "https://", or NULL */
static const char *after_scheme(const char *url)
{
    return !strncmp(url, "http://", 7) ? url + 7 : !strncmp(url, "https://", 8) ? url + 8 : NULL;
}

int net_url_ok(const char *url, size_t cap, int flags)
{
    if (!url) return 0;
    const char *h = after_scheme(url);
    if (!h || !*h || *h == '/') return 0;
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)url; *c; c++, n++)
        if (*c <= ' ' || *c == 0x7f || *c == '|') return 0;
    if (n >= cap) return 0;
    return !(flags & NET_URL_PUBLIC) || net_host_public(url, 0);
}

int net_host_public(const char *url, int dyn)
{
    const char *h = url ? after_scheme(url) : NULL;
    if (!h) return 0;
    size_t al = strcspn(h, "/?#");                   /* the authority: [login@]host[:port] */
    if (memchr(h, '@', al) || h[0] == '[') return 0; /* a login; an IPv6 number (as likely a home's as not) */
    char host[128];
    size_t hl = strcspn(h, ":/?#");
    if (hl == 0 || hl >= sizeof host) return 0;
    memcpy(host, h, hl);
    host[hl] = '\0';
    if (host[hl - 1] == '.') host[--hl] = '\0';      /* "nas.local.": the same host */
    if (hl == 0 || host[hl - 1] == '.') return 0;
    for (char *c = host; *c; c++) *c = (char)tolower((unsigned char)*c);
    const char *dot = strrchr(host, '.');
    if (!dot) return 0;                              /* "localhost", "nas": a name of the home's own */
    /* a home or office network's own names; then (dyn) a private network
     * with public names and dynamic DNS: a server at home */
    static const char *const HOME[] = {
        ".local", ".lan", ".home", ".internal", ".localdomain", ".localhost", ".home.arpa", ".test", ".invalid",
        ".corp", ".intranet", ".private", ".box", ".ip", ".router", ".gateway", ".wlan", ".mshome.net",
        ".onion", ".i2p",
        ".ts.net", ".duckdns.org", ".ddns.net", ".no-ip.org", ".no-ip.com", ".no-ip.biz", ".noip.me", ".hopto.org",
        ".zapto.org", ".sytes.net", ".dyndns.org", ".dynu.net", ".dynv6.net", ".freeddns.org", ".mooo.com",
        ".synology.me", ".myds.me", ".dscloud.me", ".myfritz.net", ".myqnapcloud.com", ".tplinkdns.com",
        ".asuscomm.com", ".selfhost.de", ".selfhost.eu", ".spdns.de", ".goip.de", ".dedyn.io"};
    enum { HOME_OWN = 20 };                          /* (the first so many: the network's own) */
    for (size_t i = 0; i < (dyn ? sizeof HOME / sizeof *HOME : (size_t)HOME_OWN); i++) {
        size_t n = strlen(HOME[i]);
        if (hl >= n && !strcmp(host + hl - n, HOME[i])) return 0;
        if (hl == n - 1 && !strcmp(host, HOME[i] + 1)) return 0;   /* ("fritz.box" has ".box"; "duckdns.org" itself) */
    }
    if (isdigit((unsigned char)dot[1])) {
        /* a number (its last part starts with a digit, as no name's does:
         * "181.fm" is a name): only four plain decimal parts will do */
        unsigned part[4];
        const char *c = host;
        for (int k = 0; k < 4; k++) {
            if (!isdigit((unsigned char)*c) || (c[0] == '0' && isdigit((unsigned char)c[1]))) return 0;   /* (no octal) */
            unsigned v = 0;
            int nd = 0;
            while (isdigit((unsigned char)*c) && nd < 4) v = v * 10 + (unsigned)(*c++ - '0'), nd++;
            if (nd > 3 || v > 255) return 0;
            if (*c != (k < 3 ? '.' : '\0')) return 0;
            c++;
            part[k] = v;
        }
        unsigned a = part[0], b = part[1];
        if (a == 10 || a == 127 || a == 0 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31) ||
            (a == 169 && b == 254) || (a == 100 && b >= 64 && b <= 127) || a >= 224)
            return 0;
    }
    return 1;
}

int net_same_host(const char *a, const char *b)
{
    const char *ha = a ? strstr(a, "://") : NULL, *hb = b ? strstr(b, "://") : NULL;
    if (!ha || !hb) return 0;
    ha += 3, hb += 3;
    size_t la = strcspn(ha, "/?#"), lb = strcspn(hb, "/?#");
    return la == lb && !strncasecmp(ha, hb, la);
}

size_t net_url_put(char *out, size_t o, size_t cap, const char *s, int plus)
{
    if (!cap) return o;
    for (const unsigned char *c = (const unsigned char *)s; *c && o + 4 < cap; c++) {
        if (isalnum(*c) || *c == '-' || *c == '.' || *c == '_' || *c == '~') out[o++] = (char)*c;
        else if (*c == ' ' && plus) out[o++] = '+';
        else o += (size_t)snprintf(out + o, cap - o, "%%%02X", *c);
    }
    out[o < cap ? o : cap - 1] = '\0';
    return o;
}

int net_name_ok(const char *s)
{
    if (!s || !*s || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++, n++)
        if (*c <= ' ' || *c == 0x7f || strchr("/\\:*?\"<>|", *c)) return 0;
    return n < NET_NAME_MAX;
}

void net_one_line(char *dst, size_t cap, const char *s)
{
    if (!cap) return;
    size_t n = 0;
    for (; s && *s && n + 1 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        dst[n++] = c < 0x20 || c == 0x7f ? ' ' : (char)c;
    }
    if (s && ((unsigned char)*s & 0xC0) == 0x80) {   /* cut inside a character: all of it goes */
        size_t k = n;
        while (k > 0 && ((unsigned char)dst[k - 1] & 0xC0) == 0x80) k--;
        if (k > 0 && (unsigned char)dst[k - 1] >= 0xC0) n = k - 1;
    }
    dst[n] = '\0';
}
