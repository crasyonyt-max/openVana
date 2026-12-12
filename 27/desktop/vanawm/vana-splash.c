/* openVana 27 — vana-splash: synthwave boot animation on the framebuffer.
 * Draws straight to the screen with KMS (no framebuffer device needed).
 * A striped sun rises over a neon grid, the striped 27 fades in, a slanted loading bar runs.
 * Started early by vana-splash.service; stopped (with a short fade-out) when the login
 * console on tty1 starts. Boot with "openvana.console" or "nosplash" to skip it. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/kd.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <cairo.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "gfx.h"

void draw_27(cairo_t *cr, double cx, double cy, double size);

static volatile sig_atomic_t stop;
static void on_term(int sig) { (void)sig; stop = 1; }

/* ---- KMS output: a dumb buffer on the first connected screen ---- */
struct kms {
    int fd;
    char path[32];
    uint32_t conn, crtc, fb, handle, pitch;
    drmModeModeInfo mode;
    uint8_t *map;
    size_t size;
    int w, h;
};

static void kms_close(struct kms *k) {
    if (k->fd < 0) return;
    if (k->map) { memset(k->map, 0, k->size); drmModeDirtyFB(k->fd, k->fb, NULL, 0); munmap(k->map, k->size); }
    if (k->fb) drmModeRmFB(k->fd, k->fb);
    if (k->handle) { struct drm_mode_destroy_dumb d = { .handle = k->handle }; drmIoctl(k->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d); }
    close(k->fd);
    memset(k, 0, sizeof *k);
    k->fd = -1;
}

static bool kms_open(struct kms *k, const char *path) {
    memset(k, 0, sizeof *k);
    k->fd = open(path, O_RDWR | O_CLOEXEC);
    if (k->fd < 0) return false;
    snprintf(k->path, sizeof k->path, "%s", path);
    drmModeRes *res = drmModeGetResources(k->fd);
    if (!res) { kms_close(k); return false; }
    for (int i = 0; i < res->count_connectors && !k->crtc; i++) {
        drmModeConnector *c = drmModeGetConnector(k->fd, res->connectors[i]);
        if (!c) continue;
        if (c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
            k->mode = c->modes[0];
            for (int m = 0; m < c->count_modes; m++)
                if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { k->mode = c->modes[m]; break; }
            for (int e = 0; e < c->count_encoders && !k->crtc; e++) {
                drmModeEncoder *enc = drmModeGetEncoder(k->fd, c->encoders[e]);
                if (!enc) continue;
                if (enc->encoder_id == c->encoder_id && enc->crtc_id) k->crtc = enc->crtc_id;
                for (int j = 0; j < res->count_crtcs && !k->crtc; j++)
                    if (enc->possible_crtcs & (1u << j)) k->crtc = res->crtcs[j];
                drmModeFreeEncoder(enc);
            }
            if (k->crtc) k->conn = c->connector_id;
        }
        drmModeFreeConnector(c);
    }
    drmModeFreeResources(res);
    if (!k->crtc) { kms_close(k); return false; }
    k->w = k->mode.hdisplay;
    k->h = k->mode.vdisplay;
    struct drm_mode_create_dumb cd = { .width = k->w, .height = k->h, .bpp = 32 };
    if (drmIoctl(k->fd, DRM_IOCTL_MODE_CREATE_DUMB, &cd)) { kms_close(k); return false; }
    k->handle = cd.handle;
    k->pitch = cd.pitch;
    k->size = cd.size;
    struct drm_mode_map_dumb md = { .handle = cd.handle };
    if (drmModeAddFB(k->fd, k->w, k->h, 24, 32, k->pitch, k->handle, &k->fb) ||
        drmIoctl(k->fd, DRM_IOCTL_MODE_MAP_DUMB, &md)) { kms_close(k); return false; }
    k->map = mmap(NULL, k->size, PROT_READ | PROT_WRITE, MAP_SHARED, k->fd, md.offset);
    if (k->map == MAP_FAILED) { k->map = NULL; kms_close(k); return false; }
    memset(k->map, 0, k->size);
    if (drmModeSetCrtc(k->fd, k->crtc, k->fb, 0, 0, &k->conn, 1, &k->mode)) { kms_close(k); return false; }
    return true;
}

/* the newest card with a screen: at boot a simple firmware driver (simpledrm) comes first and is
 * replaced by the real GPU driver a few seconds later */
static bool kms_find(struct kms *k) {
    for (int i = 7; i >= 0; i--) {
        char p[32];
        snprintf(p, sizeof p, "/dev/dri/card%d", i);
        if (access(p, F_OK)) continue;
        if (kms_open(k, p)) return true;
    }
    return false;
}
static int newest_card(void) {
    for (int i = 7; i >= 0; i--) {
        char p[32];
        snprintf(p, sizeof p, "/dev/dri/card%d", i);
        if (!access(p, F_OK)) return i;
    }
    return -1;
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static double ease(double v) { v = clamp01(v); return 1 - pow(1 - v, 3); }

static void frame(cairo_t *cr, int w, int h, double t, double fade) {
    double hz = h * 0.62;                                  /* horizon */
    /* sky */
    cairo_pattern_t *sky = cairo_pattern_create_linear(0, 0, 0, hz);
    cairo_pattern_add_color_stop_rgb(sky, 0, NIGHT);
    cairo_pattern_add_color_stop_rgb(sky, 0.7, 0.20, 0.04, 0.36);
    cairo_pattern_add_color_stop_rgb(sky, 1, 0.55, 0.08, 0.45);
    cairo_set_source(cr, sky);
    cairo_rectangle(cr, 0, 0, w, hz);
    cairo_fill(cr);
    cairo_pattern_destroy(sky);
    /* stars */
    unsigned rs = 27;
    for (int i = 0; i < 90; i++) {
        rs = rs * 1103515245u + 12345u; double x = (rs >> 8) % w;
        rs = rs * 1103515245u + 12345u; double y = (rs >> 8) % (int)(hz * 0.8);
        double tw = 0.4 + 0.4 * sin(t * 2.5 + i);
        cairo_set_source_rgba(cr, 1, 1, 1, tw * ease(t / 0.8));
        cairo_rectangle(cr, x, y, 2, 2);
        cairo_fill(cr);
    }
    /* sun rises, then the stripes keep sliding down */
    double r = h * 0.20, sy = hz + r * 1.1 - ease(t / 1.6) * r * 1.35;
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, w, hz);
    cairo_clip(cr);
    cairo_new_path(cr);
    cairo_arc(cr, w / 2.0, sy, r, 0, 2 * M_PI);
    cairo_clip(cr);
    cairo_pattern_t *sun = cairo_pattern_create_linear(0, sy - r, 0, sy + r);
    cairo_pattern_add_color_stop_rgb(sun, 0, SUN);
    cairo_pattern_add_color_stop_rgb(sun, 0.55, 1.0, 0.36, 0.55);
    cairo_pattern_add_color_stop_rgb(sun, 1, PINK);
    cairo_set_source(cr, sun);
    cairo_paint(cr);
    cairo_pattern_destroy(sun);
    double off = fmod(t * r * 0.12, r * 0.16);
    for (int i = 0; i < 8; i++) {                          /* stripe gaps, wider towards the bottom */
        double y = sy - r * 0.05 + i * r * 0.16 + off, gh = r * (0.015 + 0.012 * i);
        cairo_rectangle(cr, 0, y, w, gh);
    }
    cairo_set_source_rgb(cr, 0.40, 0.06, 0.42);
    cairo_fill(cr);
    cairo_restore(cr);
    /* ground + perspective grid moving towards the viewer */
    cairo_set_source_rgb(cr, NIGHT);
    cairo_rectangle(cr, 0, hz, w, h - hz);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.6);
    double vx = w / 2.0;
    for (int i = -24; i <= 24; i++) {
        cairo_move_to(cr, vx + i * w * 0.012, hz);
        cairo_line_to(cr, vx + i * w * 0.16, h);
    }
    double phase = fmod(t * 0.9, 1.0);
    for (int i = 0; i < 14; i++) {
        double z = (i + 1 - phase), y = hz + (h - hz) * (1.0 / z) * 0.9;
        if (y < hz || y > h) continue;
        cairo_move_to(cr, 0, y);
        cairo_line_to(cr, w, y);
    }
    cairo_set_source_rgba(cr, PINK, 0.75);
    cairo_stroke(cr);
    cairo_pattern_t *hl = neon_h(0, w, 1);
    cairo_set_source(cr, hl);
    cairo_rectangle(cr, 0, hz - 1, w, 3);
    cairo_fill(cr);
    cairo_pattern_destroy(hl);
    /* logo */
    double la = ease((t - 0.8) / 0.9);
    if (la > 0) {
        cairo_push_group(cr);
        draw_27(cr, w / 2.0, h * 0.27, h * 0.17);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_OBLIQUE, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, h * 0.045);
        cairo_text_extents_t te;
        cairo_text_extents(cr, "openVana", &te);
        cairo_move_to(cr, (w - te.width) / 2 - te.x_bearing, h * 0.13);
        cairo_set_source_rgb(cr, 0.93, 0.93, 1);
        cairo_show_text(cr, "openVana");
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, la);
    }
    /* loading bar: slanted segments with a moving light */
    double bw = w * 0.22, seg = bw / 12, bx = (w - bw) / 2, by = h * 0.86;
    for (int i = 0; i < 12; i++) {
        double d = fabs(fmod(t * 9, 16) - 2 - i);
        double a = 0.18 + 0.82 * clamp01(1 - d / 3);
        double x = bx + i * seg;
        cairo_new_path(cr);
        cairo_move_to(cr, x + 5, by);
        cairo_line_to(cr, x + seg - 2, by);
        cairo_line_to(cr, x + seg - 7, by + 8);
        cairo_line_to(cr, x, by + 8);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, i % 2 ? 0.25 : 1.0, i % 2 ? 0.84 : 0.17, i % 2 ? 1.0 : 0.84, a * ease(t / 0.6));
        cairo_fill(cr);
    }
    if (fade < 1) {
        cairo_set_source_rgba(cr, 0, 0, 0, 1 - fade);
        cairo_paint(cr);
    }
}

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void) {
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    struct kms k = { .fd = -1 };
    double start = now_s();
    while (!kms_find(&k)) {                               /* the graphics driver may still be loading */
        if (stop || now_s() - start > 20) return 0;
        usleep(100000);
    }
    int tty = open("/dev/tty1", O_RDWR | O_CLOEXEC);
    if (tty >= 0) ioctl(tty, KDSETMODE, KD_GRAPHICS);       /* keep console text off the animation */

    cairo_surface_t *surf = NULL;
    double t0 = now_s(), stop_at = 0, check = 0;
    for (;;) {
        double t = now_s() - t0;
        if (stop && !stop_at) stop_at = t;
        double fade = stop_at ? 1 - (t - stop_at) / 0.4 : 1;
        if (fade <= 0) break;
        if (t - check > 0.5) {                             /* driver handover (simpledrm -> real GPU)? */
            check = t;
            char cur[32];
            snprintf(cur, sizeof cur, "/dev/dri/card%d", newest_card());
            if (strcmp(cur, k.path) || access(k.path, F_OK)) {
                kms_close(&k);
                if (!kms_find(&k)) { usleep(100000); continue; }
            }
        }
        if (k.fd < 0 && !kms_find(&k)) { usleep(100000); continue; }
        if (!surf || cairo_image_surface_get_width(surf) != k.w || cairo_image_surface_get_height(surf) != k.h) {
            if (surf) cairo_surface_destroy(surf);
            surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, k.w, k.h);
        }
        cairo_t *cr = cairo_create(surf);
        frame(cr, k.w, k.h, t, fade);
        cairo_destroy(cr);
        cairo_surface_flush(surf);
        uint8_t *src = cairo_image_surface_get_data(surf);
        int ss = cairo_image_surface_get_stride(surf);
        for (int y = 0; y < k.h; y++)
            memcpy(k.map + (size_t)y * k.pitch, src + (size_t)y * ss, (size_t)k.w * 4);
        drmModeDirtyFB(k.fd, k.fb, NULL, 0);               /* virtual GPUs need to be told */
        double spent = now_s() - t0 - t;
        if (spent < 0.04) usleep((useconds_t)((0.04 - spent) * 1e6));
    }
    kms_close(&k);
    if (tty >= 0) { ioctl(tty, KDSETMODE, KD_TEXT); close(tty); }
    if (surf) cairo_surface_destroy(surf);
    return 0;
}
