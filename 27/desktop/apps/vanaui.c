#define _GNU_SOURCE
/* openVana 27 — vanaui implementation (see vanaui.h) */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "vanaui.h"

struct buf {
    struct wl_buffer *wl;
    void *data;
    size_t size;
    int w, h;
    bool busy;
};

struct vui {
    struct wl_display *dpy;
    struct wl_registry *reg;
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *ptr;
    struct wl_keyboard *kbd;
    struct xdg_wm_base *wm;
    struct zxdg_decoration_manager_v1 *deco_mgr;
    struct wl_surface *surf;
    struct xdg_surface *xsurf;
    struct xdg_toplevel *top;
    struct buf bufs[2];
    int w, h, pend_w, pend_h;
    bool configured, dirty, frame_pending, running;
    bool (*on_close)(vui *u, void *data);  /* return false to keep the window open */
    void *draw_data;
    struct wl_callback *frame_cb;
    vui_draw_fn draw;
    void *data;

    /* pointer */
    double mx, my, px, py, rx, ry;
    bool down, released, rreleased, dbl;
    uint32_t last_click_ms;
    double last_cx, last_cy;
    double wheel;
    /* keyboard */
    struct xkb_context *xkb;
    struct xkb_keymap *keymap;
    struct xkb_state *xstate;
    struct { xkb_keysym_t sym; char utf8[8]; bool ctrl, shift; } keys[64];   /* this frame's key presses, in order */
    int nkeys;
    int repeat_rate, repeat_delay, repeat_fd;
    uint32_t repeat_key;
    bool ctrl, shift;
    uint32_t serial;                    /* last input serial (for the clipboard) */
    struct wl_data_device_manager *ddm;
    struct wl_data_device *ddev;
    struct wl_data_offer *sel;          /* what another app put on the clipboard */
    bool sel_text;
    struct wl_data_source *src;         /* our own clipboard content */
    char *clip;
    /* drag and drop (text/uri-list: files) */
    struct wl_data_source *drag_src;    /* our running drag */
    char *drag_data;
    struct wl_data_offer *dnd_offer;    /* what is being dragged over our window */
    uint32_t dnd_serial;
    bool dnd_over;
    double dnd_x, dnd_y;
    void (*on_drop)(vui *u, double x, double y, const char *uris, void *data);
    int focus, slider_drag;
    bool defer_keys;                    /* a click moved the focus: hand typed keys to the new field next frame */

    int tick_fd, user_fd;
    void (*user_cb)(vui *u, int fd, void *data);
    void *user_data;
};

/* ---------- shm buffers ---------- */
static void buf_release(void *data, struct wl_buffer *b) { ((struct buf *)data)->busy = false; }
static const struct wl_buffer_listener buf_listener = { .release = buf_release };

static void buf_free(struct buf *b) {
    if (b->wl) wl_buffer_destroy(b->wl);
    if (b->data) munmap(b->data, b->size);
    memset(b, 0, sizeof *b);
}
static bool buf_alloc(vui *u, struct buf *b, int w, int h) {
    buf_free(b);
    int stride = w * 4;
    b->size = (size_t)stride * h;
    int fd = memfd_create("vanaui", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, b->size) < 0) { if (fd >= 0) close(fd); return false; }
    b->data = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (b->data == MAP_FAILED) { b->data = NULL; close(fd); return false; }
    struct wl_shm_pool *pool = wl_shm_create_pool(u->shm, fd, b->size);
    b->wl = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(b->wl, &buf_listener, b);
    b->w = w;
    b->h = h;
    return true;
}

/* ---------- drawing ---------- */
static void frame_done(void *data, struct wl_callback *cb, uint32_t t);
static const struct wl_callback_listener frame_listener = { .done = frame_done };

static void render(vui *u) {
    if (!u->configured || u->frame_pending || !u->dirty) return;
    struct buf *b = !u->bufs[0].busy ? &u->bufs[0] : !u->bufs[1].busy ? &u->bufs[1] : NULL;
    if (!b) return;
    if (b->w != u->w || b->h != u->h) if (!buf_alloc(u, b, u->w, u->h)) return;
    u->dirty = false;
    cairo_surface_t *cs = cairo_image_surface_create_for_data(b->data, CAIRO_FORMAT_ARGB32, u->w, u->h, u->w * 4);
    cairo_t *cr = cairo_create(cs);
    u->draw(u, cr, u->w, u->h, u->data);
    cairo_destroy(cr);
    cairo_surface_destroy(cs);
    /* events of this frame are used up; a frame that reacted to input is drawn once more so that
     * widgets drawn before the change show the new state */
    if (u->released || u->rreleased || u->dbl || u->nkeys) u->dirty = true;
    u->released = u->rreleased = u->dbl = false;
    u->wheel = 0;
    if (!u->defer_keys) u->nkeys = 0;
    u->defer_keys = false;
    wl_surface_attach(u->surf, b->wl, 0, 0);
    wl_surface_damage_buffer(u->surf, 0, 0, u->w, u->h);
    u->frame_cb = wl_surface_frame(u->surf);
    wl_callback_add_listener(u->frame_cb, &frame_listener, u);
    u->frame_pending = true;
    b->busy = true;
    wl_surface_commit(u->surf);
}
static void frame_done(void *data, struct wl_callback *cb, uint32_t t) {
    vui *u = data;
    wl_callback_destroy(cb);
    u->frame_cb = NULL;
    u->frame_pending = false;
    render(u);
}
void vui_redraw(vui *u) { u->dirty = true; }

/* ---------- xdg shell ---------- */
static void wm_ping(void *data, struct xdg_wm_base *wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
static const struct xdg_wm_base_listener wm_listener = { .ping = wm_ping };

static void xsurf_configure(void *data, struct xdg_surface *xs, uint32_t serial) {
    vui *u = data;
    xdg_surface_ack_configure(xs, serial);
    if (u->pend_w > 0 && u->pend_h > 0) { u->w = u->pend_w; u->h = u->pend_h; }
    u->configured = true;
    u->dirty = true;
}
static const struct xdg_surface_listener xsurf_listener = { .configure = xsurf_configure };

static void top_configure(void *data, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) {
    vui *u = data;
    u->pend_w = w;
    u->pend_h = h;
}
static void top_close(void *data, struct xdg_toplevel *t) {
    vui *u = data;
    if (u->on_close && !u->on_close(u, u->draw_data)) { u->dirty = true; return; }
    u->running = false;
}
void vui_on_close(vui *u, bool (*cb)(vui *u, void *data)) { u->on_close = cb; }
static void top_bounds(void *data, struct xdg_toplevel *t, int32_t w, int32_t h) {}
static void top_caps(void *data, struct xdg_toplevel *t, struct wl_array *caps) {}
static const struct xdg_toplevel_listener top_listener = {
    .configure = top_configure, .close = top_close, .configure_bounds = top_bounds, .wm_capabilities = top_caps,
};

/* ---------- pointer ---------- */
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    vui *u = d;
    u->mx = wl_fixed_to_double(x);
    u->my = wl_fixed_to_double(y);
    u->dirty = true;
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
    vui *u = d;
    u->mx = u->my = -1;
    u->down = false;
    u->slider_drag = 0;
    u->dirty = true;
}
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    vui *u = d;
    u->mx = wl_fixed_to_double(x);
    u->my = wl_fixed_to_double(y);
    u->dirty = true;
}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t button, uint32_t state) {
    vui *u = d;
    u->serial = serial;
    bool pressed = state == WL_POINTER_BUTTON_STATE_PRESSED;
    if (button == BTN_LEFT) {
        if (pressed) { u->down = true; u->px = u->mx; u->py = u->my; }
        else {
            u->down = false;
            u->slider_drag = 0;
            u->released = true;
            u->rx = u->mx;
            u->ry = u->my;
            if (t - u->last_click_ms < 400 && fabs(u->mx - u->last_cx) < 6 && fabs(u->my - u->last_cy) < 6) {
                u->dbl = true;
                u->last_click_ms = 0;
            } else {
                u->last_click_ms = t;
                u->last_cx = u->mx;
                u->last_cy = u->my;
            }
        }
    } else if (button == BTN_RIGHT && !pressed) {
        u->rreleased = true;
        u->rx = u->mx;
        u->ry = u->my;
    }
    u->dirty = true;
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t axis, wl_fixed_t v) {
    vui *u = d;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) { u->wheel += wl_fixed_to_double(v) * 3; u->dirty = true; }
}
static void p_frame(void *d, struct wl_pointer *p) {}
static void p_axis_source(void *d, struct wl_pointer *p, uint32_t s) {}
static void p_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {}
static void p_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {}
static void p_axis_v120(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {}
static void p_axis_dir(void *d, struct wl_pointer *p, uint32_t a, uint32_t dir) {}
static const struct wl_pointer_listener ptr_listener = {
    .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis,
    .frame = p_frame, .axis_source = p_axis_source, .axis_stop = p_axis_stop,
    .axis_discrete = p_axis_discrete, .axis_value120 = p_axis_v120, .axis_relative_direction = p_axis_dir,
};

/* ---------- keyboard ---------- */
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t size) {
    vui *u = d;
    if (fmt != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    if (u->xstate) xkb_state_unref(u->xstate);
    if (u->keymap) xkb_keymap_unref(u->keymap);
    u->keymap = xkb_keymap_new_from_string(u->xkb, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, size);
    u->xstate = u->keymap ? xkb_state_new(u->keymap) : NULL;
}
static void k_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *keys) {}
static void k_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) {
    vui *u = d;
    u->repeat_key = 0;
    struct itimerspec off = {0};
    timerfd_settime(u->repeat_fd, 0, &off, NULL);
}
static void key_event(vui *u, uint32_t key) {
    if (!u->xstate) return;
    if (u->nkeys >= 64) return;
    u->keys[u->nkeys].sym = xkb_state_key_get_one_sym(u->xstate, key + 8);
    char t[16];
    int n = xkb_state_key_get_utf8(u->xstate, key + 8, t, sizeof t);
    u->keys[u->nkeys].utf8[0] = 0;
    u->keys[u->nkeys].ctrl = u->ctrl;
    u->keys[u->nkeys].shift = u->shift;
    if (n > 0 && n < 8 && (unsigned char)t[0] >= 0x20 && t[0] != 0x7f && !u->ctrl) memcpy(u->keys[u->nkeys].utf8, t, n + 1);
    u->nkeys++;
    u->dirty = true;
}
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t state) {
    vui *u = d;
    u->serial = serial;
    struct itimerspec ts = {0};
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        key_event(u, key);
        if (u->repeat_rate > 0 && u->keymap && xkb_keymap_key_repeats(u->keymap, key + 8)) {
            u->repeat_key = key;
            ts.it_value.tv_sec = u->repeat_delay / 1000;
            ts.it_value.tv_nsec = (u->repeat_delay % 1000) * 1000000L;
            ts.it_interval.tv_nsec = 1000000000L / u->repeat_rate;
        }
    } else if (key != u->repeat_key) return;
    else u->repeat_key = 0;
    timerfd_settime(u->repeat_fd, 0, &ts, NULL);
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    vui *u = d;
    if (!u->xstate) return;
    xkb_state_update_mask(u->xstate, dep, lat, lock, 0, 0, grp);
    u->ctrl = xkb_state_mod_name_is_active(u->xstate, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
    u->shift = xkb_state_mod_name_is_active(u->xstate, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
}
static void k_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    vui *u = d;
    u->repeat_rate = rate;
    u->repeat_delay = delay;
}
static const struct wl_keyboard_listener kbd_listener = {
    .keymap = k_keymap, .enter = k_enter, .leave = k_leave, .key = k_key, .modifiers = k_mods, .repeat_info = k_repeat,
};

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps) {
    vui *u = d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !u->ptr) {
        u->ptr = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(u->ptr, &ptr_listener, u);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !u->kbd) {
        u->kbd = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(u->kbd, &kbd_listener, u);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) {}
static const struct wl_seat_listener seat_listener = { .capabilities = seat_caps, .name = seat_name };


/* ---- clipboard (wl_data_device) ---- */
static bool is_text_mime(const char *m) {
    return !strcmp(m, "text/plain;charset=utf-8") || !strcmp(m, "text/plain") || !strcmp(m, "UTF8_STRING") || !strcmp(m, "TEXT");
}
/* an offer's user data holds flags: 1 = has text, 2 = has a file list */
static void offer_offer(void *d, struct wl_data_offer *o, const char *mime) {
    uintptr_t f = (uintptr_t)wl_data_offer_get_user_data(o);
    if (is_text_mime(mime)) f |= 1;
    if (!strcmp(mime, "text/uri-list")) f |= 2;
    wl_data_offer_set_user_data(o, (void *)f);
    (void)d;
}
static void offer_actions(void *d, struct wl_data_offer *o, uint32_t a) {}
static void offer_action(void *d, struct wl_data_offer *o, uint32_t a) {}
static const struct wl_data_offer_listener offer_listener = { .offer = offer_offer, .source_actions = offer_actions, .action = offer_action };
static void dd_offer(void *d, struct wl_data_device *dd, struct wl_data_offer *o) {
    wl_data_offer_add_listener(o, &offer_listener, d);
    wl_data_offer_set_user_data(o, NULL);
}
static void dnd_forget(vui *u) {
    if (u->dnd_offer && u->dnd_offer != u->sel) wl_data_offer_destroy(u->dnd_offer);
    u->dnd_offer = NULL;
    u->dnd_over = false;
    u->dirty = true;
}
static void dd_enter(void *d, struct wl_data_device *dd, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) {
    vui *u = d;
    dnd_forget(u);
    u->dnd_offer = o;
    u->dnd_serial = s;
    u->dnd_x = wl_fixed_to_double(x);
    u->dnd_y = wl_fixed_to_double(y);
    bool files = o && ((uintptr_t)wl_data_offer_get_user_data(o) & 2) && u->on_drop;
    u->dnd_over = files;
    if (o) {
        wl_data_offer_accept(o, s, files ? "text/uri-list" : NULL);
        if (files && wl_data_offer_get_version(o) >= 3)
            wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE,
                                      WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    }
    u->dirty = true;
}
static void dd_leave(void *d, struct wl_data_device *dd) { dnd_forget(d); }
static void dd_motion(void *d, struct wl_data_device *dd, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    vui *u = d;
    u->dnd_x = wl_fixed_to_double(x);
    u->dnd_y = wl_fixed_to_double(y);
    u->dirty = true;
}
static char *read_all(int fd) {
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    struct pollfd pf = { fd, POLLIN, 0 };
    while (poll(&pf, 1, 2000) > 0) {
        if (len + 4096 > cap) buf = realloc(buf, cap *= 2);
        ssize_t r = read(fd, buf + len, cap - len - 1);
        if (r <= 0) break;
        len += r;
    }
    buf[len] = 0;
    return buf;
}
static void dd_drop(void *d, struct wl_data_device *dd) {
    vui *u = d;
    struct wl_data_offer *o = u->dnd_offer;
    if (!o || !u->dnd_over) { dnd_forget(u); return; }
    char *uris = NULL;
    if (u->drag_src && u->drag_data) uris = strdup(u->drag_data);  /* dropped on ourselves: no pipe round trip */
    else {
        int p[2];
        if (pipe(p) == 0) {
            wl_data_offer_receive(o, "text/uri-list", p[1]);
            wl_display_flush(u->dpy);
            close(p[1]);
            uris = read_all(p[0]);
            close(p[0]);
        }
    }
    if (wl_data_offer_get_version(o) >= 3) wl_data_offer_finish(o);
    double x = u->dnd_x, y = u->dnd_y;
    dnd_forget(u);
    if (uris && *uris && u->on_drop) u->on_drop(u, x, y, uris, u->draw_data);
    free(uris);
}
static void dd_selection(void *d, struct wl_data_device *dd, struct wl_data_offer *o) {
    vui *u = d;
    if (u->sel) wl_data_offer_destroy(u->sel);
    u->sel = o;
    u->sel_text = o && ((uintptr_t)wl_data_offer_get_user_data(o) & 1);
}
static const struct wl_data_device_listener dd_listener = {
    .data_offer = dd_offer, .enter = dd_enter, .leave = dd_leave, .motion = dd_motion, .drop = dd_drop, .selection = dd_selection };
static void src_target(void *d, struct wl_data_source *s, const char *m) {}
static void src_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd) {
    vui *u = d;
    const char *data = s == u->drag_src ? u->drag_data : u->clip;
    if (data) {
        size_t n = strlen(data), off = 0;
        while (off < n) { ssize_t w = write(fd, data + off, n - off); if (w <= 0) break; off += w; }
    }
    close(fd);
}
static void src_done(vui *u, struct wl_data_source *s) {
    if (u->src == s) u->src = NULL;
    if (u->drag_src == s) { u->drag_src = NULL; free(u->drag_data); u->drag_data = NULL; u->dirty = true; }
    wl_data_source_destroy(s);
}
static void src_cancelled(void *d, struct wl_data_source *s) { src_done(d, s); }
static void src_dnd_dropped(void *d, struct wl_data_source *s) {}
static void src_dnd_finished(void *d, struct wl_data_source *s) { src_done(d, s); }
static void src_action(void *d, struct wl_data_source *s, uint32_t a) {}
static const struct wl_data_source_listener src_listener = { .target = src_target, .send = src_send, .cancelled = src_cancelled,
    .dnd_drop_performed = src_dnd_dropped, .dnd_finished = src_dnd_finished, .action = src_action };

void vui_start_drag(vui *u, const char *uri_list) {
    if (!u->ddev || u->drag_src) return;
    u->drag_data = strdup(uri_list);
    u->drag_src = wl_data_device_manager_create_data_source(u->ddm);
    wl_data_source_add_listener(u->drag_src, &src_listener, u);
    wl_data_source_offer(u->drag_src, "text/uri-list");
    if (wl_data_source_get_version(u->drag_src) >= 3)
        wl_data_source_set_actions(u->drag_src, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    wl_data_device_start_drag(u->ddev, u->drag_src, u->surf, NULL, u->serial);
    u->down = false;                                      /* the compositor has the pointer now */
}
bool vui_dragging(vui *u) { return u->drag_src != NULL; }
bool vui_drag_from(vui *u, double x, double y, double w, double h) {
    return u->down && !u->drag_src && x <= u->px && u->px < x + w && y <= u->py && u->py < y + h &&
           fabs(u->mx - u->px) + fabs(u->my - u->py) > 10;
}
void vui_on_drop(vui *u, void (*cb)(vui *u, double x, double y, const char *uris, void *data)) { u->on_drop = cb; }
bool vui_drop_hover(vui *u, double *x, double *y) {
    if (!u->dnd_over) return false;
    if (x) *x = u->dnd_x;
    if (y) *y = u->dnd_y;
    return true;
}

void vui_copy(vui *u, const char *text) {
    free(u->clip);
    u->clip = strdup(text);
    if (!u->ddev) return;
    if (u->src) wl_data_source_destroy(u->src);
    u->src = wl_data_device_manager_create_data_source(u->ddm);
    wl_data_source_add_listener(u->src, &src_listener, u);
    wl_data_source_offer(u->src, "text/plain;charset=utf-8");
    wl_data_source_offer(u->src, "text/plain");
    wl_data_source_offer(u->src, "UTF8_STRING");
    wl_data_device_set_selection(u->ddev, u->src, u->serial);
}
char *vui_paste(vui *u) {
    if (u->src || !u->ddev) return u->clip ? strdup(u->clip) : NULL;   /* we own the clipboard */
    if (!u->sel || !u->sel_text) return NULL;
    int p[2];
    if (pipe(p) < 0) return NULL;
    wl_data_offer_receive(u->sel, "text/plain;charset=utf-8", p[1]);
    wl_display_flush(u->dpy);
    close(p[1]);
    char *buf = read_all(p[0]);
    close(p[0]);
    return buf;
}

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    vui *u = d;
    if (!strcmp(iface, wl_compositor_interface.name)) u->comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) u->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        u->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 5 ? ver : 5);
        xdg_wm_base_add_listener(u->wm, &wm_listener, u);
    } else if (!strcmp(iface, wl_seat_interface.name) && !u->seat) {
        u->seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 8 ? ver : 8);
        wl_seat_add_listener(u->seat, &seat_listener, u);
    } else if (!strcmp(iface, wl_data_device_manager_interface.name))
        u->ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, ver < 3 ? ver : 3);
    else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name))
        u->deco_mgr = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_listener = { .global = reg_global, .global_remove = reg_remove };

vui *vui_create(const char *app_id, const char *title, int w, int h) {
    vui *u = calloc(1, sizeof *u);
    vana_theme_load();
    if (getenv("VANAUI_SNAPSHOT")) {                      /* render one frame to a PNG (tests, docs) */
        u->w = w;
        u->h = h;
        u->mx = u->my = -1;
        u->repeat_fd = u->tick_fd = u->user_fd = -1;
        return u;
    }
    u->dpy = wl_display_connect(NULL);
    if (!u->dpy) { fprintf(stderr, "%s: cannot connect to the Wayland desktop\n", app_id); exit(1); }
    u->xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    u->repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    u->tick_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    u->user_fd = -1;
    u->repeat_rate = 25;
    u->repeat_delay = 400;
    u->mx = u->my = -1;
    u->reg = wl_display_get_registry(u->dpy);
    wl_registry_add_listener(u->reg, &reg_listener, u);
    wl_display_roundtrip(u->dpy);
    wl_display_roundtrip(u->dpy);
    if (u->ddm && u->seat) {
        u->ddev = wl_data_device_manager_get_data_device(u->ddm, u->seat);
        wl_data_device_add_listener(u->ddev, &dd_listener, u);
    }
    if (!u->comp || !u->shm || !u->wm) { fprintf(stderr, "%s: the desktop lacks required protocols\n", app_id); exit(1); }
    u->w = w;
    u->h = h;
    u->surf = wl_compositor_create_surface(u->comp);
    u->xsurf = xdg_wm_base_get_xdg_surface(u->wm, u->surf);
    xdg_surface_add_listener(u->xsurf, &xsurf_listener, u);
    u->top = xdg_surface_get_toplevel(u->xsurf);
    xdg_toplevel_add_listener(u->top, &top_listener, u);
    xdg_toplevel_set_app_id(u->top, app_id);
    xdg_toplevel_set_title(u->top, title);
    xdg_toplevel_set_min_size(u->top, 420, 300);
    if (u->deco_mgr) {
        struct zxdg_toplevel_decoration_v1 *deco = zxdg_decoration_manager_v1_get_toplevel_decoration(u->deco_mgr, u->top);
        zxdg_toplevel_decoration_v1_set_mode(deco, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    wl_surface_commit(u->surf);
    return u;
}
void vui_set_title(vui *u, const char *title) { if (u->top) xdg_toplevel_set_title(u->top, title); }
void vui_quit(vui *u) { u->running = false; }
void vui_every(vui *u, int ms) {
    if (u->tick_fd < 0) return;
    struct itimerspec ts = {0};
    if (ms > 0) {
        ts.it_value.tv_sec = ts.it_interval.tv_sec = ms / 1000;
        ts.it_value.tv_nsec = ts.it_interval.tv_nsec = (ms % 1000) * 1000000L;
    }
    timerfd_settime(u->tick_fd, 0, &ts, NULL);
}
void vui_watch_fd(vui *u, int fd, void (*cb)(vui *u, int fd, void *data), void *data) {
    u->user_fd = fd;
    u->user_cb = cb;
    u->user_data = data;
}

void vui_run(vui *u, vui_draw_fn draw, void *data) {
    u->draw = draw;
    u->data = data;
    u->running = true;
    u->draw_data = data;
    if (!u->dpy) {
        const char *hover = getenv("VANAUI_HOVER");     /* "x,y" to show a hover state */
        if (hover) sscanf(hover, "%lf,%lf", &u->mx, &u->my);
        cairo_surface_t *cs = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, u->w, u->h);
        for (int i = 0; i < 2; i++) {
            cairo_t *cr = cairo_create(cs);
            draw(u, cr, u->w, u->h, data);
            cairo_destroy(cr);
        }
        cairo_surface_write_to_png(cs, getenv("VANAUI_SNAPSHOT"));
        cairo_surface_destroy(cs);
        return;
    }
    while (u->running) {
        render(u);
        while (wl_display_prepare_read(u->dpy) != 0) wl_display_dispatch_pending(u->dpy);
        wl_display_flush(u->dpy);
        struct pollfd p[4] = {
            { wl_display_get_fd(u->dpy), POLLIN, 0 }, { u->repeat_fd, POLLIN, 0 },
            { u->tick_fd, POLLIN, 0 }, { u->user_fd, POLLIN, 0 },
        };
        if (poll(p, u->user_fd >= 0 ? 4 : 3, -1) < 0 && errno != EINTR) { wl_display_cancel_read(u->dpy); break; }
        if (p[0].revents & POLLIN) wl_display_read_events(u->dpy);
        else wl_display_cancel_read(u->dpy);
        if (wl_display_dispatch_pending(u->dpy) < 0) break;
        uint64_t n;
        if ((p[1].revents & POLLIN) && read(u->repeat_fd, &n, sizeof n) > 0 && u->repeat_key)
            for (uint64_t i = 0; i < n && i < 8; i++) key_event(u, u->repeat_key);
        if ((p[2].revents & POLLIN) && read(u->tick_fd, &n, sizeof n) > 0) u->dirty = true;
        if (u->user_fd >= 0 && (p[3].revents & (POLLIN | POLLHUP)) && u->user_cb) {
            u->user_cb(u, u->user_fd, u->user_data);
            u->dirty = true;
        }
    }
    xdg_toplevel_destroy(u->top);
    xdg_surface_destroy(u->xsurf);
    wl_surface_destroy(u->surf);
    wl_display_flush(u->dpy);
}

/* ---------- input queries ---------- */
static bool in(double px, double py, double x, double y, double w, double h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}
bool vui_hover(vui *u, double x, double y, double w, double h) { return in(u->mx, u->my, x, y, w, h); }
bool vui_clicked(vui *u, double x, double y, double w, double h) {
    return u->released && in(u->rx, u->ry, x, y, w, h) && in(u->px, u->py, x, y, w, h);
}
bool vui_dclicked(vui *u, double x, double y, double w, double h) { return u->dbl && in(u->rx, u->ry, x, y, w, h); }
bool vui_rclicked(vui *u, double x, double y, double w, double h) { return u->rreleased && in(u->rx, u->ry, x, y, w, h); }
double vui_wheel(vui *u, double x, double y, double w, double h) {
    if (!u->wheel || !in(u->mx, u->my, x, y, w, h)) return 0;
    double v = u->wheel;
    u->wheel = 0;
    return v;
}
bool vui_key(vui *u, xkb_keysym_t sym) {
    for (int i = 0; i < u->nkeys; i++)
        if (u->keys[i].sym == sym) { u->keys[i].sym = XKB_KEY_NoSymbol; u->keys[i].utf8[0] = 0; return true; }
    return false;
}
bool vui_ctrl(vui *u) { return u->ctrl; }
bool vui_pop_key(vui *u, vui_keypress *k) {
    for (int i = 0; i < u->nkeys; i++) {
        if (u->keys[i].sym == XKB_KEY_NoSymbol && !u->keys[i].utf8[0]) continue;
        k->sym = u->keys[i].sym;
        memcpy(k->utf8, u->keys[i].utf8, sizeof k->utf8);
        k->ctrl = u->keys[i].ctrl;
        k->shift = u->keys[i].shift;
        u->keys[i].sym = XKB_KEY_NoSymbol;
        u->keys[i].utf8[0] = 0;
        return true;
    }
    return false;
}
double vui_mouse_x(vui *u) { return u->mx; }
double vui_mouse_y(vui *u) { return u->my; }
bool vui_mouse_down(vui *u) { return u->down; }
void vui_focus(vui *u, int id) { u->focus = id; }

/* ---------- widgets ---------- */
void vui_background(cairo_t *cr, int w, int h) {
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(bg, 0, 0.075, 0.027, 0.18);
    cairo_pattern_add_color_stop_rgb(bg, 1, NIGHT);
    cairo_set_source(cr, bg);
    cairo_paint(cr);
    cairo_pattern_destroy(bg);
}
static void slant_path(cairo_t *cr, double x, double y, double w, double h, double sk) {
    cairo_new_path(cr);
    cairo_move_to(cr, x + sk, y);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x + w - sk, y + h);
    cairo_line_to(cr, x, y + h);
    cairo_close_path(cr);
}
bool vui_button(vui *u, cairo_t *cr, double x, double y, double w, double h, const char *label, int style) {
    bool hov = vui_hover(u, x, y, w, h), press = hov && u->down;
    slant_path(cr, x, y, w, h, 9);
    if (style == VUI_PRIMARY) {
        cairo_pattern_t *p = cairo_pattern_create_linear(x, y, x + w, y + h);
        cairo_pattern_add_color_stop_rgba(p, 0, PINK, press ? 0.7 : hov ? 1 : 0.88);
        cairo_pattern_add_color_stop_rgba(p, 1, VIOLET, press ? 0.7 : hov ? 1 : 0.88);
        cairo_set_source(cr, p);
        cairo_fill(cr);
        cairo_pattern_destroy(p);
    } else {
        if (style == VUI_DANGER) cairo_set_source_rgba(cr, 0.9, 0.1, 0.3, hov ? 0.45 : 0.25);
        else cairo_set_source_rgba(cr, VIOLET, press ? 0.5 : hov ? 0.38 : 0.2);
        cairo_fill_preserve(cr);
        if (style == VUI_DANGER) cairo_set_source_rgba(cr, 1, 0.3, 0.45, 0.9);
        else cairo_set_source_rgba(cr, VIOLET, 0.8);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }
    text(cr, label, "DejaVu Sans Bold 12px", x + 6, y + h / 2, w - 12, 1, 1, 1, 1, 1);
    return vui_clicked(u, x, y, w, h);
}
bool vui_row(vui *u, cairo_t *cr, double x, double y, double w, double h, bool selected) {
    bool hov = vui_hover(u, x, y, w, h);
    if (selected || hov) {
        slant_path(cr, x, y + 1, w, h - 2, 8);
        cairo_set_source_rgba(cr, PINK, selected ? 0.26 : 0.10);
        cairo_fill(cr);
        if (selected) {
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, x + 2, y + 7, 3, h - 14);
            cairo_fill(cr);
        }
    }
    return vui_clicked(u, x, y, w, h);
}
bool vui_entry(vui *u, cairo_t *cr, int id, double x, double y, double w, double h,
               char *buf, size_t size, const char *placeholder, bool password) {
    if (vui_clicked(u, x, y, w, h)) u->focus = id;
    else if (u->released && u->focus == id && u->nkeys) u->defer_keys = true;  /* maybe focus moves */
    bool foc = u->focus == id && !u->defer_keys, enter = false;
    slant_path(cr, x, y, w, h, 8);
    cairo_set_source_rgba(cr, NIGHT, 0.9);
    cairo_fill_preserve(cr);
    if (foc) cairo_set_source_rgb(cr, CYAN);
    else cairo_set_source_rgba(cr, VIOLET, vui_hover(u, x, y, w, h) ? 1 : 0.7);
    cairo_set_line_width(cr, foc ? 2 : 1.2);
    cairo_stroke(cr);
    if (foc) {
        size_t len = strlen(buf);
        for (int i = 0; i < u->nkeys; i++) {                /* typed keys, in order */
            xkb_keysym_t k = u->keys[i].sym;
            if (k == XKB_KEY_BackSpace) {
                if (len) { do len--; while (len && ((unsigned char)buf[len] & 0xC0) == 0x80); buf[len] = 0; }
            } else if (k == XKB_KEY_Return || k == XKB_KEY_KP_Enter) enter = true;
            else if (u->keys[i].utf8[0]) {
                size_t n = strlen(u->keys[i].utf8);
                if (len + n < size) { memcpy(buf + len, u->keys[i].utf8, n + 1); len += n; }
            } else continue;
            u->keys[i].sym = XKB_KEY_NoSymbol;
            u->keys[i].utf8[0] = 0;
        }
    }
    char shown[256];
    if (password) {
        size_t n = 0;
        for (const char *p = buf; *p && n < sizeof shown - 4; p++)
            if (((unsigned char)*p & 0xC0) != 0x80) { memcpy(shown + n, "\xe2\x80\xa2", 3); n += 3; }
        shown[n] = 0;
    } else snprintf(shown, sizeof shown, "%s", buf);
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("DejaVu Sans 13px");
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, shown[0] ? shown : placeholder, -1);
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    double avail = w - 30, sx = tw > avail ? avail - tw : 0;           /* keep the end of long text visible */
    cairo_save(cr);
    cairo_rectangle(cr, x + 12, y, w - 24, h);
    cairo_clip(cr);
    if (shown[0]) cairo_set_source_rgba(cr, 1, 1, 1, 1);
    else cairo_set_source_rgba(cr, 1, 1, 1, 0.4);
    cairo_move_to(cr, x + 14 + sx, y + (h - th) / 2);
    pango_cairo_show_layout(cr, l);
    if (foc) {
        double cx = x + 14 + sx + (shown[0] ? tw : 0) + 1;
        cairo_set_source_rgb(cr, PINK);
        cairo_rectangle(cr, cx, y + 9, 2, h - 18);
        cairo_fill(cr);
    }
    cairo_restore(cr);
    pango_font_description_free(fd);
    g_object_unref(l);
    return enter;
}
bool vui_toggle(vui *u, cairo_t *cr, double x, double y, bool *on) {
    double w = 52, h = 26;
    bool clicked = vui_clicked(u, x, y, w, h);
    if (clicked) *on = !*on;
    slant_path(cr, x, y, w, h, 7);
    if (*on) {
        cairo_pattern_t *p = neon_h(x, x + w, 1);
        cairo_set_source(cr, p);
        cairo_fill(cr);
        cairo_pattern_destroy(p);
    } else {
        cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, VIOLET, 0.8);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }
    double kx = *on ? x + w - 24 : x + 4;
    slant_path(cr, kx, y + 4, 20, h - 8, 4);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill(cr);
    return clicked;
}
bool vui_slider(vui *u, cairo_t *cr, int id, double x, double y, double w, int *value) {
    double h = 26, cy = y + h / 2;
    bool changed = false;
    if (u->down && in(u->px, u->py, x - 8, y, w + 16, h)) u->slider_drag = id;
    if (u->slider_drag == id && u->mx >= 0) {
        int v = (int)lround((u->mx - x) * 100 / w);
        v = v < 0 ? 0 : v > 100 ? 100 : v;
        if (v != *value) { *value = v; changed = true; }
    }
    slant_path(cr, x, cy - 4, w, 8, 4);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_fill(cr);
    double fx = x + w * *value / 100.0;
    slant_path(cr, x, cy - 4, fx - x, 8, 4);
    cairo_pattern_t *p = neon_h(x, x + w, 1);
    cairo_set_source(cr, p);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
    slant_path(cr, fx - 8, cy - 11, 16, 22, 5);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, PINK);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    return changed;
}
void vui_panel(cairo_t *cr, double x, double y, double w, double h, double cut) {
    cairo_new_path(cr);
    cairo_move_to(cr, x + cut, y);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x + w, y + h - cut);
    cairo_line_to(cr, x + w - cut, y + h);
    cairo_line_to(cr, x, y + h);
    cairo_line_to(cr, x, y + cut);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.12, 0.05, 0.27, 0.55);
    cairo_fill_preserve(cr);
    cairo_pattern_t *p = neon_h(x, x + w, 0.7);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 1.3);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);
}
void vui_progress(cairo_t *cr, double x, double y, double w, double h, double frac) {
    frac = frac < 0 ? 0 : frac > 1 ? 1 : frac;
    slant_path(cr, x, y, w, h, h * 0.6);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.1);
    cairo_fill(cr);
    if (frac > 0) {
        slant_path(cr, x, y, w * frac, h, h * 0.6);
        cairo_pattern_t *p = neon_h(x, x + w, 1);
        cairo_set_source(cr, p);
        cairo_fill(cr);
        cairo_pattern_destroy(p);
    }
}
void vui_heading(cairo_t *cr, const char *s, double x, double y) {
    text(cr, s, "DejaVu Sans Bold Oblique 22px", x, y, 0, 0.93, 0.93, 1, 1, 0);
}
void vui_text(cairo_t *cr, const char *s, double x, double y, double maxw, double alpha) {
    text(cr, s, "DejaVu Sans 13px", x, y, maxw, 1, 1, 1, alpha, 0);
}
void vui_wrap(cairo_t *cr, const char *s, double x, double y, double w, int lines, double alpha) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("DejaVu Sans 13px");
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, s, -1);
    pango_layout_set_width(l, (int)(w * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(l, -lines);
    cairo_set_source_rgba(cr, 1, 1, 1, alpha);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(fd);
    g_object_unref(l);
}
