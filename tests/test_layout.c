/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* Layout files (app/ui/layout.c): Fathom's own read as written, a layout's
 * mistakes each refused with a reason that names the line, and an element's
 * place, states and text worked out. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ui/layout.h"
#include "test_util.h"

static layout_t L;
static char err[4096];

#define HEAD "[layout]\nformat = 1\n"

/* text is refused, and the reason has `want` in it */
static void refused(const char *text, const char *want)
{
    int r = layout_parse(text, LAYOUT_NOWPLAYING, &L, err, sizeof err);
    CHECKF(r == -1, "not refused: %s", text);
    CHECKF(strstr(err, want) != NULL, "\"%s\" not in: %s", want, err);
}

/* The cases file: each layout read, and what was made of it against what its first line says */
static void run_cases(const char *path)
{
    static char file[256 * 1024];
    FILE *f = fopen(path, "rb");
    size_t len = f ? fread(file, 1, sizeof file - 1, f) : 0;
    if (f) fclose(f);
    file[len] = '\0';
    theme_t mint;
    CHECK(theme_load_file("assets/themes/studio-mint.theme", &mint, err, sizeof err) == 0);
    int n = 0;
    char *first = strstr(file, "\n=== ");                  /* (a case's first line starts a line) */
    for (char *c = first ? first + 1 : NULL; c; ) {
        char *eol = strchr(c, '\n'), *next = eol ? strstr(eol, "\n=== ") : NULL;
        if (!eol) break;
        *eol = '\0';
        if (next) next[1] = '\0';                          /* (the case's text ends before the next's first line) */
        char name[64] = "", expect[16] = "", words[200] = "";
        sscanf(c + 4, "%63[^|]| %15[a-z] | %199[^\n]", name, expect, words);
        while (name[0] && name[strlen(name) - 1] == ' ') name[strlen(name) - 1] = '\0';
        char msg[2048] = "";
        /* ("name @header": a header's layout; "@list", "@home", "@albums" ...: that list's) */
        layout_screen_t scr = LAYOUT_NOWPLAYING;
        const char *at = strrchr(name, '@');
        for (int k = 0; at && k < LAYOUT_N; k++)
            if (!strncmp(LAYOUT_FILES[k], at + 1, strlen(at + 1)) && !strcmp(LAYOUT_FILES[k] + strlen(at + 1), ".layout"))
                scr = (layout_screen_t)k;
        int r = layout_parse(eol + 1, scr, &L, err, sizeof err);
        int w = r ? 0 : layout_validate(&L, &mint, msg, sizeof msg);
        if (!strcmp(expect, "refused"))
            CHECKF(r == -1 && strstr(err, words), "case %s: refused with \"%s\"? %s", name, words, r ? err : "it was read");
        else if (!strcmp(expect, "warn"))
            CHECKF(r == 0 && w > 0 && strstr(msg, words), "case %s: warned with \"%s\"? %s%s", name, words, err, msg);
        else if (!strcmp(expect, "ok"))
            CHECKF(r == 0 && w == 0, "case %s: read without a word? %s%s", name, err, msg);
        else
            CHECKF(0, "case %s: \"%s\" is not ok, warn or refused", name, expect);
        if (!strncmp(name, "one-reason", 10)) CHECKF(!strchr(err, '\n') || !strchr(err, '\n')[1], "case %s: one reason? %s", name, err);
        n++;
        c = next ? next + 1 : NULL;
        if (c) memcpy(c, "===", 3);
    }
    CHECKF(n >= 60, "%d cases read from %s", n, path);
}

static const layout_elem_t *el(const char *id)
{
    for (int i = 0; i < L.n; i++) if (!strcmp(L.el[i].id, id)) return &L.el[i];
    printf("FAIL no element %s\n", id);
    t_fails++;
    return &L.el[0];
}

/* (the same two strings are in tools/themes/test_checker.py) */
#define UPPER_IN  "a\xC3\xA0\xC3\xA9\xC3\xBC \xC3\x9F\xC3\xBF \xC4\x85\xC4\x8D\xC5\x99 \xCE\xB1\xCF\x82 \xD0\xB6\xD1\x91 z9!"
#define UPPER_OUT "A\xC3\x80\xC3\x89\xC3\x9C \xC3\x9F\xC3\xBF \xC4\x84\xC4\x8C\xC5\x98 \xCE\x91\xCE\xA3 \xD0\x96\xD0\x81 Z9!"

int main(void)
{
    /* Fathom's own Now Playing: read without a word, and as written */
    CHECKF(layout_parse(layout_builtin(LAYOUT_NOWPLAYING), LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0, "builtin: %s", err);
    CHECK(L.format == 1 && L.n == 12 && L.bg.set);
    const layout_elem_t *e = el("art");
    CHECK(e->kind == LK_COVER && e->x == 12 && e->y == 6 && e->w == 136 && e->h == 136 && e->radius == LAYOUT_RADIUS_THEME);
    e = el("title");
    CHECK(e->kind == LK_TEXT && e->wrap && e->h == 64 && e->font == LFONT_TITLE);
    CHECK_STR(layout_str(&L, e->text), "{title}");
    e = el("artist");
    CHECK(e->h_font == LFONT_SUB && e->h == LAYOUT_UNSET && e->valign == LVALIGN_BOTTOM && e->overflow == LOVER_SCROLL);
    CHECK(e->color.role == LCOL_ARTIST);
    e = el("format");
    CHECK(e->between[0] >= 0 && !strcmp(L.el[e->between[0]].id, "album") && !strcmp(L.el[e->between[1]].id, "next"));
    CHECK(e->radius == LAYOUT_RADIUS_PILL && e->pad == 8 && e->bg.role == LCOL_CHIP_BG && e->valign == LVALIGN_CAPS);
    /* a favourite's heart: after the format's chip, 10 px on, in the accent, for a favourite alone */
    e = el("favourite");
    CHECK(e->kind == LK_IMAGE && e->right_of >= 0 && !strcmp(L.el[e->right_of].id, "format") && e->right_of_gap == 10);
    CHECK(e->x == LAYOUT_UNSET && e->y == LAYOUT_UNSET && e->color.set && e->color.role == LCOL_SELECT_BG);
    CHECK_STR(layout_str(&L, e->file), "heart.png");
    CHECK(layout_shown(e, LAYOUT_BIT(LF_favourite)) && !layout_shown(e, 0));
    /* right_of: a text before it, and nothing else placing it */
    refused(HEAD "[text a]\nx = 0\ny = 0\ntext = {title}\n[image h]\nright_of = a\nx = 4\nfile = h.png\n", "right_of places it");
    refused(HEAD "[image h]\nright_of = a\nfile = h.png\n[text a]\nx = 0\ny = 0\ntext = {title}\n", "a text before it");
    refused(HEAD "[text a]\nx = 0\ny = 0\ntext = {title}\n[box b]\nright_of = a\nw = 4\nh = 4\nbg = text\n", "right_of");
    CHECK(layout_parse(HEAD "[text a]\nx = 0\ny = 0\ntext = {title}\n[image h]\nright_of = a\nfile = h.png\n", LAYOUT_NOWPLAYING,
                       &L, err, sizeof err) == 0 && el("h")->right_of_gap == 6);
    CHECKF(layout_parse(layout_builtin(LAYOUT_NOWPLAYING), LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0, "builtin: %s", err);
    e = el("position");
    CHECK(e->n_state == 1 && e->state[0].prop == LP_COLOR && e->state[0].on.flag == LF_scrubbing &&
          e->state[0].color.role == LCOL_SIGNAL);
    CHECK(layout_state(e, LP_COLOR, 0) == NULL);
    CHECK(layout_state(e, LP_COLOR, LAYOUT_BIT(LF_scrubbing)) == &e->state[0]);
    e = el("remaining");
    CHECK(e->right == 12 && e->x == LAYOUT_UNSET && e->n_when == 1 && e->when[0].neg && e->when[0].flag == LF_radio);
    CHECK(layout_shown(e, 0) && !layout_shown(e, LAYOUT_BIT(LF_radio)));
    e = el("state");
    CHECK(layout_shown(e, LAYOUT_BIT(LF_radio)) && !layout_shown(e, LAYOUT_BIT(LF_playing)));
    e = el("output");
    CHECK(e->gives_way >= 0 && !strcmp(L.el[e->gives_way].id, "state") && e->align == LALIGN_CENTER);
    e = el("bar");
    CHECK(e->kind == LK_PROGRESS && e->style == LSTYLE_THEME && e->segments == 24 && e->marker && e->radius == 3);
    /* ...and nothing to warn of, with any of the built-in themes */
    static const char *const themes[] = {"assets/themes/studio-mint.theme", "assets/themes/studio-ember.theme",
                                         "assets/themes/studio-pastel.theme", "assets/themes/pixel-pastel.theme"};
    for (size_t i = 0; i < sizeof themes / sizeof themes[0]; i++) {
        theme_t t;
        char msg[1024];
        CHECKF(theme_load_file(themes[i], &t, err, sizeof err) == 0, "%s: %s", themes[i], err);
        CHECKF(layout_validate(&L, &t, msg, sizeof msg) == 0, "%s: %s", themes[i], msg);
    }
    /* ...nor of the header: its title ends before the icons, which sit left of the battery; nothing of its own behind it */
    CHECKF(layout_parse(layout_builtin(LAYOUT_HEADER), LAYOUT_HEADER, &L, err, sizeof err) == 0, "builtin header: %s", err);
    CHECK(L.n == 3 && !L.bg.set);
    e = el("title");
    CHECK(e->ends_before >= 0 && !strcmp(L.el[e->ends_before].id, "status") && e->space == 8 && e->valign == LVALIGN_MIDDLE && e->h == 28);
    e = el("status");
    CHECK(e->kind == LK_ICONS && e->left_of >= 0 && !strcmp(L.el[e->left_of].id, "battery") && e->space == 6 && e->gap == 6 &&
          e->w == LAYOUT_ICONS_W && e->h == 20 && e->y == 4);
    for (size_t i = 0; i < sizeof themes / sizeof themes[0]; i++) {
        theme_t t;
        char msg[1024];
        CHECK(theme_load_file(themes[i], &t, err, sizeof err) == 0);
        CHECKF(layout_validate(&L, &t, msg, sizeof msg) == 0, "%s: the header: %s", themes[i], msg);
    }
    /* ...nor of the lists: five rows of 38 px, 42 apart, in the theme's colours; Home's own is the same */
    CHECKF(layout_parse(layout_builtin(LAYOUT_LIST), LAYOUT_LIST, &L, err, sizeof err) == 0, "builtin list: %s", err);
    {
        int cw, ch;
        layout_cell(&L, &cw, &ch);
        CHECK(L.n == 0 && L.list.rows == 5 && L.list.gap == 4 && L.list.margin_l == 6 && L.list.margin_r == 6 && cw == 320 && ch == 42);
        CHECK(L.list.font == LFONT_BODY && L.list.value_font == LFONT_VALUE && L.list.sel_style == LSEL_THEME &&
              L.list.sel_radius == LAYOUT_RADIUS_THEME && L.list.selected_color.role == LCOL_SELECT_FG);
        CHECK(!strcmp(layout_builtin(LAYOUT_HOME), layout_builtin(LAYOUT_LIST)));
    }
    for (size_t i = 0; i < sizeof themes / sizeof themes[0]; i++) {
        theme_t t;
        char msg[1024];
        CHECK(theme_load_file(themes[i], &t, err, sizeof err) == 0);
        CHECKF(layout_validate(&L, &t, msg, sizeof msg) == 0, "%s: the lists: %s", themes[i], msg);
    }
    CHECK(layout_parse(layout_builtin(LAYOUT_NOWPLAYING), LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    /* the file in assets is the one compiled in (tools/themes/embed_layouts.py) */
    {
        FILE *f = fopen("assets/layouts/nowplaying.layout", "rb");
        static char file[LAYOUT_FILE_MAX + 1];
        size_t n = f ? fread(file, 1, LAYOUT_FILE_MAX, f) : 0;
        if (f) fclose(f);
        file[n] = '\0';
        CHECK(f != NULL && !strcmp(file, layout_builtin(LAYOUT_NOWPLAYING)));
        CHECK(layout_load_file("assets/layouts/nowplaying.layout", LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    }

    /* places: from the left or the right, the top or the bottom; between the two when both are given */
    CHECK(layout_parse(HEAD "[box a]\nx = 10\ny = 20\nw = 30\nh = 40\nbg = surface\n"
                            "[box b]\nright = 12\nbottom = 8\nw = 100\nh = 10\nbg = #102030\n"
                            "[box c]\nx = 10\nright = 20\ny = 5\nbottom = 7\nborder = 1\n"
                            "[text d]\nright = 12\ny = 186\ntext = {remaining}\n",
                       LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    int x, y, w, h;
    layout_place(el("a"), 320, 212, 0, 0, &x, &y, &w, &h);
    CHECK(x == 10 && y == 20 && w == 30 && h == 40);
    layout_place(el("b"), 320, 212, 0, 0, &x, &y, &w, &h);
    CHECK(x == 208 && y == 194 && w == 100 && h == 10);
    CHECK(el("b")->bg.role == LCOL_OWN && el("b")->bg.rgb == 0x102030);
    layout_place(el("c"), 320, 212, 0, 0, &x, &y, &w, &h);
    CHECK(x == 10 && y == 5 && w == 290 && h == 200);
    CHECK(el("c")->border_color.set);                       /* a border with no colour said: one it can be seen in */
    layout_place(el("d"), 320, 212, 44, 18, &x, &y, &w, &h);   /* as wide as its text: against the right edge */
    CHECK(x == 264 && y == 186 && w == 44 && h == 18);
    /* Now Playing without the header: its area is the whole screen, the header's 212 px under it otherwise */
    CHECK(layout_parse(HEAD "[screen]\nheader = hide\n[box a]\nx = 0\nbottom = 0\nw = 320\nh = 10\nbg = surface\n",
                       LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    {
        int cw, ch;
        layout_cell(&L, &cw, &ch);
        CHECK(L.no_header && cw == 320 && ch == 240);
        layout_place(el("a"), cw, ch, 0, 0, &x, &y, &w, &h);
        CHECK(y == 230);
        CHECK(layout_parse(HEAD "[screen]\nheader = show\n", LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
        layout_cell(&L, &cw, &ch);
        CHECK(!L.no_header && ch == 212);
    }

    /* texts: the calls filled in */
    const char *v[LC_N] = {0};
    v[LC_position] = "1:23";
    v[LC_length] = "3:33";
    char out[64];
    layout_expand("{position} / {length}", v, out, sizeof out);
    CHECK_STR(out, "1:23 / 3:33");
    layout_expand("{{{title}} x", v, out, sizeof out);      /* "{{": a brace; a call with nothing to say: nothing */
    CHECK_STR(out, "{} x");
    v[LC_title] = "Caf\xC3\xA9";
    CHECK(layout_expand("{title}", v, out, 5) == 3);         /* cut, never inside a character */
    CHECK_STR(out, "Caf");
    CHECK(layout_expand("{title}", v, out, 6) == 5);

    /* a comment is ";" at a line's start or after a space; quotes keep a text's spaces */
    CHECK(layout_parse(HEAD "; all of it\n[text a]   ; the first\nx = 1\ny = 2\ntext = \" {artist};{album} \"  ; both\n",
                       LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    CHECK_STR(layout_str(&L, el("a")->text), " {artist};{album} ");
    /* a byte-order mark and Windows' line ends read the same */
    CHECK(layout_parse("\xEF\xBB\xBF[layout]\r\nformat = 1\r\n[text a]\r\nx = 1\r\ny = 2\r\ntext = {title}\r\n",
                       LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    CHECK_STR(layout_str(&L, el("a")->text), "{title}");
    /* states: the last line that holds wins; a picture's file may change with one */
    CHECK(layout_parse(HEAD "[image a]\nx = 1\ny = 2\nfile = a.png\nfile.paused = b.png\nfile.radio = c.png\nopacity.!playing = 40\n",
                       LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    e = el("a");
    CHECK_STR(layout_str(&L, layout_state(e, LP_FILE, LAYOUT_BIT(LF_paused) | LAYOUT_BIT(LF_radio))->v), "c.png");
    CHECK_STR(layout_str(&L, layout_state(e, LP_FILE, LAYOUT_BIT(LF_paused))->v), "b.png");
    CHECK(layout_state(e, LP_OPACITY, 0)->v == 40 && layout_state(e, LP_OPACITY, LAYOUT_BIT(LF_playing)) == NULL);
    const char *pics[8];
    CHECK(layout_pictures(&L, pics, 8) == 3 && !strcmp(pics[0], "a.png") && !strcmp(pics[2], "c.png"));
    /* text sizes of its own: each counted once */
    CHECK(layout_parse(HEAD "[text a]\nx = 1\ny = 2\ntext = a\nfont = 40\n[text b]\nx = 1\ny = 50\ntext = b\nfont = 40\n"
                            "[text c]\nx = 1\ny = 90\ntext = c\nfont = 12\n", LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
    int sizes[4];
    CHECK(layout_font_sizes(&L, sizes, 4) == 2 && sizes[0] == 40 && sizes[1] == 12);
    {   /* ...and the small one is warned of, as a theme's own sizes are */
        theme_t t;
        char msg[512];
        CHECK(theme_load_file("assets/themes/studio-mint.theme", &t, err, sizeof err) == 0);
        CHECK(layout_validate(&L, &t, msg, sizeof msg) == 1 && strstr(msg, "[text c] text is 12 px"));
        /* text too faint on what is behind it; an element past the screen's edge */
        CHECK(layout_parse(HEAD "[text a]\nx = 1\ny = 2\ntext = a\ncolor = surface\n[box b]\nx = 300\ny = 2\nw = 40\nh = 4\nbg = text\n",
                           LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
        CHECK(layout_validate(&L, &t, msg, sizeof msg) == 2 && strstr(msg, "[text a] text on what is behind it") &&
              strstr(msg, "[box b] reaches outside"));
    }

    {   /* the test theme's layout with its pictures: nothing to say, and what its pictures take */
        theme_t t;
        layout_report_t r;
        char all[2048];
        CHECK(theme_load_file("tests/data/themes/Layout Test/theme.ini", &t, err, sizeof err) == 0);
        layout_check_theme("tests/data/themes/Layout Test", &t, &r, all, sizeof all);
        CHECKF(r.status[LAYOUT_NOWPLAYING] == LAYOUT_OK && !all[0], "the test theme's layout: %s", all);
        CHECKF(r.picture_bytes == 320 * 212 * 2 + 14 * 14 * 3 + 2 * 12 * 12 * 3, "its pictures: %ld bytes", r.picture_bytes);
        int alpha;
        CHECK(layout_png_info("tests/data/themes/Layout Test/back.png", &w, &h, &alpha) == 0 && w == 320 && h == 212 && !alpha);
        CHECK(layout_png_info("tests/data/themes/Layout Test/knob.png", &w, &h, &alpha) == 0 && w == 14 && h == 14 && alpha);
        CHECK(layout_png_info("tests/data/themes/Layout Test/theme.ini", &w, &h, &alpha) == -1);
        CHECK(layout_png_info("tests/data/themes/Layout Test/none.png", &w, &h, &alpha) == -1);
        layout_check_theme("tests/data/themes", &t, &r, all, sizeof all);     /* a folder with no layout: none */
        CHECK(r.status[LAYOUT_NOWPLAYING] == LAYOUT_NONE && !all[0]);
    }

    {   /* a theme's own text sizes, all its layouts' together: 24 at most (each layout's 6 at most). Now Playing
         * 6, the header 6, and each of the seven lists' 2 make 26: none of its layouts is used; one list fewer,
         * 24: all are. (The same theme for the Python checker: test_checker.py.) */
        theme_t t;
        layout_report_t r;
        char all[4096], dir[] = "/tmp/fathom-sizes-XXXXXX", path[256];
        CHECK(theme_load_file("tests/data/themes/Layout Test/theme.ini", &t, err, sizeof err) == 0);
        CHECK(mkdtemp(dir) != NULL);
        int px = 15;
        for (int s = 0; s < LAYOUT_N; s++) {
            snprintf(path, sizeof path, "%s/%s", dir, LAYOUT_FILES[s]);
            FILE *f = fopen(path, "w");
            if (!f) continue;
            fprintf(f, HEAD);
            if (s == LAYOUT_FOOTER) ;           /* (a footer: no sizes of its own here) */
            else if (layout_is_list((layout_screen_t)s)) {
                fprintf(f, "[list]\nrows = 3\nfont = %d\nvalue_font = %d\n", px, px + 1);
                px += 2;
            } else
                for (int i = 0; i < 6; i++, px++) fprintf(f, "[text t%d]\nx = 1\ny = 1\ntext = a\nfont = %d\n", i, px);
            fclose(f);
        }
        layout_check_theme(dir, &t, &r, all, sizeof all);
        CHECKF(px == 15 + 26 && strstr(all, "more than 24 text sizes"), "26 sizes: %s", all);
        for (int s = 0; s < LAYOUT_N; s++) CHECKF(r.status[s] == LAYOUT_REFUSED, "26 sizes: %s refused", LAYOUT_FILES[s]);
        snprintf(path, sizeof path, "%s/%s", dir, LAYOUT_FILES[LAYOUT_STATIONS]);
        unlink(path);
        layout_check_theme(dir, &t, &r, all, sizeof all);
        CHECKF(!strstr(all, "text sizes"), "24 sizes: %s", all);
        for (int s = 0; s < LAYOUT_STATIONS; s++) CHECKF(r.status[s] != LAYOUT_REFUSED, "24 sizes: %s used", LAYOUT_FILES[s]);
        for (int s = 0; s < LAYOUT_N; s++) {
            snprintf(path, sizeof path, "%s/%s", dir, LAYOUT_FILES[s]);
            unlink(path);
        }
        rmdir(dir);
    }

    /* the cases both readers are held to (tests/data/layouts-cases.txt): refused with
     * the reason and its line, read without a word, or warned of */
    run_cases("tests/data/layouts-cases.txt");
    refused("[layout]\nformat = 2\n[whatever x]\nq = 1\n", "line 2: written for a newer Fathom");
    CHECK(strstr(err, "whatever") == NULL);                 /* (the rest of a newer file isn't read) */
    {   /* every mistake of a file is said, not the first alone */
        refused(HEAD "[text a]\nx = 1\ny = 1\ntext = {nope}\ncolor = nope\n[box b]\nx = 1\n", "{nope} is not a call");
        CHECK(strstr(err, "color = nope") && strstr(err, "[box b]: a box needs its size"));
    }
    {   /* more elements than a layout holds; a file of nonsense, and one cut anywhere: refused or read, never worse */
        static char big[LAYOUT_FILE_MAX];
        size_t n = (size_t)snprintf(big, sizeof big, HEAD);
        for (int i = 0; i <= LAYOUT_MAX_ELEMS; i++)
            n += (size_t)snprintf(big + n, sizeof big - n, "[box b%d]\nx = 1\ny = 1\nw = 2\nh = 2\nbg = bg\n", i);
        refused(big, "more than 48 elements");
        /* ...and as many as it holds: all kept (read into room for the most, then kept at
         * their number), read into again, and given back */
        n = (size_t)snprintf(big, sizeof big, HEAD);
        for (int i = 0; i < LAYOUT_MAX_ELEMS; i++)
            n += (size_t)snprintf(big + n, sizeof big - n, "[box b%d]\nx = 1\ny = 1\nw = 2\nh = 2\nbg = bg\n", i);
        CHECKF(layout_parse(big, LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0, "full: %s", err);
        CHECK(L.n == LAYOUT_MAX_ELEMS && !strcmp(L.el[0].id, "b0") && !strcmp(L.el[LAYOUT_MAX_ELEMS - 1].id, "b47"));
        CHECK(layout_parse(HEAD "[box a]\nx = 1\ny = 1\nw = 2\nh = 2\nbg = bg\n", LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0);
        CHECK(L.n == 1 && !strcmp(L.el[0].id, "a") && L.el[0].w == 2);
        CHECK(layout_parse(HEAD, LAYOUT_NOWPLAYING, &L, err, sizeof err) == 0 && L.n == 0 && L.el != NULL);
        layout_release(&L);
        CHECK(L.n == 0 && L.el == NULL);
        const char *own = layout_builtin(LAYOUT_NOWPLAYING);
        size_t len = strlen(own);
        for (size_t cut = 0; cut < len; cut += 7) {
            memcpy(big, own, cut);
            big[cut] = '\0';
            layout_parse(big, LAYOUT_NOWPLAYING, &L, err, sizeof err);
        }
        unsigned seed = 12345;
        for (int round = 0; round < 200; round++) {
            memcpy(big, own, len + 1);
            for (int k = 0; k < 6; k++) {
                seed = seed * 1103515245u + 12345u;
                big[(seed >> 8) % len] = (char)(seed >> 20);
            }
            layout_parse(big, LAYOUT_NOWPLAYING, &L, err, sizeof err);
        }
        /* a text as long as the pool: refused, not written past it */
        n = (size_t)snprintf(big, sizeof big, HEAD);
        for (int i = 0; i < 40; i++) {
            n += (size_t)snprintf(big + n, sizeof big - n, "[text t%d]\nx = 1\ny = 1\ntext = ", i);
            memset(big + n, 'a', 90);
            n += 90;
            n += (size_t)snprintf(big + n, sizeof big - n, "\n");
        }
        refused(big, "texts are too long together");
    }
    /* "case = upper": the same capitals as the stand-alone checker's (test_checker.py), never longer */
    {
        char s[] = UPPER_IN;
        layout_upper(s);
        CHECKF(!strcmp(s, UPPER_OUT), "capitals: %s", s);
    }
    /* a strip that follows a value: its frames spread over 0 to max; the first with no max */
    CHECK(layout_follow_frame(8, 0, 100) == 0 && layout_follow_frame(8, 50, 100) == 4 && layout_follow_frame(8, 99, 100) == 7 &&
          layout_follow_frame(8, 100, 100) == 7 && layout_follow_frame(8, 140, 100) == 7 && layout_follow_frame(8, 40, 0) == 0);
    return t_result();
}
