/* openVana 27 — vanaui: the small UI toolkit of the openVana 27 apps.
 * Wayland window (decorated by the desktop) + Cairo/Pango drawing + immediate-mode widgets:
 * the app's draw function is called for every frame and widgets report clicks as they are drawn. */
#ifndef VANAUI_H
#define VANAUI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <cairo.h>
#include <xkbcommon/xkbcommon.h>
#include "../vanawm/gfx.h"

typedef struct vui vui;
typedef void (*vui_draw_fn)(vui *u, cairo_t *cr, int w, int h, void *data);

vui *vui_create(const char *app_id, const char *title, int w, int h);
void vui_run(vui *u, vui_draw_fn draw, void *data);       /* until the window is closed or vui_quit */
void vui_quit(vui *u);
void vui_on_close(vui *u, bool (*cb)(vui *u, void *data));   /* close button: return false to stay open */
void vui_redraw(vui *u);                                  /* draw again (after a state change) */
void vui_set_title(vui *u, const char *title);
void vui_every(vui *u, int ms);                           /* redraw periodically (0 = off) */
void vui_watch_fd(vui *u, int fd, void (*cb)(vui *u, int fd, void *data), void *data);  /* one extra fd */

/* input, valid inside the draw function */
bool vui_hover(vui *u, double x, double y, double w, double h);
bool vui_clicked(vui *u, double x, double y, double w, double h);        /* left click */
bool vui_dclicked(vui *u, double x, double y, double w, double h);       /* double click */
bool vui_rclicked(vui *u, double x, double y, double w, double h);       /* right click */
double vui_wheel(vui *u, double x, double y, double w, double h);        /* scroll amount (px) */
bool vui_key(vui *u, xkb_keysym_t sym);                   /* pressed this frame (consumes it) */
bool vui_ctrl(vui *u);
typedef struct { xkb_keysym_t sym; char utf8[8]; bool ctrl, shift; } vui_keypress;
bool vui_pop_key(vui *u, vui_keypress *k);                /* next unhandled key press, in order */
double vui_mouse_x(vui *u);
double vui_mouse_y(vui *u);
bool vui_mouse_down(vui *u);
/* drag and drop of files (text/uri-list, one file:// URI per line) */
bool vui_drag_from(vui *u, double x, double y, double w, double h);   /* the mouse was pressed here and moved away */
void vui_start_drag(vui *u, const char *uri_list);
bool vui_dragging(vui *u);                                /* our drag is still running */
void vui_on_drop(vui *u, void (*cb)(vui *u, double x, double y, const char *uris, void *data));
bool vui_drop_hover(vui *u, double *x, double *y);        /* files are being dragged over the window */

/* clipboard (shared with the other apps of the desktop) */
void vui_copy(vui *u, const char *text);
char *vui_paste(vui *u);                                  /* malloc'd text or NULL */

/* widgets */
enum { VUI_NORMAL, VUI_PRIMARY, VUI_DANGER };
void vui_background(cairo_t *cr, int w, int h);
bool vui_button(vui *u, cairo_t *cr, double x, double y, double w, double h, const char *label, int style);
bool vui_row(vui *u, cairo_t *cr, double x, double y, double w, double h, bool selected);
bool vui_entry(vui *u, cairo_t *cr, int id, double x, double y, double w, double h,
               char *buf, size_t size, const char *placeholder, bool password);   /* true on Enter */
void vui_focus(vui *u, int id);
bool vui_toggle(vui *u, cairo_t *cr, double x, double y, bool *on);
bool vui_slider(vui *u, cairo_t *cr, int id, double x, double y, double w, int *value);  /* 0..100 */
void vui_panel(cairo_t *cr, double x, double y, double w, double h, double cut);
void vui_progress(cairo_t *cr, double x, double y, double w, double h, double frac);
void vui_heading(cairo_t *cr, const char *s, double x, double y);
void vui_text(cairo_t *cr, const char *s, double x, double y, double maxw, double alpha);
void vui_wrap(cairo_t *cr, const char *s, double x, double y, double w, int lines, double alpha);

/* shared with the desktop (vanawm/icons.c, logo.c) */
void draw_27(cairo_t *cr, double cx, double cy, double size);
void draw_icon(cairo_t *cr, const char *icon, const char *label, double x, double y, double size);
#endif
