#define _GNU_SOURCE
/* openVana 27 — vana-shot: take a screenshot (wlr-screencopy) and save it as PNG.
 *   vana-shot [-o OUTPUT] [-g X,Y,W,H] [-f FILE]
 * Without -f the picture goes to ~/Pictures/Screenshots/Screenshot YYYY-MM-DD HH-MM-SS.png and a
 * notification tells where. vanawm runs it for Print (whole screen) and Shift+Print (an area). */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <cairo.h>
#include <wayland-client.h>
#include "wlr-screencopy-unstable-v1-client-protocol.h"

struct out { struct wl_output *wl; char name[64]; struct out *next; };
static struct out *outs;
static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *mgr;
static struct { uint32_t format, w, h, stride; bool ready, failed, yinvert; struct wl_buffer *buf; void *data; } F;

static void out_name(void *d, struct wl_output *o, const char *name) { snprintf(((struct out *)d)->name, 64, "%s", name); }
static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp,
                         const char *mk, const char *md, int32_t t) {}
static void out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {}
static void out_done(void *d, struct wl_output *o) {}
static void out_scale(void *d, struct wl_output *o, int32_t f) {}
static void out_desc(void *d, struct wl_output *o, const char *s) {}
static const struct wl_output_listener out_l = { out_geometry, out_mode, out_done, out_scale, out_name, out_desc };

static void reg_global(void *d, struct wl_registry *r, uint32_t id, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, id, &wl_shm_interface, 1);
    else if (!strcmp(iface, zwlr_screencopy_manager_v1_interface.name))
        mgr = wl_registry_bind(r, id, &zwlr_screencopy_manager_v1_interface, ver < 3 ? ver : 3);
    else if (!strcmp(iface, wl_output_interface.name)) {
        struct out *o = calloc(1, sizeof *o);
        o->wl = wl_registry_bind(r, id, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(o->wl, &out_l, o);
        o->next = outs;
        outs = o;
    }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t id) {}
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static void fr_buffer(void *d, struct zwlr_screencopy_frame_v1 *fr, uint32_t format, uint32_t w, uint32_t h, uint32_t stride) {
    F.format = format; F.w = w; F.h = h; F.stride = stride;
    size_t size = (size_t)stride * h;
    int fd = memfd_create("vana-shot", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size)) { F.failed = true; return; }
    F.data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    F.buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, format);
    wl_shm_pool_destroy(pool);
    close(fd);
    zwlr_screencopy_frame_v1_copy(fr, F.buf);
}
static void fr_flags(void *d, struct zwlr_screencopy_frame_v1 *fr, uint32_t flags) {
    F.yinvert = flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT;
}
static void fr_ready(void *d, struct zwlr_screencopy_frame_v1 *fr, uint32_t hi, uint32_t lo, uint32_t ns) { F.ready = true; }
static void fr_failed(void *d, struct zwlr_screencopy_frame_v1 *fr) { F.failed = true; }
static void fr_damage(void *d, struct zwlr_screencopy_frame_v1 *fr, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {}
static void fr_linux_dmabuf(void *d, struct zwlr_screencopy_frame_v1 *fr, uint32_t f, uint32_t w, uint32_t h) {}
static void fr_buffer_done(void *d, struct zwlr_screencopy_frame_v1 *fr) {}
static const struct zwlr_screencopy_frame_v1_listener fr_l = { fr_buffer, fr_flags, fr_ready, fr_failed, fr_damage,
                                                               fr_linux_dmabuf, fr_buffer_done };

int main(int argc, char **argv) {
    const char *want = NULL, *file = NULL;
    int gx = 0, gy = 0, gw = 0, gh = 0, o;
    while ((o = getopt(argc, argv, "o:g:f:h")) != -1) {
        if (o == 'o') want = optarg;
        else if (o == 'g') { if (sscanf(optarg, "%d,%d,%d,%d", &gx, &gy, &gw, &gh) != 4) gw = gh = 0; }
        else if (o == 'f') file = optarg;
        else { fprintf(stderr, "usage: vana-shot [-o OUTPUT] [-g X,Y,W,H] [-f FILE]\n"); return 2; }
    }
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "vana-shot: no Wayland desktop\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!mgr || !shm || !outs) { fprintf(stderr, "vana-shot: the desktop does not offer screen copies\n"); return 1; }
    struct out *pick = outs;
    for (struct out *x = outs; x; x = x->next) if (want && !strcmp(x->name, want)) pick = x;
    while (pick->next && !want) pick = pick->next;          /* registry order is reversed: first output */

    struct zwlr_screencopy_frame_v1 *fr = zwlr_screencopy_manager_v1_capture_output(mgr, 0, pick->wl);
    zwlr_screencopy_frame_v1_add_listener(fr, &fr_l, NULL);
    while (!F.ready && !F.failed && wl_display_dispatch(dpy) != -1) {}
    if (F.failed || !F.data) { fprintf(stderr, "vana-shot: copying the screen failed\n"); return 1; }

    /* XRGB/ARGB8888 is cairo's own layout */
    cairo_surface_t *src = cairo_image_surface_create_for_data(F.data, CAIRO_FORMAT_RGB24, F.w, F.h, F.stride);
    if (gw <= 0 || gh <= 0) { gx = gy = 0; gw = F.w; gh = F.h; }
    if (gx < 0) { gw += gx; gx = 0; }
    if (gy < 0) { gh += gy; gy = 0; }
    if (gx + gw > (int)F.w) gw = F.w - gx;
    if (gy + gh > (int)F.h) gh = F.h - gy;
    cairo_surface_t *dst = cairo_image_surface_create(CAIRO_FORMAT_RGB24, gw, gh);
    cairo_t *cr = cairo_create(dst);
    if (F.yinvert) { cairo_translate(cr, 0, gh); cairo_scale(cr, 1, -1); gy = F.h - gy - gh; }
    cairo_set_source_surface(cr, src, -gx, -gy);
    cairo_paint(cr);
    cairo_destroy(cr);

    char path[1024];
    if (file) snprintf(path, sizeof path, "%s", file);
    else {
        const char *home = getenv("HOME");
        char dir[700];
        snprintf(dir, sizeof dir, "%s/Pictures", home ? home : "/root");
        mkdir(dir, 0755);
        strncat(dir, "/Screenshots", sizeof dir - strlen(dir) - 1);
        mkdir(dir, 0755);
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        char stamp[64];
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M-%S", &tm);
        snprintf(path, sizeof path, "%s/Screenshot %s.png", dir, stamp);
    }
    if (cairo_surface_write_to_png(dst, path) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "vana-shot: cannot write %s\n", path);
        return 1;
    }
    printf("%s\n", path);
    if (!file) {
        const char *base = strrchr(path, '/');
        char body[512];
        snprintf(body, sizeof body, "Saved in Pictures/Screenshots as \"%s\"", base ? base + 1 : path);
        execlp("vana-notify", "vana-notify", "-a", "Screenshot", "-i", "vana-files", "Screenshot taken", body, (char *)NULL);
    }
    return 0;
}
