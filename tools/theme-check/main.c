/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * theme-check: check themes against the format and the legibility rules
 * (THEMES.md), the same way the player does when it lists them.
 *
 *   theme-check [--strict] THEME...
 *
 * THEME is a NAME.theme file or a folder holding theme.ini (and its fonts).
 * Errors (the player can't use the theme) always fail; warnings (it loads,
 * with a note) fail only with --strict, as for the built-in themes.
 * Font and icon files are checked for existence here; glyph coverage and icon
 * sizes are checked by the player (and the simulator) when it lists the theme.
 * A folder's layouts (nowplaying.layout ...) are read and checked with their
 * pictures: one the player would not use is an error here (on the player the
 * theme still loads, and that screen is Fathom's own).
 *
 * tools/themes/fathom_theme_check.py does the same with Python alone, for
 * people who don't build Fathom; the tests hold the two to the same answers.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "../../app/ui/layout.h"
#include "../../app/ui/theme.h"

int main(int argc, char **argv)
{
    int strict = 0, errors = 0, warnings = 0, n = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--strict")) { strict = 1; continue; }
        n++;
        char path[1200], dir[1024];
        struct stat st;
        if (stat(argv[i], &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(dir, sizeof dir, "%s", argv[i]);
            snprintf(path, sizeof path, "%s/theme.ini", argv[i]);
            /* (the player keeps "NAME/theme.ini" in theme_t.file: a longer name and it is not used) */
            const char *base = strrchr(dir, '/');
            size_t bl = strlen(base && base[1] ? base + 1 : dir);
            if (bl + sizeof "/theme.ini" > sizeof ((theme_t *)0)->file) {
                printf("ERROR %s: its folder's name is too long (%d characters at most)\n", argv[i],
                       (int)(sizeof ((theme_t *)0)->file - sizeof "/theme.ini"));
                errors++;
                continue;
            }
        } else {
            snprintf(path, sizeof path, "%s", argv[i]);
            snprintf(dir, sizeof dir, "%s", argv[i]);
            char *slash = strrchr(dir, '/');
            if (slash) *slash = '\0';
            else snprintf(dir, sizeof dir, ".");
        }
        theme_t t;
        char err[2048];
        if (theme_load_file(path, &t, err, sizeof err)) {
            printf("ERROR %s\n%s", argv[i], err);
            errors++;
            continue;
        }
        int bad = 0;
        const char *files[3] = {t.font_file, t.font_file_title, t.font_file_extra};
        for (int f = 0; f < 3; f++) {
            if (!files[f][0]) continue;
            char fp[2400];
            snprintf(fp, sizeof fp, "%s/%s", dir, files[f]);
            if (stat(fp, &st) != 0) { printf("ERROR %s: font file %s not found\n", argv[i], files[f]); bad = 1; }
        }
        for (int ic = 0; ic < THEME_ICON_N; ic++) {
            if (!t.icon[ic][0]) continue;
            char fp[2400];
            snprintf(fp, sizeof fp, "%s/%s", dir, t.icon[ic]);
            if (stat(fp, &st) != 0) { printf("ERROR %s: icon %s not found\n", argv[i], t.icon[ic]); bad = 1; }
        }
        if (bad) { errors++; continue; }
        int w = theme_validate(&t, err, sizeof err);
        /* a folder's layouts: refused (the player would use its own: an error here), or warned of */
        static char lay[4096];
        layout_report_t rep;
        memset(&rep, 0, sizeof rep);
        lay[0] = '\0';
        int refused = 0, laid = 0;
        if (S_ISDIR(st.st_mode) || (stat(argv[i], &st) == 0 && S_ISDIR(st.st_mode))) layout_check_theme(dir, &t, &rep, lay, sizeof lay);
        for (int s = 0; s < LAYOUT_N; s++) {
            laid += rep.status[s] != LAYOUT_NONE;
            refused += rep.status[s] == LAYOUT_REFUSED;
            w += rep.status[s] == LAYOUT_WARN;
        }
        printf("%s %s (%s): text %.1f, muted %.1f, selection %.1f, signal %.1f%s",
               refused ? "ERROR" : w ? "WARN " : "ok   ", argv[i], t.name,
               theme_contrast(t.text, t.bg), theme_contrast(t.text_muted, t.bg),
               theme_contrast(t.select_fg, t.select_bg), theme_contrast(t.signal, t.bg),
               t.unknown_keys ? " (some settings ignored: newer format?)" : "");
        if (laid) printf("; pictures %ld KB of %d KB", (rep.picture_bytes + 1023) / 1024, LAYOUT_PICTURE_BUDGET / 1024);
        printf("\n%s%s", err, lay);
        if (refused) { errors++; continue; }
        warnings += w != 0;
    }
    if (!n) { fprintf(stderr, "usage: %s [--strict] THEME.theme|THEME_DIR...\n", argv[0]); return 2; }
    return errors || (strict && warnings) ? 1 : 0;
}
