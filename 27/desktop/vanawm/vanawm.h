/* openVana 27 desktop — vanawm: window manager, taskbar and start menu in one Wayland compositor */
#ifndef VANAWM_H
#define VANAWM_H
#include <stdbool.h>
#include <cairo.h>
#include <xkbcommon/xkbcommon.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/util/box.h>

#define TASKBAR_H   52
#define BORDER      3
#define TITLE_H     36
#define DECO_MARGIN 6       /* invisible resize grab area around frames */
#define MAX_TASKS   32
#define MAX_APPS    128
#define MENU_W      380
#define MENU_HEAD   128
#define MENU_ROW    44
#define MENU_FOOT   72
#define QS_W        372     /* quick settings panel */
#define NOTIF_W     380     /* notification cards */
#define NOTIF_H     96
#define MAX_NOTIF   32
#define TRAY_W      78      /* speaker + bell left of the clock */
#define CLOCK_W     150

enum vw_tag_kind { TAG_VIEW = 1, TAG_DECO };
struct vw_tag { enum vw_tag_kind kind; struct vw_view *view; };

struct vw_view {
    struct wl_list link;                /* vw_server.views, front (focused) first */
    struct vw_server *server;
    struct wlr_xdg_toplevel *xdg;
    struct wlr_scene_tree *tree;        /* frame origin */
    struct wlr_scene_tree *surface_tree;
    struct wlr_scene_buffer *deco;
    struct wlr_xdg_toplevel_decoration_v1 *decoration;
    struct vw_tag tag, deco_tag;
    bool mapped, minimized, maximized, placed;
    int tile;                           /* while maximized: 0 full screen, -1 left half, 1 right half */
    int x, y;                           /* frame position in layout coordinates */
    int cw, ch;                         /* client size the frame was drawn for */
    int hover_btn;
    bool deco_active;
    struct wlr_box saved;
    struct wl_listener map, unmap, commit, destroy, request_move, request_resize,
        request_maximize, request_fullscreen, request_minimize, set_title,
        deco_request_mode, deco_destroy;
};

struct vw_output {
    struct wl_list link;
    struct vw_server *server;
    struct wlr_output *wlr_output;
    struct wlr_box box;                 /* position in the layout */
    struct wlr_scene_buffer *wallpaper, *taskbar, *deskbuf;
    struct wlr_box start_btn, qs_btn;   /* qs_btn: tray + clock (opens quick settings) */
    struct wlr_scene_buffer *lockbuf;
    cairo_surface_t *lockbg;            /* wallpaper copy for the lock screen */
    struct { struct wlr_box box; struct vw_view *view; } task[MAX_TASKS];
    int ntask;
    struct wl_listener frame, request_state, destroy;
};

struct vw_app { char name[64]; char exec[256]; char icon[96]; };

struct vw_menu {
    bool open;
    struct wlr_box box;                 /* layout coordinates */
    struct wlr_scene_buffer *buf;
    struct vw_app apps[MAX_APPS];
    int napps;
    int hover;                          /* row (index into vis), -10..-12 power buttons, -1 none */
    char q[64];                         /* search text typed while the menu is open */
    int vis[MAX_APPS], nvis, rows;      /* apps matching q (first `rows` are shown) */
};

enum vw_cursor_mode { CUR_PASS, CUR_MOVE, CUR_RESIZE, CUR_SLIDER };

/* notifications (org.freedesktop.Notifications) */
struct vw_notif {
    uint32_t id;
    char app[64], icon[96], summary[128], body[400];
    long when;
    bool toast;                         /* shown as a card right now */
    struct wlr_scene_buffer *buf;
    struct wlr_box box;                 /* card position (layout coordinates) */
    struct wl_event_source *timer;
    void *timer_ctx;
};

/* quick settings panel */
enum { QS_NONE, QS_DND, QS_MUTE, QS_LOCK, QS_VOL, QS_BRI, QS_CLEAR, QS_ITEM = 100 };
struct vw_qs {
    bool open;
    struct wlr_box box;
    struct wlr_scene_buffer *buf;
    int hover, slider;                  /* hit ids */
    struct { struct wlr_box box; int id; } hit[24];
    int nhit;
    int volume, bright;                 /* 0..100, -1 = not available */
    bool muted, dnd;
};

struct vw_lock {
    bool on, checking, failed, nopass;
    char pw[128];
    int len;
    struct wl_event_source *check;
    int check_fd;
    /* login screen mode (vanawm --greeter, run by vana-login): pick a user, power buttons */
    bool greeter;
    char users[16][64], names[16][64];
    int nusers, cur;
    struct wlr_box hit[4];              /* previous user, next user, restart, shut down (layout coords) */
    int hover;
};

struct vw_server {
    struct wl_display *display;
    struct wlr_backend *backend;
    struct wlr_session *session;
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct wlr_scene *scene;
    struct wlr_scene_output_layout *scene_layout;
    struct wlr_scene_tree *layer_bg, *layer_win, *layer_shell, *layer_menu;
    struct wlr_output_layout *layout;
    struct wl_list outputs, views, keyboards;
    struct vw_view *focused;

    struct wlr_xdg_shell *xdg_shell;
    struct wlr_xdg_decoration_manager_v1 *deco_mgr;
    struct wlr_cursor *cursor;
    struct wlr_xcursor_manager *cursor_mgr;
    struct wlr_seat *seat;

    enum vw_cursor_mode mode;
    struct vw_view *grabbed;
    double grab_x, grab_y;
    struct wlr_box grab_box;
    uint32_t resize_edges;

    struct vw_menu menu;
    struct vw_qs qs;
    struct vw_lock lock;
    struct vw_notif notif[MAX_NOTIF];   /* newest first */
    int nnotif;
    uint32_t next_notif_id;
    void *bus;                          /* sd_bus (session bus) */
    struct wl_event_source *bus_src, *startup_timer;
    struct wlr_scene_tree *layer_notif, *layer_lock;
    bool hover_start;
    bool super_alone;
    struct vw_view *hover_view;
    struct wl_event_source *clock, *idle;
    struct timespec last_input;          /* for locking after a while without input */

    struct wl_listener new_output, new_input, new_toplevel, new_popup, new_deco,
        cursor_motion, cursor_motion_abs, cursor_button, cursor_axis, cursor_frame,
        request_cursor, request_selection, request_primary, request_start_drag, start_drag;
    struct wlr_scene_tree *layer_drag;          /* the icon of a drag-and-drop, above everything */
    struct wlr_scene_rect *snap_preview;        /* where a dragged window will snap to */
    int snap;                                   /* -1 left, 1 right, 2 maximise, 0 none */
    /* screenshot of an area (Shift+Print): drag a rectangle */
    bool shot_select;
    double shot_x, shot_y;
    bool shot_dragging;
    struct wlr_scene_rect *shot_rect, *shot_dim;
    /* desktop icons (~/Desktop) */
    struct vw_desk { char name[256], path[1024], icon[96], exec[512]; int kind; struct wlr_box box; } desk[64];
    int ndesk, desk_sel;
    long desk_click_ms;
    int desk_click_i;
    struct wl_event_source *desk_watch, *status_timer;
    int desk_inotify;
    /* tray status */
    int battery, charging, wifi;                /* -1 = none */
};

void draw_27(cairo_t *cr, double cx, double cy, double size);
void draw_wallpaper(cairo_t *cr, int w, int h);
void wallpaper_load(void);                      /* ~/.config/openvana/wallpaper: a picture, or the built-in one */
void draw_desktop_icons(cairo_t *cr, struct vw_server *s, struct vw_output *o);
int tray_width(struct vw_server *s);
void draw_taskbar(cairo_t *cr, struct vw_output *o, struct vw_server *s);
void draw_menu(cairo_t *cr, struct vw_menu *m);
void draw_glyph(cairo_t *cr, int which, double x, double y, double size, double r, double g, double b, double a);
enum { GLYPH_SPEAKER, GLYPH_MUTED, GLYPH_BELL, GLYPH_BELL_OFF, GLYPH_LOCK, GLYPH_SUN };
void draw_icon(cairo_t *cr, const char *icon, const char *label, double x, double y, double size);
void draw_frame(cairo_t *cr, int fw, int fh, const char *title, bool active, int hover_btn);


/* main.c helpers used by shell.c */
struct cbuf;
struct cbuf *cbuf_new(int w, int h, cairo_t **cr);
struct wlr_scene_buffer *cbuf_show(struct cbuf *c, cairo_t *cr, struct wlr_scene_buffer *node, struct wlr_scene_tree *parent);
void spawn(const char *cmd);
struct vw_output *output_at(struct vw_server *s, double x, double y);
void redraw_taskbars(struct vw_server *s);
void menu_close(struct vw_server *s);

/* shell.c: quick settings, notifications, lock screen, sounds */
void shell_init(struct vw_server *s);
void shell_finish(struct vw_server *s);
void qs_toggle(struct vw_server *s);
void qs_close(struct vw_server *s);
bool qs_motion(struct vw_server *s);            /* true: pointer is over the panel */
bool qs_button(struct vw_server *s, bool pressed);
bool qs_key(struct vw_server *s, xkb_keysym_t sym);
bool notif_button(struct vw_server *s);
void notif_relayout(struct vw_server *s);
uint32_t notify(struct vw_server *s, const char *app, const char *icon, const char *summary, const char *body, int timeout_ms);
void lock_screen(struct vw_server *s);
void lock_key(struct vw_server *s, xkb_keysym_t sym, uint32_t ch);
void lock_redraw(struct vw_server *s);
void lock_click(struct vw_server *s, double x, double y);
void lock_motion(struct vw_server *s, double x, double y);
void sound_play(struct vw_server *s, const char *name);

/* desk.c: desktop icons, screenshots, tray status */
void desk_init(struct vw_server *s);
void desk_refresh(struct vw_server *s);
bool desk_button(struct vw_server *s, uint32_t button, uint32_t time_ms);
void desk_key(struct vw_server *s, xkb_keysym_t sym);
void shot_full(struct vw_server *s);
void shot_start(struct vw_server *s);
void shot_cancel(struct vw_server *s);
void shot_press(struct vw_server *s);
void shot_motion(struct vw_server *s);
bool shot_release(struct vw_server *s);
void status_init(struct vw_server *s);
void status_finish(struct vw_server *s);
void draw_status(cairo_t *cr, struct vw_server *s, double x, double cy);

#endif
