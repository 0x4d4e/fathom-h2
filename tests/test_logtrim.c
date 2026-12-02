/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* The logs kept in RAM, kept short (app/core/logtrim.c): over the cap, the
 * tail kept from its first whole line, in place, for a writer that appends;
 * the player's log by its caps, every other *.log and the drive's by theirs. */
#define _DEFAULT_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/logtrim.h"
#include "test_util.h"

/* n bytes of numbered lines ("000123 xxxx...\n", 32 bytes each), into path */
static void lines_file(const char *path, long n)
{
    FILE *f = fopen(path, "w");
    for (long i = 0; i * 32 < n; i++) {
        char l[40];
        snprintf(l, sizeof l, "%06ld %s\n", i, "xxxxxxxxxxxxxxxxxxxxxxxx");
        fwrite(l, 1, (size_t)(n - i * 32 < 32 ? n - i * 32 : 32), f);
    }
    fclose(f);
}

int main(void)
{
    char tmpl[600], p[700], q[700], r[700], s[700];
    char *dir = t_mkdtemp(tmpl, sizeof tmpl, "fathom-logtrim");
    snprintf(p, sizeof p, "%s/fathom-player.log", dir);
    snprintf(q, sizeof q, "%s/bluetoothd.log", dir);
    snprintf(r, sizeof r, "%s/notes.txt", dir);
    snprintf(s, sizeof s, "%s/error.log.d", dir);

    /* under the cap, or at it: untouched */
    lines_file(p, 1000);
    CHECK(log_trim(p, 4096, 2048) == 0 && t_file_size(p) == 1000);
    lines_file(p, 4096);
    CHECK(log_trim(p, 4096, 2048) == 0 && t_file_size(p) == 4096);
    /* no such file: nothing to do */
    CHECK(log_trim(r, 4096, 2048) == 0);
    /* nonsense caps: refused */
    CHECK(log_trim(p, 1024, 2048) == -1 && log_trim(p, 1024, 0) == -1);

    /* over it: the tail (lines are 32 bytes: 2048 is 64 of them, from a line's start) */
    lines_file(p, 4096 + 32 * 10);
    CHECK(log_trim(p, 4096, 2048) == 1);
    size_t n;
    char *t = t_slurp(p, &n);
    CHECKF(n == 2048, "kept %zu", n);
    CHECKF(t && !strncmp(t, "000074 ", 7), "first line %.6s", t ? t : "?");
    CHECK(t && t[n - 1] == '\n');
    free(t);
    /* a tail cut mid-line: the part line dropped */
    lines_file(p, 5000 + 16);
    CHECK(log_trim(p, 4096, 2048) == 1);
    t = t_slurp(p, &n);
    CHECKF(n < 2048 && n > 2048 - 32 && t && t[0] != 'x' && t[6] == ' ', "kept %zu: %.10s", n, t ? t : "?");
    free(t);
    /* one long line (no line end in the tail): the last bytes as they are */
    {
        FILE *f = fopen(p, "w");
        for (int i = 0; i < 5000; i++) fputc('y', f);
        fclose(f);
    }
    CHECK(log_trim(p, 4096, 2048) == 1 && t_file_size(p) == 2048);

    /* in place: a writer holding it open to append carries on at the new end */
    lines_file(p, 4096 + 100);
    int w = open(p, O_WRONLY | O_APPEND);
    CHECK(log_trim(p, 4096, 2048) == 1);
    long before = t_file_size(p);
    CHECK(write(w, "after\n", 6) == 6);
    close(w);
    CHECK(t_file_size(p) == before + 6);
    t = t_slurp(p, &n);
    CHECK(t && n >= 6 && !memcmp(t + n - 6, "after\n", 6) && t[0] != '\0');
    free(t);

    /* a folder of them: the player's by its caps, the others by theirs, not other files */
    lines_file(p, LOGTRIM_PLAYER_CAP + 1000);
    lines_file(q, LOGTRIM_OTHER_CAP + 1000);
    lines_file(r, LOGTRIM_OTHER_CAP + 1000);
    mkdir(s, 0700);                                  /* (a folder named *.log: let be) */
    char extra[700];
    snprintf(extra, sizeof extra, "%s/error.log", s);
    lines_file(extra, LOGTRIM_OTHER_CAP + 1000);
    CHECK(log_trim_dir(dir, "fathom-player.log", extra) == 3);
    CHECKF(t_file_size(p) <= LOGTRIM_PLAYER_KEEP && t_file_size(p) > LOGTRIM_PLAYER_KEEP - 32, "player %ld", t_file_size(p));
    CHECKF(t_file_size(q) <= LOGTRIM_OTHER_KEEP && t_file_size(q) > LOGTRIM_OTHER_KEEP - 32, "bt %ld", t_file_size(q));
    CHECKF(t_file_size(extra) <= LOGTRIM_OTHER_KEEP && t_file_size(extra) > LOGTRIM_OTHER_KEEP - 32, "drive %ld", t_file_size(extra));
    CHECK(t_file_size(r) == LOGTRIM_OTHER_CAP + 1000);
    /* all short now: nothing more to cut; a folder that isn't there: nothing */
    CHECK(log_trim_dir(dir, "fathom-player.log", extra) == 0);
    CHECK(log_trim_dir("/nonexistent-fathom-logs", "fathom-player.log", NULL) == 0);

    t_rm_rf(dir);
    return t_result();
}
