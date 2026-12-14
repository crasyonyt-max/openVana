/* openVana 27 desktop — vanawm
 * A Wayland compositor (built on wlroots) that is the whole openVana 27 desktop shell:
 * window manager with angular synthwave window frames, taskbar with the striped "27" start
 * button, start menu, wallpaper and clock.
 *
 * Keys:  Super            start menu          Super+Enter   terminal
 *        Super+Q / Alt+F4 close window        Alt+Tab       next window
 *        Super+Up         maximise            Super+Down    minimise
 *        Super+L          lock screen         Super+A       quick settings
 *        Super+Left/Right window to the left / right half (or drag it to a screen edge)
 *        Super+E          Files               Print / Shift+Print  screenshot (screen / area)
 *        Ctrl+Alt+F1..F6  switch console      Ctrl+Alt+Backspace  log out
 *
 * "vanawm --greeter" is the login screen (started as root by vana-login): it shows only the
 * lock screen with a user picker and prints the name of the user who logged in.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <drm_fourcc.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <libinput.h>
#include <xkbcommon/xkbcommon.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/util/log.h>
#include "vanawm.h"
#include "gfx.h"

#define TERMINAL "foot"

/* ---------- Cairo-backed wlroots buffers (for everything the shell draws itself) ---------- */
struct cbuf { struct wlr_buffer base; cairo_surface_t *surf; };

static void cbuf_destroy(struct wlr_buffer *b) {
    struct cbuf *c = wl_container_of(b, c, base);
    cairo_surface_destroy(c->surf);
    free(c);
}
static bool cbuf_begin(struct wlr_buffer *b, uint32_t flags, void **data, uint32_t *fmt, size_t *stride) {
    struct cbuf *c = wl_container_of(b, c, base);
    *data = cairo_image_surface_get_data(c->surf);
    *fmt = DRM_FORMAT_ARGB8888;
    *stride = cairo_image_surface_get_stride(c->surf);
    return true;
}
static void cbuf_end(struct wlr_buffer *b) { (void)b; }
static const struct wlr_buffer_impl cbuf_impl = {
    .destroy = cbuf_destroy, .begin_data_ptr_access = cbuf_begin, .end_data_ptr_access = cbuf_end,
};

struct cbuf *cbuf_new(int w, int h, cairo_t **cr) {
    struct cbuf *c = calloc(1, sizeof *c);
    wlr_buffer_init(&c->base, &cbuf_impl, w, h);
    c->surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    *cr = cairo_create(c->surf);
    return c;
}
/* hand a finished drawing to a scene buffer node (creating the node if needed) */
struct wlr_scene_buffer *cbuf_show(struct cbuf *c, cairo_t *cr, struct wlr_scene_buffer *node,
                                          struct wlr_scene_tree *parent) {
    cairo_destroy(cr);
    cairo_surface_flush(c->surf);
    if (node) wlr_scene_buffer_set_buffer(node, &c->base);
    else node = wlr_scene_buffer_create(parent, &c->base);
    wlr_buffer_drop(&c->base);
    return node;
}

void spawn(const char *cmd) {
    if (fork() == 0) {
        setsid();
        signal(SIGCHLD, SIG_DFL);                 /* vanawm ignores it; children must not inherit that */
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execl("/bin/sh", "/bin/sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

/* ---------- outputs, wallpaper, taskbar ---------- */
struct vw_output *output_at(struct vw_server *s, double x, double y) {
    struct wlr_output *wo = wlr_output_layout_output_at(s->layout, x, y);
    struct vw_output *o;
    wl_list_for_each(o, &s->outputs, link) if (o->wlr_output == wo) return o;
    return wl_list_empty(&s->outputs) ? NULL : wl_container_of(s->outputs.next, o, link);
}
static struct wlr_box work_area(struct vw_output *o) {
    struct wlr_box b = o->box;
    b.height -= TASKBAR_H;
    return b;
}

static void redraw_taskbar(struct vw_output *o) {
    cairo_t *cr;
    struct cbuf *c = cbuf_new(o->box.width, TASKBAR_H, &cr);
    draw_taskbar(cr, o, o->server);
    o->taskbar = cbuf_show(c, cr, o->taskbar, o->server->layer_shell);
    wlr_scene_node_set_position(&o->taskbar->node, o->box.x, o->box.y + o->box.height - TASKBAR_H);
}
void redraw_taskbars(struct vw_server *s) {
    struct vw_output *o;
    wl_list_for_each(o, &s->outputs, link) redraw_taskbar(o);
}
static void output_redraw_all(struct vw_output *o) {
    wlr_output_layout_get_box(o->server->layout, o->wlr_output, &o->box);
    if (o->box.width <= 0) return;
    cairo_t *cr;
    struct cbuf *c = cbuf_new(o->box.width, o->box.height, &cr);
    draw_wallpaper(cr, o->box.width, o->box.height);
    o->wallpaper = cbuf_show(c, cr, o->wallpaper, o->server->layer_bg);
    wlr_scene_node_set_position(&o->wallpaper->node, o->box.x, o->box.y);
    redraw_taskbar(o);
    if (!o->server->lock.greeter) desk_refresh(o->server);
    if (o->lockbg) { cairo_surface_destroy(o->lockbg); o->lockbg = NULL; }
    lock_redraw(o->server);
    notif_relayout(o->server);
}

static int clock_tick(void *data) {
    struct vw_server *s = data;
    redraw_taskbars(s);
    lock_redraw(s);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    wl_event_source_timer_update(s->clock, (60 - tm.tm_sec) * 1000 + 50);
    return 0;
}

static void output_frame(struct wl_listener *l, void *d) {
    struct vw_output *o = wl_container_of(l, o, frame);
    struct wlr_scene_output *so = wlr_scene_get_scene_output(o->server->scene, o->wlr_output);
    wlr_scene_output_commit(so, NULL);
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    wlr_scene_output_send_frame_done(so, &now);
}
static void output_request_state(struct wl_listener *l, void *d) {
    struct vw_output *o = wl_container_of(l, o, request_state);
    const struct wlr_output_event_request_state *ev = d;
    wlr_output_commit_state(o->wlr_output, ev->state);
    output_redraw_all(o);
}
static void output_destroy(struct wl_listener *l, void *d) {
    struct vw_output *o = wl_container_of(l, o, destroy);
    wl_list_remove(&o->frame.link);
    wl_list_remove(&o->request_state.link);
    wl_list_remove(&o->destroy.link);
    wl_list_remove(&o->link);
    if (o->wallpaper) wlr_scene_node_destroy(&o->wallpaper->node);
    if (o->taskbar) wlr_scene_node_destroy(&o->taskbar->node);
    if (o->deskbuf) wlr_scene_node_destroy(&o->deskbuf->node);
    if (o->lockbuf) wlr_scene_node_destroy(&o->lockbuf->node);
    if (o->lockbg) cairo_surface_destroy(o->lockbg);
    free(o);
}
static void new_output(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, new_output);
    struct wlr_output *wo = d;
    wlr_output_init_render(wo, s->allocator, s->renderer);
    struct wlr_output_state st;
    wlr_output_state_init(&st);
    wlr_output_state_set_enabled(&st, true);
    struct wlr_output_mode *mode = wlr_output_preferred_mode(wo);
    if (mode) wlr_output_state_set_mode(&st, mode);
    wlr_output_commit_state(wo, &st);
    wlr_output_state_finish(&st);

    struct vw_output *o = calloc(1, sizeof *o);
    o->server = s;
    o->wlr_output = wo;
    o->frame.notify = output_frame;
    wl_signal_add(&wo->events.frame, &o->frame);
    o->request_state.notify = output_request_state;
    wl_signal_add(&wo->events.request_state, &o->request_state);
    o->destroy.notify = output_destroy;
    wl_signal_add(&wo->events.destroy, &o->destroy);
    wl_list_insert(s->outputs.prev, &o->link);

    struct wlr_output_layout_output *lo = wlr_output_layout_add_auto(s->layout, wo);
    struct wlr_scene_output *so = wlr_scene_output_create(s->scene, wo);
    wlr_scene_output_layout_add_output(s->scene_layout, lo, so);
    output_redraw_all(o);
}

/* ---------- views (application windows) ---------- */
static bool ssd(struct vw_view *v) { return v->decoration != NULL; }
static int bw(struct vw_view *v) { return ssd(v) ? BORDER : 0; }
static int th(struct vw_view *v) { return ssd(v) ? TITLE_H : 0; }
static struct wlr_box *geo(struct vw_view *v) { return &v->xdg->base->geometry; }
static int frame_w(struct vw_view *v) { return geo(v)->width + 2 * bw(v); }
static int frame_h(struct vw_view *v) { return geo(v)->height + th(v) + bw(v); }

static const char *view_title(struct vw_view *v) {
    if (v->xdg->title && *v->xdg->title) return v->xdg->title;
    return v->xdg->app_id ? v->xdg->app_id : "Window";
}

static void view_draw_frame(struct vw_view *v) {
    wlr_scene_node_set_position(&v->surface_tree->node, bw(v) - geo(v)->x, th(v) - geo(v)->y);
    v->cw = geo(v)->width;
    v->ch = geo(v)->height;
    if (!ssd(v)) {
        if (v->deco) wlr_scene_node_set_enabled(&v->deco->node, false);
        return;
    }
    int fw = frame_w(v), fh = frame_h(v);
    if (fw <= 0 || fh <= 0) return;
    cairo_t *cr;
    struct cbuf *c = cbuf_new(fw + 2 * DECO_MARGIN, fh + 2 * DECO_MARGIN, &cr);
    draw_frame(cr, fw, fh, view_title(v), v == v->server->focused, v->hover_btn);
    bool fresh = v->deco == NULL;
    v->deco = cbuf_show(c, cr, v->deco, v->tree);
    if (fresh) {
        v->deco_tag = (struct vw_tag){ TAG_DECO, v };
        v->deco->node.data = &v->deco_tag;
        wlr_scene_node_lower_to_bottom(&v->deco->node);
    }
    wlr_scene_node_set_enabled(&v->deco->node, true);
    wlr_scene_node_set_position(&v->deco->node, -DECO_MARGIN, -DECO_MARGIN);
}

static void view_move(struct vw_view *v, int x, int y) {
    v->x = x;
    v->y = y;
    wlr_scene_node_set_position(&v->tree->node, x, y);
}

static struct vw_view *top_visible(struct vw_server *s, struct vw_view *skip) {
    struct vw_view *v;
    wl_list_for_each(v, &s->views, link) if (v != skip && v->mapped && !v->minimized) return v;
    return NULL;
}

static void focus_view(struct vw_server *s, struct vw_view *v) {
    struct vw_view *prev = s->focused;
    if (v && v->minimized) {
        v->minimized = false;
        wlr_scene_node_set_enabled(&v->tree->node, true);
    }
    s->focused = v;
    if (prev && prev != v) {
        wlr_xdg_toplevel_set_activated(prev->xdg, false);
        if (prev->mapped) view_draw_frame(prev);
    }
    if (!v) {
        wlr_seat_keyboard_notify_clear_focus(s->seat);
        redraw_taskbars(s);
        return;
    }
    wlr_scene_node_raise_to_top(&v->tree->node);
    wl_list_remove(&v->link);
    wl_list_insert(&s->views, &v->link);
    wlr_xdg_toplevel_set_activated(v->xdg, true);
    view_draw_frame(v);
    struct wlr_keyboard *kb = wlr_seat_get_keyboard(s->seat);
    if (kb) wlr_seat_keyboard_notify_enter(s->seat, v->xdg->base->surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
    redraw_taskbars(s);
}

static void view_minimize(struct vw_view *v) {
    struct vw_server *s = v->server;
    v->minimized = true;
    wlr_scene_node_set_enabled(&v->tree->node, false);
    if (s->focused == v) focus_view(s, top_visible(s, v));
    else redraw_taskbars(s);
}

/* tile: 0 maximise, -1 left half, 1 right half of the screen the window is on */
static void view_tile(struct vw_view *v, int tile, struct vw_output *o) {
    if (!v->xdg->base->initialized || !o) return;
    if (!v->maximized) v->saved = (struct wlr_box){ v->x, v->y, geo(v)->width, geo(v)->height };
    struct wlr_box a = work_area(o);
    if (tile) { a.width /= 2; if (tile > 0) a.x += a.width; }
    v->maximized = true;
    v->tile = tile;
    wlr_xdg_toplevel_set_maximized(v->xdg, tile == 0);
    if (v->xdg->base->client->shell->version >= 2)
        wlr_xdg_toplevel_set_tiled(v->xdg, tile ? (WLR_EDGE_TOP | WLR_EDGE_BOTTOM | (tile < 0 ? WLR_EDGE_LEFT : WLR_EDGE_RIGHT)) : 0);
    wlr_xdg_toplevel_set_size(v->xdg, a.width - 2 * bw(v), a.height - th(v) - bw(v));
    view_move(v, a.x, a.y);
}
static void view_toggle_maximize(struct vw_view *v) {
    if (!v->xdg->base->initialized) return;
    if (v->maximized && v->tile) {                       /* half screen → full screen */
        view_tile(v, 0, output_at(v->server, v->x + frame_w(v) / 2.0, v->y + frame_h(v) / 2.0));
        return;
    }
    if (v->maximized) {
        v->maximized = false;
        v->tile = 0;
        if (v->xdg->base->client->shell->version >= 2) wlr_xdg_toplevel_set_tiled(v->xdg, 0);
        wlr_xdg_toplevel_set_maximized(v->xdg, false);
        wlr_xdg_toplevel_set_size(v->xdg, v->saved.width, v->saved.height);
        view_move(v, v->saved.x, v->saved.y);
    } else {
        struct vw_output *o = output_at(v->server, v->x + frame_w(v) / 2.0, v->y + frame_h(v) / 2.0);
        if (!o) return;
        struct wlr_box a = work_area(o);
        v->saved = (struct wlr_box){ v->x, v->y, geo(v)->width, geo(v)->height };
        v->maximized = true;
        wlr_xdg_toplevel_set_maximized(v->xdg, true);
        wlr_xdg_toplevel_set_size(v->xdg, a.width - 2 * bw(v), a.height - th(v) - bw(v));
        view_move(v, a.x, a.y);
    }
}

static void view_map(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, map);
    struct vw_server *s = v->server;
    v->mapped = true;
    wl_list_insert(&s->views, &v->link);
    if (!v->placed) {                   /* centre new windows on the output under the cursor, cascaded */
        struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
        if (o) {
            struct wlr_box a = work_area(o);
            static int cascade;
            cascade = (cascade + 1) % 6;
            int x = a.x + (a.width - frame_w(v)) / 2 + cascade * 28 - 70;
            int y = a.y + (a.height - frame_h(v)) / 2 + cascade * 28 - 70;
            if (x < a.x) x = a.x;
            if (y < a.y) y = a.y;
            view_move(v, x, y);
        }
        v->placed = true;
    }
    focus_view(s, v);
}

static void view_unmap(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, unmap);
    struct vw_server *s = v->server;
    v->mapped = false;
    if (s->grabbed == v) { s->mode = CUR_PASS; s->grabbed = NULL; }
    if (s->hover_view == v) s->hover_view = NULL;
    wl_list_remove(&v->link);
    if (s->focused == v) {
        s->focused = NULL;
        focus_view(s, top_visible(s, v));
    } else {
        redraw_taskbars(s);
    }
}

static void view_commit(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, commit);
    if (v->xdg->base->initial_commit) {
        if (v->decoration)
            wlr_xdg_toplevel_decoration_v1_set_mode(v->decoration, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        wlr_xdg_toplevel_set_size(v->xdg, 0, 0);
        return;
    }
    if (geo(v)->width != v->cw || geo(v)->height != v->ch) view_draw_frame(v);
}

static void view_set_title(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, set_title);
    if (!v->mapped) return;
    view_draw_frame(v);
    redraw_taskbars(v->server);
}

static void begin_grab(struct vw_view *v, enum vw_cursor_mode mode, uint32_t edges) {
    struct vw_server *s = v->server;
    if (v->maximized && mode == CUR_MOVE) {     /* dragging a maximised window restores it under the cursor */
        double rel = (s->cursor->x - v->x) / (double)frame_w(v);
        v->tile = 0;
        view_toggle_maximize(v);
        view_move(v, s->cursor->x - rel * (v->saved.width + 2 * bw(v)), v->y);
    }
    s->grabbed = v;
    s->mode = mode;
    if (mode == CUR_MOVE) {
        s->grab_x = s->cursor->x - v->x;
        s->grab_y = s->cursor->y - v->y;
    } else {
        s->grab_x = s->cursor->x;
        s->grab_y = s->cursor->y;
        s->grab_box = (struct wlr_box){ v->x, v->y, frame_w(v), frame_h(v) };
        s->resize_edges = edges;
    }
}

static void view_request_move(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, request_move);
    begin_grab(v, CUR_MOVE, 0);
}
static void view_request_resize(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, request_resize);
    struct wlr_xdg_toplevel_resize_event *ev = d;
    begin_grab(v, CUR_RESIZE, ev->edges);
}
static void view_request_maximize(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, request_maximize);
    if (!v->xdg->base->initialized) return;
    if (v->xdg->requested.maximized != v->maximized) view_toggle_maximize(v);
    else wlr_xdg_surface_schedule_configure(v->xdg->base);
}
static void view_request_fullscreen(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, request_fullscreen);
    if (v->xdg->base->initialized) wlr_xdg_surface_schedule_configure(v->xdg->base);
}
static void view_request_minimize(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, request_minimize);
    if (v->mapped) view_minimize(v);
}

static void view_destroy(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, destroy);
    wl_list_remove(&v->map.link);
    wl_list_remove(&v->unmap.link);
    wl_list_remove(&v->commit.link);
    wl_list_remove(&v->destroy.link);
    wl_list_remove(&v->request_move.link);
    wl_list_remove(&v->request_resize.link);
    wl_list_remove(&v->request_maximize.link);
    wl_list_remove(&v->request_fullscreen.link);
    wl_list_remove(&v->request_minimize.link);
    wl_list_remove(&v->set_title.link);
    if (v->decoration) {
        wl_list_remove(&v->deco_request_mode.link);
        wl_list_remove(&v->deco_destroy.link);
    }
    wlr_scene_node_destroy(&v->tree->node);
    free(v);
}

static void new_toplevel(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, new_toplevel);
    struct wlr_xdg_toplevel *xdg = d;
    struct vw_view *v = calloc(1, sizeof *v);
    v->server = s;
    v->xdg = xdg;
    v->hover_btn = -1;
    v->tree = wlr_scene_tree_create(s->layer_win);
    v->tag = (struct vw_tag){ TAG_VIEW, v };
    v->tree->node.data = &v->tag;
    v->surface_tree = wlr_scene_xdg_surface_create(v->tree, xdg->base);
    xdg->base->data = v;
#define L(sig, fn) v->fn.notify = view_##fn; wl_signal_add(&(sig), &v->fn)
    L(xdg->base->surface->events.map, map);
    L(xdg->base->surface->events.unmap, unmap);
    L(xdg->base->surface->events.commit, commit);
    L(xdg->events.destroy, destroy);
    L(xdg->events.request_move, request_move);
    L(xdg->events.request_resize, request_resize);
    L(xdg->events.request_maximize, request_maximize);
    L(xdg->events.request_fullscreen, request_fullscreen);
    L(xdg->events.request_minimize, request_minimize);
    L(xdg->events.set_title, set_title);
#undef L
}

static void new_popup(struct wl_listener *l, void *d) {
    struct wlr_xdg_popup *popup = d;
    struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(popup->parent);
    if (!parent) return;
    struct wlr_scene_tree *ptree = parent->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL
        ? ((struct vw_view *)parent->data)->surface_tree : parent->data;
    popup->base->data = wlr_scene_xdg_surface_create(ptree, popup->base);
}

/* server-side decorations: openVana 27 draws the frame for every app that lets it */
static void deco_request_mode(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, deco_request_mode);
    if (v->xdg->base->initialized)
        wlr_xdg_toplevel_decoration_v1_set_mode(v->decoration, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}
static void deco_destroy(struct wl_listener *l, void *d) {
    struct vw_view *v = wl_container_of(l, v, deco_destroy);
    wl_list_remove(&v->deco_request_mode.link);
    wl_list_remove(&v->deco_destroy.link);
    v->decoration = NULL;
    if (v->mapped) view_draw_frame(v);
}
static void new_deco(struct wl_listener *l, void *d) {
    struct wlr_xdg_toplevel_decoration_v1 *deco = d;
    struct vw_view *v = deco->toplevel->base->data;
    v->decoration = deco;
    v->deco_request_mode.notify = deco_request_mode;
    wl_signal_add(&deco->events.request_mode, &v->deco_request_mode);
    v->deco_destroy.notify = deco_destroy;
    wl_signal_add(&deco->events.destroy, &v->deco_destroy);
    if (v->xdg->base->initialized)
        wlr_xdg_toplevel_decoration_v1_set_mode(deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

/* ---------- start menu ---------- */
static int app_cmp(const void *a, const void *b) {
    return strcasecmp(((const struct vw_app *)a)->name, ((const struct vw_app *)b)->name);
}
static bool in_path(const char *prog) {
    if (strchr(prog, '/')) return access(prog, X_OK) == 0;
    char path[256];
    const char *dirs[] = { "/usr/local/bin", "/usr/bin", "/usr/sbin" };
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", dirs[i], prog);
        if (access(path, X_OK) == 0) return true;
    }
    return false;
}
static void load_apps(struct vw_menu *m) {
    m->napps = 0;
    DIR *dir = opendir("/usr/share/applications");
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) && m->napps < MAX_APPS) {
        size_t n = strlen(e->d_name);
        if (n < 9 || strcmp(e->d_name + n - 8, ".desktop")) continue;
        char path[512];
        snprintf(path, sizeof path, "/usr/share/applications/%s", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        char line[512], name[64] = "", exec[256] = "", tryexec[128] = "", icon[96] = "";
        bool in_entry = false, hidden = false, app = false, term = false;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] == '[') { in_entry = !strcmp(line, "[Desktop Entry]"); continue; }
            if (!in_entry) continue;
            if (!strncmp(line, "Name=", 5) && !*name) snprintf(name, sizeof name, "%s", line + 5);
            else if (!strncmp(line, "Exec=", 5)) snprintf(exec, sizeof exec, "%s", line + 5);
            else if (!strcmp(line, "NoDisplay=true") || !strcmp(line, "Hidden=true")) hidden = true;
            else if (!strcmp(line, "Type=Application")) app = true;
            else if (!strcmp(line, "Terminal=true")) term = true;
            else if (!strncmp(line, "Icon=", 5)) snprintf(icon, sizeof icon, "%s", line + 5);
            else if (!strncmp(line, "TryExec=", 8)) snprintf(tryexec, sizeof tryexec, "%s", line + 8);
        }
        fclose(f);
        if (!app || hidden || !*name || !*exec || (*tryexec && !in_path(tryexec))) continue;
        char *p;                                        /* drop %U, %f, ... field codes */
        while ((p = strchr(exec, '%'))) memmove(p, p[1] ? p + 2 : p + 1, strlen(p) - 1);
        struct vw_app *a = &m->apps[m->napps++];
        snprintf(a->name, sizeof a->name, "%s", name);
        snprintf(a->icon, sizeof a->icon, "%s", icon);
        if (term) snprintf(a->exec, sizeof a->exec, TERMINAL " -e %s", exec);   /* console apps open in the terminal */
        else snprintf(a->exec, sizeof a->exec, "%s", exec);
    }
    closedir(dir);
    qsort(m->apps, m->napps, sizeof m->apps[0], app_cmp);
}

static void menu_filter(struct vw_menu *m) {
    m->nvis = 0;
    for (int i = 0; i < m->napps; i++)
        if (!m->q[0] || strcasestr(m->apps[i].name, m->q) || strcasestr(m->apps[i].exec, m->q)) m->vis[m->nvis++] = i;
    /* names that start with the search text first */
    if (m->q[0]) {
        int k = 0;
        for (int i = 0; i < m->nvis; i++)
            if (!strncasecmp(m->apps[m->vis[i]].name, m->q, strlen(m->q))) {
                int t = m->vis[i];
                memmove(&m->vis[k + 1], &m->vis[k], (i - k) * sizeof m->vis[0]);
                m->vis[k++] = t;
            }
    }
    m->hover = m->q[0] && m->nvis ? 0 : -1;
}
static void menu_redraw(struct vw_server *s) {
    struct vw_menu *m = &s->menu;
    cairo_t *cr;
    struct cbuf *c = cbuf_new(m->box.width, m->box.height, &cr);
    draw_menu(cr, m);
    m->buf = cbuf_show(c, cr, m->buf, s->layer_menu);
    wlr_scene_node_set_position(&m->buf->node, m->box.x, m->box.y);
    wlr_scene_node_set_enabled(&m->buf->node, true);
}
void menu_close(struct vw_server *s) {
    if (!s->menu.open) return;
    s->menu.open = false;
    if (s->menu.buf) wlr_scene_node_set_enabled(&s->menu.buf->node, false);
    redraw_taskbars(s);
}
static void menu_open(struct vw_server *s) {
    struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
    if (!o) return;
    qs_close(s);
    struct vw_menu *m = &s->menu;
    load_apps(m);
    m->q[0] = 0;
    menu_filter(m);
    int maxrows = (o->box.height - TASKBAR_H - MENU_HEAD - MENU_FOOT - 60) / MENU_ROW;
    if (maxrows > 12) maxrows = 12;
    m->rows = m->napps < maxrows ? m->napps : maxrows;
    int rows = m->rows ? m->rows : 1;
    m->box = (struct wlr_box){ o->box.x + 6, 0, MENU_W, MENU_HEAD + rows * MENU_ROW + 30 + MENU_FOOT };
    m->box.y = o->box.y + o->box.height - TASKBAR_H - m->box.height - 6;
    m->hover = -1;
    m->open = true;
    menu_redraw(s);
    redraw_taskbars(s);
}
static void menu_toggle(struct vw_server *s) { if (s->menu.open) menu_close(s); else menu_open(s); }

static int menu_hit(struct vw_menu *m, double lx, double ly) {
    int shown = m->nvis < m->rows ? m->nvis : m->rows;
    if (ly >= MENU_HEAD && ly < MENU_HEAD + shown * MENU_ROW) return (int)((ly - MENU_HEAD) / MENU_ROW);
    double py = m->box.height - MENU_FOOT, bwid = (m->box.width - 48) / 3.0;
    if (ly >= py + 12 && ly <= m->box.height - 18 && lx >= 16) {
        int i = (int)((lx - 16) / (bwid + 8));
        if (i >= 0 && i < 3) return -10 - i;
    }
    return -1;
}
static void menu_activate(struct vw_server *s, int hit) {
    if (hit >= 0 && hit < s->menu.nvis) spawn(s->menu.apps[s->menu.vis[hit]].exec);
    else if (hit == -10) wl_display_terminate(s->display);
    else if (hit == -11) spawn("systemctl reboot");
    else if (hit == -12) spawn("systemctl poweroff");
    else return;
    menu_close(s);
}

/* ---------- pointer ---------- */
enum { HIT_NONE = -1, HIT_MIN = 0, HIT_MAX = 1, HIT_CLOSE = 2, HIT_TITLE = 3, HIT_EDGE = 4 };
static int deco_hit(struct vw_view *v, double lx, double ly, uint32_t *edges) {
    int fw = frame_w(v), fh = frame_h(v);
    *edges = 0;
    if (lx < BORDER) *edges |= WLR_EDGE_LEFT;
    if (lx >= fw - BORDER) *edges |= WLR_EDGE_RIGHT;
    if (ly < 2) *edges |= WLR_EDGE_TOP;
    if (ly >= fh - BORDER) *edges |= WLR_EDGE_BOTTOM;
    if (*edges) return HIT_EDGE;
    if (ly < TITLE_H) {
        for (int i = 0; i < 3; i++) {
            double bx = fw - BORDER - (3 - i) * 44;
            if (lx >= bx && lx < bx + 42 && ly >= BORDER + 4) return i;
        }
        return HIT_TITLE;
    }
    return HIT_NONE;
}

static struct wlr_scene_node *win_node_at(struct vw_server *s, double *sx, double *sy) {
    return wlr_scene_node_at(&s->layer_win->node, s->cursor->x, s->cursor->y, sx, sy);
}
static struct vw_view *node_view(struct wlr_scene_node *n, enum vw_tag_kind *kind) {
    if (n && n->data) { struct vw_tag *t = n->data; *kind = t->kind; return t->view; }
    for (struct wlr_scene_tree *t = n ? n->parent : NULL; t; t = t->node.parent)
        if (t->node.data) { struct vw_tag *tg = t->node.data; *kind = TAG_VIEW; return tg->view; }
    return NULL;
}
static bool in_taskbar(struct vw_server *s, struct vw_output **out) {
    struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
    *out = o;
    return o && s->cursor->y >= o->box.y + o->box.height - TASKBAR_H;
}

static void set_hover_btn(struct vw_server *s, struct vw_view *v, int btn) {
    if (s->hover_view && (s->hover_view != v || s->hover_view->hover_btn != btn)) {
        struct vw_view *old = s->hover_view;
        old->hover_btn = -1;
        s->hover_view = NULL;
        view_draw_frame(old);
    }
    if (v && btn >= 0 && v->hover_btn != btn) {
        v->hover_btn = btn;
        s->hover_view = v;
        view_draw_frame(v);
    }
}

/* lock the screen after some minutes without input: ~/.config/openvana/idle-lock (minutes, 0 = never; default 10) */
static int idle_check(void *data) {
    struct vw_server *s = data;
    wl_event_source_timer_update(s->idle, 30000);
    if (s->lock.on) return 0;
    int min = 10;
    char path[512];
    snprintf(path, sizeof path, "%s/.config/openvana/idle-lock", getenv("HOME") ? getenv("HOME") : "/root");
    FILE *f = fopen(path, "r");
    if (f) { if (fscanf(f, "%d", &min) != 1) min = 10; fclose(f); }
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (min > 0 && now.tv_sec - s->last_input.tv_sec >= min * 60) lock_screen(s);
    return 0;
}
static void input_seen(struct vw_server *s) {
    clock_gettime(CLOCK_MONOTONIC, &s->last_input);
}

static void process_motion(struct vw_server *s, uint32_t time) {
    input_seen(s);
    if (s->shot_select) { wlr_seat_pointer_clear_focus(s->seat); shot_motion(s); return; }
    wlr_scene_node_set_position(&s->layer_drag->node, s->cursor->x, s->cursor->y);
    if (s->mode == CUR_MOVE) {
        view_move(s->grabbed, s->cursor->x - s->grab_x, s->cursor->y - s->grab_y);
        /* near a screen edge: show where the window will snap to */
        struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
        int snap = 0;
        if (o) {
            double lx = s->cursor->x - o->box.x, ly = s->cursor->y - o->box.y;
            if (ly <= 3) snap = 2;
            else if (lx <= 3) snap = -1;
            else if (lx >= o->box.width - 4) snap = 1;
        }
        if (snap != s->snap) {
            s->snap = snap;
            if (snap && o) {
                struct wlr_box a = work_area(o);
                if (snap != 2) { a.width /= 2; if (snap > 0) a.x += a.width; }
                float col[4] = { 0.25f * 0.3f, 0.84f * 0.3f, 1.0f * 0.3f, 0.3f };
                if (!s->snap_preview) s->snap_preview = wlr_scene_rect_create(s->layer_menu, a.width, a.height, col);
                wlr_scene_rect_set_size(s->snap_preview, a.width - 16, a.height - 16);
                wlr_scene_node_set_position(&s->snap_preview->node, a.x + 8, a.y + 8);
                wlr_scene_node_set_enabled(&s->snap_preview->node, true);
            } else if (s->snap_preview) wlr_scene_node_set_enabled(&s->snap_preview->node, false);
        }
        return;
    }
    if (s->mode == CUR_RESIZE) {
        struct vw_view *v = s->grabbed;
        struct wlr_box b = s->grab_box;
        int dx = s->cursor->x - s->grab_x, dy = s->cursor->y - s->grab_y;
        int minw = 200, minh = TITLE_H + 80;
        if (s->resize_edges & WLR_EDGE_LEFT) { if (b.width - dx < minw) dx = b.width - minw; b.x += dx; b.width -= dx; }
        if (s->resize_edges & WLR_EDGE_RIGHT) b.width = b.width + dx < minw ? minw : b.width + dx;
        if (s->resize_edges & WLR_EDGE_TOP) { if (b.height - dy < minh) dy = b.height - minh; b.y += dy; b.height -= dy; }
        if (s->resize_edges & WLR_EDGE_BOTTOM) b.height = b.height + dy < minh ? minh : b.height + dy;
        view_move(v, b.x, b.y);
        wlr_xdg_toplevel_set_size(v->xdg, b.width - 2 * bw(v), b.height - th(v) - bw(v));
        return;
    }

    if (s->lock.on) {
        wlr_seat_pointer_clear_focus(s->seat);
        wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
        lock_motion(s, s->cursor->x, s->cursor->y);
        return;
    }
    if (qs_motion(s)) {
        wlr_seat_pointer_clear_focus(s->seat);
        wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
        return;
    }

    /* start menu */
    if (s->menu.open && wlr_box_contains_point(&s->menu.box, s->cursor->x, s->cursor->y)) {
        int h = menu_hit(&s->menu, s->cursor->x - s->menu.box.x, s->cursor->y - s->menu.box.y);
        if (h != s->menu.hover) { s->menu.hover = h; menu_redraw(s); }
        wlr_seat_pointer_clear_focus(s->seat);
        wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
        return;
    }
    if (s->menu.open && s->menu.hover != -1) { s->menu.hover = -1; menu_redraw(s); }

    /* taskbar */
    struct vw_output *o;
    bool tb = in_taskbar(s, &o);
    bool hs = tb && wlr_box_contains_point(&o->start_btn, s->cursor->x - o->box.x,
                                           s->cursor->y - (o->box.y + o->box.height - TASKBAR_H));
    if (hs != s->hover_start) { s->hover_start = hs; redraw_taskbars(s); }
    if (tb) {
        set_hover_btn(s, NULL, -1);
        wlr_seat_pointer_clear_focus(s->seat);
        wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
        return;
    }

    /* windows */
    double sx, sy;
    struct wlr_scene_node *n = win_node_at(s, &sx, &sy);
    enum vw_tag_kind kind = 0;
    struct vw_view *v = node_view(n, &kind);
    if (v && kind == TAG_DECO) {
        uint32_t edges;
        int hit = deco_hit(v, s->cursor->x - v->x, s->cursor->y - v->y, &edges);
        set_hover_btn(s, v, hit <= HIT_CLOSE ? hit : -1);
        wlr_seat_pointer_clear_focus(s->seat);
        wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, hit == HIT_EDGE ? wlr_xcursor_get_resize_name(edges) : "default");
        return;
    }
    set_hover_btn(s, NULL, -1);
    if (n && n->type == WLR_SCENE_NODE_BUFFER) {
        struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(n));
        if (ss) {
            wlr_seat_pointer_notify_enter(s->seat, ss->surface, sx, sy);
            wlr_seat_pointer_notify_motion(s->seat, time, sx, sy);
            return;
        }
    }
    wlr_seat_pointer_clear_focus(s->seat);
    wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
}

static void cursor_motion(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, cursor_motion);
    struct wlr_pointer_motion_event *e = d;
    wlr_cursor_move(s->cursor, &e->pointer->base, e->delta_x, e->delta_y);
    process_motion(s, e->time_msec);
}
static void cursor_motion_abs(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, cursor_motion_abs);
    struct wlr_pointer_motion_absolute_event *e = d;
    wlr_cursor_warp_absolute(s->cursor, &e->pointer->base, e->x, e->y);
    process_motion(s, e->time_msec);
}

static void cursor_button(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, cursor_button);
    struct wlr_pointer_button_event *e = d;
    bool pressed = e->state == WL_POINTER_BUTTON_STATE_PRESSED;
    input_seen(s);
    if (s->lock.on) {
        if (pressed) lock_click(s, s->cursor->x, s->cursor->y);
        return;
    }
    if (qs_button(s, pressed)) return;
    if (pressed && notif_button(s)) return;
    if (!pressed && shot_release(s)) return;
    if (pressed && s->shot_select) { shot_press(s); return; }
    if (!pressed) {
        if (s->mode == CUR_MOVE && s->snap && s->grabbed) {   /* dropped at a screen edge: snap */
            view_tile(s->grabbed, s->snap == 2 ? 0 : s->snap, output_at(s, s->cursor->x, s->cursor->y));
        }
        if (s->snap_preview) wlr_scene_node_set_enabled(&s->snap_preview->node, false);
        s->snap = 0;
        if (s->mode != CUR_PASS) { s->mode = CUR_PASS; s->grabbed = NULL; return; }
        wlr_seat_pointer_notify_button(s->seat, e->time_msec, e->button, e->state);
        return;
    }
    /* quick settings: a click outside closes it (a click on the clock area toggles it below) */
    struct vw_output *qo;
    bool on_qs = in_taskbar(s, &qo) &&
        wlr_box_contains_point(&qo->qs_btn, s->cursor->x - qo->box.x, s->cursor->y - (qo->box.y + qo->box.height - TASKBAR_H));
    if (s->qs.open) { qs_close(s); if (on_qs) return; }
    if (on_qs) { qs_toggle(s); return; }
    /* start menu: click inside runs the entry, click outside closes it */
    if (s->menu.open) {
        if (wlr_box_contains_point(&s->menu.box, s->cursor->x, s->cursor->y)) {
            menu_activate(s, menu_hit(&s->menu, s->cursor->x - s->menu.box.x, s->cursor->y - s->menu.box.y));
            return;
        }
        struct vw_output *o;
        bool on_start = in_taskbar(s, &o) && s->hover_start;
        menu_close(s);
        if (on_start) return;
    }
    struct vw_output *o;
    if (in_taskbar(s, &o)) {
        double lx = s->cursor->x - o->box.x;
        if (s->hover_start) { menu_toggle(s); return; }
        for (int i = 0; i < o->ntask; i++) {
            if (lx >= o->task[i].box.x && lx < o->task[i].box.x + o->task[i].box.width) {
                struct vw_view *v = o->task[i].view;
                if (v == s->focused && !v->minimized) view_minimize(v);
                else focus_view(s, v);
                return;
            }
        }
        return;
    }
    double sx, sy;
    struct wlr_scene_node *n = win_node_at(s, &sx, &sy);
    enum vw_tag_kind kind = 0;
    struct vw_view *v = node_view(n, &kind);
    if (!v) { desk_button(s, e->button, e->time_msec); return; }
    if (s->desk_sel >= 0) { s->desk_sel = -1; desk_refresh(s); }
    if (v != s->focused) focus_view(s, v);
    if (kind == TAG_DECO) {
        uint32_t edges;
        switch (deco_hit(v, s->cursor->x - v->x, s->cursor->y - v->y, &edges)) {
        case HIT_MIN: view_minimize(v); break;
        case HIT_MAX: view_toggle_maximize(v); break;
        case HIT_CLOSE: wlr_xdg_toplevel_send_close(v->xdg); break;
        case HIT_TITLE: begin_grab(v, CUR_MOVE, 0); break;
        case HIT_EDGE: if (!v->maximized) begin_grab(v, CUR_RESIZE, edges); break;
        }
        return;
    }
    wlr_seat_pointer_notify_button(s->seat, e->time_msec, e->button, e->state);
}

static void cursor_axis(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, cursor_axis);
    struct wlr_pointer_axis_event *e = d;
    wlr_seat_pointer_notify_axis(s->seat, e->time_msec, e->orientation, e->delta, e->delta_discrete,
                                 e->source, e->relative_direction);
}
static void cursor_frame(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, cursor_frame);
    wlr_seat_pointer_notify_frame(s->seat);
}

/* ---------- keyboard ---------- */
struct vw_keyboard {
    struct wl_list link;
    struct vw_server *server;
    struct wlr_keyboard *kb;
    struct wl_listener modifiers, key, destroy;
};

static bool menu_key(struct vw_server *s, xkb_keysym_t sym, uint32_t ch) {
    struct vw_menu *m = &s->menu;
    int shown = m->nvis < m->rows ? m->nvis : m->rows;
    size_t ql = strlen(m->q);
    switch (sym) {
    case XKB_KEY_Escape:
        if (m->q[0]) { m->q[0] = 0; menu_filter(m); menu_redraw(s); }
        else menu_close(s);
        break;
    case XKB_KEY_Down: if (shown) { m->hover = m->hover < 0 ? 0 : (m->hover + 1) % shown; menu_redraw(s); } break;
    case XKB_KEY_Up: if (shown) { m->hover = m->hover <= 0 ? shown - 1 : m->hover - 1; menu_redraw(s); } break;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: menu_activate(s, m->hover >= 0 ? m->hover : (m->nvis ? 0 : -1)); break;
    case XKB_KEY_BackSpace:
        while (ql > 0 && (m->q[--ql] & 0xC0) == 0x80) {}
        m->q[ql] = 0;
        menu_filter(m);
        menu_redraw(s);
        break;
    default:
        if (ch >= 0x20 && ch != 0x7f && ql + 4 < sizeof m->q) {
            char u[5] = {0};
            int n = ch < 0x80 ? (u[0] = ch, 1) : ch < 0x800 ? (u[0] = 0xC0 | ch >> 6, u[1] = 0x80 | (ch & 0x3F), 2) :
                    (u[0] = 0xE0 | ch >> 12, u[1] = 0x80 | ((ch >> 6) & 0x3F), u[2] = 0x80 | (ch & 0x3F), 3);
            memcpy(m->q + ql, u, n + 1);
            menu_filter(m);
            menu_redraw(s);
        }
        break;
    }
    return true;
}

static bool keybinding(struct vw_server *s, uint32_t mods, xkb_keysym_t sym) {
    if (s->shot_select && sym == XKB_KEY_Escape) { shot_cancel(s); return true; }
    if (sym == XKB_KEY_Print) {
        if (mods & WLR_MODIFIER_SHIFT) shot_start(s);
        else shot_full(s);
        return true;
    }
    if (!s->focused && s->desk_sel >= 0 && (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter)) { desk_key(s, sym); return true; }
    if (sym >= XKB_KEY_XF86Switch_VT_1 && sym <= XKB_KEY_XF86Switch_VT_12) {
        if (s->session) wlr_session_change_vt(s->session, sym - XKB_KEY_XF86Switch_VT_1 + 1);
        return true;
    }
    if ((mods & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT)) == (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT) &&
        sym == XKB_KEY_BackSpace) { wl_display_terminate(s->display); return true; }
    if (mods & WLR_MODIFIER_LOGO) {
        switch (sym) {
        case XKB_KEY_Return: spawn(TERMINAL); return true;
        case XKB_KEY_q: case XKB_KEY_Q: if (s->focused) wlr_xdg_toplevel_send_close(s->focused->xdg); return true;
        case XKB_KEY_Up: if (s->focused) view_toggle_maximize(s->focused); return true;
        case XKB_KEY_Left: case XKB_KEY_Right:
            if (s->focused) {
                struct vw_view *v = s->focused;
                int t = sym == XKB_KEY_Left ? -1 : 1;
                if (v->maximized && v->tile == -t) { v->tile = 0; view_toggle_maximize(v); }   /* back to normal size */
                else if (!(v->maximized && v->tile == t))
                    view_tile(v, t, output_at(s, v->x + frame_w(v) / 2.0, v->y + frame_h(v) / 2.0));
            }
            return true;
        case XKB_KEY_e: case XKB_KEY_E: spawn("vana-files"); return true;
        case XKB_KEY_s: case XKB_KEY_S: if (mods & WLR_MODIFIER_SHIFT) { shot_start(s); return true; } break;
        case XKB_KEY_Down: if (s->focused) view_minimize(s->focused); return true;
        case XKB_KEY_l: case XKB_KEY_L: lock_screen(s); return true;
        case XKB_KEY_a: case XKB_KEY_A: qs_toggle(s); return true;
        default: break;
        }
    }
    if (mods & WLR_MODIFIER_ALT) {
        if (sym == XKB_KEY_F4) { if (s->focused) wlr_xdg_toplevel_send_close(s->focused->xdg); return true; }
        if (sym == XKB_KEY_Tab && wl_list_length(&s->views) > 1) {
            struct vw_view *last = wl_container_of(s->views.prev, last, link);
            focus_view(s, last);
            return true;
        }
    }
    return false;
}

static void kb_key(struct wl_listener *l, void *d) {
    struct vw_keyboard *k = wl_container_of(l, k, key);
    struct vw_server *s = k->server;
    struct wlr_keyboard_key_event *e = d;
    const xkb_keysym_t *syms;
    int n = xkb_state_key_get_syms(k->kb->xkb_state, e->keycode + 8, &syms);
    uint32_t mods = wlr_keyboard_get_modifiers(k->kb);
    bool pressed = e->state == WL_KEYBOARD_KEY_STATE_PRESSED, handled = false;
    input_seen(s);
    if (s->lock.on) {                                     /* locked: keys go to the lock screen only */
        for (int i = 0; i < n && pressed; i++) {
            if (syms[i] >= XKB_KEY_XF86Switch_VT_1 && syms[i] <= XKB_KEY_XF86Switch_VT_12) keybinding(s, mods, syms[i]);
            else lock_key(s, syms[i], xkb_state_key_get_utf32(k->kb->xkb_state, e->keycode + 8));
        }
        s->super_alone = false;
        return;
    }
    for (int i = 0; i < n; i++) {
        bool super = syms[i] == XKB_KEY_Super_L || syms[i] == XKB_KEY_Super_R;
        if (super) {
            if (pressed) s->super_alone = true;
            else if (s->super_alone) { s->super_alone = false; menu_toggle(s); }
            continue;
        }
        if (pressed) s->super_alone = false;
        if (!pressed) continue;
        if (s->menu.open && !(mods & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO)))
            handled = menu_key(s, syms[i], xkb_state_key_get_utf32(k->kb->xkb_state, e->keycode + 8));
        else if (s->menu.open) { menu_close(s); handled = keybinding(s, mods, syms[i]); }
        else if (s->qs.open && qs_key(s, syms[i])) handled = true;
        else handled = keybinding(s, mods, syms[i]) || handled;
    }
    if (!handled) {
        wlr_seat_set_keyboard(s->seat, k->kb);
        wlr_seat_keyboard_notify_key(s->seat, e->time_msec, e->keycode, e->state);
    }
}
static void kb_modifiers(struct wl_listener *l, void *d) {
    struct vw_keyboard *k = wl_container_of(l, k, modifiers);
    wlr_seat_set_keyboard(k->server->seat, k->kb);
    wlr_seat_keyboard_notify_modifiers(k->server->seat, &k->kb->modifiers);
}
static void kb_destroy(struct wl_listener *l, void *d) {
    struct vw_keyboard *k = wl_container_of(l, k, destroy);
    wl_list_remove(&k->modifiers.link);
    wl_list_remove(&k->key.link);
    wl_list_remove(&k->destroy.link);
    wl_list_remove(&k->link);
    free(k);
}

static void new_input(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, new_input);
    struct wlr_input_device *dev = d;
    if (dev->type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct vw_keyboard *k = calloc(1, sizeof *k);
        k->server = s;
        k->kb = wlr_keyboard_from_input_device(dev);
        /* layout from XKB_DEFAULT_LAYOUT etc. (set by openvana27-session from the system keymap) */
        struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        struct xkb_keymap *km = xkb_keymap_new_from_names(ctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
        wlr_keyboard_set_keymap(k->kb, km);
        xkb_keymap_unref(km);
        xkb_context_unref(ctx);
        wlr_keyboard_set_repeat_info(k->kb, 30, 400);
        k->modifiers.notify = kb_modifiers;
        wl_signal_add(&k->kb->events.modifiers, &k->modifiers);
        k->key.notify = kb_key;
        wl_signal_add(&k->kb->events.key, &k->key);
        k->destroy.notify = kb_destroy;
        wl_signal_add(&dev->events.destroy, &k->destroy);
        wlr_seat_set_keyboard(s->seat, k->kb);
        wl_list_insert(&s->keyboards, &k->link);
    } else if (dev->type == WLR_INPUT_DEVICE_POINTER) {
        if (wlr_input_device_is_libinput(dev)) {         /* touchpads: tap to click */
            struct libinput_device *li = wlr_libinput_get_device_handle(dev);
            if (libinput_device_config_tap_get_finger_count(li) > 0)
                libinput_device_config_tap_set_enabled(li, LIBINPUT_CONFIG_TAP_ENABLED);
        }
        wlr_cursor_attach_input_device(s->cursor, dev);
    }
    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!wl_list_empty(&s->keyboards)) caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    wlr_seat_set_capabilities(s->seat, caps);
}

static void request_cursor(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, request_cursor);
    struct wlr_seat_pointer_request_set_cursor_event *e = d;
    if (s->seat->pointer_state.focused_client == e->seat_client)
        wlr_cursor_set_surface(s->cursor, e->surface, e->hotspot_x, e->hotspot_y);
}
/* drag and drop between apps (files from Files into another window, ...) */
static void request_start_drag(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, request_start_drag);
    struct wlr_seat_request_start_drag_event *e = d;
    if (wlr_seat_validate_pointer_grab_serial(s->seat, e->origin, e->serial))
        wlr_seat_start_pointer_drag(s->seat, e->drag, e->serial);
    else
        wlr_data_source_destroy(e->drag->source);
}
static void start_drag(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, start_drag);
    struct wlr_drag *drag = d;
    if (drag->icon) wlr_scene_drag_icon_create(s->layer_drag, drag->icon);
    wlr_scene_node_set_position(&s->layer_drag->node, s->cursor->x, s->cursor->y);
}

static void request_selection(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, request_selection);
    struct wlr_seat_request_set_selection_event *e = d;
    wlr_seat_set_selection(s->seat, e->source, e->serial);
}
static void request_primary(struct wl_listener *l, void *d) {
    struct vw_server *s = wl_container_of(l, s, request_primary);
    struct wlr_seat_request_set_primary_selection_event *e = d;
    wlr_seat_set_primary_selection(s->seat, e->source, e->serial);
}

/* Settings → Appearance changed the theme or wallpaper: draw everything again */
static int reload_look(int sig, void *data) {
    struct vw_server *s = data;
    vana_theme_load();
    wallpaper_load();
    struct vw_output *o;
    wl_list_for_each(o, &s->outputs, link) output_redraw_all(o);
    struct vw_view *v;
    wl_list_for_each(v, &s->views, link) if (v->mapped) view_draw_frame(v);
    return 0;
}

FILE *greeter_out;
int main(int argc, char **argv) {
    wlr_log_init(getenv("VANAWM_DEBUG") ? WLR_DEBUG : WLR_INFO, NULL);
    const char *startup = argc > 2 && !strcmp(argv[1], "-s") ? argv[2] : NULL;
    bool greeter = argc > 1 && !strcmp(argv[1], "--greeter");
    if (greeter) {                                   /* stdout is the answer to vana-login */
        int out = dup(1);
        dup2(2, 1);
        greeter_out = fdopen(out, "w");
    }
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    /* SIGUSR1 (redraw with the new theme) is read through the event loop; block it before any helper
       thread exists, or it could land in a thread and end the desktop */
    sigset_t usr1set;
    sigemptyset(&usr1set);
    sigaddset(&usr1set, SIGUSR1);
    sigprocmask(SIG_BLOCK, &usr1set, NULL);
    vana_theme_load();
    if (!(argc > 1 && !strcmp(argv[1], "--greeter"))) wallpaper_load();

    struct vw_server s = {0};
    s.display = wl_display_create();
    struct wl_event_loop *loop = wl_display_get_event_loop(s.display);
    s.backend = wlr_backend_autocreate(loop, &s.session);
    if (!s.backend) { wlr_log(WLR_ERROR, "vanawm: no backend"); return 1; }
    s.renderer = wlr_renderer_autocreate(s.backend);
    if (!s.renderer) { wlr_log(WLR_ERROR, "vanawm: no renderer"); return 1; }
    wlr_renderer_init_wl_display(s.renderer, s.display);
    s.allocator = wlr_allocator_autocreate(s.backend, s.renderer);
    if (!s.allocator) { wlr_log(WLR_ERROR, "vanawm: no allocator"); return 1; }

    wlr_compositor_create(s.display, 5, s.renderer);
    wlr_subcompositor_create(s.display);
    wlr_data_device_manager_create(s.display);
    wlr_primary_selection_v1_device_manager_create(s.display);
    wlr_viewporter_create(s.display);
    wlr_single_pixel_buffer_manager_v1_create(s.display);
    wlr_screencopy_manager_v1_create(s.display);

    s.layout = wlr_output_layout_create(s.display);
    wlr_xdg_output_manager_v1_create(s.display, s.layout);
    wl_list_init(&s.outputs);
    wl_list_init(&s.views);
    wl_list_init(&s.keyboards);

    s.scene = wlr_scene_create();
    s.scene_layout = wlr_scene_attach_output_layout(s.scene, s.layout);
    s.layer_bg = wlr_scene_tree_create(&s.scene->tree);
    s.layer_win = wlr_scene_tree_create(&s.scene->tree);
    s.layer_shell = wlr_scene_tree_create(&s.scene->tree);
    s.layer_menu = wlr_scene_tree_create(&s.scene->tree);
    s.layer_drag = wlr_scene_tree_create(&s.scene->tree);

    s.new_output.notify = new_output;
    wl_signal_add(&s.backend->events.new_output, &s.new_output);

    s.xdg_shell = wlr_xdg_shell_create(s.display, 3);
    s.new_toplevel.notify = new_toplevel;
    wl_signal_add(&s.xdg_shell->events.new_toplevel, &s.new_toplevel);
    s.new_popup.notify = new_popup;
    wl_signal_add(&s.xdg_shell->events.new_popup, &s.new_popup);
    s.deco_mgr = wlr_xdg_decoration_manager_v1_create(s.display);
    s.new_deco.notify = new_deco;
    wl_signal_add(&s.deco_mgr->events.new_toplevel_decoration, &s.new_deco);

    s.cursor = wlr_cursor_create();
    wlr_cursor_attach_output_layout(s.cursor, s.layout);
    s.cursor_mgr = wlr_xcursor_manager_create(NULL, 24);
#define L(sig, fn) s.fn.notify = fn; wl_signal_add(&(sig), &s.fn)
    L(s.cursor->events.motion, cursor_motion);
    L(s.cursor->events.motion_absolute, cursor_motion_abs);
    L(s.cursor->events.button, cursor_button);
    L(s.cursor->events.axis, cursor_axis);
    L(s.cursor->events.frame, cursor_frame);
    L(s.backend->events.new_input, new_input);
    s.seat = wlr_seat_create(s.display, "seat0");
    L(s.seat->events.request_set_cursor, request_cursor);
    L(s.seat->events.request_set_selection, request_selection);
    L(s.seat->events.request_set_primary_selection, request_primary);
    L(s.seat->events.request_start_drag, request_start_drag);
    L(s.seat->events.start_drag, start_drag);
#undef L

    const char *sock = wl_display_add_socket_auto(s.display);
    if (!sock || !wlr_backend_start(s.backend)) {
        wlr_log(WLR_ERROR, "vanawm: could not start");
        return 1;
    }
    setenv("WAYLAND_DISPLAY", sock, true);
    setenv("XDG_CURRENT_DESKTOP", "openVana27", true);
    setenv("XDG_SESSION_TYPE", "wayland", true);
    wlr_cursor_set_xcursor(s.cursor, s.cursor_mgr, "default");
    s.menu.hover = -1;
    s.lock.greeter = greeter;
    s.battery = s.wifi = -1;
    s.desk_inotify = -1;
    s.desk_sel = s.desk_click_i = -1;
    shell_init(&s);
    if (!greeter) {
        desk_init(&s);
        status_init(&s);
        redraw_taskbars(&s);
    }
    struct wl_event_source *usr1 = wl_event_loop_add_signal(loop, SIGUSR1, reload_look, &s);
    s.clock = wl_event_loop_add_timer(loop, clock_tick, &s);
    clock_tick(&s);
    input_seen(&s);
    if (!greeter) {
        s.idle = wl_event_loop_add_timer(loop, idle_check, &s);
        wl_event_source_timer_update(s.idle, 30000);
    }
    if (startup) spawn(startup);
    wlr_log(WLR_INFO, "openVana 27 desktop running on WAYLAND_DISPLAY=%s", sock);
    wl_display_run(s.display);

    shell_finish(&s);
    status_finish(&s);
    wl_event_source_remove(usr1);
    wl_display_destroy_clients(s.display);
    wl_event_source_remove(s.clock);
    if (s.idle) wl_event_source_remove(s.idle);
    wlr_scene_node_destroy(&s.scene->tree.node);
    wlr_xcursor_manager_destroy(s.cursor_mgr);
    wlr_cursor_destroy(s.cursor);
    wlr_allocator_destroy(s.allocator);
    wlr_renderer_destroy(s.renderer);
    wlr_backend_destroy(s.backend);
    wl_display_destroy(s.display);
    return 0;
}
