/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * A screen drawn from a layout (ui/layout.h): its elements made once, when the
 * theme is applied (lay_build), and then only what changed set again
 * (lay_update: every render, once a second at least). The screen's own code
 * in ui.c says what each call and state is now; nothing here knows what a
 * song is.
 */
#include "ui/ui_internal.h"

#include <math.h>

const lv_font_t *lay_font(int role, int px, int face)
{
    switch (role) {
    case LFONT_META: return S.f->meta;
    case LFONT_SUB: return S.f->sub;
    case LFONT_TITLE: return S.f->title;
    case LFONT_HEAD: return S.f->head;
    case LFONT_VALUE: return VALUE_FONT;
    case LFONT_PX: {
        const lv_font_t *f = S.hooks.font_px ? S.hooks.font_px(T(), px, face) : NULL;
        if (f) return f;
        /* (no such size to be had: the theme's own nearest) */
        return px >= 21 ? S.f->title : px >= 18 ? S.f->body : S.f->meta;
    }
    default: return S.f->body;
    }
}

static const lv_font_t *font_of(const layout_elem_t *e, int role) { return lay_font(role, e->font_px, e->face); }

/* All square unless the theme's corners are round (its [shape] corner) */
int lay_radius(int radius)
{
    const theme_t *t = T();
    if (t->corner != THEME_CORNER_ROUND) return 0;
    if (radius == LAYOUT_RADIUS_THEME) return t->selection_bar ? 0 : t->radius;
    if (radius == LAYOUT_RADIUS_PILL) return LV_RADIUS_CIRCLE;
    return radius;
}

static int radius_of(const layout_elem_t *e) { return lay_radius(e->radius); }

static uint32_t rgb(layout_color_t c) { return layout_rgb(c, T()); }

/* An element's border ("border = 2"): a box's at its edges; any other's drawn over
 * its edge, inside its box, what is in it left where it was (its padding less the
 * border's width, which LVGL adds to it) */
static void border_make(lv_obj_t *o, const layout_elem_t *e)
{
    if (!e->border) return;
    lv_obj_set_style_border_width(o, e->border, 0);
    lv_obj_set_style_border_color(o, C(rgb(e->border_color)), 0);
    if (e->kind == LK_BOX) return;
    lv_obj_set_style_border_post(o, true, 0);
    lv_obj_set_style_pad_all(o, -e->border, 0);
}

/* ...and its colour in the states that hold */
static void border_update(lv_obj_t *o, const layout_elem_t *e, layout_flags_t flags)
{
    if (e->border) set_border_color(o, rgb(layout_color_in(e, LP_BORDER_COLOR, flags, e->border_color)));
}

const lv_image_dsc_t *lay_picture(const layout_t *l, uint16_t at)
{
    return at && S.hooks.picture ? S.hooks.picture(T(), layout_str(l, at)) : NULL;
}

static lv_obj_t *image(lv_obj_t *parent, const lv_image_dsc_t *src)
{
    lv_obj_t *o = lv_image_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    if (src) lv_image_set_src(o, src);
    return o;
}

/* Where a part was put, for what is placed by it and for lay_update */
static void part_at(lay_part_t *p, int x, int y, int w, int h)
{
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
}

/* A value a bar or a dial shows (LSRC_*), at no less than none and no more than all of it: its max */
static int source_at(const lay_values_t *val, int src, int *at)
{
    int max = val->max[src];
    *at = val->num[src] > max ? max : val->num[src];
    if (*at < 0) *at = 0;
    return max;
}

/* A strip of frames showing its frame (and, with steps, its row: the value's) */
static void strip_show(const lay_part_t *p, const layout_elem_t *e)
{
    if (e->steps) lv_obj_set_pos(p->strip, -p->frame * p->frame_w, -p->step * p->frame_h);
    else lv_obj_set_pos(p->strip, -(p->frame % e->columns) * p->frame_w, -(p->frame / e->columns) * p->frame_h);
}

/* At x, y; or, as wide as its text and placed from the right, against that edge */
static void place(lv_obj_t *o, const layout_elem_t *e, int x, int y)
{
    if (e->x != LAYOUT_UNSET || e->w != LAYOUT_UNSET) lv_obj_set_pos(o, x, y);
    else lv_obj_align(o, LV_ALIGN_TOP_RIGHT, -e->right, y);
}

static int text_top(const lay_view_t *v, int i);

/* How tall a text is at most: its box as built (the lines it may take, or the
 * h it was given), or a line. (Built already: it is before what is placed
 * below it in the file.) */
static int text_full_h(const lay_view_t *v, int i)
{
    const layout_elem_t *e = &v->l->el[i];
    const lay_part_t *p = &v->part[i];
    if (p->obj && p->h > 0) return p->h;
    return e->kind == LK_TEXT ? lv_font_get_line_height(font_of(e, e->font)) : 0;
}

/* The top of an element placed below a text, before anything is said: under
 * the most that text can take (lay_update moves it up to what it takes) */
static int below_top(const lay_view_t *v, const layout_elem_t *e)
{
    const layout_elem_t *t = &v->l->el[e->below];
    int top = t->kind == LK_TEXT ? text_top(v, e->below) : v->part[e->below].y;   /* (a box's or picture's: as built) */
    return top + text_full_h(v, e->below) + e->below_gap;
}

/* Where a text's line starts down the screen (its box's top, for one with h in
 * px): worked out from the layout alone, so one text can be placed by others
 * that come after it in the file */
static int text_top(const lay_view_t *v, int i)
{
    const layout_t *l = v->l;
    const layout_elem_t *e = &l->el[i];
    const lv_font_t *f = font_of(e, e->font);
    int x, y, w, h, lh = lv_font_get_line_height(f);
    layout_place(e, v->W, v->H, -1, -1, &x, &y, &w, &h);
    if (e->y == LAYOUT_UNSET && e->bottom != LAYOUT_UNSET && h < 0) y = v->H - e->bottom - lh;   /* one line, from the bottom */
    if (e->below >= 0) y = below_top(v, e);
    if (e->between[0] >= 0) {
        /* half way between the first's baseline and the second's capitals
         * (neither is itself placed so: the reader refuses that) */
        const layout_elem_t *a = &l->el[e->between[0]], *b = &l->el[e->between[1]];
        const lv_font_t *fa = font_of(a, a->font), *fb = font_of(b, b->font);
        int ct, ch;
        cap_metrics(fb, &ct, &ch);
        int base = text_top(v, e->between[0]) + lv_font_get_line_height(fa) - fa->base_line;
        y = (base + text_top(v, e->between[1]) + ct) / 2 - h / 2 + 1;
    }
    if (e->h_font >= 0) {
        /* in a line of another size: on its foot, in its middle, or at its top */
        int room = lv_font_get_line_height(font_of(e, e->h_font));
        y += e->valign == LVALIGN_BOTTOM ? room - lh : e->valign == LVALIGN_MIDDLE ? (room - lh) / 2 : 0;
    }
    return y;
}

static void build_text(lay_view_t *v, int i)
{
    const layout_t *l = v->l;
    const layout_elem_t *e = &l->el[i];
    lay_part_t *p = &v->part[i];
    lv_obj_t *o = label(v->parent);
    p->obj = o;
    p->font = font_of(e, e->font);
    style_label(o, p->font, rgb(e->color));
    if (e->letter_space) lv_obj_set_style_text_letter_space(o, e->letter_space, 0);
    if (e->line_space) lv_obj_set_style_text_line_space(o, e->line_space, 0);
    int x, y, w, h, lh = lv_font_get_line_height(p->font);
    layout_place(e, v->W, v->H, -1, -1, &x, &y, &w, &h);
    y = text_top(v, i);
    if (e->h_font >= 0) h = -1;
    if (e->lines) h = e->lines * lh + (e->lines - 1) * lv_obj_get_style_text_line_space(o, 0);   /* (as tall as that many lines) */
    if (e->ends_before >= 0) w = v->W - x - 80;                /* (until the first update says where it ends) */
    border_make(o, e);
    int b = e->border;
    if (e->pad || b) lv_obj_set_style_pad_hor(o, e->pad - b, 0);
    if (e->wrap) {
        lv_obj_set_size(o, w, h);
        lv_label_set_long_mode(o, LV_LABEL_LONG_DOT);     /* after sizing: as many lines as fit, then "..." */
    } else {
        lv_obj_set_width(o, w > 0 ? w : LV_SIZE_CONTENT);
        if (e->overflow == LOVER_CLIP) lv_label_set_long_mode(o, LV_LABEL_LONG_CLIP);
        if (h > 0) {
            /* one line in a taller box: where in it */
            int ct, ch, top = 0;
            cap_metrics(p->font, &ct, &ch);
            if (e->valign == LVALIGN_CAPS) top = (h - ch + 1) / 2 - ct;   /* (rounded once: an odd px goes above, as many above as below) */
            else if (e->valign == LVALIGN_MIDDLE) top = h / 2 - lh / 2;   /* (as LVGL centres one thing in another) */
            else if (e->valign == LVALIGN_BOTTOM) top = h - lh;
            lv_obj_set_height(o, h);
            lv_obj_set_style_pad_top(o, top - b, 0);
            /* The line's whole height (its accents and descenders' room) inside, even
             * where the box is a little lower than the line: else the line didn't fit
             * the box's height, and scrolling (overflow = scroll) moved it up and down
             * though it fitted across (Side A's artist and album, between the label's
             * lines). The box itself, and a bg drawn in it, keep their height. */
            lv_obj_set_style_pad_bottom(o, LV_MIN(0, h - top - lh) - b, 0);
        }
    }
    if (e->align != LALIGN_LEFT)
        lv_obj_set_style_text_align(o, e->align == LALIGN_CENTER ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_RIGHT, 0);
    int has_bg = e->bg.set || e->border;           /* (a ground of its own, or only in a state, or a border: its corners either way) */
    for (int s = 0; s < e->n_state; s++) has_bg |= e->state[s].prop == LP_BG;
    if (e->bg.set) fill(o, rgb(e->bg));
    if (has_bg) lv_obj_set_style_radius(o, radius_of(e), 0);
    if (e->overflow == LOVER_SCROLL) marquee_calm(o);
    lv_label_set_text(o, "");
    part_at(p, x, y, w, h);
    place(o, e, x, y);
}

static void build_cover(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    lay_cover_t *c = &v->cover;
    int x, y, w, h, size = e->w;
    layout_place(e, v->W, v->H, size, size, &x, &y, &w, &h);
    int hard = e->shadow == LSHADOW_HARD || (e->shadow == LSHADOW_THEME && T()->shadow_hard);
    c->size = size;
    c->shadow = box(v->parent, x + e->shadow_off, y + e->shadow_off, size, size);
    fill(c->shadow, rgb(e->shadow_color));
    show(c->shadow, hard);
    c->shadow_on = hard;
    c->art = box(v->parent, x, y, size, size);
    c->spin = e->spin;
    c->round = e->spin && e->radius == LAYOUT_RADIUS_PILL;
    /* (round and turning: the picture's own alpha makes it round, made once for the size;
     * clipping the corners took a layer drawn at every turn) */
    lv_obj_set_style_clip_corner(c->art, !c->round, 0);
    lv_obj_set_style_radius(c->art, radius_of(e), 0);
    fill(c->art, rgb(e->bg));
    border_make(c->art, e);
    c->img = lv_image_create(c->art);
    lv_obj_set_pos(c->img, 0, 0);
    if (c->spin) {
        lv_image_set_pivot(c->img, size / 2, size / 2);
        /* (turned, each pixel from one of the picture's, not four blended: half the
         * drawing, which was most of the 8 % a turning cover took on the H2) */
        lv_image_set_antialias(c->img, false);
    }
    show(c->img, 0);
    /* with no picture: an icon (the radio's, a podcast's), in the icon font or Pixel Pastel's own */
    c->icon = label(c->art);
    lv_label_set_text(c->icon, "");   /* (the icon font has no letters) */
    style_label(c->icon, S.f->icon_big ? S.f->icon_big : S.f->icon ? S.f->icon : S.f->title, rgb(e->color));
    lv_obj_set_style_transform_scale(c->icon, (S.f->icon_big ? 256 : 256 * 3) * size / 136, 0);
    lv_obj_set_style_transform_pivot_x(c->icon, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(c->icon, LV_PCT(50), 0);
    lv_obj_center(c->icon);
    show(c->icon, 0);
    c->icon_px = lv_image_create(c->art);
    lv_obj_set_style_image_recolor_opa(c->icon_px, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(c->icon_px, C(rgb(e->color)), 0);
    lv_obj_center(c->icon_px);
    show(c->icon_px, 0);
    /* paused: the cover dims and shows two bars (pause_color), or the theme's picture in its middle (pause_image) */
    c->pause = box(c->art, 0, 0, size, size);
    const lv_image_dsc_t *sign = lay_picture(v->l, e->file);
    if (sign) {
        lv_obj_center(image(c->pause, sign));
    } else {
        if (c->round) lv_obj_set_style_radius(c->pause, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(c->pause, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(c->pause, LV_OPA_50, 0);
        for (int i = 0; i < 2; i++) {
            lv_obj_t *bar = box(c->pause, (50 + i * 24) * size / 136, 44 * size / 136, 12 * size / 136, 48 * size / 136);
            lv_obj_set_style_bg_color(bar, e->marker_color.set ? C(rgb(e->marker_color)) : lv_color_white(), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_90, 0);
        }
    }
    show(c->pause, 0);
    c->pause_on = e->pause;
    if (p) {
        p->obj = c->art;
        p->shadow = c->shadow;
        part_at(p, x, y, size, size);
    }
}

/* One UTF-8 character of s into out (5 bytes); s after it */
static const char *utf8_one(const char *s, char out[5])
{
    int n = 1;
    while (n < 4 && ((unsigned char)s[n] & 0xC0) == 0x80) n++;
    memcpy(out, s, (size_t)n);
    out[n] = '\0';
    return s + n;
}

static uint32_t utf8_cp(const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) return u[0];
    if (u[0] < 0xE0) return (uint32_t)(u[0] & 0x1F) << 6 | (u[1] & 0x3F);
    if (u[0] < 0xF0) return (uint32_t)(u[0] & 0x0F) << 12 | (uint32_t)(u[1] & 0x3F) << 6 | (u[2] & 0x3F);
    return (uint32_t)(u[0] & 0x07) << 18 | (uint32_t)(u[1] & 0x3F) << 12 | (uint32_t)(u[2] & 0x3F) << 6 | (u[3] & 0x3F);
}

/* A bar written in characters ([progress] style = text): as many cells as w holds of
 * its font's wider character, the part done in its first (color), the rest in its
 * second (in bg, the colour of the track): "[########.......]" with the brackets
 * a text of the layout's. Two labels, set again only when a cell changes. */
static void build_progress_text(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    const lv_font_t *f = font_of(e, e->font);
    int x, y, w, h, lh = lv_font_get_line_height(f);
    layout_place(e, v->W, v->H, 0, lh, &x, &y, &w, &h);
    part_at(p, x, y, w, h);
    const char *c = e->chars ? layout_str(v->l, e->chars) : "#.";
    utf8_one(utf8_one(c, p->ch_done), p->ch_rest);
    int a = lv_font_get_glyph_width(f, utf8_cp(p->ch_done), 0), b = lv_font_get_glyph_width(f, utf8_cp(p->ch_rest), 0);
    p->cell_w = a > b ? a : b;
    if (p->cell_w < 1) p->cell_w = 1;
    p->cells = w / p->cell_w;
    p->obj = lv_label_create(v->parent);
    p->rest = lv_label_create(v->parent);
    for (int k = 0; k < 2; k++) {                     /* (each character in a cell of the wider's width) */
        lv_obj_t *o = k ? p->rest : p->obj;
        lv_obj_set_style_text_font(o, f, 0);
        lv_obj_set_style_text_letter_space(o, p->cell_w - (k ? b : a), 0);
        lv_label_set_long_mode(o, LV_LABEL_LONG_CLIP);
        lv_obj_set_pos(o, x, y + (h - lh) / 2);
        lv_label_set_text(o, "");
    }
    p->font = f;
    p->lit = -1;
}

static void build_progress(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    if (e->style == LSTYLE_TEXT) { build_progress_text(v, e, p); return; }
    int x, y, w, h;
    layout_place(e, v->W, v->H, 0, 0, &x, &y, &w, &h);
    part_at(p, x, y, w, h);
    p->segments = e->style == LSTYLE_SEGMENTS || (e->style == LSTYLE_THEME && T()->progress_segments);
    p->obj = box(v->parent, x, y, w, h);
    p->fill = box(p->obj, 0, 0, 0, h);
    fill(p->obj, rgb(e->bg));
    fill(p->fill, rgb(e->color));
    lv_obj_set_style_radius(p->obj, radius_of(e), 0);      /* (theme, pill or px; square unless corners are round) */
    lv_obj_set_style_radius(p->fill, radius_of(e), 0);
    border_make(p->obj, e);                                /* (over the bar and what is done of it) */
    show(p->obj, !p->segments);
    /* as segments: a pixel taller each way than the bar they stand for */
    int n = e->segments, seg_w = (w - (n - 1) * e->gap) / n;
    if (seg_w < 1) seg_w = 1;
    p->seg = p->segments ? calloc((size_t)n, sizeof *p->seg) : NULL;
    for (int i = 0; p->seg && i < n; i++) {
        p->seg[i] = box(v->parent, x + i * (seg_w + e->gap), y - 1, seg_w, h + 2);
        fill(p->seg[i], rgb(e->bg));
    }
    if (!p->seg) p->segments = 0;
    /* a picture that moves along it, its middle where the bar has got to */
    const lv_image_dsc_t *knob = lay_picture(v->l, e->file);
    if (knob) {
        p->knob = image(v->parent, knob);
        p->knob_w = (int)knob->header.w;
        p->knob_h = (int)knob->header.h;
        p->knob_x = x - p->knob_w / 2;
        lv_obj_set_pos(p->knob, p->knob_x, y + h / 2 - p->knob_h / 2);
    }
    /* seeking with the wheel: where <Play> would jump to */
    p->marker = box(v->parent, x, y - 5, 3, h + 10);
    show(p->marker, 0);
    p->lit = p->fill_w = 0;
    p->marker_x = x;
}

static void translate(lv_obj_t *o, int dx, int dy)
{
    lv_obj_set_style_translate_x(o, dx, 0);
    lv_obj_set_style_translate_y(o, dy, 0);
}

/* An element moved by its states ("x.playing = 40"): every object it is drawn with (a bar's
 * segments, knob and marker are beside it, the cover's shadow too), shifted as one */
static void shift_part(lay_part_t *p, const layout_elem_t *e, int dx, int dy)
{
    lv_obj_t *o[] = {p->obj, p->shadow, p->knob, p->marker, p->rest};
    for (size_t i = 0; i < sizeof o / sizeof o[0]; i++)
        if (o[i]) translate(o[i], dx, dy);
    for (int i = 0; p->seg && i < e->segments; i++) translate(p->seg[i], dx, dy);
    p->dx = dx;
    p->dy = dy;
}

/* ---------- what draws itself: a dial, a meter ---------- */

static void look_gone(lv_event_t *ev)
{
    lv_free(lv_obj_get_user_data(lv_event_get_current_target_obj(ev)));
}

/* The look of an object that draws itself with draw (a dial's, a meter's): size bytes, all 0,
 * kept in its user data and freed with it. NULL: no room (it draws nothing). */
static void *look_make(lv_obj_t *o, size_t size, lv_event_cb_t draw)
{
    void *look = lv_malloc(size);
    if (!look) return NULL;
    memset(look, 0, size);
    lv_obj_set_user_data(o, look);
    lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, look_gone, LV_EVENT_DELETE, NULL);
    return look;
}

/* The look of a view's first element of a kind that draws itself (NULL: none) */
static void *elem_look(const lay_view_t *v, int kind)
{
    for (int i = 0; v->l && i < v->l->n; i++)
        if (v->l->el[i].kind == kind && v->part[i].obj) return lv_obj_get_user_data(v->part[i].obj);
    return NULL;
}

/* ---------- a dial ---------- */

/* A dial as drawn: its hand's angle (tenths of a degree, clockwise from 12
 * o'clock) and colour; one object, redrawn only when the hand moves */
typedef struct {
    const layout_elem_t *e;
    int tenths;
    lv_color_t ink;
} dial_look_t;

static void dial_draw(lv_event_t *ev)
{
    lv_obj_t *o = lv_event_get_current_target_obj(ev);
    const dial_look_t *d = lv_obj_get_user_data(o);
    if (!d) return;
    const layout_elem_t *e = d->e;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    float size = (float)lv_area_get_width(&a), cx = (float)a.x1 + size / 2.0f, cy = (float)a.y1 + size / 2.0f;
    float rad = (float)d->tenths * (float)M_PI / 1800.0f, sx = sinf(rad), sy = -cosf(rad);   /* (once a move: soft floats, a few) */
    lv_opa_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
    if (e->hand == LHAND_NEEDLE) {
        lv_draw_line_dsc_t l;
        lv_draw_line_dsc_init(&l);
        l.color = d->ink;
        l.width = e->dot;
        l.opa = opa;
        l.round_start = l.round_end = 1;
        float r0 = (float)e->inner, r1 = size / 2.0f - (float)e->dot / 2.0f;
        l.p1.x = (lv_value_precise_t)(cx + sx * r0); l.p1.y = (lv_value_precise_t)(cy + sy * r0);
        l.p2.x = (lv_value_precise_t)(cx + sx * r1); l.p2.y = (lv_value_precise_t)(cy + sy * r1);
        lv_draw_line(lv_event_get_layer(ev), &l);
    } else {
        float r = size / 2.0f - (float)e->dot / 2.0f;    /* (the dot inside the square) */
        int x = (int)lroundf(cx + sx * r - (float)e->dot / 2.0f), y = (int)lroundf(cy + sy * r - (float)e->dot / 2.0f);
        lv_area_t dot = {x, y, x + e->dot - 1, y + e->dot - 1};
        lv_draw_rect_dsc_t r2;
        lv_draw_rect_dsc_init(&r2);
        r2.bg_color = d->ink;
        r2.bg_opa = opa;
        r2.radius = LV_RADIUS_CIRCLE;
        lv_draw_rect(lv_event_get_layer(ev), &r2, &dot);
    }
}

int lay_dial_tenths(const lay_view_t *v)
{
    const dial_look_t *d = elem_look(v, LK_DIAL);
    return d ? d->tenths : INT32_MIN;
}

static void build_dial(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    int x, y, w, h;
    layout_place(e, v->W, v->H, e->w, e->h, &x, &y, &w, &h);
    p->obj = box(v->parent, x, y, w, h);
    dial_look_t *d = look_make(p->obj, sizeof *d, dial_draw);
    if (d) {
        d->e = e;
        d->tenths = e->from * 10;
        d->ink = C(rgb(e->color));
    }
    part_at(p, x, y, w, h);
}

/* ---------- a spectrum meter ---------- */

/* A meter as drawn: its bars' levels and peaks (0..255, in 256ths: integers, the H2's
 * build has no floating point unit), the cells each draws (lit segments or px, and the
 * peak's), one object that draws them all (a box and a segment an object each was 300
 * objects for ten bars); drawn again only when a bar's cells change, not each time its
 * level does, and its colours with its states (color.playing, bg.paused, art ...) */
typedef struct {
    const layout_elem_t *e;
    lv_color_t on, off, peak;
    int has_off;
    int32_t lv[LAYOUT_METER_BARS_MAX], pk[LAYOUT_METER_BARS_MAX];
    uint32_t pk_at[LAYOUT_METER_BARS_MAX];
    int16_t lit[LAYOUT_METER_BARS_MAX], top[LAYOUT_METER_BARS_MAX];   /* as drawn: cells lit, the peak's (0: none) */
} meter_look_t;

#define METER_FALL      460        /* per second, of 255: a bar falls from the top in about half a second */
#define METER_PEAK_MS   700        /* a peak held before it falls */
#define METER_PEAK_FALL 200

/* A level of 255 (in 256ths) as cells of n, rounded */
static int meter_cells(int32_t lv, int n) { return (int)(((int64_t)lv * n + 255 * 128) / (255 * 256)); }

static void meter_draw(lv_event_t *ev)
{
    lv_obj_t *o = lv_event_get_current_target_obj(ev);
    meter_look_t *m = lv_obj_get_user_data(o);
    if (!m) return;
    const layout_elem_t *e = m->e;
    lv_layer_t *layer = lv_event_get_layer(ev);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    int w = lv_area_get_width(&a), n = e->bars, gap = e->gap;
    int bw = (w - (n - 1) * gap) / n, x0 = a.x1 + (w - (bw * n + gap * (n - 1))) / 2;   /* (what's left over: either side) */
    int segs = e->segments, sh = segs ? (lv_area_get_height(&a) - (segs - 1)) / segs : 0;   /* (segments from the foot up; what's left: above) */
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
    d.radius = e->radius == LAYOUT_RADIUS_THEME ? 0 : lay_radius(e->radius);   /* (square unless it says: round tops, LED bars) */
    for (int b = 0; b < n; b++) {
        lv_area_t r = {x0 + b * (bw + gap), a.y1, x0 + b * (bw + gap) + bw - 1, a.y2};
        int lit = m->lit[b], top = m->top[b];
        if (segs) {                                /* segments: lit to the level, the rest unlit (bg), a peak */
            for (int s = 0; s < segs; s++) {
                int on = s < lit, pk = top && s == top - 1;
                if (!on && !pk && !m->has_off) continue;
                r.y2 = a.y2 - s * (sh + 1);
                r.y1 = r.y2 - sh + 1;
                d.bg_color = pk ? m->peak : on ? m->on : m->off;
                lv_draw_rect(layer, &d, &r);
            }
        } else {                                   /* solid: the bar, its unlit rest, a 2 px peak */
            if (m->has_off && lit < lv_area_get_height(&a)) {
                r.y1 = a.y1; r.y2 = d.radius ? a.y2 : a.y2 - lit;   /* (rounded: the whole bar under the lit part, no notch between) */
                d.bg_color = m->off;
                lv_draw_rect(layer, &d, &r);
            }
            if (lit > 0) {
                r.y1 = a.y2 - lit + 1; r.y2 = a.y2;
                d.bg_color = m->on;
                lv_draw_rect(layer, &d, &r);
            }
            if (top) {
                r.y2 = a.y2 - top + 2; r.y1 = r.y2 - 1;
                d.bg_color = m->peak;
                lv_draw_rect(layer, &d, &r);
            }
        }
    }
}

static void build_meter(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    int x, y, w, h;
    layout_place(e, v->W, v->H, 0, 0, &x, &y, &w, &h);
    p->obj = box(v->parent, x, y, w, h);
    meter_look_t *m = look_make(p->obj, sizeof *m, meter_draw);
    if (m) {
        m->e = e;
        m->on = C(rgb(e->color));
        m->peak = C(rgb(e->marker_color));
        m->has_off = e->bg.set;
        if (m->has_off) m->off = C(rgb(e->bg));
    }
    part_at(p, x, y, w, h);
    v->n_meter++;
}

/* Its colours in the states that hold (and the cover's, which change with it): drawn again if they changed */
static void meter_colours(lv_obj_t *o, const layout_elem_t *e, layout_flags_t flags)
{
    meter_look_t *m = lv_obj_get_user_data(o);
    if (!m) return;
    lv_color_t on = C(rgb(layout_color_in(e, LP_COLOR, flags, e->color)));
    const layout_state_t *st = layout_state(e, LP_BG, flags);
    int has_off = st ? 1 : e->bg.set;
    lv_color_t off = has_off ? C(rgb(st ? st->color : e->bg)) : m->off;
    if (lv_color_eq(on, m->on) && has_off == m->has_off && (!has_off || lv_color_eq(off, m->off))) return;
    m->on = on;
    m->off = off;
    m->has_off = has_off;
    lv_obj_invalidate(o);
}

int lay_meter_level(const lay_view_t *v)
{
    int top = 0;
    for (int i = 0; v->l && i < v->l->n; i++) {
        if (v->l->el[i].kind != LK_METER || !v->part[i].obj) continue;
        const meter_look_t *m = lv_obj_get_user_data(v->part[i].obj);
        for (int b = 0; m && b < m->e->bars; b++) if (m->lv[b] >> 8 > top) top = m->lv[b] >> 8;
    }
    return top;
}

int lay_meter(lay_view_t *v, const uint8_t *bands, int n_bands, uint32_t ms)
{
    if (!v->l || !v->n_meter) return 0;
    int32_t dt = v->meter_ms && ms > v->meter_ms ? (int32_t)(ms - v->meter_ms) : 40;   /* ms */
    if (dt > 250) dt = 250;
    v->meter_ms = ms;
    int32_t fall = METER_FALL * 256 * dt / 1000, pk_fall = METER_PEAK_FALL * 256 * dt / 1000;
    int busy = 0;
    for (int i = 0; i < v->l->n; i++) {
        if (v->l->el[i].kind != LK_METER || !v->part[i].obj) continue;
        meter_look_t *m = lv_obj_get_user_data(v->part[i].obj);
        if (!m) continue;
        const layout_elem_t *e = m->e;
        int cells = e->segments ? e->segments : v->part[i].h, changed = 0;
        for (int b = 0; b < e->bars; b++) {
            int32_t want = 0;
            if (bands) {                           /* the bar: the loudest of its bands */
                int lo = b * n_bands / e->bars, hi = (b + 1) * n_bands / e->bars;
                for (int k = lo; k < hi || k == lo; k++) if (bands[k] << 8 > want) want = bands[k] << 8;
            }
            int32_t lv = want >= m->lv[b] ? want : m->lv[b] - fall;   /* up at once, down slowly */
            if (lv < want) lv = want;
            if (lv < 0) lv = 0;
            int32_t pk = m->pk[b];
            if (lv >= pk) { pk = lv; m->pk_at[b] = ms; }
            else if (ms - m->pk_at[b] > METER_PEAK_MS) { pk -= pk_fall; if (pk < lv) pk = lv; }
            m->lv[b] = lv;
            m->pk[b] = pk;
            busy |= lv > 0 || (e->peak && pk > 0);
            /* the cells drawn: a segment's peak above the lit ones, a solid bar's 2 px over it */
            int lit = meter_cells(lv, cells), p = e->peak ? meter_cells(pk, cells) : 0;
            int top = e->segments ? (p > lit ? p : 0) : (p > lit + 2 ? p : 0);
            if (lit != m->lit[b] || top != m->top[b]) {
                m->lit[b] = (int16_t)lit;
                m->top[b] = (int16_t)top;
                changed = 1;
            }
        }
        if (changed) lv_obj_invalidate(v->part[i].obj);
    }
    return busy;
}

static void build_box(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    int x, y, w, h;
    layout_place(e, v->W, v->H, 0, 0, &x, &y, &w, &h);
    if (e->below >= 0) y = below_top(v, e);
    p->obj = box(v->parent, x, y, w, h);
    if (e->bg.set) fill(p->obj, rgb(e->bg));
    lv_obj_set_style_radius(p->obj, radius_of(e), 0);
    border_make(p->obj, e);
    part_at(p, x, y, w, h);
}

/* The status icons: a row filled from its right end by the screen's code */
static void build_icons(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    int x, y, w, h;
    layout_place(e, v->W, v->H, 0, 0, &x, &y, &w, &h);
    p->obj = box(v->parent, x, y, w, h);
    lv_obj_set_flex_flow(p->obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(p->obj, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(p->obj, e->gap, 0);
    part_at(p, x, y, w, h);
    if (!v->icons) v->icons = p->obj;
}

static void build_image(lay_view_t *v, const layout_elem_t *e, lay_part_t *p)
{
    const lv_image_dsc_t *src = lay_picture(v->l, e->file);
    int pw = src ? (int)src->header.w : 0, ph = src ? (int)src->header.h : 0;
    if (e->frames) {                           /* (a strip: a frame of it shows; with steps, its rows are those) */
        pw /= e->columns;
        ph /= e->steps ? e->steps : (e->frames + e->columns - 1) / e->columns;
    }
    int x, y, w, h;
    layout_place(e, v->W, v->H, pw, ph, &x, &y, &w, &h);
    if (e->below >= 0) y = below_top(v, e);
    if (e->frames) {
        /* a window a frame wide, the strip in it moved a frame at a time (lay_animate) */
        p->obj = box(v->parent, x, y, pw > 0 ? pw : 1, ph > 0 ? ph : 1);
        p->strip = image(p->obj, src);
        lv_obj_set_pos(p->strip, 0, 0);
        p->frame_w = pw;
        p->frame_h = ph;
        p->frame = 0;
        if (!e->follow || e->steps) v->n_anim++;   /* (one that follows a value moves in lay_update; with steps, both) */
    } else {
        p->obj = image(v->parent, src);
        lv_obj_set_pos(p->obj, x, y);
        lv_obj_set_style_radius(p->obj, radius_of(e), 0);   /* (its corners cut: a still picture's) */
    }
    if (e->color.set) {                        /* a picture in one colour, the theme's (a white heart in its accent) */
        lv_obj_t *o = p->strip ? p->strip : p->obj;
        lv_obj_set_style_image_recolor(o, C(rgb(e->color)), 0);
        lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
    }
    border_make(p->obj, e);
    p->file = src ? e->file : 0;
    part_at(p, x, y, w, h);
}

void lay_build(lay_view_t *v, lv_obj_t *parent, const layout_t *l)
{
    for (int i = 0; i < LAYOUT_MAX_ELEMS; i++) free(v->part[i].seg);
    memset(v, 0, sizeof *v);
    lv_obj_clean(parent);
    v->l = l;
    v->parent = parent;
    layout_cell(l, &v->W, &v->H);                             /* (Now Playing's without the header: the whole screen) */
    if (l->bg.set) fill(parent, rgb(l->bg));
    else lv_obj_set_style_bg_opa(parent, LV_OPA_TRANSP, 0);   /* (the header: what is behind it shows) */
    const lv_image_dsc_t *back = lay_picture(l, l->image);
    if (back) lv_obj_set_pos(image(parent, back), 0, 0);     /* a picture behind everything */
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        p->opa = 100;
        switch (e->kind) {
        case LK_BOX: build_box(v, e, p); break;
        case LK_TEXT: build_text(v, i); break;
        case LK_COVER:
            if (!v->has_cover) build_cover(v, e, p);
            v->has_cover = 1;
            break;
        case LK_PROGRESS: build_progress(v, e, p); break;
        case LK_METER: build_meter(v, e, p); break;
        case LK_DIAL: build_dial(v, e, p); break;
        case LK_ICONS: build_icons(v, e, p); break;
        case LK_IMAGE: build_image(v, e, p); break;
        default: break;
        }
    }
    if (!v->has_cover) {
        /* a layout without the cover: its parts are there all the same, unseen, for the code that fills them */
        layout_elem_t none;
        memset(&none, 0, sizeof none);
        none.kind = LK_COVER;
        none.x = none.y = 0;
        none.w = none.h = 136;
        none.right = none.bottom = LAYOUT_UNSET;
        build_cover(v, &none, NULL);
        show(v->cover.art, 0);
        show(v->cover.shadow, 0);
        v->cover.shadow_on = 0;
    }
    /* Laid out now, its one-line texts a line high: a label cuts a long text
     * with "..." only if it has its height by the time the text is set */
    lv_obj_update_layout(parent);
}

const lay_cover_t *lay_cover(const lay_view_t *v) { return &v->cover; }

lv_obj_t *lay_text(const lay_view_t *v, const char *tmpl)
{
    for (int i = 0; v->l && i < v->l->n; i++)
        if (v->l->el[i].kind == LK_TEXT && v->part[i].obj && !strcmp(layout_str(v->l, v->l->el[i].text), tmpl)) return v->part[i].obj;
    return NULL;
}
int lay_has_cover(const lay_view_t *v) { return v->has_cover; }

/* Where a text's letters are across the screen now: from *a to *b */
static void text_span(const lay_view_t *v, int i, int *a, int *b)
{
    const layout_elem_t *e = &v->l->el[i];
    const lay_part_t *p = &v->part[i];
    int tw = p->empty ? 0 : p->tw;
    if (p->w > 0) {
        int room = p->w - 2 * e->pad;
        if (tw > room) tw = room;
        *a = p->x + e->pad + (e->align == LALIGN_CENTER ? (room - tw) / 2 : e->align == LALIGN_RIGHT ? room - tw : 0);
    } else if (e->x != LAYOUT_UNSET) {
        *a = p->x + e->pad;
    } else {
        *a = v->W - e->right - e->pad - tw;
    }
    *b = *a + tw;
}

/* Its texts with what their calls say now (on[i]: what shows, in its states, and a text only
 * with something to say) */
static void update_texts(lay_view_t *v, const lay_values_t *val, unsigned char *on)
{
    const layout_t *l = v->l;
    char buf[400];
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        on[i] = p->obj && layout_shown(e, val->flags);
        if (!on[i] || e->kind != LK_TEXT) continue;
        layout_expand(layout_str(l, (uint16_t)layout_v_in(e, LP_TEXT, val->flags, e->text)), val->text, buf, sizeof buf);
        if (e->upper) layout_upper(buf);
        p->empty = !buf[0];
        on[i] = !p->empty;
        if (p->empty) continue;
        const char *had = lv_obj_get_user_data(p->obj);
        if (!had || strcmp(had, buf)) {
            set_text(p->obj, buf);
            p->tw = (int)lv_text_get_width(buf, (uint32_t)strlen(buf), p->font, e->letter_space);
            p->text_h = 0;                          /* (worked out below, if something is placed under it) */
            /* a new song or station title: its two passes, even after the last text's ended */
            if (v->marquee && e->overflow == LOVER_SCROLL && lv_label_get_long_mode(p->obj) != LV_LABEL_LONG_SCROLL)
                lv_label_set_long_mode(p->obj, LV_LABEL_LONG_SCROLL);
        }
    }
}

/* How tall a text's letters are now, for what is placed below it: the lines it takes (a
 * title on one line or two), worked out once each time it changes */
static int text_now_h(lay_view_t *v, int i)
{
    const layout_elem_t *et = &v->l->el[i];
    lay_part_t *pt = &v->part[i];
    if (pt->text_h) return pt->text_h;
    int lh = lv_font_get_line_height(pt->font);
    if (et->wrap) {
        lv_point_t sz;
        lv_text_get_size(&sz, lv_label_get_text(pt->obj), pt->font, lv_obj_get_style_text_letter_space(pt->obj, 0),
                         lv_obj_get_style_text_line_space(pt->obj, 0), pt->w - 2 * et->pad, LV_TEXT_FLAG_NONE);
        pt->text_h = pt->h > 0 && sz.y > pt->h ? pt->h : sz.y > 0 ? (int)sz.y : lh;
    } else {
        pt->text_h = pt->h > 0 ? pt->h : lh;
    }
    return pt->text_h;
}

/* What is placed by what other elements say now: the icons to the left of a text, a text
 * that ends before the icons or another text, one that gives way to another (hidden in on[]),
 * and what is below a text */
static void update_places(lay_view_t *v, const lay_values_t *val, unsigned char *on)
{
    const layout_t *l = v->l;
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->obj) continue;
        if (e->kind == LK_ICONS && e->left_of >= 0) {
            int a, b;
            text_span(v, e->left_of, &a, &b);
            int x = a - (on[e->left_of] ? e->space : 0) - p->w;
            if (x != p->x) { lv_obj_set_x(p->obj, x); p->x = x; }
        }
    }
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->obj || e->kind != LK_TEXT || e->ends_before < 0) continue;
        const lay_part_t *o = &v->part[e->ends_before];
        int a, b;
        if (l->el[e->ends_before].kind == LK_ICONS) a = o->x + o->w - val->icons_w;
        else text_span(v, e->ends_before, &a, &b);
        int w = a - e->space - p->x;
        if (w < 1) w = 1;
        if (w != p->w) { lv_obj_set_width(p->obj, w); p->w = w; p->text_h = 0; }   /* (narrower: a wrapped text's lines again) */
    }
    /* ...and one that gives way to another, not while their letters would touch */
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        if (e->kind != LK_TEXT || e->gives_way < 0 || !on[i] || !on[e->gives_way]) continue;
        int a0, a1, b0, b1;
        text_span(v, i, &a0, &a1);
        text_span(v, e->gives_way, &b0, &b1);
        if (a1 + 6 > b0 && b1 + 6 > a0) on[i] = 0;
    }
    /* what is placed below a text: under the lines it takes now, or in its place when it
     * shows nothing. In the file's order: a text placed so may have another below it. */
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->obj || e->below < 0) continue;
        const lay_part_t *pt = &v->part[e->below];
        int y = pt->y;
        if (on[e->below] && l->el[e->below].kind != LK_TEXT) y = pt->y + (pt->h > 0 ? pt->h : 0) + e->below_gap;
        else if (on[e->below]) y = pt->y + text_now_h(v, e->below) + e->below_gap;
        if (y != p->y) {
            if (e->kind == LK_TEXT) place(p->obj, e, p->x, y);
            else lv_obj_set_y(p->obj, y);
            p->y = y;
        }
    }
    /* a picture right of a text: after its box (a pill's, its padding too), centred on it; after
     * the texts placed below others have moved (its text may be one: it followed a beat late) */
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->obj || e->right_of < 0) continue;
        const lay_part_t *t = &v->part[e->right_of];
        int a, b;
        text_span(v, e->right_of, &a, &b);
        int x = b + l->el[e->right_of].pad + e->right_of_gap;
        int th = t->h > 0 ? t->h : text_now_h(v, e->right_of);
        int y = t->y + (th - p->h) / 2;
        if (x != p->x || y != p->y) { lv_obj_set_pos(p->obj, x, y); p->x = x; p->y = y; }
    }
}

/* A bar written in characters at its value: seeking, the part done reaches the marker, in its colour */
static void update_progress_text(lay_part_t *p, const layout_elem_t *e, const lay_values_t *val, int on, int at, int max,
                                 uint32_t ink, uint32_t track, int opa_new, uint8_t opa)
{
    int mark = on && e->marker && e->source == LSRC_POSITION && val->marker >= 0 && max > 0;
    int lit = max > 0 ? (int)((int64_t)p->cells * (mark ? val->marker : at) / max) : 0;
    if (lit > p->cells) lit = p->cells;
    if (mark) ink = rgb(e->marker_color);
    if (lit != p->lit) {
        char s[4 * 160 + 1];
        int cells = p->cells < 160 ? p->cells : 160;   /* (320 px of cells 2 px wide at most) */
        size_t n = 0, d = strlen(p->ch_done), r = strlen(p->ch_rest);
        for (int k = 0; k < lit && k < cells; k++, n += d) memcpy(s + n, p->ch_done, d);
        s[n] = '\0';
        lv_label_set_text(p->obj, s);
        n = 0;
        for (int k = lit; k < cells; k++, n += r) memcpy(s + n, p->ch_rest, r);
        s[n] = '\0';
        lv_label_set_text(p->rest, s);
        lv_obj_set_x(p->rest, p->x + lit * p->cell_w);
        p->lit = lit;
    }
    set_text_color(p->obj, C(ink));
    set_text_color(p->rest, C(track));
    if (opa_new) {
        lv_opa_t lopa = (lv_opa_t)(255 * opa / 100);
        lv_obj_set_style_opa(p->obj, lopa, 0);
        lv_obj_set_style_opa(p->rest, lopa, 0);
        p->opa = opa;
    }
    show(p->obj, on);
    show(p->rest, on);
}

/* A progress bar at its value, in the states that hold. 1: it is done (in characters, or as
 * segments, the bar itself unseen); 0: its track's opacity and showing are an element's, below. */
static int update_progress(lay_part_t *p, const layout_elem_t *e, const lay_values_t *val, int on)
{
    int at, max = source_at(val, e->source, &at);
    uint32_t ink = rgb(layout_color_in(e, LP_COLOR, val->flags, e->color));
    uint32_t track = rgb(layout_color_in(e, LP_BG, val->flags, e->bg));   /* (its track, or the segments not lit) */
    /* opacity: the segments, the knob and the marker are beside the bar, not in it */
    uint8_t opa = (uint8_t)layout_v_in(e, LP_OPACITY, val->flags, e->opacity);
    int opa_new = opa != p->opa;
    lv_opa_t lopa = (lv_opa_t)(255 * opa / 100);
    if (p->rest) {
        update_progress_text(p, e, val, on, at, max, ink, track, opa_new, opa);
        return 1;
    }
    if (p->segments) {
        int lit = max > 0 ? e->segments * at / max : 0;
        for (int k = 0; k < e->segments; k++) {
            fill(p->seg[k], k < lit ? ink : track);
            if (opa_new) lv_obj_set_style_opa(p->seg[k], lopa, 0);
            show(p->seg[k], on);
        }
    } else {
        int fw = max > 0 ? p->w * at / max : 0;
        if (fw != p->fill_w) { lv_obj_set_width(p->fill, fw); p->fill_w = fw; }
        fill(p->fill, ink);
        fill(p->obj, track);
    }
    if (opa_new) {
        if (p->knob) lv_obj_set_style_opa(p->knob, lopa, 0);
        if (p->marker) lv_obj_set_style_opa(p->marker, lopa, 0);
        if (p->segments) p->opa = opa;               /* (the bar itself: below) */
    }
    if (p->knob) {
        int kx = p->x + (max > 0 ? p->w * at / max : 0) - p->knob_w / 2;
        if (kx != p->knob_x) { lv_obj_set_x(p->knob, kx); p->knob_x = kx; }
        show(p->knob, on);
    }
    int mark = on && e->marker && e->source == LSRC_POSITION && val->marker >= 0 && max > 0;
    show(p->marker, mark);
    if (mark) {
        int mx = p->x + p->w * val->marker / max - 1;
        fill(p->marker, rgb(e->marker_color));
        if (mx != p->marker_x) { lv_obj_set_x(p->marker, mx); p->marker_x = mx; }
    }
    return p->segments;                               /* (the bar itself stays unseen) */
}

/* A dial's hand at its value, in its colour now: drawn again if it moved or changed colour */
static void update_dial(lay_part_t *p, const layout_elem_t *e, const lay_values_t *val)
{
    dial_look_t *d = lv_obj_get_user_data(p->obj);
    int at, max = source_at(val, e->source, &at);
    lv_color_t ink = C(rgb(layout_color_in(e, LP_COLOR, val->flags, e->color)));
    int tenths = e->from * 10 + (max > 0 ? (int)((int64_t)(e->to - e->from) * 10 * at / max) : 0);
    if (d && (tenths != d->tenths || !lv_color_eq(ink, d->ink))) {   /* (moved: drawn again; not, not) */
        d->tenths = tenths;
        d->ink = ink;
        lv_obj_invalidate(p->obj);
    }
}

/* A picture: its own, or another while a state holds, and a strip's frame or row for a value.
 * 0: it has none to show (one that can't be had: nothing) */
static int update_image(const layout_t *l, lay_part_t *p, const layout_elem_t *e, const lay_values_t *val)
{
    uint16_t at = (uint16_t)layout_v_in(e, LP_FILE, val->flags, e->file);
    if (at != p->file) {
        const lv_image_dsc_t *src = lay_picture(l, at);
        if (src) lv_image_set_src(p->strip ? p->strip : p->obj, src);
        p->file = src ? at : 0;
    }
    if (p->strip && e->follow && e->steps) {   /* a row for the value, its frames turning (lay_animate) */
        int r = layout_follow_frame(e->steps, val->num[e->follow - 1], val->max[e->follow - 1]);
        if (r != p->step) {
            p->step = r;
            strip_show(p, e);
        }
    } else if (p->strip && e->follow) {        /* a frame for the value: tape wound, a candle burnt down */
        int k = layout_follow_frame(e->frames, val->num[e->follow - 1], val->max[e->follow - 1]);
        if (k != p->frame) {
            p->frame = k;
            strip_show(p, e);
        }
    }
    return p->file != 0;
}

void lay_update(lay_view_t *v, const lay_values_t *val)
{
    const layout_t *l = v->l;
    if (l->bg.set && LCOL_IS_ART(l->bg.role)) fill(v->parent, rgb(l->bg));   /* (the cover's colour: it changes) */
    unsigned char on[LAYOUT_MAX_ELEMS];
    update_texts(v, val, on);
    update_places(v, val, on);
    for (int i = 0; i < l->n; i++) {
        const layout_elem_t *e = &l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->obj) continue;
        int dx, dy;
        layout_shift(e, val->flags, &dx, &dy);
        if (dx != p->dx || dy != p->dy) shift_part(p, e, dx, dy);   /* (moved only when its state changes) */
        if (e->kind == LK_TEXT && on[i]) set_text_color(p->obj, C(rgb(layout_color_in(e, LP_COLOR, val->flags, e->color))));
        else if (e->kind == LK_PROGRESS && update_progress(p, e, val, on[i])) continue;
        else if (e->kind == LK_METER) meter_colours(p->obj, e, val->flags);   /* (its states', the cover's: drawn again if they changed) */
        else if (e->kind == LK_DIAL) update_dial(p, e, val);
        else if (e->kind == LK_COVER) show(p->shadow, on[i] && v->cover.shadow_on);
        else if (e->kind == LK_IMAGE && !update_image(l, p, e, val)) on[i] = 0;
        if (e->kind == LK_BOX || e->kind == LK_TEXT) {
            const layout_state_t *st = layout_state(e, LP_BG, val->flags);
            if (st || e->bg.set) fill(p->obj, rgb(st ? st->color : e->bg));
            else if (lv_obj_get_style_bg_opa(p->obj, 0) != LV_OPA_TRANSP)
                lv_obj_set_style_bg_opa(p->obj, LV_OPA_TRANSP, 0);   /* (a state's ground over: none again) */
        }
        border_update(p->obj, e, val->flags);
        uint8_t opa = (uint8_t)layout_v_in(e, LP_OPACITY, val->flags, e->opacity);
        if (opa != p->opa) {
            lv_opa_t lopa = (lv_opa_t)(255 * opa / 100);
            lv_obj_set_style_opa(p->obj, lopa, 0);
            if (p->shadow) lv_obj_set_style_opa(p->shadow, lopa, 0);   /* (a cover's: with it) */
            p->opa = opa;
        }
        show(p->obj, on[i]);
    }
}

/* A box or picture drawn in each list row or tile, made in parent: placed in its cell (W x H,
 * dy down in parent), hidden until lay_deco_apply shows it; *file: its picture as drawn */
lv_obj_t *lay_deco_make(lv_obj_t *parent, const layout_t *l, const layout_elem_t *e, int W, int H, int dy, uint16_t *file)
{
    const lv_image_dsc_t *src = e->kind == LK_IMAGE ? lay_picture(l, e->file) : NULL;
    int x, y, w, h;
    layout_place(e, W, H, src ? (int)src->header.w : 0, src ? (int)src->header.h : 0, &x, &y, &w, &h);
    lv_obj_t *o;
    if (e->kind == LK_IMAGE) {
        o = image(parent, src);
        lv_obj_set_pos(o, x, dy + y);
        *file = src ? e->file : 0;
    } else {
        o = box(parent, x, dy + y, w, h);
        if (e->bg.set) fill(o, rgb(e->bg));
    }
    lv_obj_set_style_radius(o, radius_of(e), 0);
    border_make(o, e);
    show(o, 0);
    return o;
}

/* A box or picture drawn in each list row or tile (a list's layout): in the states that
 * hold, its picture (file, kept in *file as drawn), ground and opacity; shown if `shown` and
 * its when holds (and a picture could be had) */
void lay_deco_apply(lv_obj_t *o, const layout_t *l, const layout_elem_t *e, layout_flags_t flags, uint16_t *file, int shown)
{
    shown = shown && layout_shown(e, flags);
    if (e->kind == LK_IMAGE) {
        uint16_t at = (uint16_t)layout_v_in(e, LP_FILE, flags, e->file);
        if (at != *file) {
            const lv_image_dsc_t *src = lay_picture(l, at);
            if (src) lv_image_set_src(o, src);
            *file = src ? at : 0;
        }
        shown = shown && *file;
    } else {
        const layout_state_t *bg = layout_state(e, LP_BG, flags);
        if (e->bg.set || bg) fill(o, rgb(bg ? bg->color : e->bg));
    }
    border_update(o, e, flags);
    int dx, dy;                                      /* (moved in a row's state: "x.selected = 8") */
    layout_shift(e, flags, &dx, &dy);
    if (lv_obj_get_style_translate_x(o, 0) != dx) lv_obj_set_style_translate_x(o, dx, 0);
    if (lv_obj_get_style_translate_y(o, 0) != dy) lv_obj_set_style_translate_y(o, dy, 0);
    lv_opa_t opa = (lv_opa_t)(255 * layout_v_in(e, LP_OPACITY, flags, e->opacity) / 100);
    if (lv_obj_get_style_opa(o, 0) != opa) lv_obj_set_style_opa(o, opa, 0);
    show(o, shown);
}

void lay_animate(lay_view_t *v, uint32_t ms)
{
    if (!v->l || !v->n_anim) return;
    for (int i = 0; i < v->l->n; i++) {
        const layout_elem_t *e = &v->l->el[i];
        lay_part_t *p = &v->part[i];
        if (!p->strip || !e->frames || (e->follow && !e->steps) || lv_obj_has_flag(p->obj, LV_OBJ_FLAG_HIDDEN)) continue;
        /* (ms * fps / 1000 frames in, in 32 bits: the seconds' and the rest's apart, the same
         * frame without the H2's library call for a 64-bit division, each frame of each strip) */
        uint32_t fps = e->fps;
        int k = (int)(((ms / 1000) * fps + (ms % 1000) * fps / 1000) % e->frames);
        if (k == p->frame) continue;
        p->frame = k;
        strip_show(p, e);                           /* (with steps, in its row: the value's) */
    }
}

void lay_marquee(lay_view_t *v, int on)
{
    lv_label_long_mode_t m = on ? LV_LABEL_LONG_SCROLL : LV_LABEL_LONG_DOT;
    v->marquee = on;
    for (int i = 0; i < v->l->n; i++) {
        const layout_elem_t *e = &v->l->el[i];
        if (e->kind != LK_TEXT || e->overflow != LOVER_SCROLL || !v->part[i].obj) continue;
        if (lv_label_get_long_mode(v->part[i].obj) != m) lv_label_set_long_mode(v->part[i].obj, m);
    }
}

/* ---------- the cover at a layout's size ---------- */

/* a pixel's three colours apart (r 5 bits, g 6, b 5), and together again */
#define R5(p) ((p) >> 11)
#define G6(p) (((p) >> 5) & 63)
#define B5(p) ((p) & 31)

void lay_scale_565(const uint16_t *src, int sn, uint16_t *dst, int dn)
{
    if (dn < sn) {
        /* smaller: each pixel the average of the square of the source it covers */
        for (int y = 0; y < dn; y++) {
            int y0 = y * sn / dn, y1 = (y + 1) * sn / dn;
            if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < dn; x++) {
                int x0 = x * sn / dn, x1 = (x + 1) * sn / dn;
                if (x1 <= x0) x1 = x0 + 1;
                unsigned r = 0, g = 0, b = 0, n = (unsigned)((y1 - y0) * (x1 - x0));
                for (int sy = y0; sy < y1; sy++)
                    for (int sx = x0; sx < x1; sx++) {
                        uint16_t p = src[sy * sn + sx];
                        r += R5(p); g += G6(p); b += B5(p);
                    }
                dst[y * dn + x] = (uint16_t)(((r + n / 2) / n) << 11 | ((g + n / 2) / n) << 5 | (b + n / 2) / n);
            }
        }
        return;
    }
    /* larger: between the four source pixels around it, by how near each is (in 256ths) */
    for (int y = 0; y < dn; y++) {
        int fy = dn > 1 ? y * (sn - 1) * 256 / (dn - 1) : 0, y0 = fy >> 8, wy = fy & 255, y1 = y0 + 1 < sn ? y0 + 1 : y0;
        for (int x = 0; x < dn; x++) {
            int fx = dn > 1 ? x * (sn - 1) * 256 / (dn - 1) : 0, x0 = fx >> 8, wx = fx & 255, x1 = x0 + 1 < sn ? x0 + 1 : x0;
            uint16_t a = src[y0 * sn + x0], b = src[y0 * sn + x1], c = src[y1 * sn + x0], d = src[y1 * sn + x1];
#define MIX(F) (unsigned)(((F(a) * (256 - wx) + F(b) * wx) * (256 - wy) + (F(c) * (256 - wx) + F(d) * wx) * wy + 32768) >> 16)
            dst[y * dn + x] = (uint16_t)(MIX(R5) << 11 | MIX(G6) << 5 | MIX(B5));
#undef MIX
        }
    }
}

/* Where pixel d of a side n long comes from, in a side sn long, k kept at each end */
static int slice_from(int d, int n, int sn, int k)
{
    if (d < k) return d;
    if (d >= n - k) return sn - (n - d);
    return k + (int)((int64_t)(d - k) * (sn - 2 * k) / (n - 2 * k));
}

int lay_slice(lay_sliced_t *out, const lv_image_dsc_t *src, int w, int h, int k)
{
    free(out->px);
    out->px = NULL;
    memset(&out->dsc, 0, sizeof out->dsc);
    if (w <= 0 || h <= 0 || !src || !src->data) return -1;
    int sw = (int)src->header.w, sh = (int)src->header.h;
    int alpha = src->header.cf == LV_COLOR_FORMAT_RGB565A8;
    if ((!alpha && src->header.cf != LV_COLOR_FORMAT_RGB565) || sw <= 0 || sh <= 0) return -1;
    /* (k no more than half of either side, the picture's or the size's: a middle left to stretch) */
    int kx = k, ky = k;
    if (kx > (sw - 1) / 2) kx = (sw - 1) / 2;
    if (kx > (w - 1) / 2) kx = (w - 1) / 2;
    if (ky > (sh - 1) / 2) ky = (sh - 1) / 2;
    if (ky > (h - 1) / 2) ky = (h - 1) / 2;
    uint8_t *px = malloc((size_t)w * h * (alpha ? 3 : 2));
    if (!px) return -1;
    const uint16_t *sc = (const uint16_t *)(const void *)src->data;
    const uint8_t *sa = src->data + (size_t)sw * sh * 2;
    uint16_t *c = (uint16_t *)(void *)px;
    uint8_t *a = px + (size_t)w * h * 2;
    for (int y = 0; y < h; y++) {
        int fy = slice_from(y, h, sh, ky);
        for (int x = 0; x < w; x++) {
            size_t from = (size_t)fy * sw + slice_from(x, w, sw, kx), to = (size_t)y * w + x;
            c[to] = sc[from];
            if (alpha) a[to] = sa[from];
        }
    }
    out->px = px;
    out->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    out->dsc.header.cf = src->header.cf;
    out->dsc.header.w = (uint32_t)w;
    out->dsc.header.h = (uint32_t)h;
    out->dsc.header.stride = (uint32_t)w * 2;
    out->dsc.data_size = (uint32_t)((size_t)w * h * (alpha ? 3 : 2));
    out->dsc.data = px;
    lv_image_cache_drop(&out->dsc);
    return 0;
}
