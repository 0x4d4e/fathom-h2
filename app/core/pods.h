/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * AirPods (and the headphones that speak Apple's accessory protocol): which
 * buds are in an ear, and the battery of each bud and the case. Bose
 * headphones (their app's protocol, BMAP): the battery.
 *
 * fathom-avrcp opens the protocol's link (L2CAP, PSM 0x1001) when headphones
 * connect, decodes what they send (pods_packet) and writes the state to
 * /tmp/fathom-pods (pods_format); the player reads it (pods_parse), pauses
 * when a bud comes out and plays again when it goes back in (pods_ear_step),
 * and shows the battery (pods_battery_text). The packets are as LibrePods
 * documents them (github.com/librepods-org/librepods, its "AAP Definitions" notes).
 * The headphones' metadata packet (names and serial numbers) is never kept.
 * Bose's is as bosectl documents it (github.com/aaronsb/bosectl, NOTES.md):
 * a GET of [2.2], the battery, on an RFCOMM channel (2 on their newer models).
 */
#ifndef FATHOM_PODS_H
#define FATHOM_PODS_H

#include <stddef.h>
#include <stdint.h>

#define PODS_FILE "/tmp/fathom-pods"

enum { PODS_IN_EAR = 0, PODS_OUT = 1, PODS_IN_CASE = 2, PODS_UNKNOWN = -1 };
enum { PODS_LEFT, PODS_RIGHT, PODS_CASE, PODS_ONE };   /* (PODS_ONE: headphones with one battery) */

typedef struct {
    int ear[2];          /* the primary bud's and the other's: PODS_IN_EAR, PODS_OUT, PODS_IN_CASE or PODS_UNKNOWN */
    int level[4];        /* left, right, case, one: percent, or -1 unknown */
    int charging[4];
} pods_t;

void pods_init(pods_t *p);

/* The protocol's first two packets, to send once connected: the handshake,
 * then (once it's answered: pods_packet's PODS_GOT_HELLO) the ask for
 * notifications. */
extern const uint8_t PODS_HELLO[16];
extern const uint8_t PODS_NOTIFY[10];

/* One packet from the headphones: what it changed in p (PODS_GOT_*, 0 for
 * anything else). The case's level stays as last known when it's not
 * reported (the buds out of it): it's only told while a bud is inside. */
enum { PODS_GOT_HELLO = 1, PODS_GOT_EAR = 2, PODS_GOT_BATTERY = 4 };
int pods_packet(pods_t *p, const uint8_t *b, size_t n);

/* Bose (BMAP): the battery's GET, to send once connected and now and then;
 * how long the frame at b is (0: not all there yet; frames are
 * [block, function, flags, length, payload]); and one frame: PODS_GOT_BATTERY
 * for the battery's reply (each record [level, ff, ff, who]: 00 the
 * headphones, 01 right, 02 left, 03 case, 04 the buds together), else 0. */
extern const uint8_t PODS_BMAP_BATTERY[4];
size_t pods_bmap_frame(const uint8_t *b, size_t n);
int pods_bmap_packet(pods_t *p, const uint8_t *b, size_t n);

/* The state as text (/tmp/fathom-pods) and back; pods_parse: 0, or -1 when
 * nothing in it was understood. */
void pods_format(const pods_t *p, char *out, size_t cap);
int pods_parse(pods_t *p, const char *text);

/* How many buds are in an ear: 0 to 2, or -1 unknown. */
int pods_in_ear(const pods_t *p);

/* Pause and play again with the buds (the player, at each look):
 * a bud coming out (fewer in an ear) while playing pauses; the buds back in
 * (as many as before) within PODS_RESUME_MS play again, only if it was this
 * that paused and nothing has played since. */
#define PODS_RESUME_MS 120000u
typedef struct { int n, resume_to, paused; uint32_t paused_at; } pods_ear_t;
enum { PODS_NONE, PODS_PAUSE, PODS_PLAY };
void pods_ear_reset(pods_ear_t *s);
int pods_ear_step(pods_ear_t *s, int in_ear, int playing, uint32_t now_ms, int enabled);

/* "L: 90% - R: 88%" (one bud away: "L: 90%"; headphones with one battery:
 * "Battery: 80%"), and with full a second line "Case: 75%" when the case's
 * level is known; "" when no level is. */
void pods_battery_text(const pods_t *p, int full, char *out, size_t cap);

#endif
