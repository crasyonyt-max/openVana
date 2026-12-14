#define _GNU_SOURCE
/* openVana 27 desktop — desktop icons, screenshots, tray status.
 *   Desktop icons: the files in ~/Desktop on the first screen (double click opens them like Files does;
 *                  .desktop launchers start their app). The folder is watched, so changes show at once.
 *   Screenshots:   Print = whole screen, Shift+Print = drag a rectangle (Esc cancels). vana-shot saves
 *                  the picture in ~/Pictures/Screenshots.
 *   Tray status:   battery and Wi-Fi signal next to the speaker (only shown when there are any). */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wlr/util/log.h>
#include "vanawm.h"
#include "gfx.h"

/* ---------- small helpers ---------- */
static void shell_quote(char *out, size_t n, const char *s) {      /* 'it'\''s' */
    size_t o = 0;
    if (o < n) out[o++] = '\'';
    for (; *s && o + 5 < n; s++) {
        if (*s == '\'') { memcpy(out + o, "'\\''", 4); o += 4; }
        else out[o++] = *s;
    }
    if (o < n) out[o++] = '\'';
    out[o < n ? o : n - 1] = 0;
}
static struct vw_output *first_output(struct vw_server *s) {
    if (wl_list_empty(&s->outputs)) return NULL;
    struct vw_output *o = wl_container_of(s->outputs.next, o, link);
    return o;
}

/* ---------- desktop icons ---------- */
enum { DK_DIR, DK_FILE, DK_APP, DK_IMAGE, DK_MEDIA, DK_TEXT, DK_EXE };
static int desk_cmp(const void *a, const void *b) {
    const struct vw_desk *x = a, *y = b;
    if ((x->kind == DK_DIR) != (y->kind == DK_DIR)) return x->kind == DK_DIR ? -1 : 1;
    return strcasecmp(x->name, y->name);
}
static void desk_dir(char *out, size_t n) {
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/Desktop", home ? home : "/root");
}
static void desk_load(struct vw_server *s) {
    char dir[512];
    desk_dir(dir, sizeof dir);
    s->ndesk = 0;
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && s->ndesk < 64) {
        if (e->d_name[0] == '.') continue;
        struct vw_desk *k = &s->desk[s->ndesk];
        memset(k, 0, sizeof *k);
        snprintf(k->path, sizeof k->path, "%s/%s", dir, e->d_name);
        snprintf(k->name, sizeof k->name, "%s", e->d_name);
        const char *x = strrchr(e->d_name, '.');
        x = x ? x + 1 : "";
        DIR *sub = opendir(k->path);
        if (sub) { closedir(sub); k->kind = DK_DIR; }
        else if (!strcasecmp(x, "desktop")) {
            k->kind = DK_APP;
            FILE *f = fopen(k->path, "r");
            char line[600];
            bool entry = false;
            while (f && fgets(line, sizeof line, f)) {
                line[strcspn(line, "\r\n")] = 0;
                if (line[0] == '[') { entry = !strcmp(line, "[Desktop Entry]"); continue; }
                if (!entry) continue;
                if (!strncmp(line, "Name=", 5)) snprintf(k->name, sizeof k->name, "%s", line + 5);
                else if (!strncmp(line, "Icon=", 5)) snprintf(k->icon, sizeof k->icon, "%s", line + 5);
                else if (!strncmp(line, "Exec=", 5)) snprintf(k->exec, sizeof k->exec, "%s", line + 5);
            }
            if (f) fclose(f);
            char *p;
            while ((p = strchr(k->exec, '%'))) memmove(p, p[1] ? p + 2 : p + 1, strlen(p) - 1);
        } else if (strcasestr(" png jpg jpeg gif bmp webp svg ", x) && *x) k->kind = DK_IMAGE;
        else if (strcasestr(" mp3 wav ogg flac opus m4a mp4 mkv webm avi mov ", x) && *x) k->kind = DK_MEDIA;
        else if (strcasestr(" txt md c h py sh json conf log html ", x) && *x) k->kind = DK_TEXT;
        else if (strcasestr(" exe msi ", x) && *x) k->kind = DK_EXE;
        else k->kind = DK_FILE;
        s->ndesk++;
    }
    if (d) closedir(d);
    qsort(s->desk, s->ndesk, sizeof s->desk[0], desk_cmp);
    if (s->desk_sel >= s->ndesk) s->desk_sel = -1;
}

#define DCELL_W 100
#define DCELL_H 104
static void desk_icon(cairo_t *cr, struct vw_desk *k, double x, double y, double sz) {
    if (k->kind == DK_APP) { draw_icon(cr, k->icon, k->name, x, y, sz); return; }
    cairo_save(cr);
    cairo_translate(cr, x, y);
    if (k->kind == DK_DIR) {
        cairo_new_path(cr);
        cairo_move_to(cr, sz * 0.06, sz * 0.20);
        cairo_line_to(cr, sz * 0.40, sz * 0.20);
        cairo_line_to(cr, sz * 0.48, sz * 0.30);
        cairo_line_to(cr, sz * 0.94, sz * 0.30);
        cairo_line_to(cr, sz * 0.88, sz * 0.84);
        cairo_line_to(cr, sz * 0.06, sz * 0.84);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, VIOLET, 0.92);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, PINK);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
    } else {
        double c = sz * 0.22;
        cairo_new_path(cr);
        cairo_move_to(cr, sz * 0.18, sz * 0.06);
        cairo_line_to(cr, sz * 0.82 - c, sz * 0.06);
        cairo_line_to(cr, sz * 0.82, sz * 0.06 + c);
        cairo_line_to(cr, sz * 0.82, sz * 0.94);
        cairo_line_to(cr, sz * 0.18, sz * 0.94);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 0.16, 0.07, 0.34, 0.95);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, CYAN, 0.9);
        cairo_set_line_width(cr, 1.6);
        cairo_stroke(cr);
        static const double band[][3] = { { 0.6, 0.6, 0.8 }, { 0.6, 0.6, 0.8 }, { 0.6, 0.6, 0.8 }, { 1.0, 0.82, 0.25 },
                                           { 1.0, 0.45, 0.3 }, { 0.25, 0.84, 1.0 }, { 1.0, 0.17, 0.84 } };
        cairo_rectangle(cr, sz * 0.18, sz * 0.58, sz * 0.64, sz * 0.24);
        cairo_set_source_rgba(cr, band[k->kind][0], band[k->kind][1], band[k->kind][2], 0.9);
        cairo_fill(cr);
        const char *x = strrchr(k->name, '.');
        if (x && strlen(x + 1) <= 4 && x[1]) {
            char lbl[8];
            snprintf(lbl, sizeof lbl, "%s", x + 1);
            for (char *q = lbl; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
            char font[48];
            snprintf(font, sizeof font, "DejaVu Sans Bold %dpx", (int)(sz * 0.16));
            text(cr, lbl, font, sz * 0.18, sz * 0.70, sz * 0.64, NIGHT, 1, 1);
        }
    }
    cairo_restore(cr);
}
void draw_desktop_icons(cairo_t *cr, struct vw_server *s, struct vw_output *o) {
    if (o != first_output(s)) return;
    int rows = (o->box.height - TASKBAR_H - 24) / DCELL_H;
    if (rows < 1) rows = 1;
    for (int i = 0; i < s->ndesk; i++) {
        struct vw_desk *k = &s->desk[i];
        double x = 14 + (i / rows) * DCELL_W, y = 14 + (i % rows) * DCELL_H;
        k->box = (struct wlr_box){ o->box.x + (int)x, o->box.y + (int)y, DCELL_W - 8, DCELL_H - 8 };
        if (i == s->desk_sel) {
            slant(cr, x, y, DCELL_W - 8, DCELL_H - 8, 10);
            cairo_set_source_rgba(cr, PINK, 0.28);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, PINK, 0.9);
            cairo_set_line_width(cr, 1.5);
            cairo_stroke(cr);
        }
        desk_icon(cr, k, x + (DCELL_W - 8 - 52) / 2.0, y + 6, 52);
        PangoLayout *l = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string("DejaVu Sans 11px");
        pango_layout_set_font_description(l, fd);
        pango_layout_set_text(l, k->name, -1);
        pango_layout_set_width(l, (DCELL_W - 12) * PANGO_SCALE);
        pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        pango_layout_set_height(l, -2);
        for (int sh = 1; sh >= 0; sh--) {                 /* text shadow so names read on any wallpaper */
            cairo_move_to(cr, x + 2 + sh, y + 62 + sh);
            if (sh) cairo_set_source_rgba(cr, 0, 0, 0, 0.85);
            else cairo_set_source_rgba(cr, 1, 1, 1, 1);
            pango_cairo_show_layout(cr, l);
        }
        pango_font_description_free(fd);
        g_object_unref(l);
    }
}
static void desk_redraw(struct vw_server *s) {
    struct vw_output *o = first_output(s);
    if (!o || o->box.width <= 0) return;
    cairo_t *cr;
    struct cbuf *c = cbuf_new(o->box.width, o->box.height - TASKBAR_H, &cr);
    draw_desktop_icons(cr, s, o);
    o->deskbuf = cbuf_show(c, cr, o->deskbuf, s->layer_bg);
    wlr_scene_node_set_position(&o->deskbuf->node, o->box.x, o->box.y);
    wlr_scene_node_raise_to_top(&o->deskbuf->node);
}
void desk_refresh(struct vw_server *s) {
    desk_load(s);
    desk_redraw(s);
}
static int desk_changed(int fd, uint32_t mask, void *data) {
    struct vw_server *s = data;
    char buf[4096];
    while (read(fd, buf, sizeof buf) > 0) {}
    desk_refresh(s);
    return 0;
}
static void desk_open(struct vw_server *s, struct vw_desk *k) {
    char cmd[2200], q[1100];
    if (k->kind == DK_APP && k->exec[0]) { spawn(k->exec); return; }
    shell_quote(q, sizeof q, k->path);
    snprintf(cmd, sizeof cmd, "vana-files --open %s", q);
    spawn(cmd);
}
/* a click on the desktop (no window under the pointer). true when it was handled */
bool desk_button(struct vw_server *s, uint32_t button, uint32_t time_ms) {
    int hit = -1;
    for (int i = 0; i < s->ndesk; i++)
        if (wlr_box_contains_point(&s->desk[i].box, s->cursor->x, s->cursor->y)) hit = i;
    bool dbl = hit >= 0 && hit == s->desk_click_i && time_ms - s->desk_click_ms < 450;
    s->desk_click_i = hit;
    s->desk_click_ms = time_ms;
    if (button == 0x111 /* BTN_RIGHT */) {                /* right click: open the Desktop folder in Files */
        char dir[512], q[600], cmd[700];
        desk_dir(dir, sizeof dir);
        shell_quote(q, sizeof q, hit >= 0 ? s->desk[hit].path : dir);
        if (hit >= 0 && s->desk[hit].kind != DK_DIR) shell_quote(q, sizeof q, dir);
        snprintf(cmd, sizeof cmd, "mkdir -p %s; vana-files %s", q, q);
        spawn(cmd);
        return true;
    }
    if (hit != s->desk_sel) { s->desk_sel = hit; desk_redraw(s); }
    if (dbl) { desk_open(s, &s->desk[hit]); s->desk_click_i = -1; }
    return hit >= 0;
}
void desk_key(struct vw_server *s, xkb_keysym_t sym) {
    if (s->desk_sel < 0 || s->desk_sel >= s->ndesk) return;
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) desk_open(s, &s->desk[s->desk_sel]);
}
void desk_init(struct vw_server *s) {
    s->desk_sel = s->desk_click_i = -1;
    char dir[512];
    desk_dir(dir, sizeof dir);
    mkdir(dir, 0755);
    s->desk_inotify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (s->desk_inotify >= 0 &&
        inotify_add_watch(s->desk_inotify, dir, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE) >= 0)
        s->desk_watch = wl_event_loop_add_fd(wl_display_get_event_loop(s->display), s->desk_inotify, WL_EVENT_READABLE,
                                             desk_changed, s);
    desk_refresh(s);
}

/* ---------- screenshots ---------- */
void shot_full(struct vw_server *s) {
    struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
    if (!o) return;
    char cmd[256];
    snprintf(cmd, sizeof cmd, "vana-shot -o '%s'", o->wlr_output->name);
    spawn(cmd);
}
void shot_start(struct vw_server *s) {
    menu_close(s);
    qs_close(s);
    s->shot_select = true;
    s->shot_dragging = false;
    struct wlr_box all;
    wlr_output_layout_get_box(s->layout, NULL, &all);
    float dim[4] = { 0, 0, 0, 0.35f };
    if (!s->shot_dim) s->shot_dim = wlr_scene_rect_create(s->layer_menu, all.width, all.height, dim);
    wlr_scene_rect_set_size(s->shot_dim, all.width, all.height);
    wlr_scene_node_set_position(&s->shot_dim->node, all.x, all.y);
    wlr_scene_node_set_enabled(&s->shot_dim->node, true);
    wlr_scene_node_raise_to_top(&s->shot_dim->node);
    wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "crosshair");
}
static void shot_end(struct vw_server *s) {
    s->shot_select = s->shot_dragging = false;
    if (s->shot_dim) wlr_scene_node_set_enabled(&s->shot_dim->node, false);
    if (s->shot_rect) wlr_scene_node_set_enabled(&s->shot_rect->node, false);
    wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "default");
}
void shot_cancel(struct vw_server *s) { if (s->shot_select) shot_end(s); }
void shot_press(struct vw_server *s) {
    s->shot_dragging = true;
    s->shot_x = s->cursor->x;
    s->shot_y = s->cursor->y;
}
void shot_motion(struct vw_server *s) {
    wlr_cursor_set_xcursor(s->cursor, s->cursor_mgr, "crosshair");
    if (!s->shot_dragging) return;
    double x0 = fmin(s->shot_x, s->cursor->x), y0 = fmin(s->shot_y, s->cursor->y);
    double w = fabs(s->cursor->x - s->shot_x), h = fabs(s->cursor->y - s->shot_y);
    float col[4] = { 0.25f * 0.25f, 0.84f * 0.25f, 0.25f, 0.25f };
    if (!s->shot_rect) s->shot_rect = wlr_scene_rect_create(s->layer_menu, 1, 1, col);
    wlr_scene_rect_set_size(s->shot_rect, w > 1 ? w : 1, h > 1 ? h : 1);
    wlr_scene_node_set_position(&s->shot_rect->node, x0, y0);
    wlr_scene_node_set_enabled(&s->shot_rect->node, true);
    wlr_scene_node_raise_to_top(&s->shot_rect->node);
}
bool shot_release(struct vw_server *s) {
    if (!s->shot_select || !s->shot_dragging) return false;
    double x0 = fmin(s->shot_x, s->cursor->x), y0 = fmin(s->shot_y, s->cursor->y);
    double w = fabs(s->cursor->x - s->shot_x), h = fabs(s->cursor->y - s->shot_y);
    struct vw_output *o = output_at(s, x0 + w / 2, y0 + h / 2);
    shot_end(s);
    if (!o || w < 4 || h < 4) return true;
    char cmd[256];
    /* after one frame, so the selection rectangle is gone from the picture */
    snprintf(cmd, sizeof cmd, "sleep 0.2; vana-shot -o '%s' -g %d,%d,%d,%d", o->wlr_output->name,
             (int)(x0 - o->box.x), (int)(y0 - o->box.y), (int)w, (int)h);
    spawn(cmd);
    return true;
}

/* ---------- tray status: battery, Wi-Fi ---------- */
static void status_read(struct vw_server *s, int *bat, int *chg, int *wifi) {
    *bat = -1; *chg = 0; *wifi = -1;
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[512], buf[32] = "";
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name);
        FILE *f = fopen(p, "r");
        if (f) { if (!fgets(buf, sizeof buf, f)) buf[0] = 0; fclose(f); }
        if (strncmp(buf, "Battery", 7)) continue;
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name);
        if ((f = fopen(p, "r"))) { if (fscanf(f, "%d", bat) != 1) *bat = -1; fclose(f); }
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", e->d_name);
        if ((f = fopen(p, "r"))) { if (fgets(buf, sizeof buf, f)) *chg = !strncmp(buf, "Charging", 8) || !strncmp(buf, "Full", 4); fclose(f); }
        break;
    }
    if (d) closedir(d);
    /* Wi-Fi: is there a wireless interface, and its signal (link quality out of 70) */
    d = opendir("/sys/class/net");
    bool have = false;
    while (d && (e = readdir(d))) {
        char p[512];
        snprintf(p, sizeof p, "/sys/class/net/%s/wireless", e->d_name);
        if (e->d_name[0] != '.' && access(p, F_OK) == 0) have = true;
    }
    if (d) closedir(d);
    if (!have) return;
    *wifi = 0;
    FILE *f = fopen("/proc/net/wireless", "r");
    char line[256];
    for (int n = 0; f && fgets(line, sizeof line, f); n++) {
        if (n < 2) continue;
        char *c = strchr(line, ':');
        float q;
        if (c && sscanf(c + 1, "%*s %f", &q) == 1 && q > 0) { int v = (int)(q * 100 / 70); *wifi = v > 100 ? 100 : v; }
    }
    if (f) fclose(f);
}
static int status_tick(void *data) {
    struct vw_server *s = data;
    int b, c, w;
    status_read(s, &b, &c, &w);
    if (b != s->battery || c != s->charging || w != s->wifi) {
        s->battery = b; s->charging = c; s->wifi = w;
        redraw_taskbars(s);
    }
    wl_event_source_timer_update(s->status_timer, 10000);
    return 0;
}
int tray_width(struct vw_server *s) {
    return 78 + (s->battery >= 0 ? 34 : 0) + (s->wifi >= 0 ? 34 : 0);
}
void status_init(struct vw_server *s) {
    status_read(s, &s->battery, &s->charging, &s->wifi);
    s->status_timer = wl_event_loop_add_timer(wl_display_get_event_loop(s->display), status_tick, s);
    wl_event_source_timer_update(s->status_timer, 10000);
}
void status_finish(struct vw_server *s) {
    if (s->status_timer) wl_event_source_remove(s->status_timer);
    if (s->desk_watch) wl_event_source_remove(s->desk_watch);
    if (s->desk_inotify >= 0) close(s->desk_inotify);
}
/* tray glyphs: Wi-Fi fan (0..4 bars lit) and battery outline with its charge */
void draw_status(cairo_t *cr, struct vw_server *s, double x, double cy) {
    if (s->wifi >= 0) {
        int bars = s->wifi == 0 ? 0 : s->wifi < 25 ? 1 : s->wifi < 50 ? 2 : s->wifi < 75 ? 3 : 4;
        double bx = x + 13, by = cy + 8;
        for (int i = 0; i < 4; i++) {
            cairo_new_sub_path(cr);
            if (i == 0) cairo_arc(cr, bx, by, 2.2, 0, 2 * M_PI);
            else cairo_arc(cr, bx, by, 4.5 * i + 1, -M_PI * 0.75, -M_PI * 0.25);
            if (i < bars || (i == 0 && bars)) cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
            else cairo_set_source_rgba(cr, 1, 1, 1, 0.28);
            if (i == 0) cairo_fill(cr);
            else { cairo_set_line_width(cr, 2.2); cairo_stroke(cr); }
        }
        x += 34;
    }
    if (s->battery >= 0) {
        double bx = x + 3, by = cy - 6, bw2 = 24, bh = 12;
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_set_line_width(cr, 1.5);
        cairo_rectangle(cr, bx, by, bw2, bh);
        cairo_stroke(cr);
        cairo_rectangle(cr, bx + bw2, by + 3.5, 2.5, 5);
        cairo_fill(cr);
        double f = s->battery / 100.0;
        if (s->battery <= 15 && !s->charging) cairo_set_source_rgb(cr, 1.0, 0.3, 0.35);
        else cairo_set_source_rgb(cr, CYAN);
        cairo_rectangle(cr, bx + 2, by + 2, (bw2 - 4) * f, bh - 4);
        cairo_fill(cr);
        if (s->charging) {                                  /* lightning */
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_move_to(cr, bx + 13, by - 1);
            cairo_line_to(cr, bx + 9, by + 7);
            cairo_line_to(cr, bx + 13, by + 7);
            cairo_line_to(cr, bx + 11, by + 13);
            cairo_line_to(cr, bx + 16, by + 4);
            cairo_line_to(cr, bx + 12, by + 4);
            cairo_close_path(cr);
            cairo_fill(cr);
        }
    }
}
