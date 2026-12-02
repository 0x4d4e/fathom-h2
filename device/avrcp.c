/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * fathom-avrcp: the player as Bluetooth headphones see it (AVRCP target).
 *
 * Without a media player registered with BlueZ, headphones learn nothing about
 * what's playing, and some (AirPods) then send only "play", whatever the
 * gesture. This registers one (org.bluez.Media1.RegisterPlayer, MPRIS-style
 * properties): its state, track and position come from the player's
 * /tmp/fathom-now (written while Bluetooth is on, main.c), and the commands
 * BlueZ calls on it (Play, Pause, Next, ...) go to the player as keys on a
 * uinput device whose name ends in " (AVRCP)", like BlueZ's own (input.c).
 *
 * Started and stopped by fathom-bt, with the card's libdbus.
 *
 * It also asks headphones that speak Apple's accessory protocol (AirPods,
 * Beats) which buds are in an ear and how charged they are: when the player
 * names the headphones it plays to ("headphones ADDR" in /tmp/fathom-now), a
 * link to them (L2CAP, PSM 0x1001), the protocol's handshake, then what they
 * send, decoded by core/pods.c and written to /tmp/fathom-pods for the player.
 * Other headphones refuse the link at once and aren't asked again. Bose
 * headphones (by their maker's number in BlueZ's Modalias) are asked for
 * their battery instead, over their app's channel (BMAP, RFCOMM), now and then.
 *
 * `fathom-avrcp pcm-open PCM` is a second, one-shot job for the player (out_bt.c),
 * which has no D-Bus of its own: it opens a bluez-alsa PCM (org.bluealsa.PCM1.Open)
 * and passes its two descriptors, the audio FIFO and the control socket (Pause,
 * Resume, Drop, Drain), back over the socket it was given as descriptor 3.
 */
#include <dbus/dbus.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "core/clock.h"
#include "core/pods.h"

#define NOW_FILE "/tmp/fathom-now"
#define OBJ      "/org/fathom/player"
#define MPRIS    "org.mpris.MediaPlayer2.Player"
#define PROPS    "org.freedesktop.DBus.Properties"

typedef struct {
    char status[12];             /* Playing, Paused, Stopped */
    long long id;
    unsigned len_ms, pos_ms;
    char title[256], artist[256], album[256];
} now_t;

static int ui_fd = -1;
static now_t cur;                /* as last told to BlueZ */
static uint32_t cur_at;          /* when (ms) */

/* ---- commands to the player: a small keyboard ---- */

static int uinput_open(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    static const int keys[] = {KEY_PLAY, KEY_PAUSECD, KEY_PLAYPAUSE, KEY_STOPCD, KEY_NEXTSONG, KEY_PREVIOUSSONG};
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) ioctl(fd, UI_SET_KEYBIT, keys[i]);
    struct uinput_setup us;
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    snprintf(us.name, sizeof us.name, "Fathom player (AVRCP)");
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void emit(int type, int code, int value)
{
    struct input_event ie;
    memset(&ie, 0, sizeof ie);
    ie.type = (unsigned short)type;
    ie.code = (unsigned short)code;
    ie.value = value;
    if (write(ui_fd, &ie, sizeof ie) < 0) perror("fathom-avrcp: uinput");
}

static void key(int code)
{
    emit(EV_KEY, code, 1);
    emit(EV_SYN, SYN_REPORT, 0);
    emit(EV_KEY, code, 0);
    emit(EV_SYN, SYN_REPORT, 0);
}

/* ---- the player's state ---- */

/* The length of the valid UTF-8 sequence at s (n bytes left), 0 if there's
 * none: no overlong forms, surrogates or code points past U+10FFFF, as
 * libdbus checks. */
static size_t utf8_seq(const unsigned char *s, size_t n)
{
    unsigned c = s[0];
    if (c < 0x80) return 1;
    size_t len = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!len || n < len) return 0;
    unsigned lo = c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80;   /* (overlong) */
    unsigned hi = c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;   /* (surrogates, past U+10FFFF) */
    if (s[1] < lo || s[1] > hi) return 0;
    for (size_t i = 2; i < len; i++)
        if ((s[i] & 0xc0) != 0x80) return 0;
    return len;
}

/* s (cap bytes) made valid UTF-8, in place. libdbus aborts the program on a
 * string that isn't, and the player's title can be anything a radio sends
 * (Latin-1 is common), or cut in the middle of a character: a byte that
 * starts no valid sequence is taken as Latin-1, an incomplete one at the
 * end is left out, and what doesn't fit is cut between characters. */
static void utf8_fix(char *s, size_t cap)
{
    size_t n = strlen(s), i = 0, k;
    while (i < n && (k = utf8_seq((const unsigned char *)s + i, n - i))) i += k;
    if (i == n) return;                          /* (nearly always: nothing to do) */
    char out[sizeof ((now_t *)0)->title];
    size_t o = 0;
    if (cap > sizeof out) cap = sizeof out;
    memcpy(out, s, i);
    o = i;
    while (i < n) {
        const unsigned char *p = (const unsigned char *)s + i;
        if ((k = utf8_seq(p, n - i))) {
            if (o + k >= cap) break;
            memcpy(out + o, p, k);
            o += k;
            i += k;
            continue;
        }
        if (n + 1 == cap && *p >= 0xc2 && *p <= 0xf4 && n - i < 4) {   /* cut short by the buffer's end? */
            size_t j = 1;
            while (i + j < n && (p[j] & 0xc0) == 0x80) j++;
            if (i + j == n) break;
        }
        if (o + 2 >= cap) break;                 /* Latin-1: U+0080..U+00FF in two bytes */
        out[o++] = (char)(0xc0 | *p >> 6);
        out[o++] = (char)(0x80 | (*p & 0x3f));
        i++;
    }
    memcpy(s, out, o);
    s[o] = '\0';
}

static void read_now(now_t *n)
{
    memset(n, 0, sizeof *n);
    snprintf(n->status, sizeof n->status, "Stopped");
    FILE *f = fopen(NOW_FILE, "re");
    if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        char *v = strchr(line, ' ');
        if (!v) continue;
        *v++ = '\0';
        if (!strcmp(line, "status")) snprintf(n->status, sizeof n->status, "%s", v);
        else if (!strcmp(line, "id")) n->id = atoll(v);
        else if (!strcmp(line, "len")) n->len_ms = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(line, "pos")) n->pos_ms = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(line, "title")) snprintf(n->title, sizeof n->title, "%s", v);
        else if (!strcmp(line, "artist")) snprintf(n->artist, sizeof n->artist, "%s", v);
        else if (!strcmp(line, "album")) snprintf(n->album, sizeof n->album, "%s", v);
    }
    fclose(f);
    utf8_fix(n->status, sizeof n->status);
    utf8_fix(n->title, sizeof n->title);
    utf8_fix(n->artist, sizeof n->artist);
    utf8_fix(n->album, sizeof n->album);
}

/* ---- MPRIS-style properties ---- */

static void entry_open(DBusMessageIter *dict, DBusMessageIter *e, DBusMessageIter *var, const char *k, const char *sig)
{
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, e);
    dbus_message_iter_append_basic(e, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(e, DBUS_TYPE_VARIANT, sig, var);
}

static void entry_close(DBusMessageIter *dict, DBusMessageIter *e, DBusMessageIter *var)
{
    dbus_message_iter_close_container(e, var);
    dbus_message_iter_close_container(dict, e);
}

static void put_str(DBusMessageIter *dict, const char *k, const char *v)
{
    DBusMessageIter e, var;
    entry_open(dict, &e, &var, k, "s");
    dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
    entry_close(dict, &e, &var);
}

static void put_bool(DBusMessageIter *dict, const char *k, int v)
{
    DBusMessageIter e, var;
    dbus_bool_t b = v ? TRUE : FALSE;
    entry_open(dict, &e, &var, k, "b");
    dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &b);
    entry_close(dict, &e, &var);
}

static void put_i64(DBusMessageIter *dict, const char *k, int64_t v)
{
    DBusMessageIter e, var;
    dbus_int64_t x = v;
    entry_open(dict, &e, &var, k, "x");
    dbus_message_iter_append_basic(&var, DBUS_TYPE_INT64, &x);
    entry_close(dict, &e, &var);
}

static void put_metadata(DBusMessageIter *dict, const now_t *n)
{
    DBusMessageIter e, var, md, arr;
    entry_open(dict, &e, &var, "Metadata", "a{sv}");
    dbus_message_iter_open_container(&var, DBUS_TYPE_ARRAY, "{sv}", &md);
    char path[64];
    snprintf(path, sizeof path, "/org/fathom/track/%lld", n->id > 0 ? n->id : 0);
    const char *p = path, *k = "mpris:trackid";
    {
        DBusMessageIter e2, v2;
        entry_open(&md, &e2, &v2, k, "o");
        dbus_message_iter_append_basic(&v2, DBUS_TYPE_OBJECT_PATH, &p);
        entry_close(&md, &e2, &v2);
    }
    put_str(&md, "xesam:title", n->title);
    put_str(&md, "xesam:album", n->album);
    {
        DBusMessageIter e2, v2;
        const char *a = n->artist;
        entry_open(&md, &e2, &v2, "xesam:artist", "as");
        dbus_message_iter_open_container(&v2, DBUS_TYPE_ARRAY, "s", &arr);
        dbus_message_iter_append_basic(&arr, DBUS_TYPE_STRING, &a);
        dbus_message_iter_close_container(&v2, &arr);
        entry_close(&md, &e2, &v2);
    }
    put_i64(&md, "mpris:length", (int64_t)n->len_ms * 1000);
    dbus_message_iter_close_container(&var, &md);
    entry_close(dict, &e, &var);
}

enum { P_STATUS = 1, P_META = 2, P_POS = 4, P_CAPS = 8, P_ALL = 15 };

static void put_props(DBusMessageIter *it, const now_t *n, int which)
{
    DBusMessageIter dict;
    dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    if (which & P_CAPS) {
        put_str(&dict, "Identity", "Fathom");
        put_bool(&dict, "CanControl", 1);
        put_bool(&dict, "CanPlay", 1);
        put_bool(&dict, "CanPause", 1);
        put_bool(&dict, "CanGoNext", 1);
        put_bool(&dict, "CanGoPrevious", 1);
    }
    if (which & P_STATUS) put_str(&dict, "PlaybackStatus", n->status);
    if (which & P_META) put_metadata(&dict, n);
    if (which & P_POS) put_i64(&dict, "Position", (int64_t)n->pos_ms * 1000);
    dbus_message_iter_close_container(it, &dict);
}

/* ---- D-Bus ---- */

static DBusHandlerResult on_message(DBusConnection *c, DBusMessage *m, void *data)
{
    (void)data;
    static const struct { const char *method; int key; } cmds[] = {
        {"Play", KEY_PLAY}, {"Pause", KEY_PAUSECD}, {"PlayPause", KEY_PLAYPAUSE},
        {"Stop", KEY_STOPCD}, {"Next", KEY_NEXTSONG}, {"Previous", KEY_PREVIOUSSONG},
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        if (!dbus_message_is_method_call(m, MPRIS, cmds[i].method)) continue;
        fprintf(stderr, "fathom-avrcp: %s\n", cmds[i].method);
        key(cmds[i].key);
        if (!dbus_message_get_no_reply(m)) {
            DBusMessage *r = dbus_message_new_method_return(m);
            dbus_connection_send(c, r, NULL);
            dbus_message_unref(r);
        }
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (dbus_message_is_method_call(m, PROPS, "GetAll")) {
        DBusMessage *r = dbus_message_new_method_return(m);
        DBusMessageIter it;
        dbus_message_iter_init_append(r, &it);
        put_props(&it, &cur, P_ALL);
        dbus_connection_send(c, r, NULL);
        dbus_message_unref(r);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static int register_player(DBusConnection *c)
{
    DBusMessage *m = dbus_message_new_method_call("org.bluez", "/org/bluez/hci0", "org.bluez.Media1", "RegisterPlayer");
    DBusMessageIter it;
    const char *obj = OBJ;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &obj);
    put_props(&it, &cur, P_ALL);
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(c, m, 5000, &err);
    dbus_message_unref(m);
    if (!r) {
        static char last[200];
        if (strcmp(last, err.message ? err.message : "")) {   /* say each new reason once */
            snprintf(last, sizeof last, "%s", err.message ? err.message : "");
            fprintf(stderr, "fathom-avrcp: not registered yet: %s\n", last);
        }
        dbus_error_free(&err);
        return 0;
    }
    dbus_message_unref(r);
    fprintf(stderr, "fathom-avrcp: registered with BlueZ\n");
    return 1;
}

static void changed(DBusConnection *c, int which)
{
    DBusMessage *s = dbus_message_new_signal(OBJ, PROPS, "PropertiesChanged");
    DBusMessageIter it, inv;
    const char *iface = MPRIS;
    dbus_message_iter_init_append(s, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &iface);
    put_props(&it, &cur, which);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &inv);
    dbus_message_iter_close_container(&it, &inv);
    dbus_connection_send(c, s, NULL);
    dbus_message_unref(s);
}

/* ---- Headphones' own channels: AirPods' ears and battery (Apple's accessory
 * link), Bose's battery (their app's channel, BMAP) ---- */

#define AF_BT 31                                 /* (AF_BLUETOOTH: no BlueZ headers needed for this) */
#define BTPROTO_L2CAP 0
#define BTPROTO_RFCOMM 3
struct l2addr {
    sa_family_t family;
    unsigned short psm;
    uint8_t bdaddr[6];
    unsigned short cid;
    uint8_t type;
};
struct rcaddr {
    sa_family_t family;
    uint8_t bdaddr[6];
    uint8_t channel;
};
#define RFCOMM_KO "/mnt/sd/fathom/wifi/modules/rfcomm.ko"
#define BOSE_EVERY_MS 300000u                    /* the battery asked again, every 5 minutes */

enum { KIND_NONE, KIND_APPLE, KIND_BOSE };
static const uint8_t BOSE_CHANNELS[] = {2, 8, 9};   /* (where bosectl found BMAP: 2 on the newer models) */

static DBusConnection *bus;
static struct {
    int fd;                      /* the link, or -1 */
    int kind;                    /* KIND_*: by the headphones' maker */
    int connected, hello;        /* connect() done; the link answered (the handshake, or Bose's first reply) */
    char addr[18];               /* the headphones it's for ("" none) */
    char refused[18];            /* headphones that don't speak it: not asked again */
    int tries;                   /* links lost or not made for these headphones (3: given up) */
    int chan;                    /* Bose: the channel tried (BOSE_CHANNELS' index) */
    uint32_t retry_at, asked_at, ask_at;
    uint8_t buf[512];            /* Bose: what came in, not yet a whole frame */
    size_t have;
    pods_t p;
} P = {.fd = -1};

/* The headphones the player plays to, from its /tmp/fathom-now: "" none. */
static void read_headphones(char *out, size_t cap)
{
    out[0] = '\0';
    FILE *f = fopen(NOW_FILE, "re");
    if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "headphones ", 11)) {
            line[strcspn(line, "\n")] = '\0';
            snprintf(out, cap, "%.17s", line + 11);
        }
    fclose(f);
}

/* Their maker, from BlueZ's Modalias ("bluetooth:v004Cp...": Apple 004C,
 * Bose 009E): KIND_APPLE also when it isn't known (asking costs a refusal). */
static int headphones_kind(const char *addr)
{
    char path[64];
    snprintf(path, sizeof path, "/org/bluez/hci0/dev_%s", addr);
    for (char *c = path; *c; c++) if (*c == ':') *c = '_';
    DBusMessage *m = dbus_message_new_method_call("org.bluez", path, PROPS, "Get");
    const char *iface = "org.bluez.Device1", *prop = "Modalias";
    dbus_message_append_args(m, DBUS_TYPE_STRING, &iface, DBUS_TYPE_STRING, &prop, DBUS_TYPE_INVALID);
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(bus, m, 2000, &err);
    dbus_message_unref(m);
    if (!r) { dbus_error_free(&err); return KIND_APPLE; }
    int kind = KIND_APPLE;
    DBusMessageIter it, v;
    const char *ma = NULL;
    if (dbus_message_iter_init(r, &it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&it, &v);
        if (dbus_message_iter_get_arg_type(&v) == DBUS_TYPE_STRING) dbus_message_iter_get_basic(&v, &ma);
    }
    if (ma && !strncmp(ma, "bluetooth:v", 11)) {
        unsigned vendor = (unsigned)strtoul(ma + 11, NULL, 16);
        kind = vendor == 0x004c ? KIND_APPLE : vendor == 0x009e ? KIND_BOSE : KIND_NONE;
    }
    dbus_message_unref(r);
    return kind;
}

static void pods_publish(void)
{
    char buf[160];
    pods_format(&P.p, buf, sizeof buf);
    FILE *f = fopen(PODS_FILE ".new", "we");
    if (!f) return;
    fputs(buf, f);
    if (fclose(f) == 0) rename(PODS_FILE ".new", PODS_FILE);
}

static void pods_close(void)
{
    if (P.fd >= 0) close(P.fd);
    P.fd = -1;
    P.connected = P.hello = 0;
    P.have = 0;
    unlink(PODS_FILE);
}

static void pods_failed(uint32_t t)
{
    pods_close();
    P.tries++;
    P.retry_at = t + 5000;
}

/* Not spoken (or not on any of Bose's channels): these headphones aren't asked again. */
static void pods_refused(void)
{
    pods_close();
    snprintf(P.refused, sizeof P.refused, "%s", P.addr);
    fprintf(stderr, "fathom-avrcp: these headphones don't report their %s\n", P.kind == KIND_BOSE ? "battery" : "ears or battery");
}

static void pods_open(uint32_t t)
{
    unsigned a[6];
    if (sscanf(P.addr, "%x:%x:%x:%x:%x:%x", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6) { P.tries = 3; return; }
    int fd, r;
    if (P.kind == KIND_BOSE) {
        fd = socket(AF_BT, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, BTPROTO_RFCOMM);
        if (fd < 0) {                            /* RFCOMM is a module of its own, loaded for this */
            int ko = open(RFCOMM_KO, O_RDONLY | O_CLOEXEC);
            if (ko >= 0) {
                if (syscall(SYS_finit_module, ko, "", 0) < 0 && errno != EEXIST)
                    fprintf(stderr, "fathom-avrcp: can't load rfcomm: %s\n", strerror(errno));
                close(ko);
            }
            fd = socket(AF_BT, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, BTPROTO_RFCOMM);
        }
        if (fd < 0) { P.tries = 3; return; }
        struct rcaddr sa;
        memset(&sa, 0, sizeof sa);
        sa.family = AF_BT;
        sa.channel = BOSE_CHANNELS[P.chan];
        for (int i = 0; i < 6; i++) sa.bdaddr[i] = (uint8_t)a[5 - i];
        r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    } else {
        fd = socket(AF_BT, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, BTPROTO_L2CAP);
        if (fd < 0) { P.tries = 3; return; }
        struct l2addr sa;
        memset(&sa, 0, sizeof sa);
        sa.family = AF_BT;
        sa.psm = 0x1001;                         /* (little-endian, as the H2 is) */
        for (int i = 0; i < 6; i++) sa.bdaddr[i] = (uint8_t)a[5 - i];
        r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    }
    if (r < 0 && errno != EINPROGRESS) {
        close(fd);
        P.tries++;
        P.retry_at = t + 5000;
        return;
    }
    P.fd = fd;
    P.connected = P.hello = 0;
    P.have = 0;
    pods_init(&P.p);
}

/* The headphones played to now (hp) and the time: the link opened, closed or
 * tried again (every 5 s, three times) as they come and go. */
static void pods_follow(const char *hp, uint32_t t)
{
    if (strcmp(hp, P.addr)) {
        pods_close();
        snprintf(P.addr, sizeof P.addr, "%s", hp);
        P.tries = P.chan = 0;
        P.retry_at = t;
        P.kind = hp[0] && strcmp(hp, P.refused) ? headphones_kind(hp) : KIND_NONE;
    }
    if (P.addr[0] && P.kind != KIND_NONE && P.fd < 0 && strcmp(P.addr, P.refused) && P.tries < 3 &&
        (int32_t)(t - P.retry_at) >= 0)
        pods_open(t);
    if (P.kind == KIND_BOSE && P.connected) {
        if (!P.hello && t - P.asked_at > 5000) {  /* the channel took the link, but says nothing: the next */
            pods_close();
            if (++P.chan >= (int)sizeof BOSE_CHANNELS) pods_refused();
            P.retry_at = t;
        } else if (P.hello && (int32_t)(t - P.ask_at) >= 0) {
            if (write(P.fd, PODS_BMAP_BATTERY, sizeof PODS_BMAP_BATTERY) < 0) pods_failed(t);
            P.ask_at = t + BOSE_EVERY_MS;
        }
    }
}

/* How long poll may wait for the next thing to do: -1 nothing due. */
static int pods_wait(uint32_t t)
{
    int32_t left = -1;
    if (P.addr[0] && P.kind != KIND_NONE && P.fd < 0 && strcmp(P.addr, P.refused) && P.tries < 3)
        left = (int32_t)(P.retry_at - t);
    else if (P.kind == KIND_BOSE && P.connected)
        left = !P.hello ? (int32_t)(P.asked_at + 5001 - t) : (int32_t)(P.ask_at - t);
    else return -1;
    return left < 0 ? 0 : left;
}

static void pods_event(short revents, uint32_t t)
{
    if (!P.connected) {
        int err = 0;
        socklen_t len = sizeof err;
        if (getsockopt(P.fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0) err = errno;
        if (!err && !(revents & (POLLERR | POLLHUP))) {
            P.connected = 1;
            P.asked_at = t;
            if (P.kind == KIND_BOSE) { if (write(P.fd, PODS_BMAP_BATTERY, sizeof PODS_BMAP_BATTERY) < 0) err = errno; }
            else if (write(P.fd, PODS_HELLO, sizeof PODS_HELLO) < 0) err = errno;
        }
        if (!err && P.connected) return;
        if (P.kind == KIND_BOSE && (err == ECONNREFUSED || err == EBUSY || err == EHOSTUNREACH)) {   /* the next channel */
            pods_close();
            if (++P.chan >= (int)sizeof BOSE_CHANNELS) pods_refused();
            P.retry_at = t;
            return;
        }
        if (err == ECONNREFUSED || err == EPROTONOSUPPORT || err == EOPNOTSUPP) { pods_refused(); return; }
        pods_failed(t);
        return;
    }
    if (P.kind == KIND_BOSE) {                   /* a stream: whole frames out of it */
        ssize_t n = read(P.fd, P.buf + P.have, sizeof P.buf - P.have);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0) { pods_failed(t); return; }
        P.have += (size_t)n;
        int got = 0;
        size_t f;
        while ((f = pods_bmap_frame(P.buf, P.have)) > 0) {
            got |= pods_bmap_packet(&P.p, P.buf, f);
            memmove(P.buf, P.buf + f, P.have - f);
            P.have -= f;
        }
        if (P.have == sizeof P.buf) P.have = 0;  /* (not frames: dropped) */
        if (got && !P.hello) {
            P.hello = 1;
            P.tries = 0;
            P.ask_at = t + BOSE_EVERY_MS;
            fprintf(stderr, "fathom-avrcp: the headphones report their battery (channel %d)\n", BOSE_CHANNELS[P.chan]);
        }
        if (got) pods_publish();
        return;
    }
    uint8_t b[1024];
    ssize_t n = read(P.fd, b, sizeof b);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n <= 0) { pods_failed(t); return; }   /* gone (the headphones off, or out of range) */
    int got = pods_packet(&P.p, b, (size_t)n);
    if ((got & PODS_GOT_HELLO) && !P.hello) {
        P.hello = 1;
        P.tries = 0;
        if (write(P.fd, PODS_NOTIFY, sizeof PODS_NOTIFY) < 0) { pods_close(); return; }
        fprintf(stderr, "fathom-avrcp: the headphones report their ears and battery\n");
    }
    if (got & (PODS_GOT_EAR | PODS_GOT_BATTERY)) pods_publish();
}

/* pcm-open: the PCM's FIFO and control socket to descriptor 3 (SCM_RIGHTS). */
static int pcm_open(const char *path)
{
    DBusError err;
    dbus_error_init(&err);
    DBusConnection *c = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
    if (!c) { fprintf(stderr, "fathom-avrcp: %s\n", err.message); return 1; }
    DBusMessage *m = dbus_message_new_method_call("org.bluealsa", path, "org.bluealsa.PCM1", "Open");
    DBusMessage *r = dbus_connection_send_with_reply_and_block(c, m, 5000, &err);
    dbus_message_unref(m);
    int fds[2] = {-1, -1};
    if (!r || !dbus_message_get_args(r, &err, DBUS_TYPE_UNIX_FD, &fds[0], DBUS_TYPE_UNIX_FD, &fds[1],
                                     DBUS_TYPE_INVALID)) {
        fprintf(stderr, "fathom-avrcp: can't open %s: %s\n", path, err.message ? err.message : "?");
        return 1;
    }
    dbus_message_unref(r);
    char byte = 'P';
    struct iovec iov = {.iov_base = &byte, .iov_len = 1};
    union { struct cmsghdr h; char buf[CMSG_SPACE(sizeof fds)]; } u;
    memset(&u, 0, sizeof u);
    struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = u.buf, .msg_controllen = sizeof u.buf};
    struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
    h->cmsg_level = SOL_SOCKET;
    h->cmsg_type = SCM_RIGHTS;
    h->cmsg_len = CMSG_LEN(sizeof fds);
    memcpy(CMSG_DATA(h), fds, sizeof fds);
    if (sendmsg(3, &msg, 0) != 1) { perror("fathom-avrcp: sendmsg"); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "pcm-open")) return pcm_open(argv[2]);
    ui_fd = uinput_open();
    if (ui_fd < 0) { perror("fathom-avrcp: /dev/uinput"); return 1; }
    DBusError err;
    dbus_error_init(&err);
    DBusConnection *c = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (!c) { fprintf(stderr, "fathom-avrcp: %s\n", err.message); return 1; }
    bus = c;
    static const DBusObjectPathVTable vt = {.message_function = on_message};
    dbus_connection_register_object_path(c, OBJ, &vt, NULL);

    /* The player's state is looked at when it's renamed into place (or goes),
     * not polled: no wakeups while nothing plays. Without inotify, twice a
     * second as before. */
    int in = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (in >= 0 && inotify_add_watch(in, "/tmp", IN_MOVED_TO | IN_DELETE) < 0) { close(in); in = -1; }
    int dfd = -1;
    dbus_connection_get_unix_fd(c, &dfd);

    read_now(&cur);
    cur_at = clock_ms32();
    unlink(PODS_FILE);                           /* (an earlier run's) */
    char hp[18];
    read_headphones(hp, sizeof hp);
    int registered = 0;
    uint32_t tried = 0;
    for (;;) {
        while (dbus_connection_dispatch(c) == DBUS_DISPATCH_DATA_REMAINS) {}
        dbus_connection_flush(c);
        if (!dbus_connection_get_is_connected(c)) break;
        pods_follow(hp, clock_ms32());
        struct pollfd p[3] = {{.fd = dfd, .events = POLLIN}, {.fd = in, .events = POLLIN},
                              {.fd = P.fd, .events = P.connected ? POLLIN : POLLOUT}};
        int wait = !registered ? (tried ? 2000 : 0) : in < 0 ? 500 : -1;
        int pw = pods_wait(clock_ms32());
        if (pw >= 0 && (wait < 0 || pw < wait)) wait = pw;
        int r = poll(p, 3, wait);                /* (a descriptor of -1 is left out by poll) */
        if (r < 0 && errno != EINTR) break;
        if (r > 0 && p[0].revents && !dbus_connection_read_write(c, 0)) break;
        if (r > 0 && P.fd >= 0 && p[2].fd == P.fd && p[2].revents) pods_event(p[2].revents, clock_ms32());
        int look = in < 0;
        if (r > 0 && in >= 0 && p[1].revents) {
            char ev[1024] __attribute__((aligned(__alignof__(struct inotify_event))));
            ssize_t len;
            while ((len = read(in, ev, sizeof ev)) > 0)
                for (char *e = ev; e < ev + len; e += sizeof(struct inotify_event) + ((struct inotify_event *)e)->len) {
                    const struct inotify_event *ie = (const struct inotify_event *)e;
                    if (ie->len && !strcmp(ie->name, NOW_FILE + 5)) look = 1;   /* (past "/tmp/") */
                }
        }
        if (look) read_headphones(hp, sizeof hp);
        uint32_t t = clock_ms32();
        if (!registered) {
            if (t - tried >= 2000 || !tried) { tried = t; registered = register_player(c); }
            if (!registered) { read_now(&cur); cur_at = t; continue; }
        }
        if (!look) continue;
        now_t n;
        read_now(&n);
        int which = 0;
        if (strcmp(n.status, cur.status)) which |= P_STATUS;
        if (n.id != cur.id || strcmp(n.title, cur.title)) which |= P_META | P_POS;
        /* a seek: the position isn't where playing on from the last one puts it */
        int64_t expect = (int64_t)cur.pos_ms + (!strcmp(cur.status, "Playing") ? (int64_t)(t - cur_at) : 0);
        if (llabs((int64_t)n.pos_ms - expect) > 2000) which |= P_POS;
        if (!which) continue;
        cur = n;
        cur_at = t;
        changed(c, which);
    }
    return 0;
}
