/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* How albums, songs and artists sort (app/library/library.c): leading punctuation
 * skipped, "the " too for albums, accents off Latin letters (É among the E's, Ł
 * among the L's, Æ as ae), and an older library re-sorted on opening. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sqlite3.h>

#include "library/library.h"
#include "test_flac.h"
#include "test_util.h"

static const char *const ALBUMS[][3] = {   /* album, its one song, its artist */
    {"Zebra", "Alpha", "Mika"}, {"(What's the Story) Morning Glory", "(Intro)", "Zap"}, {"Apple", "Beta", "Łona"},
    {"The Wall", "\"Quoted\"", "Ébène"}, {"Écoute", "Éclair", "Eddy"}, {"Ægir", "Œuvre", "Kat"},
};
#define N 6

static int write_flac(const char *path, const char *album, const char *title, const char *artist)
{
    return t_write_flac(path, &(t_flac_t){.frames = 4410, .tags = {{"ALBUM", album}, {"TITLE", title}, {"ARTIST", artist}}});
}

static void names(library_t *lib, lib_view_t v, char out[N][64])
{
    lib_list_t l;
    char meta[64];
    memset(out, 0, N * 64);
    int n = library_list(lib, v, 0, &l);
    for (int i = 0; i < n && i < N; i++) library_row(lib, v, l.ids[i], out[i], 64, meta, sizeof meta);
    library_list_free(&l);
}

static void check_order(library_t *lib)
{
    char a[N][64], s[N][64], r[N][64];
    names(lib, LIB_ALBUMS, a);   /* aegir, apple, ecoute, wall, what's ..., zebra */
    CHECKF(!strcmp(a[0], "Ægir") && !strcmp(a[1], "Apple") && !strcmp(a[2], "Écoute") && !strcmp(a[3], "The Wall") &&
           !strcmp(a[4], "(What's the Story) Morning Glory") && !strcmp(a[5], "Zebra"),
           "albums: %s, %s, %s, %s, %s, %s", a[0], a[1], a[2], a[3], a[4], a[5]);
    names(lib, LIB_SONGS, s);    /* alpha, beta, eclair, intro, oeuvre, quoted */
    CHECKF(!strcmp(s[0], "Alpha") && !strcmp(s[1], "Beta") && !strcmp(s[2], "Éclair") && !strcmp(s[3], "(Intro)") &&
           !strcmp(s[4], "Œuvre") && !strcmp(s[5], "\"Quoted\""), "songs: %s, %s, %s, %s, %s, %s", s[0], s[1], s[2], s[3], s[4], s[5]);
    names(lib, LIB_ARTISTS, r);  /* ebene, eddy, kat, lona, mika, zap */
    CHECKF(!strcmp(r[0], "Ébène") && !strcmp(r[1], "Eddy") && !strcmp(r[2], "Kat") && !strcmp(r[3], "Łona") &&
           !strcmp(r[4], "Mika") && !strcmp(r[5], "Zap"), "artists: %s, %s, %s, %s, %s, %s", r[0], r[1], r[2], r[3], r[4], r[5]);
}

/* The fast-scroll letter is the first of this key (ui.c's row_initial): it agrees with the order */
static void check_keys(void)
{
    char k[64];
    library_sort_key("\xC5\x81ona", 1, k, sizeof k);           /* Łona: under L */
    CHECKF(!strcmp(k, "lona"), "Łona: %s", k);
    library_sort_key("The Wall", 1, k, sizeof k);
    CHECKF(!strcmp(k, "wall"), "The Wall: %s", k);
    library_sort_key("The Wall", 0, k, sizeof k);                /* (a song's: as titled) */
    CHECKF(!strcmp(k, "the wall"), "The Wall, a song: %s", k);
    library_sort_key("\xC2\xBFY t\xC3\xBA?", 0, k, sizeof k);     /* ¿Y tú? */
    CHECKF(!strcmp(k, "y tu?"), "¿Y tú?: %s", k);
    library_sort_key("\xC3\x86gir", 1, k, sizeof k);            /* Ægir */
    CHECKF(!strcmp(k, "aegir"), "Ægir: %s", k);
}

int main(void)
{
    check_keys();
    char dir[200];
    t_mkdtemp(dir, sizeof dir, "fathom-test-sort");
    char music[300], path[400], db[300], art[300];
    snprintf(music, sizeof music, "%s/music", dir);
    mkdir(music, 0755);
    for (int i = 0; i < N; i++) {
        snprintf(path, sizeof path, "%s/%d.flac", music, i);
        if (write_flac(path, ALBUMS[i][0], ALBUMS[i][1], ALBUMS[i][2])) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    }
    snprintf(db, sizeof db, "%s/lib.db", dir);
    snprintf(art, sizeof art, "%s/art", dir);
    library_t *lib = library_open(db, art);
    CHECK(lib && library_scan(lib, music, NULL, NULL) == N);
    check_order(lib);
    library_close(lib);

    /* a library from before: songs by title, albums by the old sort (and
     * its schema's version then: opening upgrades only what's older) */
    sqlite3 *raw = NULL;
    CHECK(sqlite3_open(db, &raw) == SQLITE_OK);
    CHECK(sqlite3_exec(raw, "UPDATE tracks SET sort=NULL; UPDATE albums SET sort=lower(title); PRAGMA user_version=4;",
                       NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(raw);
    lib = library_open(db, art);
    CHECK(lib != NULL);
    check_order(lib);
    library_close(lib);

    /* ...and one from before accents came off (9): keys as they were then, É after Z */
    CHECK(sqlite3_open(db, &raw) == SQLITE_OK);
    CHECK(sqlite3_exec(raw, "UPDATE tracks SET sort=lower(title); UPDATE albums SET sort=lower(title);"
                            " UPDATE artists SET sort=lower(name); PRAGMA user_version=9;", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(raw);
    lib = library_open(db, art);
    CHECK(lib != NULL);
    check_order(lib);
    library_close(lib);

    return t_result();
}
