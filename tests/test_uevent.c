/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* The kernel's uevents as fathom-usbrole reads them (device/uevent_msg.h):
 * only the card's disk events run fathom-sdcard, with the environment
 * busybox's uevent gave it (its own, then the event's fields). */
#include <stdio.h>
#include <string.h>

#include "uevent_msg.h"
#include "test_util.h"

/* A message as the kernel sends it: the strings, each ending in a NUL */
static size_t msg(char *out, size_t cap, const char *const *parts)
{
    size_t n = 0;
    for (int i = 0; parts[i]; i++) {
        size_t l = strlen(parts[i]) + 1;
        if (n + l >= cap) break;
        memcpy(out + n, parts[i], l);
        n += l;
    }
    out[n] = '\0';
    return n;
}

static int has(char **env, const char *kv)
{
    for (int i = 0; env[i]; i++)
        if (!strcmp(env[i], kv)) return 1;
    return 0;
}

int main(void)
{
    char m[2048];
    static const char *const card_add[] = {
        "add@/devices/platform/ahb2/13450000.mmc/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0",
        "ACTION=add", "DEVPATH=/devices/platform/ahb2/13450000.mmc/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0",
        "SUBSYSTEM=block", "MAJOR=179", "MINOR=0", "DEVNAME=mmcblk0", "DEVTYPE=disk", "DISKSEQ=3",
        "SEQNUM=1234", NULL};
    static const char *const part_add[] = {
        "add@/devices/platform/ahb2/13450000.mmc/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0/mmcblk0p1",
        "ACTION=add", "DEVPATH=/devices/.../mmcblk0/mmcblk0p1", "SUBSYSTEM=block", "DEVNAME=mmcblk0p1",
        "DEVTYPE=partition", "PARTN=1", "SEQNUM=1235", NULL};
    static const char *const net_add[] = {
        "add@/devices/virtual/net/wlan0", "ACTION=add", "DEVPATH=/devices/virtual/net/wlan0",
        "SUBSYSTEM=net", "INTERFACE=wlan0", "IFINDEX=3", "DEVTYPE=wlan", "SEQNUM=1300", NULL};
    static const char *const odd[] = {
        "remove@/x", "ACTION=remove", "SUBSYSTEM=blockx", "DEVTYPE=disk", "9X=1", "=y", NULL};

    size_t n = msg(m, sizeof m, card_add);
    CHECK(uevent_is_block_disk(m, n));
    CHECK_STR(uevent_get(m, n, "DEVNAME"), "mmcblk0");
    CHECK_STR(uevent_get(m, n, "ACTION"), "add");
    CHECK(uevent_get(m, n, "DEV") == NULL);            /* (a name's prefix is not the name) */
    CHECK(uevent_get(m, n, "add@/devices") == NULL);

    /* not the disk: a partition, the network, a near miss */
    n = msg(m, sizeof m, part_add);
    CHECK(!uevent_is_block_disk(m, n));
    n = msg(m, sizeof m, net_add);
    CHECK(!uevent_is_block_disk(m, n));
    n = msg(m, sizeof m, odd);
    CHECK(!uevent_is_block_disk(m, n));
    CHECK(uevent_get(m, n, "9X") == NULL);
    /* empty or only the header: none */
    CHECK(!uevent_is_block_disk("", 0));
    CHECK(!uevent_is_block_disk("add@/x", 6));

    /* the environment: ours, then the event's; ours by a name the event sets left out */
    n = msg(m, sizeof m, card_add);
    char *base[] = {"PATH=/sbin:/usr/sbin:/bin:/usr/bin", "HOME=/", "ACTION=stale", "TERM=linux", "junk", NULL};
    char *env[64];
    int k = uevent_env(m, n, base, env, 64);
    CHECK(k == 3 + 9);
    CHECK(env[k] == NULL);
    CHECK(has(env, "PATH=/sbin:/usr/sbin:/bin:/usr/bin") && has(env, "HOME=/") && has(env, "TERM=linux"));
    CHECK(!has(env, "ACTION=stale") && has(env, "ACTION=add"));
    CHECK(has(env, "SUBSYSTEM=block") && has(env, "DEVTYPE=disk") && has(env, "DEVNAME=mmcblk0") &&
          has(env, "SEQNUM=1234"));
    for (int i = 0; env[i]; i++) CHECK(strchr(env[i], '@') == NULL);   /* (not the header) */
    /* no room: cut short, still ending in NULL */
    k = uevent_env(m, n, base, env, 4);
    CHECK(k == 3 && env[3] == NULL);
    /* no environment of our own */
    k = uevent_env(m, n, NULL, env, 64);
    CHECK(k == 9 && !strcmp(env[0], "ACTION=add"));

    return t_result();
}
