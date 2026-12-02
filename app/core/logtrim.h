/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * The logs kept in RAM (/tmp, and the network drive's error log in /run),
 * kept short: there's no swap, so what they hold is RAM nobody gets back
 * until they're cut. The player looks every 10 minutes while it runs
 * (device/main.c, queue_timer), and S90fathom each time the player exits,
 * by the same rule and caps (its trim_logs): a log over its cap keeps its
 * last part, cut in place. Whoever writes it appends (O_APPEND: `>>` in the
 * scripts, lighttpd's error log), so carries on at its new end.
 *
 * (It used to be a loop of S90fathom's own beside the player, a shell and a
 * `sleep 600` for the player's whole life.)
 */
#ifndef FATHOM_LOGTRIM_H
#define FATHOM_LOGTRIM_H

/* The player's own log (fathom-player.log): over the cap, the last KEEP bytes */
#define LOGTRIM_PLAYER_CAP  (128 * 1024)
#define LOGTRIM_PLAYER_KEEP (64 * 1024)
/* Every other log there (bluetoothd, bluealsa, fathom-avrcp, the drive's error log) */
#define LOGTRIM_OTHER_CAP   (32 * 1024)
#define LOGTRIM_OTHER_KEEP  (16 * 1024)
/* (256 KB over which 128 KB were kept, for every one of them: up to 1.3 MB
 * of RAM nobody could have back. Now 128 + 4 x 32 KB at most.) */

/* path over cap bytes: its last keep bytes (from the first whole line in
 * them, when there's a line end there) are all it holds after. 1 cut, 0
 * nothing to cut (or no such file), -1 it couldn't be read or written. */
int log_trim(const char *path, long cap, long keep);

/* Every *.log in dir (the player's own, named own, by its caps; the others
 * by theirs), and extra (NULL: none) by the others' caps. How many were cut. */
int log_trim_dir(const char *dir, const char *own, const char *extra);

#endif
