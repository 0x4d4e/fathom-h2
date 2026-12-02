/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
#include "ui/layout.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ui/layout_builtin.inc"

const char *const LAYOUT_FILES[LAYOUT_N] = {"nowplaying.layout", "header.layout", "footer.layout", "list.layout", "home.layout",
                                            "albums.layout", "songs.layout", "settings.layout", "artists.layout", "stations.layout"};

const char *const LAYOUT_CALLS[LC_N] = {
#define LAYOUT_CALL(name, where, what) #name,
#include "ui/layout_names.def"
#undef LAYOUT_CALL
};
/* (their lengths: layout_expand looks each text's calls up at every redraw) */
static const uint8_t CALL_LEN[LC_N] = {
#define LAYOUT_CALL(name, where, what) sizeof #name - 1,
#include "ui/layout_names.def"
#undef LAYOUT_CALL
};
const char *const LAYOUT_FLAGS[LF_N] = {
#define LAYOUT_FLAG(name, where, what) #name,
#include "ui/layout_names.def"
#undef LAYOUT_FLAG
};
/* Which screens each is for */
/* (Now Playing's calls and states are the footer's too: what plays, under a list) */
enum { WHERE_ANY = 0xFFFF, WHERE_FTR = 1 << LAYOUT_FOOTER, WHERE_NP = 1 << LAYOUT_NOWPLAYING | WHERE_FTR, WHERE_HDR = 1 << LAYOUT_HEADER,
       WHERE_NPONLY = 1 << LAYOUT_NOWPLAYING,
       WHERE_LIST = 1 << LAYOUT_LIST | 1 << LAYOUT_HOME | 1 << LAYOUT_ALBUMS | 1 << LAYOUT_SONGS | 1 << LAYOUT_SETTINGS |
                    1 << LAYOUT_ARTISTS | 1 << LAYOUT_STATIONS };
static const uint16_t CALL_WHERE[LC_N] = {
#define LAYOUT_CALL(name, where, what) WHERE_##where,
#include "ui/layout_names.def"
#undef LAYOUT_CALL
};
static const uint16_t FLAG_WHERE[LF_N] = {
#define LAYOUT_FLAG(name, where, what) WHERE_##where,
#include "ui/layout_names.def"
#undef LAYOUT_FLAG
};

const char *const LAYOUT_KINDS[LK_N] = {"box", "text", "image", "cover", "progress", "icons", "meter", "dial"};
/* ...and the screens each kind is for: the cover is Now Playing's, the status icons the header's (and a
 * Now Playing's that hides the header: finish) */
static const uint16_t KIND_WHERE[LK_N] = {WHERE_ANY, WHERE_NP | WHERE_HDR, WHERE_ANY, WHERE_NPONLY, WHERE_NP | WHERE_HDR,
                                          WHERE_NPONLY | WHERE_HDR, WHERE_NPONLY, WHERE_NP | WHERE_HDR};
const char *const LAYOUT_COLORS[LCOL_N] = {"bg", "surface", "text", "text_muted", "select_bg", "select_fg", "signal", "info",
                                           "mode", "battery", "warning", "danger", "artist", "album", "chip_bg", "chip_fg",
                                           "art", "art_dim", "art_text"};
const char *const LAYOUT_FONTS[LFONT_N] = {"meta", "body", "sub", "title", "head", "value"};
const char *const LAYOUT_SOURCES[LSRC_N] = {"position", "battery", "volume"};
const char *const LAYOUT_ICONS[LAYOUT_ICON_N] = {"play", "shuffle", "repeat", "bluetooth", "wifi", "charging"};
static const char *const SCREEN_NAMES[LAYOUT_N] = {"Now Playing", "the header", "the footer", "a list", "Home", "a list of albums",
                                                   "a list of songs", "Settings", "a list of artists", "Radio and Podcasts"};
/* The lists whose rows have covers (or a station's or a show's picture), and those that are numbered */
static int has_covers(layout_screen_t s) { return s == LAYOUT_LIST || s == LAYOUT_ALBUMS || s == LAYOUT_SONGS || s == LAYOUT_STATIONS; }
static int has_numbers(layout_screen_t s) { return s == LAYOUT_LIST || s == LAYOUT_ALBUMS || s == LAYOUT_SONGS || s == LAYOUT_ARTISTS; }

void layout_area(layout_screen_t screen, int *w, int *h)
{
    *w = LAYOUT_SCREEN_W;
    *h = screen == LAYOUT_HEADER ? LAYOUT_HEADER_H : screen == LAYOUT_FOOTER ? LAYOUT_FOOTER_H : LAYOUT_SCREEN_H - LAYOUT_HEADER_H;
}

void layout_cell(const layout_t *l, int *w, int *h)
{
    layout_area(l->screen, w, h);
    if (l->screen == LAYOUT_NOWPLAYING && l->no_header) *h = LAYOUT_SCREEN_H;
    if (l->screen == LAYOUT_FOOTER) *h = l->footer_h;
    if (l->screen == LAYOUT_HOME && l->list.tiles) layout_tile(l, w, h);
    else if (layout_is_list(l->screen) && l->list.rows) *h = (*h - l->list.top - l->list.bottom) / l->list.rows;
}

void layout_tile(const layout_t *l, int *w, int *h)
{
    int cols = l->list.tiles ? l->list.tiles : 1, rows = l->list.rows ? l->list.rows : 1;
    *w = (LAYOUT_SCREEN_W - l->list.margin_l - l->list.margin_r - (cols - 1) * l->list.gap) / cols;
    *h = (LAYOUT_SCREEN_H - LAYOUT_HEADER_H - l->list.top - l->list.bottom) / rows - l->list.gap;
}

int layout_cover_px(int cover, int row_h)
{
    int n = cover ? cover : LAYOUT_COVER;
    if (row_h >= n) return n;
    return row_h - 2 >= LAYOUT_COVER_MIN ? row_h - 2 : 0;   /* (a pixel above and below) */
}

const char *layout_builtin(layout_screen_t screen)
{
    return screen == LAYOUT_NOWPLAYING ? LAYOUT_BUILTIN_NOWPLAYING : screen == LAYOUT_HEADER ? LAYOUT_BUILTIN_HEADER
         : screen == LAYOUT_FOOTER ? "[layout]\nformat = 1\n"   /* (Fathom has none: an empty one) */
         : LAYOUT_BUILTIN_LIST;                    /* (Home's own is the lists') */
}

static struct { int have; uint32_t art, dim, text; } g_art;

/* art_dim and art_text from art: the same at 30 % (a ground for light text), and white or near-black */
static uint32_t art_dim(uint32_t rgb)
{
    unsigned r = rgb >> 16 & 255, g = rgb >> 8 & 255, b = rgb & 255;
    return (r * 30 / 100) << 16 | (g * 30 / 100) << 8 | (b * 30 / 100);
}

static uint32_t art_text(uint32_t rgb)
{
    return theme_contrast(0xFFFFFF, rgb) >= theme_contrast(0x111111, rgb) ? 0xFFFFFF : 0x111111;
}

int layout_set_art(int have, uint32_t rgb)
{
    uint32_t dim = 0, text = 0;
    if (have) {
        dim = art_dim(rgb);
        text = art_text(rgb);
    }
    if (have == g_art.have && (!have || rgb == g_art.art)) return 0;
    g_art.have = have;
    g_art.art = rgb;
    g_art.dim = dim;
    g_art.text = text;
    return 1;
}

uint32_t layout_art_colour(const uint16_t *px, int n, int step)
{
    /* each pixel weighted by its chroma squared: a cover's vivid parts, not
     * the mud its average is; a grey cover, its plain average */
    unsigned long long wr = 0, wg = 0, wb = 0, wt = 0, ar = 0, ag = 0, ab = 0, k = 0;
    if (step < 1) step = 1;
    for (int y = 0; y < n; y += step)
        for (int x = 0; x < n; x += step) {
            uint16_t p = px[y * n + x];
            unsigned r = (p >> 11) * 255 / 31, g = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
            unsigned mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            unsigned long long w = (unsigned long long)(mx - mn) * (mx - mn) * (mx > 40);
            wr += w * r; wg += w * g; wb += w * b; wt += w;
            ar += r; ag += g; ab += b; k++;
        }
    if (!k) return 0x808080;
    unsigned r, g, b;
    if (wt > k * 400) { r = (unsigned)(wr / wt); g = (unsigned)(wg / wt); b = (unsigned)(wb / wt); }
    else { r = (unsigned)(ar / k); g = (unsigned)(ag / k); b = (unsigned)(ab / k); }
    unsigned mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (mx < 170) {                                   /* lit: its brightest part at 170 at least */
        unsigned f = mx ? 170 * 256 / mx : 0;
        r = mx ? r * f / 256 : 170; g = mx ? g * f / 256 : 170; b = mx ? b * f / 256 : 170;
    }
    return (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}

uint32_t layout_rgb(layout_color_t c, const theme_t *t)
{
    switch (c.role) {
    /* (no cover: as if the theme's accent were the cover's colour) */
    case LCOL_ART: return g_art.have ? g_art.art : t->signal;
    case LCOL_ART_DIM: return g_art.have ? g_art.dim : art_dim(t->signal);
    case LCOL_ART_TEXT: return g_art.have ? g_art.text : art_text(t->signal);
    case LCOL_BG: return t->bg;
    case LCOL_SURFACE: return t->surface;
    case LCOL_TEXT: return t->text;
    case LCOL_TEXT_MUTED: return t->text_muted;
    case LCOL_SELECT_BG: return t->select_bg;
    case LCOL_SELECT_FG: return t->select_fg;
    case LCOL_SIGNAL: return t->signal;
    case LCOL_INFO: return t->info;
    case LCOL_MODE: return t->mode;
    case LCOL_BATTERY: return t->battery;
    case LCOL_WARNING: return t->warning;
    case LCOL_DANGER: return t->danger;
    case LCOL_ARTIST: return t->artist;
    case LCOL_ALBUM: return t->album;
    case LCOL_CHIP_BG: return t->chip_bg;
    case LCOL_CHIP_FG: return t->chip_fg;
    default: return c.rgb & 0xFFFFFF;
    }
}

/* ---------- reading ---------- */

/* The keys, and the kinds of element each is for (bit LK_*; K_SCREEN: [screen]) */
enum { K_X, K_Y, K_W, K_H, K_RIGHT, K_BOTTOM, K_WHEN, K_OPACITY, K_BG, K_COLOR, K_RADIUS, K_BORDER, K_BORDER_COLOR,
       K_TEXT, K_FONT, K_ALIGN, K_VALIGN, K_WRAP, K_LINES, K_OVERFLOW, K_PAD, K_BETWEEN, K_GIVES_WAY, K_FILE, K_SIZE, K_SHADOW,
       K_PAUSE, K_SOURCE, K_STYLE, K_SEGMENTS, K_GAP, K_MARKER, K_MARKER_COLOR, K_KNOB, K_ENDS_BEFORE, K_LEFT_OF,
       K_SPACE, K_BELOW, K_FACE, K_FRAMES, K_FPS, K_COLUMNS, K_CASE, K_HIDE, K_BARS, K_PEAK, K_PEAK_COLOR, K_PLAY_COLOR, K_FROM, K_TO, K_HAND, K_DOT, K_INNER, K_SPIN, K_CHARS, K_LETTER_SPACE, K_LINE_SPACE, K_SHADOW_COLOR, K_SHADOW_OFFSET, K_PAUSE_IMAGE, K_PAUSE_COLOR, K_STEPS, K_RIGHT_OF, K_N };
#define B(k) (1u << LK_##k)
#define ALL (B(BOX) | B(TEXT) | B(IMAGE) | B(COVER) | B(PROGRESS) | B(ICONS) | B(METER) | B(DIAL))
static const struct { const char *name; unsigned kinds; } KEYS[K_N] = {
    [K_X] = {"x", ALL}, [K_Y] = {"y", ALL}, [K_W] = {"w", B(BOX) | B(TEXT) | B(PROGRESS) | B(METER)},
    [K_H] = {"h", B(BOX) | B(TEXT) | B(PROGRESS) | B(ICONS) | B(METER)}, [K_RIGHT] = {"right", ALL}, [K_BOTTOM] = {"bottom", ALL},
    [K_WHEN] = {"when", ALL}, [K_OPACITY] = {"opacity", ALL},
    [K_BG] = {"bg", B(BOX) | B(TEXT) | B(COVER) | B(PROGRESS) | B(METER)},
    [K_COLOR] = {"color", B(TEXT) | B(COVER) | B(PROGRESS) | B(ICONS) | B(METER) | B(DIAL) | B(IMAGE)},
    [K_RADIUS] = {"radius", B(BOX) | B(TEXT) | B(IMAGE) | B(COVER) | B(PROGRESS) | B(METER)},
    [K_BORDER] = {"border", B(BOX) | B(TEXT) | B(IMAGE) | B(COVER) | B(PROGRESS)},
    [K_BORDER_COLOR] = {"border_color", B(BOX) | B(TEXT) | B(IMAGE) | B(COVER) | B(PROGRESS)},
    [K_TEXT] = {"text", B(TEXT)}, [K_FONT] = {"font", B(TEXT) | B(PROGRESS)}, [K_ALIGN] = {"align", B(TEXT)},
    [K_VALIGN] = {"valign", B(TEXT)}, [K_WRAP] = {"wrap", B(TEXT)}, [K_LINES] = {"lines", B(TEXT)},
    [K_OVERFLOW] = {"overflow", B(TEXT)},
    [K_PAD] = {"pad", B(TEXT)}, [K_BETWEEN] = {"between", B(TEXT)}, [K_GIVES_WAY] = {"gives_way_to", B(TEXT)},
    [K_FILE] = {"file", B(IMAGE)}, [K_SIZE] = {"size", B(COVER) | B(DIAL)}, [K_SHADOW] = {"shadow", B(COVER)},
    [K_PAUSE] = {"pause", B(COVER)}, [K_SOURCE] = {"source", B(PROGRESS) | B(IMAGE) | B(DIAL)}, [K_STYLE] = {"style", B(PROGRESS)},
    [K_SEGMENTS] = {"segments", B(PROGRESS) | B(METER)}, [K_GAP] = {"gap", B(PROGRESS) | B(ICONS) | B(METER)}, [K_MARKER] = {"marker", B(PROGRESS)},
    [K_MARKER_COLOR] = {"marker_color", B(PROGRESS)}, [K_KNOB] = {"knob", B(PROGRESS)},
    [K_ENDS_BEFORE] = {"ends_before", B(TEXT)}, [K_LEFT_OF] = {"left_of", B(ICONS)}, [K_SPACE] = {"space", B(TEXT) | B(ICONS)},
    [K_BELOW] = {"below", B(TEXT) | B(BOX) | B(IMAGE)}, [K_RIGHT_OF] = {"right_of", B(IMAGE)},
    [K_FACE] = {"face", B(TEXT) | B(PROGRESS)},
    [K_FRAMES] = {"frames", B(IMAGE)}, [K_FPS] = {"fps", B(IMAGE)}, [K_COLUMNS] = {"columns", B(IMAGE)},
    [K_CASE] = {"case", B(TEXT)},
    [K_HIDE] = {"hide", B(ICONS)},
    [K_BARS] = {"bars", B(METER)}, [K_PEAK] = {"peak", B(METER)}, [K_PEAK_COLOR] = {"peak_color", B(METER)},
    [K_PLAY_COLOR] = {"play_color", B(ICONS)},
    [K_FROM] = {"from", B(DIAL)}, [K_TO] = {"to", B(DIAL)}, [K_HAND] = {"hand", B(DIAL)}, [K_DOT] = {"dot", B(DIAL)},
    [K_INNER] = {"inner", B(DIAL)}, [K_SPIN] = {"spin", B(COVER)}, [K_CHARS] = {"chars", B(PROGRESS)},
    [K_LETTER_SPACE] = {"letter_space", B(TEXT)}, [K_LINE_SPACE] = {"line_space", B(TEXT)},
    [K_SHADOW_COLOR] = {"shadow_color", B(COVER)}, [K_SHADOW_OFFSET] = {"shadow_offset", B(COVER)},
    [K_PAUSE_IMAGE] = {"pause_image", B(COVER)}, [K_PAUSE_COLOR] = {"pause_color", B(COVER)},
    [K_STEPS] = {"steps", B(IMAGE)},
};
/* ...and the ones a state may change, as the properties they are */
static const struct { int key, prop; } STATE_KEYS[] = {
    {K_COLOR, LP_COLOR}, {K_BG, LP_BG}, {K_OPACITY, LP_OPACITY}, {K_TEXT, LP_TEXT}, {K_FILE, LP_FILE},
    {K_BORDER_COLOR, LP_BORDER_COLOR}, {K_X, LP_X}, {K_Y, LP_Y}, {K_RIGHT, LP_RIGHT}, {K_BOTTOM, LP_BOTTOM},
};

typedef struct {
    layout_t *l;
    char *err;
    size_t errcap;
    int bad, line;
    unsigned where;                             /* this screen's bit in the names' "where" */
    uint16_t ref_between[LAYOUT_MAX_ELEMS][2];  /* names (pool) until every element is read */
    uint16_t ref_gives[LAYOUT_MAX_ELEMS], ref_below[LAYOUT_MAX_ELEMS];
    uint16_t ref_ends[LAYOUT_MAX_ELEMS], ref_left[LAYOUT_MAX_ELEMS], ref_right[LAYOUT_MAX_ELEMS];
    uint8_t said[LAYOUT_MAX_ELEMS];             /* its text or picture was given, and refused: not also "missing" */
    uint8_t said_font[LAYOUT_MAX_ELEMS];        /* its font or face was given (a bar's: only in characters) */
    int rows_line;                              /* [list] rows: its line (0: not said), checked with tiles at the end */
    int face_line;                              /* [list] face = extra: its line, checked with the fonts at the end */
} parse_t;

static void fail(parse_t *p, const char *fmt, ...)
{
    p->bad++;
    if (!p->err || !p->errcap) return;
    size_t len = strlen(p->err);
    if (len + 1 >= p->errcap) return;
    int n = p->line ? snprintf(p->err + len, p->errcap - len, "line %d: ", p->line) : 0;
    if (n < 0 || len + (size_t)n + 1 >= p->errcap) return;
    len += (size_t)n;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->err + len, p->errcap - len, fmt, ap);
    va_end(ap);
    len = strlen(p->err);
    if (len + 1 < p->errcap) { p->err[len] = '\n'; p->err[len + 1] = '\0'; }
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

static int pick(const char *v, const char *const *opts, int n)
{
    for (int i = 0; i < n; i++) if (!strcmp(v, opts[i])) return i;
    return -1;
}

/* The names of a list, for a message: "left, center, right" */
static const char *names(const char *const *opts, int n)
{
    static char b[800];
    b[0] = '\0';
    for (int i = 0; i < n; i++) snprintf(b + strlen(b), sizeof b - strlen(b), "%s%s", i ? ", " : "", opts[i]);
    return b;
}

static uint16_t pool_add(parse_t *p, const char *s)
{
    layout_t *l = p->l;
    size_t n = strlen(s) + 1;
    if ((size_t)l->pool_len + n > sizeof l->pool) { fail(p, "the layout's texts are too long together"); return 0; }
    memcpy(l->pool + l->pool_len, s, n);
    uint16_t at = (uint16_t)l->pool_len;
    l->pool_len += (int)n;
    return at;
}

/* Digits, with a sign in front or not: nothing else (strtol let " 5" through,
 * the stand-alone checker didn't) */
static int digits(const char *v)
{
    if (*v == '+' || *v == '-') v++;
    if (!*v) return 0;
    for (; *v; v++) if (!isdigit((unsigned char)*v)) return 0;
    return 1;
}

/* v is a whole number from lo to hi (1), into *out; or not (0, and nothing said) */
static int whole(const char *v, int lo, int hi, int *out)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (!digits(v) || *end || n < lo || n > hi) return 0;
    *out = (int)n;
    return 1;
}

/* A whole number from lo to hi */
static int number(parse_t *p, const char *what, const char *v, int lo, int hi, int *out)
{
    if (!whole(v, lo, hi, out)) { fail(p, "%s = %s: a whole number from %d to %d", what, v, lo, hi); return -1; }
    return 0;
}

/* ...into a byte or a 16-bit place of the layout, left as it was if v isn't one */
static void number_u8(parse_t *p, const char *what, const char *v, int lo, int hi, uint8_t *out)
{
    int n = 0;
    if (!number(p, what, v, lo, hi, &n)) *out = (uint8_t)n;
}

static void number_i16(parse_t *p, const char *what, const char *v, int lo, int hi, int16_t *out)
{
    int n = 0;
    if (!number(p, what, v, lo, hi, &n)) *out = (int16_t)n;
}

static int color(parse_t *p, const char *what, const char *v, layout_color_t *out)
{
    int role = pick(v, LAYOUT_COLORS, LCOL_N);
    if (role >= 0 && LCOL_IS_ART(role) && p->l->screen != LAYOUT_NOWPLAYING && p->l->screen != LAYOUT_HEADER) {
        fail(p, "%s = %s: the cover's colours are for Now Playing and the header", what, v);
        return -1;
    }
    if (role >= 0) { out->set = 1; out->role = (uint8_t)role; out->rgb = 0; return 0; }
    int hex = v[0] == '#' && strlen(v) == 7;
    for (int i = 1; hex && i < 7; i++) hex = isxdigit((unsigned char)v[i]) != 0;
    if (!hex) {
        fail(p, "%s = %s: one of the theme's colours (%s) or #RRGGBB", what, v, names(LAYOUT_COLORS, LCOL_N));
        return -1;
    }
    out->set = 1;
    out->role = LCOL_OWN;
    out->rgb = (uint32_t)strtoul(v + 1, NULL, 16);
    return 0;
}

/* A text size: one of the theme's, or px of its font */
static void font(parse_t *p, const char *what, const char *v, uint8_t *role, int16_t *px)
{
    int r = pick(v, LAYOUT_FONTS, LFONT_N), n = 0;
    if (r >= 0) { *role = (uint8_t)r; return; }
    if (!whole(v, 8, 120, &n)) {
        fail(p, "%s = %s: one of the theme's text sizes (%s) or a size in px from 8 to 120", what, v, names(LAYOUT_FONTS, LFONT_N));
        return;
    }
    *role = LFONT_PX;
    *px = (int16_t)n;
}

/* One of the words opts into *out (its place in them); if not, `what = v: said`
 * (the words as a message says them: "yes or no") */
static int word(parse_t *p, const char *what, const char *v, const char *const *opts, int n, const char *said, uint8_t *out)
{
    int r = pick(v, opts, n);
    if (r < 0) { fail(p, "%s = %s: %s", what, v, said); return -1; }
    *out = (uint8_t)r;
    return 0;
}

static int yes_no(parse_t *p, const char *what, const char *v, uint8_t *out)
{
    static const char *const yn[] = {"no", "yes"};
    return word(p, what, v, yn, 2, "yes or no", out);
}

/* One of the words opts (as `what = v: a, b, c` if not) into *out */
static int choice(parse_t *p, const char *what, const char *v, const char *const *opts, int n, uint8_t *out)
{
    return word(p, what, v, opts, n, names(opts, n), out);
}

/* "left", "right" or "none": a line at a row's edge (LEDGE_*) */
static void edge(parse_t *p, const char *what, const char *v, uint8_t *out)
{
    static const char *const sides[] = {"none", "left", "right"};
    word(p, what, v, sides, 3, "left, right or none", out);
}

/* The theme's font or its [font] extra (LFACE_*) */
static int face(parse_t *p, const char *what, const char *v, uint8_t *out)
{
    static const char *const faces[] = {"main", "extra"};
    return word(p, what, v, faces, 2, "main or extra", out);
}

/* A corner: the theme's, a pill's, or px from 0 to 120 (LAYOUT_RADIUS_*) */
static void radius(parse_t *p, const char *what, const char *v, int16_t *out)
{
    if (!strcmp(v, "theme")) *out = LAYOUT_RADIUS_THEME;
    else if (!strcmp(v, "pill")) *out = LAYOUT_RADIUS_PILL;
    else number_i16(p, what, v, 0, 120, out);
}

/* "playing" or "!radio" */
static int cond(parse_t *p, char *v, layout_cond_t *out)
{
    v = trim(v);
    int neg = *v == '!';
    if (neg) v = trim(v + 1);
    int f = pick(v, LAYOUT_FLAGS, LF_N);
    if (f < 0 || !(FLAG_WHERE[f] & p->where)) {
        if (f >= 0) fail(p, "the state \"%s\" isn't known on this screen (%s)", v, SCREEN_NAMES[p->l->screen]);
        else fail(p, "\"%s\" is not a state (the states: %s)", v, names(LAYOUT_FLAGS, LF_N));
        return -1;
    }
    out->flag = (uint8_t)f;
    out->neg = (uint8_t)neg;
    return 0;
}

/* A text's calls are all known: "{title}", and "{{" for a brace */
static int text_ok(parse_t *p, const char *what, const char *v)
{
    for (const char *s = v; *s; s++) {
        if (*s != '{') continue;
        if (s[1] == '{') { s++; continue; }
        const char *end = strchr(s, '}');
        char name[32];
        if (!end || end - s - 1 >= (int)sizeof name || end == s + 1) {
            fail(p, "%s = %s: a \"{\" opens a call, as {title} (write {{ for a brace itself)", what, v);
            return -1;
        }
        memcpy(name, s + 1, (size_t)(end - s - 1));
        name[end - s - 1] = '\0';
        int c = pick(name, LAYOUT_CALLS, LC_N);
        if (c < 0) { fail(p, "{%s} is not a call (the calls: %s)", name, names(LAYOUT_CALLS, LC_N)); return -1; }
        if (!(CALL_WHERE[c] & p->where)) {
            fail(p, "{%s} isn't known on this screen (%s)", name, SCREEN_NAMES[p->l->screen]);
            return -1;
        }
        s = end;
    }
    return 0;
}

/* A picture of the theme's: a PNG inside its folder */
static int picture_ok(parse_t *p, const char *what, const char *v)
{
    size_t n = strlen(v);
    if (!n || v[0] == '/' || v[0] == '\\' || strstr(v, "..") || strchr(v, ':')) {
        fail(p, "%s = %s: a file inside the theme's folder", what, v);
        return -1;
    }
    if (n < 5 || strcasecmp(v + n - 4, ".png")) { fail(p, "%s = %s: a PNG picture (.png)", what, v); return -1; }
    if (n > LAYOUT_PICTURE_NAME_MAX) { fail(p, "%s: a picture's name of %d characters at most", what, LAYOUT_PICTURE_NAME_MAX); return -1; }
    return 0;
}

static void elem_defaults(layout_elem_t *e, int kind)
{
    memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind;
    e->x = e->y = e->w = e->h = e->right = e->bottom = LAYOUT_UNSET;
    e->opacity = 100;
    e->h_font = -1;
    e->between[0] = e->between[1] = e->gives_way = e->ends_before = e->left_of = e->below = e->right_of = -1;
    if (kind == LK_TEXT) {
        e->font = LFONT_BODY;
        e->color = (layout_color_t){1, LCOL_TEXT, 0};
        e->space = 8;
    } else if (kind == LK_DIAL) {              /* a dot of the text's colour, a knob's travel: 7 o'clock to 5 */
        e->color = (layout_color_t){1, LCOL_TEXT, 0};
        e->from = -135;
        e->to = 135;
        e->dot = 5;
    } else if (kind == LK_METER) {             /* ten bars of the text's colour, 2 px apart, solid */
        e->color = (layout_color_t){1, LCOL_TEXT, 0};
        e->marker_color = (layout_color_t){1, LCOL_SIGNAL, 0};
        e->bars = 10;
        e->gap = 2;
    } else if (kind == LK_ICONS) {
        e->w = LAYOUT_ICONS_W;
        e->h = 20;
        e->gap = 6;
        e->space = 6;
    } else if (kind == LK_COVER) {
        e->w = e->h = 136;
        e->bg = (layout_color_t){1, LCOL_OWN, 0x2B3F63};      /* with no picture: a quiet blue, and the icon on it */
        e->color = (layout_color_t){1, LCOL_OWN, 0xC9D4E8};
        e->radius = LAYOUT_RADIUS_THEME;
        e->shadow = LSHADOW_THEME;
        e->shadow_off = 4;
        e->shadow_color = (layout_color_t){1, LCOL_OWN, 0x0B0918};
        e->pause = 1;
    } else if (kind == LK_PROGRESS) {
        e->font = LFONT_BODY;                  /* (written in characters: style = text) */
        e->color = (layout_color_t){1, LCOL_SIGNAL, 0};
        e->bg = (layout_color_t){1, LCOL_SURFACE, 0};
        e->marker_color = (layout_color_t){1, LCOL_TEXT, 0};
        e->radius = 3;
        e->segments = 24;
        e->gap = 2;
        e->marker = 1;
    }
}

/* One "key = value" of an element; `what` is "[text title] key" for messages */
static void elem_key(parse_t *p, int idx, int key, const char *what, char *v)
{
    layout_elem_t *e = &p->l->el[idx];
    int n = 0;
    switch (key) {
    case K_X: number_i16(p, what, v, 0, LAYOUT_SCREEN_W, &e->x); break;
    case K_Y: number_i16(p, what, v, 0, LAYOUT_SCREEN_H, &e->y); break;
    case K_RIGHT: number_i16(p, what, v, 0, LAYOUT_SCREEN_W, &e->right); break;
    case K_BOTTOM: number_i16(p, what, v, 0, LAYOUT_SCREEN_H, &e->bottom); break;
    case K_W: number_i16(p, what, v, 1, LAYOUT_SCREEN_W, &e->w); break;
    case K_H: {
        int role = e->kind == LK_TEXT ? pick(v, LAYOUT_FONTS, LFONT_N) : -1;
        if (role >= 0) { e->h_font = (int8_t)role; e->h = LAYOUT_UNSET; }
        else if (!number(p, what, v, 1, LAYOUT_SCREEN_H, &n)) { e->h = (int16_t)n; e->h_font = -1; }
        break;
    }
    case K_WHEN: {
        e->n_when = 0;
        for (char *save = NULL, *tok = strtok_r(v, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            if (e->n_when == LAYOUT_MAX_WHEN) { fail(p, "%s: at most %d states", what, LAYOUT_MAX_WHEN); break; }
            if (!cond(p, tok, &e->when[e->n_when])) e->n_when++;
        }
        break;
    }
    case K_OPACITY: number_u8(p, what, v, 0, 100, &e->opacity); break;
    case K_BG: color(p, what, v, &e->bg); break;
    case K_COLOR: color(p, what, v, &e->color); break;
    case K_BORDER_COLOR: color(p, what, v, &e->border_color); break;
    case K_MARKER_COLOR: color(p, what, v, &e->marker_color); break;
    case K_RADIUS: radius(p, what, v, &e->radius); break;
    case K_BORDER: number_u8(p, what, v, 0, 8, &e->border); break;
    case K_TEXT: if (!text_ok(p, what, v)) e->text = pool_add(p, v); else p->said[idx] = 1; break;
    case K_FONT: font(p, what, v, &e->font, &e->font_px); p->said_font[idx] = 1; break;
    case K_ALIGN: {
        static const char *const o[] = {"left", "center", "right"};
        choice(p, what, v, o, 3, &e->align);
        break;
    }
    case K_VALIGN: {
        static const char *const o[] = {"top", "middle", "bottom", "caps"};
        choice(p, what, v, o, 4, &e->valign);
        break;
    }
    case K_OVERFLOW: {
        static const char *const o[] = {"dots", "scroll", "clip"};
        choice(p, what, v, o, 3, &e->overflow);
        break;
    }
    case K_WRAP: yes_no(p, what, v, &e->wrap); break;
    case K_LINES: number_u8(p, what, v, 2, 6, &e->lines); break;
    case K_PAD: number_i16(p, what, v, 0, 40, &e->pad); break;
    case K_LETTER_SPACE: if (!number(p, what, v, -4, 20, &n)) e->letter_space = (int8_t)n; break;
    case K_LINE_SPACE: if (!number(p, what, v, -8, 20, &n)) e->line_space = (int8_t)n; break;
    case K_BETWEEN: {
        char *comma = strchr(v, ',');
        if (!comma) { fail(p, "%s = %s: two texts' names, as: between = album, next", what, v); break; }
        *comma = '\0';
        p->ref_between[idx][0] = pool_add(p, trim(v));
        p->ref_between[idx][1] = pool_add(p, trim(comma + 1));
        break;
    }
    case K_GIVES_WAY: p->ref_gives[idx] = pool_add(p, v); break;
    case K_CASE: {
        static const char *const cases[] = {"normal", "upper"};
        choice(p, what, v, cases, 2, &e->upper);
        break;
    }
    case K_FACE: p->said_font[idx] = 1; face(p, what, v, &e->face); break;
    case K_BELOW: {                                   /* "below = title" or "below = title, 4" */
        char *comma = strchr(v, ',');
        if (comma) {
            *comma = '\0';
            if (number(p, what, trim(comma + 1), 0, 40, &n)) break;
            e->below_gap = (int8_t)n;
        }
        p->ref_below[idx] = pool_add(p, trim(v));
        break;
    }
    case K_RIGHT_OF: {                                /* "right_of = format" or "right_of = format, 10" */
        char *comma = strchr(v, ',');
        e->right_of_gap = 6;
        if (comma) {
            *comma = '\0';
            if (number(p, what, trim(comma + 1), 0, 40, &n)) break;
            e->right_of_gap = (int8_t)n;
        }
        p->ref_right[idx] = pool_add(p, trim(v));
        break;
    }
    case K_ENDS_BEFORE: p->ref_ends[idx] = pool_add(p, v); break;
    case K_LEFT_OF: p->ref_left[idx] = pool_add(p, v); break;
    case K_SPACE: number_i16(p, what, v, 0, 40, &e->space); break;
    case K_FILE:
    case K_KNOB: if (!picture_ok(p, what, v)) e->file = pool_add(p, v); else p->said[idx] = 1; break;
    case K_SIZE: if (!number(p, what, v, e->kind == LK_DIAL ? 8 : 34, LAYOUT_SCREEN_H, &n)) e->w = e->h = (int16_t)n; break;
    case K_FROM: number_i16(p, what, v, -360, 360, &e->from); break;
    case K_TO: number_i16(p, what, v, -360, 360, &e->to); break;
    case K_HAND: {
        static const char *const o[] = {"dot", "needle"};
        choice(p, what, v, o, 2, &e->hand);
        break;
    }
    case K_DOT: number_u8(p, what, v, 1, 24, &e->dot); break;
    case K_INNER: number_u8(p, what, v, 0, 120, &e->inner); break;
    case K_SPIN: number_u8(p, what, v, 1, 60, &e->spin); break;
    case K_SHADOW: {
        static const char *const o[] = {"theme", "none", "hard"};
        choice(p, what, v, o, 3, &e->shadow);
        break;
    }
    case K_PAUSE: yes_no(p, what, v, &e->pause); break;
    case K_PAUSE_IMAGE: if (!picture_ok(p, what, v)) e->file = pool_add(p, v); break;   /* (a cover's file: its pause sign) */
    case K_PAUSE_COLOR: color(p, what, v, &e->marker_color); break;                      /* (a cover's marker_color: the bars') */
    case K_SHADOW_COLOR: color(p, what, v, &e->shadow_color); break;
    case K_SHADOW_OFFSET: number_u8(p, what, v, 1, 16, &e->shadow_off); break;
    case K_HIDE: {                                    /* the icons the row leaves out: "hide = play, shuffle" */
        char list[160];
        snprintf(list, sizeof list, "%s", v);
        for (char *save = NULL, *t = strtok_r(list, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
            t = trim(t);
            int r = pick(t, LAYOUT_ICONS, LAYOUT_ICON_N);
            if (r < 0) { fail(p, "%s = %s: %s", what, t, names(LAYOUT_ICONS, LAYOUT_ICON_N)); break; }
            e->hide |= (uint8_t)(1u << r);
        }
        break;
    }
    case K_SOURCE: {
        int r = pick(v, LAYOUT_SOURCES, LSRC_N);
        if (r < 0) fail(p, "%s = %s: %s", what, v, names(LAYOUT_SOURCES, LSRC_N));
        else if (e->kind == LK_IMAGE) e->follow = (uint8_t)(r + 1);
        else e->source = (uint8_t)r;
        break;
    }
    case K_STYLE: {
        static const char *const o[] = {"theme", "bar", "segments", "text"};
        choice(p, what, v, o, 4, &e->style);
        break;
    }
    case K_CHARS: {                                   /* "#.": two characters, the part done and the rest */
        int cps = 0;
        for (const unsigned char *s = (const unsigned char *)v; *s; s++) cps += (*s & 0xC0) != 0x80;
        if (cps != 2 || strchr(v, '{') || strchr(v, '}')) fail(p, "%s = %s: two characters, the part done and the rest, as #.", what, v);
        else e->chars = pool_add(p, v);
        break;
    }
    case K_SEGMENTS: number_u8(p, what, v, 2, 64, &e->segments); break;
    case K_FRAMES: number_u8(p, what, v, 2, 32, &e->frames); break;
    case K_FPS: number_u8(p, what, v, 1, 12, &e->fps); break;
    case K_COLUMNS: number_u8(p, what, v, 1, 32, &e->columns); break;
    case K_STEPS: number_u8(p, what, v, 2, 32, &e->steps); break;
    case K_GAP: number_u8(p, what, v, 0, 8, &e->gap); break;
    case K_BARS: number_u8(p, what, v, 2, LAYOUT_METER_BARS_MAX, &e->bars); break;
    case K_PEAK: yes_no(p, what, v, &e->peak); break;
    case K_PEAK_COLOR:
    case K_PLAY_COLOR: color(p, what, v, &e->marker_color); break;
    case K_MARKER: yes_no(p, what, v, &e->marker); break;
    default: break;
    }
}

/* "color.scrubbing = signal": the property while the state holds */
static void elem_state(parse_t *p, int idx, int key, char *flag, const char *what, char *v)
{
    layout_elem_t *e = &p->l->el[idx];
    int prop = -1;
    for (size_t i = 0; i < sizeof STATE_KEYS / sizeof STATE_KEYS[0]; i++)
        if (STATE_KEYS[i].key == key) prop = STATE_KEYS[i].prop;
    if (prop < 0) {
        fail(p, "%s: a state can change color, bg, border_color, opacity, text, file, x, y, right and bottom, not %s", what, KEYS[key].name);
        return;
    }
    /* (the cover's colour and ground are its square's, under the picture: its opacity, border and place change with a state) */
    if (e->kind == LK_COVER && (prop == LP_COLOR || prop == LP_BG)) {
        fail(p, "%s: a state can change the cover's opacity, border_color and place, not its %s", what, KEYS[key].name);
        return;
    }
    if (e->n_state == LAYOUT_MAX_STATES) { fail(p, "%s: at most %d lines like this for an element", what, LAYOUT_MAX_STATES); return; }
    layout_state_t st;
    memset(&st, 0, sizeof st);
    st.prop = (uint8_t)prop;
    int bad = p->bad, n = 0;
    cond(p, flag, &st.on);
    switch (prop) {
    case LP_COLOR:
    case LP_BG:
    case LP_BORDER_COLOR: color(p, what, v, &st.color); break;
    case LP_OPACITY: if (!number(p, what, v, 0, 100, &n)) st.v = (uint16_t)n; break;
    case LP_TEXT: if (!text_ok(p, what, v)) st.v = pool_add(p, v); break;
    case LP_FILE: if (!picture_ok(p, what, v)) st.v = pool_add(p, v); break;
    case LP_X: case LP_RIGHT: if (!number(p, what, v, 0, LAYOUT_SCREEN_W, &n)) st.v = (uint16_t)n; break;
    case LP_Y: case LP_BOTTOM: if (!number(p, what, v, 0, LAYOUT_SCREEN_H, &n)) st.v = (uint16_t)n; break;
    default: break;
    }
    if (bad == p->bad) e->state[e->n_state++] = st;
}

/* "[list] color.current = signal": a list's colour while a row's state holds */
static void list_state(parse_t *p, char *k, char *v)
{
    static const char *const which[LLC_N] = {"color", "value_color", "icon_color", "mark_color"};
    layout_t *l = p->l;
    char *dot = strchr(k, '.');
    *dot = '\0';
    int w = pick(k, which, LLC_N);
    char what[48];
    snprintf(what, sizeof what, "[list] %s.%s", k, dot + 1);
    if (w < 0) { fail(p, "%s: a row's state can change color, value_color, icon_color and mark_color", what); return; }
    if (l->list.n_state == LAYOUT_MAX_STATES) { fail(p, "%s: at most %d lines like this in [list]", what, LAYOUT_MAX_STATES); return; }
    layout_cond_t on;
    layout_color_t c;
    int bad = p->bad;
    cond(p, dot + 1, &on);
    color(p, what, v, &c);
    if (bad != p->bad) return;
    l->list.state[l->list.n_state].which = (uint8_t)w;
    l->list.state[l->list.n_state].on = on;
    l->list.state[l->list.n_state].color = c;
    l->list.n_state++;
}

static int find_elem(const layout_t *l, const char *id)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->el[i].id, id)) return i;
    return -1;
}

/* The first element of a kind among the first n (-1: none), and how many of it they have */
static int first_kind(const layout_t *l, int kind, int n)
{
    for (int k = 0; k < n; k++) if (l->el[k].kind == kind) return k;
    return -1;
}

static int count_kind(const layout_t *l, int kind, int n)
{
    int c = 0;
    for (int k = 0; k < n; k++) c += l->el[k].kind == kind;
    return c;
}

/* What only shows once the whole file is read: an element with what it needs,
 * and the elements it names */
static void finish(parse_t *p)
{
    layout_t *l = p->l;
    int W, H;                                       /* (the area its elements are placed in) */
    layout_cell(l, &W, &H);
    for (int i = 0; i < l->n; i++) {
        layout_elem_t *e = &l->el[i];
        char what[64];
        snprintf(what, sizeof what, "[%s %s]", LAYOUT_KINDS[e->kind], e->id);
        p->line = e->line;
        for (int k = 0; k < e->n_state; k++) {      /* a place in a state: moved from its own */
            int pr = e->state[k].prop;
            int16_t own = pr == LP_X ? e->x : pr == LP_Y ? e->y : pr == LP_RIGHT ? e->right : pr == LP_BOTTOM ? e->bottom : 0;
            if (pr >= LP_X && pr <= LP_BOTTOM && own == LAYOUT_UNSET) {
                static const char *const nm[] = {"x", "y", "right", "bottom"};
                fail(p, "%s: %s.%s%s moves it from its own %s: give it %s", what, nm[pr - LP_X],
                     e->state[k].on.neg ? "!" : "", LAYOUT_FLAGS[e->state[k].on.flag], nm[pr - LP_X], nm[pr - LP_X]);
            }
        }
        if (p->ref_between[i][0]) {
            int a = find_elem(l, l->pool + p->ref_between[i][0]), b = find_elem(l, l->pool + p->ref_between[i][1]);
            if (a < 0 || b < 0 || a == i || b == i || l->el[a].kind != LK_TEXT || l->el[b].kind != LK_TEXT)
                fail(p, "%s between: the names of two other texts of this layout", what);
            else if (e->y != LAYOUT_UNSET || e->bottom != LAYOUT_UNSET)
                fail(p, "%s: between places it; leave y and bottom out", what);
            else if (e->h == LAYOUT_UNSET)
                fail(p, "%s: between needs its height (h, in px)", what);
            else if (p->ref_between[a][0] || p->ref_between[b][0])
                fail(p, "%s between: two texts that have a place of their own (y or bottom), not between others", what);
            else { e->between[0] = (int8_t)a; e->between[1] = (int8_t)b; }
        }
        if (p->ref_below[i]) {
            int a = find_elem(l, l->pool + p->ref_below[i]);
            if (a < 0 || a >= i || (l->el[a].kind != LK_TEXT && l->el[a].kind != LK_BOX && l->el[a].kind != LK_IMAGE))
                fail(p, "%s below: the name of a text, box or picture before it in this layout", what);
            else if (e->y != LAYOUT_UNSET || e->bottom != LAYOUT_UNSET || p->ref_between[i][0])
                fail(p, "%s: below places it; leave y, bottom and between out", what);
            else e->below = (int8_t)a;
        }
        if (p->ref_right[i]) {
            int a = find_elem(l, l->pool + p->ref_right[i]);
            if (a < 0 || a >= i || l->el[a].kind != LK_TEXT)
                fail(p, "%s right_of: the name of a text before it in this layout", what);
            else if (e->x != LAYOUT_UNSET || e->right != LAYOUT_UNSET || e->y != LAYOUT_UNSET || e->bottom != LAYOUT_UNSET ||
                     p->ref_below[i])
                fail(p, "%s: right_of places it, across and down; leave x, right, y, bottom and below out", what);
            else e->right_of = (int8_t)a;
        }
        if (p->ref_gives[i]) {
            int a = find_elem(l, l->pool + p->ref_gives[i]);
            if (a < 0 || a == i || l->el[a].kind != LK_TEXT) fail(p, "%s gives_way_to: the name of another text of this layout", what);
            else e->gives_way = (int8_t)a;
        }
        if (p->ref_ends[i]) {
            int a = find_elem(l, l->pool + p->ref_ends[i]);
            if (a < 0 || a == i || (l->el[a].kind != LK_TEXT && l->el[a].kind != LK_ICONS))
                fail(p, "%s ends_before: the name of another text of this layout, or of its icons", what);
            else if (e->x == LAYOUT_UNSET || e->w != LAYOUT_UNSET || e->right != LAYOUT_UNSET)
                fail(p, "%s: ends_before gives its width, from x; leave w and right out", what);
            else e->ends_before = (int8_t)a;
        }
        if (p->ref_left[i]) {
            int a = find_elem(l, l->pool + p->ref_left[i]);
            if (a < 0 || l->el[a].kind != LK_TEXT) fail(p, "%s left_of: the name of a text of this layout", what);
            else if (e->x != LAYOUT_UNSET || e->right != LAYOUT_UNSET) fail(p, "%s: left_of places it; leave x and right out", what);
            else e->left_of = (int8_t)a;
        }
        int has_w = e->w != LAYOUT_UNSET || (e->x != LAYOUT_UNSET && e->right != LAYOUT_UNSET) || e->ends_before >= 0;
        int has_h = e->h != LAYOUT_UNSET || (e->y != LAYOUT_UNSET && e->bottom != LAYOUT_UNSET);
        /* both ends given: the size between them, which must be there (x + right past the width left it below 0) */
        if (e->x != LAYOUT_UNSET && e->right != LAYOUT_UNSET && e->w == LAYOUT_UNSET && W - e->x - e->right < 1)
            fail(p, "%s: x %d and right %d leave it no width (the area is %d px wide)", what, e->x, e->right, W);
        if (e->y != LAYOUT_UNSET && e->bottom != LAYOUT_UNSET && e->h == LAYOUT_UNSET && H - e->y - e->bottom < 1)
            fail(p, "%s: y %d and bottom %d leave it no height (the area is %d px high)", what, e->y, e->bottom, H);
        if (e->x == LAYOUT_UNSET && e->right == LAYOUT_UNSET && !p->ref_left[i] && !p->ref_right[i])
            fail(p, "%s: where it is across the screen (x, or right)", what);
        if (e->y == LAYOUT_UNSET && e->bottom == LAYOUT_UNSET && e->between[0] < 0 && !p->ref_between[i][0] && !p->ref_below[i] &&
            !p->ref_right[i])
            fail(p, "%s: where it is down the screen (y, or bottom)", what);
        if (e->border && !e->border_color.set) e->border_color = (layout_color_t){1, LCOL_TEXT_MUTED, 0};
        switch (e->kind) {
        case LK_BOX:
            if (!has_w || !has_h) fail(p, "%s: a box needs its size (w and h)", what);
            if (!e->bg.set && !e->border) fail(p, "%s: a box needs a colour (bg) or a border", what);
            break;
        case LK_TEXT:
            if (!e->text && !p->said[i]) fail(p, "%s: what it says (text = ...)", what);
            if (e->face == LFACE_EXTRA && e->font != LFONT_PX) fail(p, "%s: face = extra needs its size in px (font = 40)", what);
            if (e->lines && (e->h != LAYOUT_UNSET || e->h_font >= 0 || e->bottom != LAYOUT_UNSET || e->between[0] >= 0))
                fail(p, "%s: lines works out its height, from y down; leave h, bottom and between out", what);
            else if (e->lines && !has_w) fail(p, "%s: a text of several lines needs its width (w)", what);
            else if (e->lines) e->wrap = 1;
            if (e->wrap && !has_h && !e->lines) fail(p, "%s: a wrapped text needs how tall it is (lines, or h in px)", what);
            if (e->wrap && !e->lines && !has_w) fail(p, "%s: a wrapped text needs its width (w)", what);
            if (e->wrap && e->h_font >= 0) fail(p, "%s: h as a text size is for one line; a wrapped text needs h in px", what);
            if (e->overflow == LOVER_SCROLL && !has_w) fail(p, "%s: a scrolling text needs its width (w)", what);
            if (e->overflow == LOVER_SCROLL && e->wrap) fail(p, "%s: a text scrolls or wraps, not both", what);
            break;
        case LK_IMAGE:
            if (!e->file && !p->said[i]) fail(p, "%s: its picture (file = name.png)", what);
            if (e->fps && !e->frames) fail(p, "%s: fps is for a strip of frames (frames = 2 to 32)", what);
            if (e->follow && !e->frames) fail(p, "%s: source is for a strip of frames (frames = 2 to 32)", what);
            else if (e->follow && e->fps && !e->steps)
                fail(p, "%s: a strip moves by fps or follows its source; both at once take steps (its rows, down)", what);
            if (e->steps && !(e->frames && e->fps && e->follow))
                fail(p, "%s: steps is for a strip that turns and follows a value at once: frames, fps and source with it", what);
            else if (e->steps && e->columns) fail(p, "%s: a strip with steps has its frames across and its steps down: leave columns out", what);
            if (e->frames && !e->fps && !e->follow) e->fps = 4;
            if (e->columns && !e->frames) fail(p, "%s: columns is for a strip of frames (frames = 2 to 32)", what);
            else if (e->columns > e->frames) fail(p, "%s: columns %d, more than its %d frames", what, e->columns, e->frames);
            if (e->frames && !e->columns) e->columns = e->frames;
            break;
        case LK_COVER: {
            int k = first_kind(l, LK_COVER, i);
            if (k >= 0) fail(p, "%s: a layout has one cover ([cover %s] is it)", what, l->el[k].id);
            break;
        }
        case LK_PROGRESS:
            if (e->style == LSTYLE_TEXT) {             /* written in characters: as wide as w, a line of its font high */
                if (!has_w) fail(p, "%s: a bar in characters needs its width (w)", what);
                if (e->face == LFACE_EXTRA && e->font != LFONT_PX) fail(p, "%s: face = extra needs its size in px (font = 40)", what);
            } else {
                if (!has_w || !has_h) fail(p, "%s: a progress bar needs its size (w and h)", what);
                if (e->chars || p->said_font[i]) fail(p, "%s: chars, font and face are for a bar in characters (style = text)", what);
            }
            if (l->screen == LAYOUT_HEADER && e->source == LSRC_POSITION)
                fail(p, "%s: in the header a bar shows the battery (source = battery)", what);
            /* (each may be 64 segments, an object each: a few bars, not 48) */
            if (count_kind(l, LK_PROGRESS, i + 1) == LAYOUT_MAX_BARS + 1) fail(p, "%s: at most %d progress bars in a layout", what, LAYOUT_MAX_BARS);
            break;
        case LK_DIAL:
            if (e->w == LAYOUT_UNSET) fail(p, "%s: a dial needs its size (size)", what);
            else if (e->dot * 2 > e->w) fail(p, "%s: a dot of %d px in a dial of %d", what, e->dot, e->w);
            else if (e->hand == LHAND_NEEDLE && e->inner * 2 >= e->w) fail(p, "%s: a needle from %d px out, in a dial of %d", what, e->inner, e->w);
            if (e->from == e->to) fail(p, "%s: from and to are the same angle", what);
            else if (abs(e->to - e->from) > 360) fail(p, "%s: from %d to %d is more than a turn", what, e->from, e->to);
            if (l->screen == LAYOUT_HEADER && e->source == LSRC_POSITION)
                fail(p, "%s: in the header a dial shows the battery or the volume (source = battery or volume)", what);
            break;
        case LK_METER:
            if (!has_w || !has_h) fail(p, "%s: a meter needs its size (w and h)", what);
            else if (e->bars + (e->bars - 1) * e->gap > e->w)
                fail(p, "%s: %d bars %d px apart need %d px across; it is %d", what, e->bars, e->gap, e->bars + (e->bars - 1) * e->gap, e->w);
            else if (e->segments && e->segments * 2 - 1 > e->h)
                fail(p, "%s: %d segments need %d px down; it is %d", what, e->segments, e->segments * 2 - 1, e->h);
            if (count_kind(l, LK_METER, i + 1) == LAYOUT_MAX_METERS + 1) fail(p, "%s: at most %d meters in a layout", what, LAYOUT_MAX_METERS);
            break;
        case LK_ICONS: {
            if (l->screen == LAYOUT_NOWPLAYING && !l->no_header)
                fail(p, "%s: the status icons are the header's; on Now Playing they need [screen] header = hide", what);
            int k = first_kind(l, LK_ICONS, i);
            if (k >= 0) fail(p, "%s: a header has one row of icons ([icons %s] is it)", what, l->el[k].id);
            break;
        }
        default: break;
        }
    }
    p->line = 0;
}

/* (what rows may be on Home, said where a list's may not) */
#define TILE_ROWS_TOO(screen) ((screen) == LAYOUT_HOME ? " (2 to 4 with tiles)" : "")
_Static_assert(LAYOUT_TILE_ROWS_MIN == 2 && LAYOUT_TILE_ROWS_MAX == 4, "TILE_ROWS_TOO says them");

/* A list's rows a screen, now that it is known whether they are rows of tiles; and the tiles' size */
static void list_rows(parse_t *p)
{
    layout_t *l = p->l;
    int line = p->line;
    p->line = p->rows_line;
    if (l->list.tiles && !p->rows_line) l->list.rows = LAYOUT_TILE_ROWS;
    else if (l->list.tiles && l->list.rows > LAYOUT_TILE_ROWS_MAX) {
        fail(p, "[list] rows = %d with tiles: a whole number from %d to %d", l->list.rows, LAYOUT_TILE_ROWS_MIN, LAYOUT_TILE_ROWS_MAX);
        l->list.rows = LAYOUT_TILE_ROWS;
    } else if (!l->list.tiles && p->rows_line && l->list.rows < LAYOUT_ROWS_MIN) {
        fail(p, "[list] rows = %d: a whole number from %d to %d%s", l->list.rows, LAYOUT_ROWS_MIN, LAYOUT_ROWS_MAX, TILE_ROWS_TOO(l->screen));
        l->list.rows = 5;
    }
    p->line = p->face_line;
    if (l->list.face == LFACE_EXTRA && l->list.font != LFONT_PX && l->list.value_font != LFONT_PX)
        fail(p, "[list] face = extra needs font or value_font in px (font = 20)");
    p->line = line;
    int w, h;
    layout_tile(l, &w, &h);
    if (l->list.tiles && (w < LAYOUT_TILE_MIN_W || h < LAYOUT_TILE_MIN_H))
        fail(p, "[list] tiles = %d and rows = %d leave tiles of %d x %d px: at least %d x %d (fewer tiles across or rows, "
                "or a smaller margin, gap or top)", l->list.tiles, l->list.rows, w, h, LAYOUT_TILE_MIN_W, LAYOUT_TILE_MIN_H);
}

/* A list's own parts before its layout says anything of them: Fathom's own rows */
static void list_defaults(layout_t *l)
{
    l->list.rows = 5;
    l->list.gap = 4;
    l->list.margin_l = l->list.margin_r = 6;
    l->list.font = LFONT_BODY;
    l->list.value_font = LFONT_VALUE;
    l->list.color = (layout_color_t){1, LCOL_TEXT, 0};
    l->list.value_color = l->list.icon_color = (layout_color_t){1, LCOL_TEXT_MUTED, 0};
    l->list.mark_color = (layout_color_t){1, LCOL_SIGNAL, 0};
    l->list.selected_color = (layout_color_t){1, LCOL_SELECT_FG, 0};
    l->list.sel_bg = (layout_color_t){1, LCOL_SELECT_BG, 0};
    l->list.sel_radius = LAYOUT_RADIUS_THEME;
    l->list.sel_line = 2;
    l->list.tile_pad = LAYOUT_TILE_PAD;
    l->list.sel_edge_w = l->list.mark_edge_w = 3;
    l->list.sel_edge_color = (layout_color_t){1, LCOL_SIGNAL, 0};
    l->list.sb_color = (layout_color_t){1, LCOL_TEXT_MUTED, 0};
    l->list.sb_opacity = 60;
    l->list.sb_w = 3;
    l->list.sb_right = 1;
    l->list.sb_radius = 2;
}

/* The sections a layout has: [layout], [screen], a list's [list], [selection] and [scrollbar], and
 * an element's; SEC_SKIP, one refused (its lines say nothing more) */
enum { SEC_NONE, SEC_LAYOUT, SEC_SCREEN, SEC_LIST, SEC_SELECTION, SEC_SCROLLBAR, SEC_ELEM, SEC_SKIP };

/* A section's line, "[kind name]" (t, trimmed): the section it starts. An element's is made here:
 * *cur is its number, and what its "[kind name]" for messages. */
static int section(parse_t *p, char *t, int *cur, char *what, size_t whatcap)
{
    layout_t *l = p->l;
    int is_list = layout_is_list(l->screen);
    char *end = strchr(t, ']');
    if (!end || end[1]) { fail(p, "a section is written [kind name], alone on its line"); return SEC_SKIP; }
    *end = '\0';
    char *name = trim(t + 1);
    if (!strcmp(name, "layout")) return SEC_LAYOUT;
    if (!strcmp(name, "screen")) return SEC_SCREEN;
    if (is_list && !strcmp(name, "list")) return SEC_LIST;
    if (is_list && !strcmp(name, "selection")) return SEC_SELECTION;
    if (is_list && !strcmp(name, "scrollbar")) return SEC_SCROLLBAR;
    char *sp = name;
    while (*sp && !isspace((unsigned char)*sp)) sp++;
    char *id = *sp ? trim(sp + 1) : sp;
    *sp = '\0';
    int kind = pick(name, LAYOUT_KINDS, LK_N);
    if (kind < 0) { fail(p, "[%s]: not a kind of element (%s)", name, names(LAYOUT_KINDS, LK_N)); return SEC_SKIP; }
    if (!(KIND_WHERE[kind] & p->where)) {
        fail(p, "[%s %s]: %s", name, id, (p->where & WHERE_LIST) ? "a list's layout has boxes and pictures; its texts are Fathom's"
                                         : kind == LK_COVER ? "the cover is Now Playing's"
                                         : kind == LK_METER ? "a meter is Now Playing's"
                                         : kind == LK_DIAL ? "a dial is Now Playing's or the header's" : "the status icons are the header's");
        return SEC_SKIP;
    }
    int ok = *id && strlen(id) < sizeof l->el[0].id;
    for (const char *c = id; *c; c++) ok = ok && (isalnum((unsigned char)*c) || *c == '_' || *c == '-');
    if (!ok) { fail(p, "[%s %s]: an element needs a name of its own, of letters, digits, _ and -", name, id); return SEC_SKIP; }
    if (find_elem(l, id) >= 0) { fail(p, "[%s %s]: there is an element named %s already", name, id, id); return SEC_SKIP; }
    if (l->n == LAYOUT_MAX_ELEMS) { fail(p, "more than %d elements", LAYOUT_MAX_ELEMS); return SEC_SKIP; }
    if ((p->where & WHERE_LIST) && l->n == LAYOUT_MAX_DECOR) {
        fail(p, "more than %d boxes and pictures in a row", LAYOUT_MAX_DECOR);
        return SEC_SKIP;
    }
    *cur = l->n++;
    elem_defaults(&l->el[*cur], kind);
    snprintf(l->el[*cur].id, sizeof l->el[*cur].id, "%s", id);
    l->el[*cur].line = (uint16_t)p->line;
    snprintf(what, whatcap, "[%s %s]", name, id);
    return SEC_ELEM;
}

/* [layout] format: 1 if the file is written for a newer Fathom (nothing more of it is read: its
 * keys may mean other things) */
static int layout_key(parse_t *p, const char *k, const char *v)
{
    int f = 0;
    if (strcmp(k, "format")) { fail(p, "[layout] has no %s (it has: format)", k); return 0; }
    if (number(p, "[layout] format", v, 1, 9999, &f)) return 0;
    p->l->format = f;
    if (f <= LAYOUT_FORMAT) return 0;
    fail(p, "written for a newer Fathom (layout format %d; this one reads %d)", f, LAYOUT_FORMAT);
    return 1;
}

static void screen_key(parse_t *p, const char *k, const char *v)
{
    layout_t *l = p->l;
    layout_screen_t screen = l->screen;
    if (!strcmp(k, "bg") && !strcmp(v, "none") && (screen == LAYOUT_HEADER || screen == LAYOUT_FOOTER))
        l->bg.set = 0;                                /* (what is behind shows) */
    else if (!strcmp(k, "bg")) color(p, "[screen] bg", v, &l->bg);
    else if (!strcmp(k, "image")) { if (!picture_ok(p, "[screen] image", v)) l->image = pool_add(p, v); }
    else if (!strcmp(k, "header")) {             /* Now Playing on the whole screen, its header not drawn */
        static const char *const o[] = {"show", "hide"};
        if (screen != LAYOUT_NOWPLAYING) fail(p, "[screen] header = %s: only Now Playing's layout hides the header", v);
        else word(p, "[screen] header", v, o, 2, "show or hide", &l->no_header);
    }
    else if (!strcmp(k, "volume")) {             /* Now Playing shows the volume itself: no pop-up over it */
        static const char *const o[] = {"popup", "layout"};
        if (screen != LAYOUT_NOWPLAYING) fail(p, "[screen] volume = %s: only Now Playing's layout shows the volume itself", v);
        else word(p, "[screen] volume", v, o, 2, "popup or layout", &l->own_volume);
    }
    else if (!strcmp(k, "height") && screen == LAYOUT_FOOTER)   /* the footer's px, at the foot of the lists */
        number_u8(p, "[screen] height", v, 12, 80, &l->footer_h);
    else fail(p, "[screen] has no %s (it has: bg, image%s)", k, screen == LAYOUT_NOWPLAYING ? ", header, volume"
                                                               : screen == LAYOUT_FOOTER ? ", height" : "");
}

static void list_key(parse_t *p, char *k, char *v)
{
    layout_t *l = p->l;
    layout_screen_t screen = l->screen;
    int n = 0;
    if (!strcmp(k, "rows")) {
        /* (2 to 4 with tiles, which may come after it: checked together at the end) */
        if (!whole(v, LAYOUT_TILE_ROWS_MIN, LAYOUT_ROWS_MAX, &n))
            fail(p, "[list] rows = %s: a whole number from %d to %d%s", v, LAYOUT_ROWS_MIN, LAYOUT_ROWS_MAX, TILE_ROWS_TOO(screen));
        else { l->list.rows = (uint8_t)n; p->rows_line = p->line; }
    }
    else if (!strcmp(k, "gap")) number_u8(p, "[list] gap", v, 0, 12, &l->list.gap);
    else if (!strcmp(k, "margin")) { if (!number(p, "[list] margin", v, 0, 40, &n)) l->list.margin_l = l->list.margin_r = (uint8_t)n; }
    else if (!strcmp(k, "margin_left")) number_u8(p, "[list] margin_left", v, 0, 80, &l->list.margin_l);
    else if (!strcmp(k, "margin_right")) number_u8(p, "[list] margin_right", v, 0, 80, &l->list.margin_r);
    else if (!strcmp(k, "top")) number_u8(p, "[list] top", v, 0, 40, &l->list.top);
    else if (!strcmp(k, "bottom")) number_u8(p, "[list] bottom", v, 0, 80, &l->list.bottom);
    else if (!strcmp(k, "detail")) {
        static const char *const where[] = {"right", "below"};
        word(p, "[list] detail", v, where, 2, "right or below", &l->list.detail_below);
    }
    else if (!strcmp(k, "font")) font(p, "[list] font", v, &l->list.font, &l->list.font_px);
    else if (!strcmp(k, "value_font")) font(p, "[list] value_font", v, &l->list.value_font, &l->list.value_font_px);
    else if (!strcmp(k, "face")) { if (!face(p, "[list] face", v, &l->list.face)) p->face_line = p->line; }
    else if (strchr(k, '.')) list_state(p, k, v);
    else if (!strcmp(k, "color")) color(p, "[list] color", v, &l->list.color);
    else if (!strcmp(k, "value_color")) color(p, "[list] value_color", v, &l->list.value_color);
    else if (!strcmp(k, "icon_color")) color(p, "[list] icon_color", v, &l->list.icon_color);
    else if (!strcmp(k, "mark_color")) color(p, "[list] mark_color", v, &l->list.mark_color);
    else if (!strcmp(k, "selected_color")) color(p, "[list] selected_color", v, &l->list.selected_color);
    else if (!strcmp(k, "tiles") && screen != LAYOUT_HOME)
        fail(p, "[list] tiles: Home's alone (home.layout); the other lists are rows");
    else if (!strcmp(k, "tiles")) {
        static const char *const across[] = {"0", "2", "3"};
        uint8_t w = 0;
        if (!word(p, "[list] tiles", v, across, 3, "2 or 3 (tiles across), or 0 (rows)", &w)) l->list.tiles = (uint8_t)(w ? w + 1 : 0);
    }
    else if (!strcmp(k, "cover") && !strcmp(v, "no")) l->list.no_covers = 1;
    else if (!strcmp(k, "cover") && !digits(v))
        fail(p, "[list] cover = %s: px from %d to %d, or no", v, LAYOUT_COVER_MIN, LAYOUT_COVER_MAX);
    else if (!strcmp(k, "cover")) number_u8(p, "[list] cover", v, LAYOUT_COVER_MIN, LAYOUT_COVER_MAX, &l->list.cover);
    else if (!strcmp(k, "number")) yes_no(p, "[list] number", v, &l->list.number);
    else if (!strcmp(k, "mark_image")) { if (!picture_ok(p, "[list] mark_image", v)) l->list.mark_image = pool_add(p, v); }
    else if (!strcmp(k, "mark_paused")) { if (!picture_ok(p, "[list] mark_paused", v)) l->list.mark_paused = pool_add(p, v); }
    else if (!strcmp(k, "mark_edge")) edge(p, "[list] mark_edge", v, &l->list.mark_edge);
    else if (!strcmp(k, "mark_edge_w")) number_u8(p, "[list] mark_edge_w", v, 1, 8, &l->list.mark_edge_w);
    else if (!strcmp(k, "text_right")) number_u8(p, "[list] text_right", v, 0, 120, &l->list.text_right);
    else if ((!strcmp(k, "tile_icon") || !strcmp(k, "tile_top") || !strcmp(k, "tile_pad") || !strcmp(k, "tile_wrap") ||
              !strcmp(k, "tile_line_space")) && screen != LAYOUT_HOME)
        fail(p, "[list] %s: Home's tiles alone (home.layout, with tiles)", k);
    else if (!strcmp(k, "tile_top")) number_u8(p, "[list] tile_top", v, 0, 60, &l->list.tile_top);
    else if (!strcmp(k, "tile_pad")) number_u8(p, "[list] tile_pad", v, 0, 40, &l->list.tile_pad);
    else if (!strcmp(k, "tile_wrap")) yes_no(p, "[list] tile_wrap", v, &l->list.tile_wrap);
    else if (!strcmp(k, "tile_line_space")) {
        if (!number(p, "[list] tile_line_space", v, -8, 12, &n)) l->list.tile_line_space = (int8_t)n;
    }
    else if (!strcmp(k, "tile_icon")) number_u8(p, "[list] tile_icon", v, LAYOUT_TILE_ICON_MIN, LAYOUT_TILE_ICON_MAX, &l->list.tile_icon);
    else if (!strcmp(k, "icons") || !strcmp(k, "mark")) {
        uint8_t on = 1;
        yes_no(p, k[0] == 'i' ? "[list] icons" : "[list] mark", v, &on);
        if (k[0] == 'i') l->list.no_icons = !on; else l->list.no_mark = !on;
    }
    else fail(p, "[list] has no %s (it has: rows, gap, margin, margin_left, margin_right, top, bottom, detail, font, value_font, face, color, value_color, "
                 "icon_color, mark_color, selected_color, cover, number, icons, mark, mark_image, mark_paused, mark_edge, mark_edge_w, text_right%s)", k,
                 screen == LAYOUT_HOME ? ", tiles, tile_icon, tile_top, tile_pad, tile_wrap, tile_line_space" : "");
}

static void selection_key(parse_t *p, const char *k, const char *v)
{
    static const char *const styles[] = {"theme", "pill", "bar", "outline", "underline"};
    layout_t *l = p->l;
    if (!strcmp(k, "style")) choice(p, "[selection] style", v, styles, 5, &l->list.sel_style);
    else if (!strcmp(k, "line")) number_u8(p, "[selection] line", v, 1, 6, &l->list.sel_line);
    else if (!strcmp(k, "edge")) edge(p, "[selection] edge", v, &l->list.sel_edge);
    else if (!strcmp(k, "edge_w")) number_u8(p, "[selection] edge_w", v, 1, 8, &l->list.sel_edge_w);
    else if (!strcmp(k, "edge_color")) color(p, "[selection] edge_color", v, &l->list.sel_edge_color);
    else if (!strcmp(k, "slice")) number_u8(p, "[selection] slice", v, 0, 40, &l->list.sel_slice);
    else if (!strcmp(k, "bg")) color(p, "[selection] bg", v, &l->list.sel_bg);
    else if (!strcmp(k, "radius")) radius(p, "[selection] radius", v, &l->list.sel_radius);
    else if (!strcmp(k, "image")) { if (!picture_ok(p, "[selection] image", v)) l->list.sel_image = pool_add(p, v); }
    else fail(p, "[selection] has no %s (it has: style, bg, radius, image, slice, line, edge, edge_w, edge_color)", k);
}

static void scrollbar_key(parse_t *p, const char *k, const char *v)
{
    layout_t *l = p->l;
    if (!strcmp(k, "color")) color(p, "[scrollbar] color", v, &l->list.sb_color);
    else if (!strcmp(k, "opacity")) number_u8(p, "[scrollbar] opacity", v, 0, 100, &l->list.sb_opacity);
    else if (!strcmp(k, "w")) number_u8(p, "[scrollbar] w", v, 1, 12, &l->list.sb_w);
    else if (!strcmp(k, "right")) number_u8(p, "[scrollbar] right", v, 0, 40, &l->list.sb_right);
    else if (!strcmp(k, "radius")) {
        if (!strcmp(v, "pill")) l->list.sb_radius = LAYOUT_RADIUS_PILL;
        else number_i16(p, "[scrollbar] radius", v, 0, 6, &l->list.sb_radius);
    } else if (!strcmp(k, "show")) {
        uint8_t on = 1;
        yes_no(p, "[scrollbar] show", v, &on);
        l->list.sb_hide = !on;
    } else fail(p, "[scrollbar] has no %s (it has: color, opacity, w, right, radius, show)", k);
}

/* An element's line: "key = value", or "key.state = value" (what: its "[kind name]") */
static void elem_line(parse_t *p, int cur, const char *what, char *k, char *v)
{
    const layout_elem_t *e = &p->l->el[cur];
    char *dot = strchr(k, '.');
    if (dot) *dot = '\0';
    int key = -1;
    for (int i = 0; i < K_N; i++) if (!strcmp(k, KEYS[i].name)) key = i;
    char full[160];
    snprintf(full, sizeof full, "%s %s%s%s", what, k, dot ? "." : "", dot ? dot + 1 : "");
    if (key < 0 || !(KEYS[key].kinds & (1u << e->kind))) {
        char has[400] = "";
        for (int i = 0; i < K_N; i++)
            if (KEYS[i].kinds & (1u << e->kind))
                snprintf(has + strlen(has), sizeof has - strlen(has), "%s%s", has[0] ? ", " : "", KEYS[i].name);
        static const char *const a_kind[LK_N] = {"a box", "a text", "an image", "the cover", "a progress bar", "the icons' row",
                                                 "a meter", "a dial"};
        fail(p, "%s: %s has no %s (it has: %s)", what, a_kind[e->kind], k, has);
        return;
    }
    if (dot) elem_state(p, cur, key, dot + 1, full, v);
    else elem_key(p, cur, key, full, v);
}

void layout_release(layout_t *l)
{
    free(l->el);
    l->el = NULL;
    l->n = 0;
}

int layout_parse(const char *text, layout_screen_t screen, layout_t *l, char *err, size_t errcap)
{
    if (err && errcap) err[0] = '\0';
    layout_release(l);
    memset(l, 0, sizeof *l);
    l->screen = screen;
    l->pool_len = 1;                              /* (pool[0]: the empty text) */
    l->bg = (layout_color_t){screen != LAYOUT_HEADER, LCOL_BG, 0};   /* (the header: none of its own) */
    l->footer_h = screen == LAYOUT_FOOTER ? LAYOUT_FOOTER_H : 0;
    parse_t *p = calloc(1, sizeof *p);
    char *copy = strdup(text ? text : "");
    /* (read into room for the most a layout may have, then kept at its own size) */
    layout_elem_t *work = calloc(LAYOUT_MAX_ELEMS, sizeof *work);
    if (!p || !copy || !work) {
        free(p);
        free(copy);
        free(work);
        if (err && errcap) snprintf(err, errcap, "out of memory\n");
        return -1;
    }
    l->el = work;
    p->l = l;
    p->err = err;
    p->errcap = errcap;
    p->where = 1u << screen;
    int is_list = layout_is_list(screen);
    list_defaults(l);
    int sec = SEC_NONE, cur = -1, newer = 0;
    char what[96] = "";
    char *start = !strncmp(copy, "\xEF\xBB\xBF", 3) ? copy + 3 : copy;
    /* (50 mistakes are enough to say: a long file of them, each with its list of names, took a tenth of a second on the H2) */
    for (char *next = start; next && !newer && p->bad < LAYOUT_MAX_MISTAKES; ) {
        char *line = next;
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        p->line++;
        /* a comment: ";" at the start of a line or after a space (so "a;b" in a text stays) */
        for (char *s = line; *s; s++)
            if (*s == ';' && (s == line || isspace((unsigned char)s[-1]))) { *s = '\0'; break; }
        char *t = trim(line);
        if (!*t) continue;
        if (*t == '[') { sec = section(p, t, &cur, what, sizeof what); continue; }
        char *eq = strchr(t, '=');
        if (!eq) { fail(p, "expected key = value (a comment starts with ;)"); continue; }
        *eq = '\0';
        char *k = trim(t), *v = trim(eq + 1);
        size_t vn = strlen(v);
        if (vn >= 2 && v[0] == '"' && v[vn - 1] == '"') { v[vn - 1] = '\0'; v++; }   /* "  quoted  ": its spaces kept */
        switch (sec) {
        case SEC_SKIP: break;                     /* (a section already refused: its lines said nothing more) */
        case SEC_NONE: fail(p, "%s: before any section; a layout starts with [layout]", k); break;
        case SEC_LAYOUT: newer = layout_key(p, k, v); break;
        case SEC_SCREEN: screen_key(p, k, v); break;
        case SEC_LIST: list_key(p, k, v); break;
        case SEC_SELECTION: selection_key(p, k, v); break;
        case SEC_SCROLLBAR: scrollbar_key(p, k, v); break;
        default: elem_line(p, cur, what, k, v); break;
        }
    }
    if (!newer) {
        p->line = 0;
        if (!l->format) fail(p, "no [layout] format: the file starts with [layout] and format = %d", LAYOUT_FORMAT);
        if (is_list) list_rows(p);
        finish(p);
        int sizes[LAYOUT_PX_SIZES_MAX + 1];
        if (layout_font_sizes(l, sizes, LAYOUT_PX_SIZES_MAX + 1) > LAYOUT_PX_SIZES_MAX)
            fail(p, "more than %d text sizes of its own (font = a number)", LAYOUT_PX_SIZES_MAX);
        int cw, ch;
        layout_cell(l, &cw, &ch);
        if (is_list && !l->list.tiles && ch - l->list.gap < LAYOUT_ROW_H_MIN)
            fail(p, "[list] rows = %d and gap = %d leave rows of %d px: at least %d (fewer rows, or a smaller gap or top)", l->list.rows,
                 l->list.gap, ch - l->list.gap, LAYOUT_ROW_H_MIN);
    }
    int bad = p->bad;
    free(copy);
    free(p);
    size_t keep = (size_t)(l->n > 0 ? l->n : 1);   /* (one at least: el is never NULL after a parse) */
    layout_elem_t *fit = keep < LAYOUT_MAX_ELEMS ? malloc(keep * sizeof *fit) : NULL;
    if (fit) {                                    /* (no memory for it: the whole room kept) */
        memcpy(fit, work, keep * sizeof *fit);
        free(work);
        l->el = fit;
    }
    return bad ? -1 : 0;
}

int layout_load_file(const char *path, layout_screen_t screen, layout_t *l, char *err, size_t errcap)
{
    FILE *f = fopen(path, "rbe");
    if (!f) { if (err && errcap) snprintf(err, errcap, "cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = len >= 0 && len <= LAYOUT_FILE_MAX ? malloc((size_t)len + 1) : NULL;
    size_t got = buf ? fread(buf, 1, (size_t)len, f) : 0;
    fclose(f);
    if (!buf || got != (size_t)len) {
        free(buf);
        if (err && errcap) snprintf(err, errcap, len > LAYOUT_FILE_MAX ? "larger than %d KB\n" : "can't be read\n", LAYOUT_FILE_MAX / 1024);
        return -1;
    }
    buf[got] = '\0';
    int r = layout_parse(buf, screen, l, err, errcap);
    free(buf);
    return r;
}

/* ---------- a theme's layouts ---------- */

static uint32_t be32(const unsigned char *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

int layout_png_info(const char *path, int *w, int *h, int *alpha)
{
    FILE *f = fopen(path, "rbe");
    if (!f) return -1;
    unsigned char b[33];
    int ok = fread(b, 1, sizeof b, f) == sizeof b && !memcmp(b, "\x89PNG\r\n\x1a\n", 8) && !memcmp(b + 12, "IHDR", 4);
    if (ok) {
        uint32_t ww = be32(b + 16), hh = be32(b + 20);
        int type = b[25];
        ok = ww > 0 && hh > 0 && ww < 100000 && hh < 100000;
        *w = (int)ww;
        *h = (int)hh;
        *alpha = type == 4 || type == 6;
        /* a tRNS chunk before the pixels: transparency in a picture without an alpha channel */
        for (int guard = 0; ok && !*alpha && guard < 64; guard++) {
            unsigned char c[8];
            if (fread(c, 1, 8, f) != 8 || !memcmp(c + 4, "IDAT", 4) || !memcmp(c + 4, "IEND", 4)) break;
            if (!memcmp(c + 4, "tRNS", 4)) *alpha = 1;
            if (fseek(f, (long)be32(c) + 4, SEEK_CUR)) break;
        }
    }
    fclose(f);
    return ok ? 0 : -1;
}

static void say(char *all, size_t cap, const char *file, const char *msg)
{
    if (!all || !cap) return;
    for (const char *s = msg; *s; ) {             /* (each of its lines, the file's name first) */
        const char *nl = strchr(s, '\n');
        int n = nl ? (int)(nl - s) : (int)strlen(s);
        size_t len = strlen(all);
        if (n && len + 1 < cap) snprintf(all + len, cap - len, "%s: %.*s\n", file, n, s);
        s += n + (nl ? 1 : 0);
    }
}

static void first_line(char *out, size_t cap, const char *msg)
{
    snprintf(out, cap, "%s", msg);
    char *nl = strchr(out, '\n');
    if (nl) *nl = '\0';
}

/* A screen's layout found usable with a warning, or refused: its note the message's first line,
 * and each of its lines in all */
static void report(layout_report_t *r, int s, int status, const char *msg, char *all, size_t allcap)
{
    r->status[s] = status;
    first_line(r->note[s], sizeof r->note[s], msg);
    say(all, allcap, LAYOUT_FILES[s], msg);
}

/* A picture a layout names, as the player would have it: its size and transparency, and in msg
 * why it can't be used ("" if it can) */
static void picture_check(const char *dir, const char *name, int *w, int *h, int *alpha, char *msg, size_t cap)
{
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *pf = fopen(path, "rbe");
    long size = -1;
    if (pf) { fseek(pf, 0, SEEK_END); size = ftell(pf); fclose(pf); }
    msg[0] = '\0';
    if (size < 0 || layout_png_info(path, w, h, alpha))
        snprintf(msg, cap, "picture %s can't be read (a PNG in the theme's folder)", name);
    else if (*w > LAYOUT_SCREEN_W || *h > LAYOUT_SCREEN_H)
        snprintf(msg, cap, "picture %s is %d x %d, larger than the screen's %d x %d", name, *w, *h, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    else if (size > LAYOUT_PICTURE_FILE_MAX)
        snprintf(msg, cap, "picture %s is a file of %ld KB, over %d KB", name, size / 1024, LAYOUT_PICTURE_FILE_MAX / 1024);
}

void layout_check_theme(const char *dir, const theme_t *t, layout_report_t *r, char *all, size_t allcap)
{
    memset(r, 0, sizeof *r);
    /* a theme that is one file (Fathom's own pixel-pastel.theme, beside the others in one folder):
     * its layouts are its own, named after it (pixel-pastel.nowplaying.layout) */
    size_t fl = t ? strlen(t->file) : 0;
    if (t && t->own[0]) snprintf(r->prefix, sizeof r->prefix, "%s.", t->own);
    else if (fl > 6 && !strcmp(t->file + fl - 6, ".theme")) {
        const char *base = strrchr(t->file, '/');
        base = base ? base + 1 : t->file;
        int stem = (int)(strlen(base) - 6);
        if (stem > 0 && stem + 2 < (int)sizeof r->prefix) snprintf(r->prefix, sizeof r->prefix, "%.*s.", stem, base);
    }
    if (all && allcap) all[0] = '\0';
    /* (a layout read, and the theme's pictures each counted once: about 6 KB more, on the heap while it is
     * checked, not kept for good) */
    struct {
        layout_t l;
        char seen[LAYOUT_PICTURES_MAX + 1][LAYOUT_PICTURE_NAME_MAX + 1];
        const char *pics[LAYOUT_PICTURE_REFS];
    } *c = calloc(1, sizeof *c);                  /* (zeroed: layout_parse reads into c->l) */
    if (!c) return;
    layout_t *l = &c->l;
    char (*seen)[LAYOUT_PICTURE_NAME_MAX + 1] = c->seen;
    const char **pics = c->pics;
    int nseen = 0, sizes[LAYOUT_THEME_PX_SIZES_MAX + 1], nsizes = 0;   /* (its own text sizes, all its layouts') */
    int foot_h = 0;                                /* the footer's height (it comes before the lists) */
    for (int s = 0; s < LAYOUT_N; s++) {
        char path[1400], msg[2048];
        const char *file = LAYOUT_FILES[s];
        snprintf(path, sizeof path, "%s/%s%s", dir, r->prefix, file);
        FILE *probe = fopen(path, "rbe");
        if (!probe) continue;
        fclose(probe);
        if (layout_load_file(path, (layout_screen_t)s, l, msg, sizeof msg)) {
            report(r, s, LAYOUT_REFUSED, msg, all, allcap);
            continue;
        }
        r->status[s] = LAYOUT_OK;
        int np = layout_pictures(l, pics, LAYOUT_PICTURE_REFS);   /* (every one: no layout names more) */
        for (int i = 0; i < np && r->status[s] != LAYOUT_REFUSED; i++) {
            int w = 0, h = 0, alpha = 0, known = 0;
            for (int k = 0; k < nseen; k++) known |= !strcmp(seen[k], pics[i]);
            picture_check(dir, pics[i], &w, &h, &alpha, msg, sizeof msg);
            if (msg[0]) {
                report(r, s, LAYOUT_REFUSED, msg, all, allcap);
                break;
            }
            if (!known && nseen <= LAYOUT_PICTURES_MAX) {
                snprintf(seen[nseen++], sizeof seen[0], "%s", pics[i]);
                r->picture_bytes += (long)w * h * (alpha ? 3 : 2);   /* (with transparency: RGB565A8) */
            }
        }
        if (r->status[s] == LAYOUT_REFUSED) continue;
        int mine[LAYOUT_PX_SIZES_MAX], nm = layout_font_sizes(l, mine, LAYOUT_PX_SIZES_MAX);
        for (int i = 0; i < nm && i < LAYOUT_PX_SIZES_MAX; i++) {
            int known = 0;
            for (int k = 0; k < nsizes && k <= LAYOUT_THEME_PX_SIZES_MAX; k++) known |= sizes[k] == mine[i];
            if (!known && nsizes <= LAYOUT_THEME_PX_SIZES_MAX) sizes[nsizes++] = mine[i];
        }
        int warned = layout_validate(l, t, msg, sizeof msg);
        if (s == LAYOUT_FOOTER) foot_h = l->footer_h;
        /* a list under the footer: its rows leave it room ([list] bottom), or its lines go over the last row */
        if (layout_is_list((layout_screen_t)s) && foot_h && l->list.bottom < foot_h && !(s == LAYOUT_HOME && l->list.tiles)) {
            size_t len = strlen(msg);
            snprintf(msg + len, sizeof msg - len, "[list] bottom = %d: the footer is %d px high, over the last rows (bottom = %d)\n",
                     l->list.bottom, foot_h, foot_h);
            warned = 1;
        }
        if (warned) report(r, s, LAYOUT_WARN, msg, all, allcap);
    }
    layout_release(&c->l);
    free(c);
    if (foot_h && r->status[LAYOUT_LIST] == LAYOUT_NONE && r->status[LAYOUT_FOOTER] != LAYOUT_REFUSED) {
        static const char m[] = "no list.layout: Fathom's own rows go under the footer (a list.layout with [list] bottom leaves it room)";
        if (r->status[LAYOUT_FOOTER] == LAYOUT_OK) first_line(r->note[LAYOUT_FOOTER], sizeof r->note[LAYOUT_FOOTER], m);
        r->status[LAYOUT_FOOTER] = LAYOUT_WARN;
        say(all, allcap, LAYOUT_FILES[LAYOUT_FOOTER], m);
    }
    if (r->picture_bytes > LAYOUT_PICTURE_BUDGET || nseen > LAYOUT_PICTURES_MAX || nsizes > LAYOUT_THEME_PX_SIZES_MAX) {
        /* too much for the player's memory, or more than it keeps: none of the theme's layouts is used */
        char msg[160];
        if (nsizes > LAYOUT_THEME_PX_SIZES_MAX)
            snprintf(msg, sizeof msg, "the theme's layouts use more than %d text sizes of their own (font = a number), all together",
                     LAYOUT_THEME_PX_SIZES_MAX);
        else if (nseen > LAYOUT_PICTURES_MAX)
            snprintf(msg, sizeof msg, "the theme names more than %d pictures", LAYOUT_PICTURES_MAX);
        else
            snprintf(msg, sizeof msg, "the theme's pictures take %ld KB of memory, over %d KB", (r->picture_bytes + 1023) / 1024,
                     LAYOUT_PICTURE_BUDGET / 1024);
        for (int s = 0; s < LAYOUT_N; s++)
            if (r->status[s] != LAYOUT_NONE && r->status[s] != LAYOUT_REFUSED) report(r, s, LAYOUT_REFUSED, msg, all, allcap);
    }
}

int layout_load_theme(const char *dir, layout_screen_t screen, const theme_t *t, layout_t *l)
{
    layout_report_t r;
    if (!dir || !dir[0]) return -1;
    layout_check_theme(dir, t, &r, NULL, 0);
    return layout_load_checked(dir, screen, &r, l);
}

int layout_load_checked(const char *dir, layout_screen_t screen, const layout_report_t *r, layout_t *l)
{
    char path[1400], err[256];
    if (!dir || !dir[0] || (r->status[screen] != LAYOUT_OK && r->status[screen] != LAYOUT_WARN)) return -1;
    snprintf(path, sizeof path, "%s/%s%s", dir, r->prefix, LAYOUT_FILES[screen]);
    return layout_load_file(path, screen, l, err, sizeof err);
}

/* ---------- what a layout asks for ---------- */

int layout_pictures(const layout_t *l, const char **out, int max)
{
    int n = 0;
#define ADD(at) do { if (at) { if (n < max) out[n] = l->pool + (at); n++; } } while (0)
    ADD(l->image);
    ADD(l->list.sel_image);
    ADD(l->list.mark_image);
    ADD(l->list.mark_paused);
    for (int i = 0; i < l->n; i++) {
        ADD(l->el[i].file);
        for (int s = 0; s < l->el[i].n_state; s++)
            if (l->el[i].state[s].prop == LP_FILE) ADD(l->el[i].state[s].v);
    }
#undef ADD
    return n;
}

int layout_font_sizes(const layout_t *l, int *out, int max)
{
    int n = 0;
    /* (its elements' texts, and a list's name and value) */
    for (int i = -2; i < l->n; i++) {
        int px = i == -2 ? (l->list.font == LFONT_PX ? l->list.font_px : 0)
               : i == -1 ? (l->list.value_font == LFONT_PX ? l->list.value_font_px : 0)
               : LAYOUT_HAS_FONT(&l->el[i]) && l->el[i].font == LFONT_PX ? l->el[i].font_px : 0;
        if (!px) continue;
        int seen = 0;
        for (int k = 0; k < n && k < max; k++) seen |= out[k] == px;
        if (seen) continue;
        if (n < max) out[n] = px;
        n++;
    }
    return n;
}

static void warn(char *msg, size_t cap, int *n, const char *fmt, ...)
{
    (*n)++;
    if (!msg || !cap) return;
    size_t len = strlen(msg);
    if (len + 2 >= cap) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg + len, cap - len - 1, fmt, ap);
    va_end(ap);
    len = strlen(msg);
    msg[len] = '\n';
    msg[len + 1] = '\0';
}

/* Something in the layout shows this value: a text with its call (or a state's text), a bar, a dial
 * or a picture that follows it */
static int layout_shows(const layout_t *l, const char *call, int src)
{
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        if (e->kind == LK_TEXT && strstr(layout_str(l, e->text), call)) return 1;
        for (int s = 0; s < e->n_state; s++)
            if (e->state[s].prop == LP_TEXT && strstr(layout_str(l, e->state[s].v), call)) return 1;
        if (((e->kind == LK_PROGRESS || e->kind == LK_DIAL) && e->source == src) || (e->kind == LK_IMAGE && e->follow == src + 1)) return 1;
    }
    return 0;
}

int layout_validate(const layout_t *l, const theme_t *t, char *msg, size_t cap)
{
    if (msg && cap) msg[0] = '\0';
    int n = 0, W, H;
    layout_cell(l, &W, &H);
    if (layout_is_list(l->screen)) {
        /* a list's own texts: their size, in rows that hold them, on what is behind them */
        int tiles = l->list.tiles, row_h = tiles ? H : H - l->list.gap;   /* (a tile's cell is the tile) */
        const struct { const char *key; uint8_t role; int px; } f[] = {{"font", l->list.font, l->list.font_px},
                                                                        {"value_font", l->list.value_font, l->list.value_font_px}};
        if (l->list.face == LFACE_EXTRA && !t->font_file_extra[0])
            warn(msg, cap, &n, "[list] face = extra: the theme has no [font] extra (its own font is used)");
        for (int i = 0; i < 2; i++) {
            if (f[i].role != LFONT_PX) continue;
            if (f[i].px < THEME_MIN_PX && !t->small_text) warn(msg, cap, &n, "[list] %s is %d px, under %d px", f[i].key, f[i].px, THEME_MIN_PX);
            if (f[i].px > row_h) warn(msg, cap, &n, tiles ? "[list] %s is %d px, in tiles %d px high" : "[list] %s is %d px, in rows of %d px",
                                      f[i].key, f[i].px, row_h);
            /* a tile: its name's line (about 5/4 of its size), and an icon over it */
            else if (tiles && !i && row_h - 2 * LAYOUT_TILE_PAD - LAYOUT_TILE_SPACE - f[i].px * 5 / 4 < LAYOUT_TILE_ICON_MIN)
                warn(msg, cap, &n, "[list] font is %d px: tiles %d px high have no room for an icon over the name (it shows alone)",
                     f[i].px, row_h);
        }
        /* covers and numbers: Home has neither, Settings neither, artists no covers, Radio and Podcasts no
         * numbers; covers in rows too low for any */
        static const char *const whose[LAYOUT_N] = {[LAYOUT_HOME] = "Home's rows", [LAYOUT_SETTINGS] = "Settings' rows",
                                                    [LAYOUT_ARTISTS] = "lists of artists", [LAYOUT_STATIONS] = "Radio's and Podcasts' rows"};
        if (!has_covers(l->screen) && l->list.cover) warn(msg, cap, &n, "[list] cover: %s have no covers", whose[l->screen]);
        if (!has_numbers(l->screen) && l->list.number) warn(msg, cap, &n, "[list] number: %s are not numbered", whose[l->screen]);
        if (has_covers(l->screen) && l->list.cover && !layout_cover_px(l->list.cover, row_h))
            warn(msg, cap, &n, "[list] cover = %d: rows of %d px are too low for covers (%d px at least)", l->list.cover, row_h,
                 l->list.cover < LAYOUT_COVER_MIN + 2 ? l->list.cover : LAYOUT_COVER_MIN + 2);
        if (!l->image) {
            uint32_t behind = layout_rgb(l->bg, t);
            const struct { const char *key; layout_color_t c; } c[] = {{"color", l->list.color}, {"value_color", l->list.value_color},
                                                                      {"icon_color", l->list.icon_color}, {"mark_color", l->list.mark_color}};
            for (int i = 0; i < 4; i++) {
                double r = theme_contrast(layout_rgb(c[i].c, t), behind);
                if (r < 4.5) warn(msg, cap, &n, "[list] %s on the list's background: %.1f < 4.5", c[i].key, r);
            }
            /* ...and in a row's states (a selected row's text is selected_color: measured below) */
            for (int s = 0; s < l->list.n_state; s++) {
                const layout_cond_t on = l->list.state[s].on;
                if (on.flag == LF_selected && !on.neg) continue;
                double r = theme_contrast(layout_rgb(l->list.state[s].color, t), behind);
                if (r < 4.5) warn(msg, cap, &n, "[list] %s.%s%s on the list's background: %.1f < 4.5",
                                  c[l->list.state[s].which].key, on.neg ? "!" : "", LAYOUT_FLAGS[on.flag], r);
            }
        }
        /* (a selection that is a line, an outline or an underline: its text is on the list's background) */
        int line = l->list.sel_style == LSEL_OUTLINE || l->list.sel_style == LSEL_UNDERLINE;
        if (!l->list.sel_image && !(line && l->image)) {
            double r = theme_contrast(layout_rgb(l->list.selected_color, t), layout_rgb(line ? l->bg : l->list.sel_bg, t));
            if (r < 7.0) warn(msg, cap, &n, line ? "[list] selected_color on the list's background (the selection is a line): %.1f < 7.0"
                                               : "[list] selected_color on the selection: %.1f < 7.0", r);
        }
    }
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        char what[64];
        snprintf(what, sizeof what, "[%s %s]", LAYOUT_KINDS[e->kind], e->id);
        int x, y, w, h;
        layout_place(e, W, H, 0, 0, &x, &y, &w, &h);
        if (x < 0 || y < 0 || x + w > W || y + h > H)
            warn(msg, cap, &n, "%s reaches outside the %s %d x %d", what,
                 l->list.tiles ? "tile's" : layout_is_list(l->screen) ? "row's" : "screen's", W, H);
        if (!LAYOUT_HAS_FONT(e)) continue;
        if (e->font == LFONT_PX && e->font_px < THEME_MIN_PX && !t->small_text)   /* ([font] small = yes: chosen) */
            warn(msg, cap, &n, "%s text is %d px, under %d px", what, e->font_px, THEME_MIN_PX);
        if (e->face == LFACE_EXTRA && !t->font_file_extra[0])
            warn(msg, cap, &n, "%s face = extra: the theme has no [font] extra (its own font is used)", what);
        if (e->kind != LK_TEXT) continue;          /* (a bar in characters: its colours are a bar's) */
        /* its colour on what is behind it: its own bg, or the screen's (a picture there: not measured) */
        if (!e->bg.set && l->image) continue;
        uint32_t behind = e->bg.set ? layout_rgb(e->bg, t) : l->bg.set ? layout_rgb(l->bg, t) : t->bg;
        /* (the cover's colours: they change with the cover, and art_text is made to be read on art) */
        int art = (e->bg.set && LCOL_IS_ART(e->bg.role)) || (!e->bg.set && l->bg.set && LCOL_IS_ART(l->bg.role));
        double c = theme_contrast(layout_rgb(e->color, t), behind);
        if (!art && !LCOL_IS_ART(e->color.role) && c < 4.5) warn(msg, cap, &n, "%s text on what is behind it: %.1f < 4.5", what, c);
        for (int s = 0; s < e->n_state && !art; s++) {
            if (e->state[s].prop != LP_COLOR || LCOL_IS_ART(e->state[s].color.role)) continue;
            c = theme_contrast(layout_rgb(e->state[s].color, t), behind);
            if (c < 4.5) warn(msg, cap, &n, "%s text while %s: %.1f < 4.5", what, LAYOUT_FLAGS[e->state[s].on.flag], c);
        }
    }
    /* what the header (or the pop-up) showed: something on a Now Playing without it should */
    if (l->screen == LAYOUT_NOWPLAYING && l->no_header && !layout_shows(l, "{battery}", LSRC_BATTERY))
        warn(msg, cap, &n, "[screen] header = hide: nothing on Now Playing shows the battery ({battery}, or a bar or dial with source = battery)");
    if (l->screen == LAYOUT_NOWPLAYING && l->own_volume && !layout_shows(l, "{volume}", LSRC_VOLUME))
        warn(msg, cap, &n, "[screen] volume = layout: nothing on Now Playing shows the volume ({volume}, or a picture, bar or dial with source = volume)");
    return n;
}

/* ---------- a layout at work ---------- */

void layout_upper(char *s)
{
    for (unsigned char *c = (unsigned char *)s; *c; c++) {
        if (*c >= 'a' && *c <= 'z') { *c -= 32; continue; }
        if ((c[0] & 0xE0) != 0xC0 || (c[1] & 0xC0) != 0x80) continue;
        unsigned u = (unsigned)(c[0] & 0x1F) << 6 | (c[1] & 0x3F), up = u;
        if ((u >= 0xE0 && u <= 0xFE && u != 0xF7) || (u >= 0x3B1 && u <= 0x3CB && u != 0x3C2) || (u >= 0x430 && u <= 0x44F)) up = u - 0x20;
        else if (u == 0x3C2) up = 0x3A3;                          /* final sigma */
        else if (u >= 0x450 && u <= 0x45F) up = u - 0x50;
        else if (((u >= 0x100 && u <= 0x137) || (u >= 0x14A && u <= 0x177)) && (u & 1)) up = u - 1;
        else if (((u >= 0x139 && u <= 0x148) || (u >= 0x179 && u <= 0x17E)) && !(u & 1)) up = u - 1;
        if (up != u && up >= 0x80 && up < 0x800) {               /* (two bytes still: in place) */
            c[0] = (unsigned char)(0xC0 | up >> 6);
            c[1] = (unsigned char)(0x80 | (up & 0x3F));
        }
        c++;
    }
}

int layout_follow_frame(int frames, int at, int max)
{
    if (frames < 1 || max <= 0 || at <= 0) return 0;
    if (at >= max) return frames - 1;
    return (int)((long long)at * frames / max);
}

size_t layout_expand(const char *tmpl, const char *const *values, char *out, size_t cap)
{
    size_t n = 0;
    int cut = 0;                                   /* more to say than fits */
    if (!cap) return 0;
#define PUT(ch) do { if (n + 1 < cap) out[n++] = (ch); else cut = 1; } while (0)
    for (const char *s = tmpl; *s && !cut; s++) {
        if (*s != '{') { PUT(*s); continue; }
        if (s[1] == '{') { PUT('{'); s++; continue; }
        const char *end = strchr(s, '}');
        if (!end) break;
        size_t len = (size_t)(end - s - 1);
        for (int c = 0; c < LC_N; c++) {
            if (len != CALL_LEN[c] || memcmp(s + 1, LAYOUT_CALLS[c], len)) continue;
            for (const char *v = values[c] ? values[c] : ""; *v && !cut; v++) PUT(*v);
            break;
        }
        s = end;
    }
#undef PUT
    if (cut) {                                     /* (cut inside a character of several bytes: the whole character goes) */
        while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80) n--;
        if (n && ((unsigned char)out[n - 1] & 0xC0) == 0xC0) n--;
    }
    out[n] = '\0';
    return n;
}

static int holds(layout_cond_t c, layout_flags_t flags) { return ((flags >> c.flag) & 1) != c.neg; }

int layout_shown(const layout_elem_t *e, layout_flags_t flags)
{
    for (int i = 0; i < e->n_when; i++) if (!holds(e->when[i], flags)) return 0;
    return 1;
}

layout_color_t layout_list_color(const layout_t *l, int which, layout_flags_t flags)
{
    const layout_color_t *base[LLC_N] = {&l->list.color, &l->list.value_color, &l->list.icon_color, &l->list.mark_color};
    layout_color_t c = *base[which];
    for (int i = 0; i < l->list.n_state; i++)
        if (l->list.state[i].which == which && holds(l->list.state[i].on, flags)) c = l->list.state[i].color;
    return c;
}

const layout_state_t *layout_state(const layout_elem_t *e, int prop, layout_flags_t flags)
{
    const layout_state_t *st = NULL;
    for (int i = 0; i < e->n_state; i++)
        if (e->state[i].prop == prop && holds(e->state[i].on, flags)) st = &e->state[i];
    return st;
}

void layout_shift(const layout_elem_t *e, layout_flags_t flags, int *dx, int *dy)
{
    *dx = *dy = 0;
    const layout_state_t *st;
    if ((st = layout_state(e, LP_X, flags))) *dx = st->v - e->x;
    else if ((st = layout_state(e, LP_RIGHT, flags))) *dx = e->right - st->v;
    if ((st = layout_state(e, LP_Y, flags))) *dy = st->v - e->y;
    else if ((st = layout_state(e, LP_BOTTOM, flags))) *dy = e->bottom - st->v;
}

void layout_place(const layout_elem_t *e, int W, int H, int cw, int ch, int *x, int *y, int *w, int *h)
{
    *w = e->w != LAYOUT_UNSET ? e->w : e->x != LAYOUT_UNSET && e->right != LAYOUT_UNSET ? W - e->x - e->right : cw;
    *x = e->x != LAYOUT_UNSET ? e->x : e->right != LAYOUT_UNSET ? W - e->right - *w : 0;
    *h = e->h != LAYOUT_UNSET ? e->h : e->y != LAYOUT_UNSET && e->bottom != LAYOUT_UNSET ? H - e->y - e->bottom : ch;
    *y = e->y != LAYOUT_UNSET ? e->y : e->bottom != LAYOUT_UNSET ? H - e->bottom - *h : 0;
}
