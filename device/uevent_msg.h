/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* A kernel uevent as read from the NETLINK_KOBJECT_UEVENT socket, for
 * fathom-usbrole (usbrole.c), which runs fathom-sdcard for the card's disk:
 * "ACTION@DEVPATH", then KEY=VALUE strings, each ending in a NUL. A header
 * only (usbrole.c is built alone), with no Linux headers: tests/test_uevent.c
 * reads it on the Mac. */
#ifndef FATHOM_UEVENT_MSG_H
#define FATHOM_UEVENT_MSG_H

#include <stddef.h>
#include <string.h>

/* A KEY=VALUE string's name length (a shell variable's name: letters, digits
 * and _, not a digit first, then '='), or 0 if it isn't one (the
 * "ACTION@DEVPATH" header). The same test as busybox's uevent (endofname). */
static inline size_t uevent_name_len(const char *s)
{
    size_t i = 0;
    if (!((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z') || s[0] == '_')) return 0;
    while ((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') ||
           s[i] == '_')
        i++;
    return s[i] == '=' ? i : 0;
}

/* The value of KEY in the message (len bytes, msg[len] a NUL), or NULL */
static inline const char *uevent_get(const char *msg, size_t len, const char *key)
{
    size_t kl = strlen(key);
    for (const char *s = msg; s < msg + len; s += strlen(s) + 1)
        if (uevent_name_len(s) == kl && !strncmp(s, key, kl)) return s + kl + 1;
    return NULL;
}

/* An event for a whole disk (SUBSYSTEM=block, DEVTYPE=disk): the only ones
 * fathom-sdcard acts on (it looks at DEVPATH and ACTION itself) */
static inline int uevent_is_block_disk(const char *msg, size_t len)
{
    const char *sub = uevent_get(msg, len, "SUBSYSTEM"), *type = uevent_get(msg, len, "DEVTYPE");
    return sub && type && !strcmp(sub, "block") && !strcmp(type, "disk");
}

/* The environment fathom-sdcard is run with, as busybox's uevent gave it:
 * our own (base), then each of the message's KEY=VALUE (an entry of base by
 * a name the message sets left out). out: room for cap pointers, into base
 * and msg (keep both while it's used), the last NULL. How many were put. */
static inline int uevent_env(const char *msg, size_t len, char *const *base, char **out, int cap)
{
    int n = 0;
    for (int i = 0; base && base[i] && n < cap - 1; i++) {
        const char *eq = strchr(base[i], '=');
        if (!eq) continue;
        int set = 0;
        for (const char *s = msg; s < msg + len && !set; s += strlen(s) + 1) {
            size_t l = uevent_name_len(s);
            set = l && l == (size_t)(eq - base[i]) && !strncmp(s, base[i], l);
        }
        if (!set) out[n++] = base[i];
    }
    for (const char *s = msg; s < msg + len && n < cap - 1; s += strlen(s) + 1)
        if (uevent_name_len(s)) out[n++] = (char *)s;
    out[n] = NULL;
    return n;
}

#endif
