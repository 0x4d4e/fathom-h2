/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
#include "ui/assets.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "stb/stb_image.h"
#include "library/stb_cap.h"
#include "ui/fonts.h"

static const char *const BUILTIN[] = {"studio-mint.theme", "studio-ember.theme", "studio-pastel.theme",
                                      "pixel-pastel.theme"};
#define N_BUILTIN (int)(sizeof BUILTIN / sizeof BUILTIN[0])

static char g_assets[512];

/* Our own files (the fonts, the logo) are far under this; a theme's have limits of their own. */
#define FILE_MAX (16 * 1024 * 1024)
/* A theme's icon is 16 x 16 pixels: 1 KB of them, so any real file is far under this. */
#define ICON_FILE_MAX (64 * 1024)
/* A theme's own font: read whole at every start to check its letters, and kept
 * for good once the theme is shown (ours are 50 to 160 KB). */
#define THEME_FONT_MAX (2 * 1024 * 1024)

/* A whole file under max bytes (to free); NULL if it is missing, empty or larger. */
static void *slurp(const char *path, size_t *len, long max)
{
    FILE *f = fopen(path, "rbe");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *buf = n > 0 && n < max ? malloc((size_t)n) : NULL;
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); buf = NULL; }
    fclose(f);
    *len = buf ? (size_t)n : 0;
    return buf;
}

/* The same, mapped read-only instead of read (never unmapped); NULL if it can't be */
static void *map_whole(const char *path, size_t *len, long max)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    void *p = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < max) {
        p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (p == MAP_FAILED) p = NULL;
    }
    close(fd);
    *len = p ? (size_t)st.st_size : 0;
    return p;
}

/* ---------- font files: read once, shared by every size and theme ---------- */

#define MAX_FILES 12
static struct { char path[640]; void *data; size_t len; } g_files[MAX_FILES];

/* One of our own fonts (assets/fonts): those only change with an update,
 * which puts new files in their place (a rename: the one in use stays as it
 * was) and starts the player again. They are mapped from the card rather than
 * read into memory: only the parts drawn from are read, and the kernel can
 * drop them again. A theme's own font is read whole: it can be replaced over
 * the network drive while it is in use. */
static int own_font(const char *path)
{
    size_t n = strlen(g_assets);
    return n && !strncmp(path, g_assets, n) && !strncmp(path + n, "/fonts/", 7);
}

static int font_file(const char *path, long max, void **data, size_t *len)
{
    int slot = 0;
    for (; slot < MAX_FILES && g_files[slot].path[0]; slot++)
        if (!strcmp(g_files[slot].path, path)) { *data = g_files[slot].data; *len = g_files[slot].len; return 0; }
    /* No room to remember another: refused. (Read all the same, it was read
     * again for each size of the set, and every copy kept.) */
    if (slot == MAX_FILES) return -1;
    void *d = own_font(path) ? map_whole(path, len, max) : NULL;
    if (!d) d = slurp(path, len, max);
    if (!d) return -1;
    snprintf(g_files[slot].path, sizeof g_files[slot].path, "%s", path);
    g_files[slot].data = d;
    g_files[slot].len = *len;
    *data = d;   /* kept for the program's lifetime (never freed or unmapped): tiny_ttf reads from it */
    return 0;
}

/* Room to keep a set's two files (those not kept already): asked before any
 * of its fonts is made. With one file kept and the other refused, the set's
 * first fonts were made and lost, and the last place taken for nothing. */
static int files_room(const char *a, const char *b)
{
    int used = 0, need = strcmp(a, b) ? 2 : 1;
    for (; used < MAX_FILES && g_files[used].path[0]; used++)
        if (!strcmp(g_files[used].path, a) || !strcmp(g_files[used].path, b)) need--;
    return used + need <= MAX_FILES;
}

/* How many glyphs each font keeps drawn (ui_font_ttf), by what it draws. Only
 * the time to draw a glyph again depends on it, never what is drawn. A
 * set's text in a Latin script uses ~80-100 letters and signs per size. */
#define CACHE_TEXT 192        /* a set's text sizes */
#define CACHE_FALLBACK 48     /* Noto behind them: only the letters the font lacks */
#define CACHE_PX 128          /* a layout's own text sizes (a few texts each) */
#define CACHE_ICON 32         /* Home's and the lists' icons at text size */
#define CACHE_ICON_BIG 16     /* Home's icons at 72 px (a tile each; ~5 KB a glyph) */

static const lv_font_t *ttf(const char *path, long max, int px, const lv_font_t *fallback, int cache)
{
    void *data;
    size_t len;
    if (font_file(path, max, &data, &len)) { fprintf(stderr, "cannot read %s\n", path); return NULL; }
    lv_font_t *f = ui_font_ttf(data, len, px, fallback, cache);
    if (!f) fprintf(stderr, "cannot load font %s\n", path);
    return f;
}

/* ---------- font sets ---------- */

#define MAX_SETS 12
static struct { char key[900]; ui_fonts_t fonts; } g_sets[MAX_SETS];

/* Built-in families: files and default sizes per role (meta, body, sub, title, head),
 * and how much bigger than meta a row's value is drawn (ui.h: value). The pixel
 * families stay on their grid; a theme's own font is its maker's to size. */
static const struct {
    const char *family, *file, *file_title;
    int px[THEME_PX_N];
    int value_add;
} FAMILIES[] = {
    {"atkinson", "AtkinsonHyperlegibleNext-Regular.ttf", "AtkinsonHyperlegibleNext-Medium.ttf", {15, 20, 18, 22, 16}, 1},
    /* Ark Pixel (10 px proportional) is drawn on a 100-unit grid: 20 px = 2 screen
     * pixels per font pixel, 30 px = 3. Only these sizes stay crisp. */
    {"arkpixel", "ArkPixel-10px-Proportional.ttf", "ArkPixel-10px-Proportional.ttf", {20, 20, 20, 30, 20}, 0},
    /* VT323 is drawn small for its pixel size: these match Atkinson's cap height */
    {"vt323", "VT323-Regular.ttf", "VT323-Regular.ttf", {20, 26, 24, 30, 22}, 0},
};

/* Behind every font: Noto Sans (a subset: Latin Extended-A and B, Greek,
 * Cyrillic) for the letters the others lack. */
static const char *const FALLBACK_FILE = "NotoSans-Subset.ttf";
/* Tabler Icons (MIT), cut down to the icons the UI uses (tools/fonts/subset_ttf.py --keep) */
static const char *const ICON_FILE = "TablerIcons-Home.ttf";

/* (max: the most a font file of the set may be: FILE_MAX, or a theme's THEME_FONT_MAX;
 * behind: the set is only ever a fallback (Noto's): smaller glyph caches, and
 * no icons, which only a theme's own set (ui_theme_fonts) draws) */
static const ui_fonts_t *load_set(const char *family, const char *file, const char *file_title, long max,
                                  const int *px, int value_add, const ui_fonts_t *fallback, int behind)
{
    int c = behind ? CACHE_FALLBACK : CACHE_TEXT;
    char key[900];
    snprintf(key, sizeof key, "%s|%s|%d,%d,%d,%d,%d+%d", file, file_title, px[0], px[1], px[2], px[3], px[4], value_add);
    int free_slot = -1;
    for (int i = 0; i < MAX_SETS; i++) {
        if (!strcmp(g_sets[i].key, key)) return &g_sets[i].fonts;
        if (!g_sets[i].key[0] && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) return NULL;
    if (!files_room(file, file_title)) { fprintf(stderr, "no room to keep %s\n", file); return NULL; }
    ui_fonts_t f = {
        .family = family,
        .meta  = ttf(file, max, px[THEME_PX_META], fallback ? fallback->meta : NULL, c),
        .body  = ttf(file, max, px[THEME_PX_BODY], fallback ? fallback->body : NULL, c),
        .sub   = ttf(file, max, px[THEME_PX_SUB], fallback ? fallback->sub : NULL, c),
        .title = ttf(file_title, max, px[THEME_PX_TITLE], fallback ? fallback->title : NULL, c),
        .head  = ttf(file_title, max, px[THEME_PX_HEAD], fallback ? fallback->head : NULL, c),
    };
    f.value = value_add ? ttf(file, max, px[THEME_PX_META] + value_add, fallback ? fallback->value : NULL, c) : f.meta;
    if (!f.meta || !f.body || !f.sub || !f.title || !f.head || !f.value) return NULL;
    /* Home's icons, the same for every family (Pixel Pastel draws its own) */
    if (!behind) {
        char icons[600];
        snprintf(icons, sizeof icons, "%s/fonts/%s", g_assets, ICON_FILE);
        f.icon = ttf(icons, FILE_MAX, px[THEME_PX_BODY], NULL, CACHE_ICON);
        f.icon_big = ttf(icons, FILE_MAX, 72, NULL, CACHE_ICON_BIG);   /* drawn at its size, not a 20 px glyph stretched */
    }
    snprintf(g_sets[free_slot].key, sizeof g_sets[free_slot].key, "%s", key);
    g_sets[free_slot].fonts = f;
    return &g_sets[free_slot].fonts;
}

/* The last-resort fallback at the sizes of a set (NULL if the file is missing). */
static const ui_fonts_t *fallback_set(const int *px, int value_add)
{
    char f[640];
    snprintf(f, sizeof f, "%s/fonts/%s", g_assets, FALLBACK_FILE);
    FILE *probe = fopen(f, "rbe");
    if (!probe) return NULL;
    fclose(probe);
    /* ...and behind Noto, the character packs (Japanese...), in the cell size
     * nearest each role's: there for every set, whether a pack is on the card
     * or not (it is looked for when a character first needs one) */
    ui_fonts_t packs = {
        .meta = ui_font_pack(px[THEME_PX_META]), .body = ui_font_pack(px[THEME_PX_BODY]), .sub = ui_font_pack(px[THEME_PX_SUB]),
        .title = ui_font_pack(px[THEME_PX_TITLE]), .head = ui_font_pack(px[THEME_PX_HEAD]),
        .value = ui_font_pack(px[THEME_PX_META] + (value_add > 0 ? value_add : 0)),
    };
    return load_set("noto", f, f, FILE_MAX, px, value_add, &packs, 1);
}

/* value_add: the family's own (-1), or the one of the set this is the fallback of. */
static const ui_fonts_t *builtin_family(const char *family, const int *override_px, int value_add)
{
    for (size_t i = 0; i < sizeof FAMILIES / sizeof FAMILIES[0]; i++) {
        if (strcmp(FAMILIES[i].family, family)) continue;
        char f[640], ft[640];
        snprintf(f, sizeof f, "%s/fonts/%s", g_assets, FAMILIES[i].file);
        snprintf(ft, sizeof ft, "%s/fonts/%s", g_assets, FAMILIES[i].file_title);
        int px[THEME_PX_N];
        for (int r = 0; r < THEME_PX_N; r++) px[r] = override_px && override_px[r] ? override_px[r] : FAMILIES[i].px[r];
        /* Atkinson falls back to Noto; the other families to Atkinson first (punctuation
         * like "‹" that pixel fonts lack), then Noto */
        int add = value_add < 0 ? FAMILIES[i].value_add : value_add;
        const ui_fonts_t *fb = i == 0 ? fallback_set(px, add) : builtin_family("atkinson", px, add);
        return load_set(FAMILIES[i].family, f, ft, FILE_MAX, px, add, fb, 0);
    }
    return NULL;
}

const ui_fonts_t *ui_theme_fonts(const theme_t *t)
{
    if (!t) return NULL;
    if (!t->font_file[0]) return builtin_family(t->font, t->font_px, -1);
    /* the theme's own font, with Atkinson (and Noto behind that) for anything it lacks */
    int px[THEME_PX_N];
    for (int r = 0; r < THEME_PX_N; r++) px[r] = t->font_px[r] ? t->font_px[r] : FAMILIES[0].px[r];
    const ui_fonts_t *fallback = builtin_family("atkinson", px, 0);
    char f[640], ft[640];
    snprintf(f, sizeof f, "%s/%s", t->dir, t->font_file);
    snprintf(ft, sizeof ft, "%s/%s", t->dir, t->font_file_title[0] ? t->font_file_title : t->font_file);
    return load_set("theme", f, ft, THEME_FONT_MAX, px, 0, fallback, 0);
}

/* A layout's own text sizes: a font each, of the theme's file. A theme's
 * layouts may ask for 6 sizes each (24 in all), and the theme before's are
 * still in use until the new one's screens are made: room for both. Each is
 * known by its file's name (hashed: the names are long) and its size. */
#define MAX_PX_FONTS 48
static struct { uint64_t file; int px; const lv_font_t *font; } g_px_fonts[MAX_PX_FONTS];

static uint64_t name_hash(const char *s)
{
    uint64_t h = 1469598103934665603ull;            /* (FNV-1a) */
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    return h;
}

/* The file a theme's own sizes are made of: its [font] extra for a text that
 * asks for it (and the theme has one), else its own, or its family's */
static int px_font_file(const theme_t *t, int face, char *f, size_t cap, long *max)
{
    f[0] = '\0';
    *max = FILE_MAX;
    if (face == LFACE_EXTRA && t->font_file_extra[0]) {
        snprintf(f, cap, "%s/%s", t->dir, t->font_file_extra);
        *max = THEME_FONT_MAX;
    } else if (t->font_file[0]) {
        snprintf(f, cap, "%s/%s", t->dir, t->font_file);
        *max = THEME_FONT_MAX;
    } else {
        for (size_t i = 0; i < sizeof FAMILIES / sizeof FAMILIES[0]; i++)
            if (!strcmp(FAMILIES[i].family, t->font)) snprintf(f, cap, "%s/fonts/%s", g_assets, FAMILIES[i].file);
    }
    return f[0] ? 0 : -1;
}

const lv_font_t *ui_theme_font_px(const theme_t *t, int px, int face)
{
    const ui_fonts_t *set = ui_theme_fonts(t);     /* (its file is read; what it lacks is drawn from the set's title size) */
    if (!t || !set || px < 8 || px > 120) return NULL;
    char f[640];
    long max;
    if (px_font_file(t, face, f, sizeof f, &max)) return NULL;
    uint64_t file = name_hash(f);
    int slot = -1;
    for (int i = 0; i < MAX_PX_FONTS; i++) {
        if (g_px_fonts[i].px == px && g_px_fonts[i].file == file) return g_px_fonts[i].font;
        if (!g_px_fonts[i].px && slot < 0) slot = i;
    }
    if (slot < 0) return NULL;
    const lv_font_t *font = ttf(f, max, px, set->title, CACHE_PX);
    if (!font) return NULL;
    g_px_fonts[slot].file = file;
    g_px_fonts[slot].px = px;
    g_px_fonts[slot].font = font;
    return font;
}

/* ---------- icons ---------- */

#define MAX_ICONS 24
static struct { char path[640]; lv_image_dsc_t dsc; int ok; } g_icons[MAX_ICONS];

/* Decode a PNG to LVGL's ARGB8888 (B, G, R, A in memory). Size in *w, *h. */
/* The most stb may allocate at once for a theme's picture or icon (at most the
 * screen's size): its data unpacked at 16 bits a channel with transparency,
 * 320 x 240 x 8 bytes and a byte a row, with room to spare */
#define PICTURE_STB_CAP (1536 * 1024)

static uint8_t *decode_png(const unsigned char *file, size_t len, int *w, int *h)
{
    int ch;
    STB_CAP_BEGIN(PICTURE_STB_CAP);
    unsigned char *rgba = stbi_load_from_memory(file, (int)len, w, h, &ch, 4);
    STB_CAP_END();
    if (!rgba) return NULL;
    for (int i = 0; i < *w * *h; i++) {          /* RGBA -> BGRA */
        unsigned char r = rgba[4 * i];
        rgba[4 * i] = rgba[4 * i + 2];
        rgba[4 * i + 2] = r;
    }
    return rgba;
}

static uint8_t *load_png(const char *path, int *w, int *h)
{
    size_t len;
    unsigned char *file = slurp(path, &len, FILE_MAX);
    if (!file) return NULL;
    uint8_t *px = decode_png(file, len, w, h);
    free(file);
    return px;
}

/* A theme's icon: its size from the PNG's header (0 = read; -1 = can't be), and
 * its pixels in *px (to free) only when that is an icon's size. A picture of any
 * other size is never decoded: 2048 x 2048 would be two 17 MB buffers, at every
 * start, for a theme nobody has chosen. */
static int load_icon(const char *path, int *w, int *h, uint8_t **px)
{
    size_t len;
    int ch;
    *px = NULL;
    unsigned char *file = slurp(path, &len, ICON_FILE_MAX);
    if (!file) return -1;
    int ok = stbi_info_from_memory(file, (int)len, w, h, &ch);
    if (ok && *w == THEME_ICON_PX && *h == THEME_ICON_PX) {
        *px = decode_png(file, len, w, h);
        ok = *px != NULL;
    }
    free(file);
    return ok ? 0 : -1;
}

/* ---------- a theme's pictures (its layouts') ---------- */

#define MAX_PICTURES LAYOUT_PICTURES_MAX       /* (what the checkers allow a theme) */
static struct { char file[LAYOUT_PICTURE_NAME_MAX + 1]; lv_image_dsc_t dsc; } g_pics[MAX_PICTURES];   /* (dsc.data NULL: can't be used) */
static char g_pics_dir[256];
static long g_pics_bytes;

static void pictures_release(void)
{
    for (int i = 0; i < MAX_PICTURES; i++) {
        if (g_pics[i].dsc.data) {
            lv_image_cache_drop(&g_pics[i].dsc);
            free((void *)g_pics[i].dsc.data);
        }
        memset(&g_pics[i], 0, sizeof g_pics[i]);
    }
    g_pics_bytes = 0;
}

void ui_theme_applied(const theme_t *t)
{
    const char *dir = t ? theme_folder(t) : NULL;
    if (strcmp(dir ? dir : "", g_pics_dir)) {      /* (another theme's pictures, none of them asked for since) */
        pictures_release();
        snprintf(g_pics_dir, sizeof g_pics_dir, "%s", dir ? dir : "");
    }
    char f[640];
    long max;
    uint64_t mine = t && !px_font_file(t, LFACE_MAIN, f, sizeof f, &max) ? name_hash(f) : 0;
    uint64_t extra = t && !px_font_file(t, LFACE_EXTRA, f, sizeof f, &max) ? name_hash(f) : 0;
    for (int i = 0; i < MAX_PX_FONTS; i++) {
        if (!g_px_fonts[i].px || g_px_fonts[i].file == mine || g_px_fonts[i].file == extra) continue;
        ui_font_ttf_free(g_px_fonts[i].font);       /* (the screens that drew with it are made again) */
        memset(&g_px_fonts[i], 0, sizeof g_px_fonts[i]);
    }
}

const lv_image_dsc_t *ui_theme_picture(const theme_t *t, const char *file)
{
    const char *dir = t ? theme_folder(t) : NULL;
    if (strcmp(dir ? dir : "", g_pics_dir)) {      /* another theme's: the last one's go */
        pictures_release();
        snprintf(g_pics_dir, sizeof g_pics_dir, "%s", dir ? dir : "");
    }
    if (!dir || !file || !file[0] || strlen(file) >= sizeof g_pics[0].file) return NULL;
    if (file[0] == '/' || strstr(file, "..")) return NULL;   /* (inside its folder: a layout is refused for less) */
    int slot = -1;
    for (int i = 0; i < MAX_PICTURES; i++) {
        if (!strcmp(g_pics[i].file, file)) return g_pics[i].dsc.data ? &g_pics[i].dsc : NULL;
        if (!g_pics[i].file[0] && slot < 0) slot = i;
    }
    if (slot < 0) return NULL;
    snprintf(g_pics[slot].file, sizeof g_pics[slot].file, "%s", file);   /* (remembered, usable or not) */
    char path[640];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    int w, h, alpha, ch;
    /* its size from the file's start first: nothing larger than the screen is ever decoded */
    if (layout_png_info(path, &w, &h, &alpha) || w > LAYOUT_SCREEN_W || h > LAYOUT_SCREEN_H) return NULL;
    long cost = (long)w * h * (alpha ? 3 : 2);
    if (g_pics_bytes + cost > LAYOUT_PICTURE_BUDGET) return NULL;
    size_t len;
    unsigned char *data = slurp(path, &len, LAYOUT_PICTURE_FILE_MAX + 1);
    if (!data) return NULL;
    STB_CAP_BEGIN(PICTURE_STB_CAP);
    unsigned char *rgba = stbi_load_from_memory(data, (int)len, &w, &h, &ch, 4);
    STB_CAP_END();
    free(data);
    if (!rgba || w > LAYOUT_SCREEN_W || h > LAYOUT_SCREEN_H) { stbi_image_free(rgba); return NULL; }
    lv_image_dsc_t *d = &g_pics[slot].dsc;
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.w = (uint32_t)w;
    d->header.h = (uint32_t)h;
    if (alpha) {
        /* with transparency: the panel's 2 bytes a pixel, then a plane of each pixel's alpha
         * (RGB565A8: 3 bytes a pixel, where ARGB8888 took 4, and blended onto the panel's
         * 565 without a conversion of every pixel each time it is drawn) */
        uint8_t *px = malloc((size_t)w * h * 3);
        if (!px) { stbi_image_free(rgba); return NULL; }
        uint16_t *c = (uint16_t *)(void *)px;
        uint8_t *a = px + (size_t)w * h * 2;
        for (int i = 0; i < w * h; i++) {
            c[i] = (uint16_t)((rgba[4 * i] >> 3) << 11 | (rgba[4 * i + 1] >> 2) << 5 | rgba[4 * i + 2] >> 3);
            a[i] = rgba[4 * i + 3];
        }
        stbi_image_free(rgba);
        d->header.cf = LV_COLOR_FORMAT_RGB565A8;
        d->header.stride = (uint32_t)w * 2;
        d->data_size = (uint32_t)(w * h * 3);
        d->data = px;
    } else {                                       /* without: the panel's own 2 bytes a pixel */
        uint16_t *px = malloc((size_t)w * h * 2);
        if (!px) { stbi_image_free(rgba); return NULL; }
        for (int i = 0; i < w * h; i++)
            px[i] = (uint16_t)((rgba[4 * i] >> 3) << 11 | (rgba[4 * i + 1] >> 2) << 5 | rgba[4 * i + 2] >> 3);
        stbi_image_free(rgba);
        d->header.cf = LV_COLOR_FORMAT_RGB565;
        d->header.stride = (uint32_t)w * 2;
        d->data_size = (uint32_t)(w * h * 2);
        d->data = (const uint8_t *)px;
    }
    g_pics_bytes += cost;
    return d;
}

static lv_image_dsc_t g_logo;

const lv_image_dsc_t *ui_logo(void)
{
    if (g_logo.data) return &g_logo;
    char path[600];
    snprintf(path, sizeof path, "%s/logo.png", g_assets);
    int w, h;
    uint8_t *px = load_png(path, &w, &h);
    if (!px) return NULL;
    g_logo.header.magic = LV_IMAGE_HEADER_MAGIC;
    g_logo.header.cf = LV_COLOR_FORMAT_ARGB8888;
    g_logo.header.w = (uint32_t)w;
    g_logo.header.h = (uint32_t)h;
    g_logo.header.stride = (uint32_t)w * 4;
    g_logo.data_size = (uint32_t)(w * h * 4);
    g_logo.data = px;
    return &g_logo;
}

void ui_logo_release(void)
{
    if (!g_logo.data) return;
    lv_image_cache_drop(&g_logo);
    free((void *)g_logo.data);
    memset(&g_logo, 0, sizeof g_logo);
}

const lv_image_dsc_t *ui_theme_icon(const theme_t *t, int which)
{
    if (!t || which < 0 || which >= THEME_ICON_N || !t->icon[which][0]) return NULL;
    char path[640];
    snprintf(path, sizeof path, "%s/%s", t->dir, t->icon[which]);
    int slot = -1;
    for (int i = 0; i < MAX_ICONS; i++) {
        if (!strcmp(g_icons[i].path, path)) return g_icons[i].ok ? &g_icons[i].dsc : NULL;
        if (!g_icons[i].path[0] && slot < 0) slot = i;
    }
    if (slot < 0) return NULL;
    snprintf(g_icons[slot].path, sizeof g_icons[slot].path, "%s", path);
    int w, h;
    uint8_t *px;
    if (load_icon(path, &w, &h, &px) || !px) return NULL;   /* remembered as unusable */
    lv_image_dsc_t *d = &g_icons[slot].dsc;
    memset(d, 0, sizeof *d);
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_ARGB8888;
    d->header.w = (uint32_t)w;
    d->header.h = (uint32_t)h;
    d->header.stride = (uint32_t)w * 4;
    d->data = px;                                /* kept: LVGL draws from it */
    d->data_size = (uint32_t)(w * h * 4);
    g_icons[slot].ok = 1;
    return d;
}

/* ---------- the catalogue ---------- */

static void note(theme_t *t, theme_status_t st, const char *msg)
{
    if (st < t->status) return;           /* an error outranks a warning */
    if (st > t->status || !t->note[0]) {
        snprintf(t->note, sizeof t->note, "%.159s", msg);
        char *nl = strchr(t->note, '\n');
        if (nl) *nl = '\0';
    }
    t->status = st;
}

/* Accented letters U+00C0..U+017F (without x and division signs) the font lacks. */
static int missing_accents(const char *path, long max)
{
    size_t len;
    void *data = slurp(path, &len, max);
    if (!data) return -1;
    font_cov_t *c = font_cov_new(data, len);
    int missing = 0;
    for (uint32_t cp = 0xC0; c && cp <= 0x17F; cp++)
        if (cp != 0xD7 && cp != 0xF7 && !font_cov_has(c, cp)) missing++;
    font_cov_free(c);
    free(data);
    return c ? missing : -1;
}

/* How many accented letters the default font (Atkinson) lacks: the bar a theme's font is held to. */
static int default_missing(void)
{
    static int m = -2;
    if (m == -2) {
        char path[640];
        snprintf(path, sizeof path, "%s/fonts/%s", g_assets, "AtkinsonHyperlegibleNext-Regular.ttf");
        m = missing_accents(path, FILE_MAX);
        if (m < 0) m = 0;
    }
    return m;
}

static void check_theme(theme_t *t)
{
    char msg[1024];
    if (theme_validate(t, msg, sizeof msg)) note(t, THEME_WARN, msg);
    if (t->font_file[0]) {
        const char *files[2] = {t->font_file, t->font_file_title};
        for (int i = 0; i < 2; i++) {
            if (!files[i][0]) continue;
            char path[640];
            snprintf(path, sizeof path, "%s/%s", t->dir, files[i]);
            int m = missing_accents(path, THEME_FONT_MAX);
            if (m < 0) { snprintf(msg, sizeof msg, "font %s can't be read", files[i]); note(t, THEME_ERROR, msg); }
            else if (m > default_missing()) {
                snprintf(msg, sizeof msg, "font lacks %d accented letters (the default font, %d)", m, default_missing());
                note(t, THEME_WARN, msg);
            }
        }
    }
    for (int i = 0; i < THEME_ICON_N; i++) {
        if (!t->icon[i][0]) continue;
        char path[640];
        snprintf(path, sizeof path, "%s/%s", t->dir, t->icon[i]);
        int w, h;
        uint8_t *px;
        int readable = load_icon(path, &w, &h, &px) == 0;
        free(px);
        if (!readable) { snprintf(msg, sizeof msg, "icon %s can't be read", t->icon[i]); note(t, THEME_ERROR, msg); }
        else if (w != THEME_ICON_PX || h != THEME_ICON_PX) {
            snprintf(msg, sizeof msg, "icon %s is %dx%d, not %dx%d", t->icon[i], w, h, THEME_ICON_PX, THEME_ICON_PX);
            note(t, THEME_WARN, msg);
        }
    }
    /* its layouts: one that is refused leaves its screen to Fathom's own, and the list says why */
    const char *dir = theme_folder(t);
    if (dir) {
        layout_report_t r;
        layout_check_theme(dir, t, &r, NULL, 0);
        for (int i = 0; i < LAYOUT_N; i++) {
            if (r.status[i] != LAYOUT_WARN && r.status[i] != LAYOUT_REFUSED) continue;
            snprintf(msg, sizeof msg, "%s: %s", LAYOUT_FILES[i], r.note[i]);
            note(t, THEME_WARN, msg);
        }
    }
    if (t->unknown_keys && t->status == THEME_OK)
        snprintf(t->note, sizeof t->note, "%d setting(s) ignored", t->unknown_keys);
}

static int load_one(const char *path, const char *dir, const char *file, const char *fallback_name, theme_t *t, int builtin)
{
    char msg[1024];
    if (theme_load_file(path, t, msg, sizeof msg)) {
        /* keep a name so the list can say what's wrong with it */
        if (!t->name[0]) snprintf(t->name, sizeof t->name, "%s", fallback_name);
        t->status = THEME_OK;
        note(t, THEME_ERROR, msg[0] ? msg : "can't be read");
    }
    snprintf(t->dir, sizeof t->dir, "%s", dir);
    snprintf(t->file, sizeof t->file, "%s", file);
    t->builtin = builtin;                      /* (after the reading, which clears it; before the check: its layouts) */
    if (t->status != THEME_ERROR) check_theme(t);
    return 0;
}

static int cmp_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Fathom's own themes that are folders (fathom/assets/themes/NAME/theme.ini,
 * with layouts and pictures: Hifi system, Nocturne, Shell, Side A, Side B), after the four files, by name.
 * The count loaded. */
static int load_builtin_folders(const char *assets_dir, theme_t *themes, int max)
{
    char top[600];
    snprintf(top, sizeof top, "%s/themes", assets_dir);
    DIR *d = opendir(top);
    char *names[UI_MAX_THEMES];
    int nn = 0, n = 0;
    struct dirent *e;
    while (d && (e = readdir(d)) && nn < UI_MAX_THEMES) {
        if (e->d_name[0] == '.' || strchr(e->d_name, '.')) continue;   /* (the four .theme files) */
        names[nn] = strdup(e->d_name);
        if (names[nn]) nn++;
    }
    if (d) closedir(d);
    qsort(names, (size_t)nn, sizeof *names, cmp_name);
    for (int i = 0; i < nn; i++) {
        char dir[1000], path[1200];
        struct stat st;
        snprintf(dir, sizeof dir, "%s/%s", top, names[i]);
        snprintf(path, sizeof path, "%s/theme.ini", dir);
        if (n < max && strlen(dir) < sizeof themes[n].dir && stat(path, &st) == 0) {
            memset(&themes[n], 0, sizeof themes[n]);
            load_one(path, dir, "", names[i], &themes[n], 1);
            if (themes[n].status != THEME_OK) fprintf(stderr, "%s: %s\n", path, themes[n].note);
            n++;
        }
        free(names[i]);
    }
    return n;
}

int ui_load_themes(const char *assets_dir, const char *user_dir, theme_t *themes, int max)
{
    snprintf(g_assets, sizeof g_assets, "%s", assets_dir);
    int n = 0, usable = 0;
    for (int i = 0; i < N_BUILTIN && n < max; i++) {
        char path[640], dir[600];
        snprintf(dir, sizeof dir, "%s/themes", assets_dir);
        snprintf(path, sizeof path, "%s/%s", dir, BUILTIN[i]);
        memset(&themes[n], 0, sizeof themes[n]);
        /* (its folder the four's: its pictures there, and any layout named after it) */
        load_one(path, dir, "", BUILTIN[i], &themes[n], 1);
        snprintf(themes[n].own, sizeof themes[n].own, "%.*s", (int)(strlen(BUILTIN[i]) - 6), BUILTIN[i]);
        if (themes[n].status != THEME_OK) fprintf(stderr, "%s: %s\n", path, themes[n].note);
        usable += themes[n].status != THEME_ERROR;
        n++;
    }
    if (!usable) return -1;
    n += load_builtin_folders(assets_dir, themes + n, max - n);

    DIR *d = user_dir ? opendir(user_dir) : NULL;
    char *names[UI_MAX_THEMES];
    int nn = 0;
    struct dirent *e;
    while (d && (e = readdir(d)) && nn < UI_MAX_THEMES) {
        if (e->d_name[0] == '.') continue;
        names[nn] = strdup(e->d_name);
        if (names[nn]) nn++;
    }
    if (d) closedir(d);
    qsort(names, (size_t)nn, sizeof *names, cmp_name);
    for (int i = 0; i < nn; i++) {
        char path[1200], dir[1000];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", user_dir, names[i]);
        const char *dot = strrchr(names[i], '.');
        if (n < max && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(dir, sizeof dir, "%.999s", path);
            snprintf(path, sizeof path, "%s/theme.ini", dir);
            if (stat(path, &st) == 0) {
                char file[300];
                snprintf(file, sizeof file, "%.250s/theme.ini", names[i]);
                memset(&themes[n], 0, sizeof themes[n]);
                if (strlen(file) >= sizeof themes[n].file || strlen(dir) >= sizeof themes[n].dir) {
                    /* (cut to fit, it was no longer a folder's theme.ini: its layouts and pictures were
                     * passed over without a word, while the checker, given the folder, found them) */
                    snprintf(themes[n].name, sizeof themes[n].name, "%.40s", names[i]);
                    note(&themes[n], THEME_ERROR, "its folder's name is too long");
                } else {
                    load_one(path, dir, file, names[i], &themes[n], 0);
                }
                n++;
            }
        } else if (n < max && dot && !strcmp(dot, ".theme")) {
            memset(&themes[n], 0, sizeof themes[n]);
            load_one(path, user_dir, names[i], names[i], &themes[n], 0);
            n++;
        }
        free(names[i]);
    }
    return n;
}

/* ---------- the theme editor's files ---------- */

int ui_theme_write(const char *user_dir, const theme_t *t, const char *file, char *saved, size_t cap)
{
    static char text[8192];
    char rel[300], path[1200], tmp[1300];
    if (!user_dir || theme_format(t, text, sizeof text) < 0) return -1;
    if (file && file[0]) {
        if (strstr(file, "..") || file[0] == '/') return -1;
        snprintf(rel, sizeof rel, "%s", file);
    } else {                                   /* a new file, named after the theme (as the card allows) */
        char base[64];
        size_t n = 0;
        for (const char *c = t->name; *c && n + 1 < sizeof base; c++) {
            if (n == 0 && (*c == '.' || *c == ' ')) continue;
            base[n++] = (unsigned char)*c < 32 || strchr("/\\:*?\"<>|", *c) ? '-' : *c;
        }
        while (n && base[n - 1] == ' ') n--;
        base[n] = '\0';
        if (!n) snprintf(base, sizeof base, "Theme");
        mkdir(user_dir, 0755);
        for (int k = 1; k < 100; k++) {
            if (k == 1) snprintf(rel, sizeof rel, "%s.theme", base);
            else snprintf(rel, sizeof rel, "%s %d.theme", base, k);
            snprintf(path, sizeof path, "%s/%s", user_dir, rel);
            if (access(path, F_OK) != 0) break;
        }
    }
    snprintf(path, sizeof path, "%s/%s", user_dir, rel);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "we");
    if (!f) return -1;
    int ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok &= fclose(f) == 0;
    if (!ok || rename(tmp, path) != 0) { unlink(tmp); return -1; }
    snprintf(saved, cap, "%s", rel);
    return 0;
}

/* A folder and all in it, its folders too (none followed that is a link: there are
 * none on FAT); depth: how many folders down it may still go. 0 = removed. */
static int remove_tree(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return -1;
    int bad = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (lstat(p, &st)) { bad = 1; continue; }
        if (S_ISDIR(st.st_mode)) bad |= depth > 0 ? remove_tree(p, depth - 1) != 0 : 1;
        else bad |= unlink(p) != 0;
    }
    closedir(d);
    return bad || rmdir(dir) ? -1 : 0;
}

int ui_theme_delete(const char *user_dir, const char *file)
{
    char path[1200];
    if (!user_dir || !file || !file[0] || strstr(file, "..") || file[0] == '/') return -1;
    const char *slash = strchr(file, '/');
    if (!slash) {                                  /* NAME.theme */
        snprintf(path, sizeof path, "%s/%s", user_dir, file);
        return unlink(path);
    }
    /* NAME/theme.ini, and nothing else: its folder, one level under user_dir */
    if (slash == file || strcmp(slash, "/theme.ini")) return -1;
    snprintf(path, sizeof path, "%s/%.*s", user_dir, (int)(slash - file), file);
    return remove_tree(path, 4);
}
