/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
#include "disp_drm.h"
#include "hw_paths.h"
#include "core/lat.h"
#include "core/clock.h"
#include "ui/ui.h"

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define BL_PATH HW_BACKLIGHT "brightness"

static struct {
    int fd;
    uint32_t fb_id, pitch;
    uint8_t *map;
    size_t size;
    int w, h;
} D = {.fd = -1};

static const uint16_t *g_last;

static int io(unsigned long req, void *arg)
{
    int r;
    do r = ioctl(D.fd, req, arg); while (r == -1 && errno == EINTR);
    return r;
}

/* What changed is drawn one area at a time, and each area drawn is everything
 * inside it as it now is. The kernel's driver (x1000-slcd) sends the panel a
 * whole frame for every DIRTYFB: it waits for the frame in flight to end,
 * copies the area given into its own copy of the screen and starts the next.
 * An area sent as it was drawn therefore cost a frame each, and each frame
 * showed the screen with only the areas drawn so far: a theme's big time,
 * whose box covers the top of the seek marker, moved the marker's top in one
 * frame and its foot two frames later (pixels trailing the marker, at its
 * foot under the time, at its top under the time left: the owner's video).
 * So the areas are kept until the last is drawn (direct mode: they are all
 * in the buffer by then) and given to the driver in one DIRTYFB: it takes
 * the rectangle round them all, and the panel gets one frame with everything
 * in it. */
#define PENDING_MAX 40                  /* (LVGL keeps at most 32 areas a refresh) */
static struct drm_clip_rect g_pending[PENDING_MAX];
static int g_n_pending;

static void send_pending(void)
{
    if (!g_n_pending) return;
    struct drm_mode_fb_dirty_cmd dirty = {.fb_id = D.fb_id, .num_clips = (uint32_t)g_n_pending, .clips_ptr = (uintptr_t)g_pending};
    /* (returns once the frame before is out and this one is on its way) */
    int64_t t0 = clock_us();
    int r = io(DRM_IOCTL_MODE_DIRTYFB, &dirty);
    ui_waited(UI_WAIT_SCREEN, (long)(clock_us() - t0));
    if (r) {
        /* refused whole (it never was with one area): each by itself, as before, and said once */
        static int said;
        if (!said++) fprintf(stderr, "drm: %d areas in one call refused (%s): sent one by one\n", g_n_pending, strerror(errno));
        for (int i = 0; i < g_n_pending; i++) {
            dirty.num_clips = 1;
            dirty.clips_ptr = (uintptr_t)&g_pending[i];
            io(DRM_IOCTL_MODE_DIRTYFB, &dirty);
        }
    }
    LAT("drm: flushed %d areas, the first %d,%d %dx%d", g_n_pending, g_pending[0].x1, g_pending[0].y1,
        g_pending[0].x2 - g_pending[0].x1, g_pending[0].y2 - g_pending[0].y1);
    g_n_pending = 0;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *a, uint8_t *px)
{
    (void)px;   /* direct mode: LVGL already drew into the dumb buffer */
    if (g_n_pending == PENDING_MAX) send_pending();   /* (never, with LVGL's 32) */
    g_pending[g_n_pending++] = (struct drm_clip_rect){(uint16_t)a->x1, (uint16_t)a->y1, (uint16_t)(a->x2 + 1), (uint16_t)(a->y2 + 1)};
    if (lv_display_flush_is_last(disp)) send_pending();
    lv_display_flush_ready(disp);
}

/* (a refresh that ended without a last area said: nothing stays unsent) */
static void refr_done(lv_event_t *e)
{
    (void)e;
    send_pending();
}

void disp_drm_set_last_frame(const uint16_t *rgb565) { g_last = rgb565; }

int disp_drm_copy(int y, int h, uint16_t *dst, int stride)
{
    if (D.fd < 0 || !D.map || y < 0 || h <= 0 || y + h > D.h || stride < D.w * 2) return -1;
    for (int r = 0; r < h; r++)
        memcpy((uint8_t *)dst + (size_t)r * (size_t)stride, D.map + (size_t)(y + r) * D.pitch, (size_t)D.w * 2);
    return 0;
}

void disp_drm_show_last_frame(void)
{
    if (D.fd < 0 || !D.map || !g_last) return;
    for (int y = 0; y < D.h; y++)
        memcpy(D.map + (size_t)y * D.pitch, g_last + (size_t)y * D.w, (size_t)D.w * 2);
    struct drm_clip_rect clip = {0, 0, (uint16_t)D.w, (uint16_t)D.h};
    struct drm_mode_fb_dirty_cmd dirty = {.fb_id = D.fb_id, .num_clips = 1, .clips_ptr = (uintptr_t)&clip};
    ioctl(D.fd, DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

lv_display_t *disp_drm_create(const char *card)
{
    D.fd = open(card, O_RDWR | O_CLOEXEC);
    if (D.fd < 0) { perror(card); return NULL; }

    uint32_t conns[4], crtcs[4], encs[4], fbs[4];
    struct drm_mode_card_res res = {0};
    if (io(DRM_IOCTL_MODE_GETRESOURCES, &res)) goto fail;
    res.count_connectors = res.count_connectors > 4 ? 4 : res.count_connectors;
    res.count_crtcs = res.count_crtcs > 4 ? 4 : res.count_crtcs;
    res.count_encoders = res.count_encoders > 4 ? 4 : res.count_encoders;
    res.count_fbs = res.count_fbs > 4 ? 4 : res.count_fbs;
    res.connector_id_ptr = (uintptr_t)conns; res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs;    res.fb_id_ptr = (uintptr_t)fbs;
    if (io(DRM_IOCTL_MODE_GETRESOURCES, &res) || !res.count_connectors || !res.count_crtcs) goto fail;

    struct drm_mode_modeinfo modes[4];
    struct drm_mode_get_connector c = {.connector_id = conns[0]};
    if (io(DRM_IOCTL_MODE_GETCONNECTOR, &c)) goto fail;
    c.count_modes = c.count_modes > 4 ? 4 : c.count_modes;
    c.modes_ptr = (uintptr_t)modes; c.count_props = 0; c.count_encoders = 0;
    if (io(DRM_IOCTL_MODE_GETCONNECTOR, &c) || !c.count_modes) goto fail;
    D.w = modes[0].hdisplay;
    D.h = modes[0].vdisplay;

    struct drm_mode_create_dumb cd = {.width = (uint32_t)D.w, .height = (uint32_t)D.h, .bpp = 16};
    if (io(DRM_IOCTL_MODE_CREATE_DUMB, &cd)) goto fail;
    D.pitch = cd.pitch;
    D.size = cd.size;
    struct drm_mode_fb_cmd fb = {.width = (uint32_t)D.w, .height = (uint32_t)D.h, .pitch = cd.pitch,
                                 .bpp = 16, .depth = 16, .handle = cd.handle};
    if (io(DRM_IOCTL_MODE_ADDFB, &fb)) goto fail;
    D.fb_id = fb.fb_id;
    struct drm_mode_map_dumb md = {.handle = cd.handle};
    if (io(DRM_IOCTL_MODE_MAP_DUMB, &md)) goto fail;
    D.map = mmap(NULL, D.size, PROT_READ | PROT_WRITE, MAP_SHARED, D.fd, (off_t)md.offset);
    if (D.map == MAP_FAILED) goto fail;
    memset(D.map, 0, D.size);

    struct drm_mode_crtc crtc = {.crtc_id = crtcs[0], .fb_id = D.fb_id, .set_connectors_ptr = (uintptr_t)&conns[0],
                                 .count_connectors = 1, .mode = modes[0], .mode_valid = 1};
    if (io(DRM_IOCTL_MODE_SETCRTC, &crtc)) goto fail;

    lv_display_t *disp = lv_display_create(D.w, D.h);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    /* Direct mode needs LVGL's stride to match the dumb buffer's pitch. */
    if (D.pitch != (uint32_t)lv_draw_buf_width_to_stride((uint32_t)D.w, LV_COLOR_FORMAT_RGB565)) {
        fprintf(stderr, "drm: pitch %u does not match LVGL stride\n", D.pitch);
        goto fail;
    }
    lv_display_set_buffers(disp, D.map, NULL, (uint32_t)D.size, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_add_event_cb(disp, refr_done, LV_EVENT_REFR_READY, NULL);
    fprintf(stderr, "drm: %dx%d, pitch %u\n", D.w, D.h, D.pitch);
    return disp;

fail:
    perror("drm");
    close(D.fd);
    D.fd = -1;
    return NULL;
}

void disp_drm_set_backlight_raw(int value)
{
    FILE *f = fopen(BL_PATH, "we");
    if (!f) return;
    fprintf(f, "%d\n", value < 0 ? 0 : value);
    fclose(f);
}

int disp_drm_backlight_max(void)
{
    static int max;
    if (!max) {
        FILE *f = fopen(HW_BACKLIGHT "max_brightness", "re");
        if (!f || fscanf(f, "%d", &max) != 1 || max <= 0) max = 255;
        if (f) fclose(f);
    }
    return max;
}