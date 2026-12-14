#define _GNU_SOURCE
/* openVana 27 desktop — drawing: wallpaper, taskbar, start menu, window frames.
 * Everything is drawn with Cairo + Pango in the synthwave style:
 * neon pink #FF2BD6, cyan #3FD7FF, violet #8A3BFF on night blue #0B0420, angular / slanted shapes. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include "vanawm.h"

#include "gfx.h"

static unsigned rnd_state;
static double rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return ((rnd_state >> 8) & 0xffff) / 65535.0; }

/* a picture chosen in Settings → Appearance (scaled to cover the screen) */
static cairo_surface_t *wall_img;
void wallpaper_load(void) {
    if (wall_img) { cairo_surface_destroy(wall_img); wall_img = NULL; }
    char path[1024], pic[1024] = "";
    const char *home = getenv("HOME");
    snprintf(path, sizeof path, "%s/.config/openvana/wallpaper", home ? home : "/root");
    FILE *f = fopen(path, "r");
    if (f) { if (fgets(pic, sizeof pic, f)) pic[strcspn(pic, "\r\n")] = 0; fclose(f); }
    if (!pic[0]) return;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(pic, 3840, 2160, TRUE, NULL);
    if (!pb) return;
    GdkPixbuf *o = gdk_pixbuf_apply_embedded_orientation(pb);
    GdkPixbuf *src = o ? o : pb;
    int w = gdk_pixbuf_get_width(src), h = gdk_pixbuf_get_height(src), ch = gdk_pixbuf_get_n_channels(src);
    int rs = gdk_pixbuf_get_rowstride(src);
    const guchar *px = gdk_pixbuf_read_pixels(src);
    wall_img = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    unsigned char *d = cairo_image_surface_get_data(wall_img);
    int ds = cairo_image_surface_get_stride(wall_img);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar *p = px + y * rs + x * ch;
            *(uint32_t *)(d + y * ds + x * 4) = 0xff000000u | p[0] << 16 | p[1] << 8 | p[2];
        }
    cairo_surface_mark_dirty(wall_img);
    if (o) g_object_unref(o);
    g_object_unref(pb);
}

void draw_wallpaper(cairo_t *cr, int w, int h) {
    if (wall_img) {
        double iw = cairo_image_surface_get_width(wall_img), ih = cairo_image_surface_get_height(wall_img);
        double sc = fmax(w / iw, h / ih);
        cairo_save(cr);
        cairo_translate(cr, (w - iw * sc) / 2, (h - ih * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, wall_img, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
        return;
    }
    double hy = h * 0.64;                                   /* horizon */
    /* sky */
    cairo_pattern_t *sky = cairo_pattern_create_linear(0, 0, 0, hy);
    cairo_pattern_add_color_stop_rgb(sky, 0.00, NIGHT);
    cairo_pattern_add_color_stop_rgb(sky, 0.45, (vana_theme[3][0] * 0.70 + vana_theme[2][0] * 0.30), (vana_theme[3][1] * 0.70 + vana_theme[2][1] * 0.30), (vana_theme[3][2] * 0.70 + vana_theme[2][2] * 0.30));
    cairo_pattern_add_color_stop_rgb(sky, 0.80, (vana_theme[2][0] * 0.55 + vana_theme[0][0] * 0.45), (vana_theme[2][1] * 0.55 + vana_theme[0][1] * 0.45), (vana_theme[2][2] * 0.55 + vana_theme[0][2] * 0.45));
    cairo_pattern_add_color_stop_rgb(sky, 1.00, PINK);
    cairo_set_source(cr, sky);
    cairo_rectangle(cr, 0, 0, w, hy);
    cairo_fill(cr);
    cairo_pattern_destroy(sky);

    /* stars */
    rnd_state = 2027;
    for (int i = 0; i < w * h / 9000; i++) {
        double sx = rnd() * w, sy = rnd() * hy * 0.7, r = 0.6 + rnd() * 1.3;
        cairo_set_source_rgba(cr, 1, 1, 1, 0.25 + rnd() * 0.6);
        cairo_arc(cr, sx, sy, r, 0, 2 * M_PI);
        cairo_fill(cr);
    }

    /* sun with retro stripes */
    double r = h * 0.21, sx = w / 2.0, sy = hy - r * 0.42;
    cairo_push_group(cr);
    cairo_pattern_t *sg = cairo_pattern_create_linear(0, sy - r, 0, sy + r);
    cairo_pattern_add_color_stop_rgb(sg, 0.0, SUN);
    cairo_pattern_add_color_stop_rgb(sg, 0.55, 1.0, 0.42, 0.45);
    cairo_pattern_add_color_stop_rgb(sg, 1.0, PINK);
    cairo_set_source(cr, sg);
    cairo_arc(cr, sx, sy, r, 0, 2 * M_PI);
    cairo_fill(cr);
    cairo_pattern_destroy(sg);
    cairo_set_operator(cr, CAIRO_OPERATOR_DEST_OUT);
    double y = sy - r * 0.05;
    for (int i = 0; y < sy + r; i++) {
        double gap = r * (0.025 + 0.022 * i);
        cairo_rectangle(cr, sx - r, y, 2 * r, gap);
        y += gap + r * (0.13 - 0.012 * i > 0.04 ? 0.13 - 0.012 * i : 0.04);
    }
    cairo_fill(cr);
    cairo_pop_group_to_source(cr);
    cairo_rectangle(cr, 0, 0, w, hy);
    cairo_fill(cr);

    /* sun glow */
    cairo_pattern_t *glow = cairo_pattern_create_radial(sx, sy, r * 0.9, sx, sy, r * 1.9);
    cairo_pattern_add_color_stop_rgba(glow, 0, PINK, 0.35);
    cairo_pattern_add_color_stop_rgba(glow, 1, PINK, 0.0);
    cairo_set_source(cr, glow);
    cairo_rectangle(cr, 0, 0, w, hy);
    cairo_fill(cr);
    cairo_pattern_destroy(glow);

    /* angular mountains */
    rnd_state = 27;
    for (int side = 0; side < 2; side++) {
        cairo_new_path(cr);
        double x0 = side ? w : 0, dir = side ? -1 : 1;
        cairo_move_to(cr, x0, hy);
        double x = 0;
        while (x < w * 0.40) {
            double peak = hy - h * (0.04 + rnd() * 0.12) * (1 - x / (w * 0.45));
            cairo_line_to(cr, x0 + dir * (x + w * 0.03), peak);
            x += w * (0.04 + rnd() * 0.05);
            cairo_line_to(cr, x0 + dir * x, hy - h * 0.01 * rnd());
        }
        cairo_line_to(cr, x0 + dir * x, hy);
        cairo_close_path(cr);
        cairo_set_source_rgb(cr, (vana_theme[3][0] * 0.88 + vana_theme[2][0] * 0.12), (vana_theme[3][1] * 0.88 + vana_theme[2][1] * 0.12), (vana_theme[3][2] * 0.88 + vana_theme[2][2] * 0.12));
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, VIOLET, 0.9);
        cairo_set_line_width(cr, 1.5);
        cairo_stroke(cr);
    }

    /* ground */
    cairo_pattern_t *gr = cairo_pattern_create_linear(0, hy, 0, h);
    cairo_pattern_add_color_stop_rgb(gr, 0, (vana_theme[3][0] * 0.84 + vana_theme[2][0] * 0.16), (vana_theme[3][1] * 0.84 + vana_theme[2][1] * 0.16), (vana_theme[3][2] * 0.84 + vana_theme[2][2] * 0.16));
    cairo_pattern_add_color_stop_rgb(gr, 1, NIGHT);
    cairo_set_source(cr, gr);
    cairo_rectangle(cr, 0, hy, w, h - hy);
    cairo_fill(cr);
    cairo_pattern_destroy(gr);

    /* neon perspective grid */
    for (int pass = 0; pass < 2; pass++) {
        cairo_set_line_width(cr, pass ? 1.4 : 5);
        double a = pass ? 0.9 : 0.18;
        for (int i = 1; i <= 14; i++) {
            double t = (double)i / 14, gy = hy + (h - hy) * t * t;
            cairo_set_source_rgba(cr, PINK, a * (0.35 + 0.65 * t));
            cairo_move_to(cr, 0, gy);
            cairo_line_to(cr, w, gy);
            cairo_stroke(cr);
        }
        for (int i = -24; i <= 24; i++) {
            cairo_set_source_rgba(cr, CYAN, a * 0.8);
            cairo_move_to(cr, w / 2.0 + i * w * 0.012, hy);
            cairo_line_to(cr, w / 2.0 + i * w * 0.11, h);
            cairo_stroke(cr);
        }
    }
    /* horizon line */
    cairo_set_source_rgba(cr, CYAN, 0.9);
    cairo_set_line_width(cr, 2);
    cairo_move_to(cr, 0, hy);
    cairo_line_to(cr, w, hy);
    cairo_stroke(cr);
}

void draw_taskbar(cairo_t *cr, struct vw_output *o, struct vw_server *s) {
    int w = o->box.width, h = TASKBAR_H;
    cairo_set_source_rgba(cr, NIGHT, 0.93);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);
    cairo_pattern_t *p = neon_h(0, w, 1);
    cairo_set_source(cr, p);
    cairo_rectangle(cr, 0, 0, w, 2);
    cairo_fill(cr);
    cairo_pattern_destroy(p);

    /* start button: the striped 27 */
    o->start_btn = (struct wlr_box){ 6, 5, 86, h - 8 };
    slant(cr, 6, 6, 86, h - 10, 12);
    cairo_set_source_rgba(cr, VIOLET, s->menu.open ? 0.45 : (s->hover_start ? 0.30 : 0.14));
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, PINK, s->menu.open ? 1 : 0.55);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    draw_27(cr, 49, h / 2.0 + 1, 34);

    /* window buttons */
    int clock_w = CLOCK_W, x0 = 104, tray_w = tray_width(s), avail = w - x0 - clock_w - tray_w - 24;
    int n = 0;
    struct vw_view *v;
    wl_list_for_each(v, &s->views, link) if (v->mapped) n++;
    int bw = n ? avail / n : 0;
    if (bw > 230) bw = 230;
    o->ntask = 0;
    int i = 0;
    wl_list_for_each_reverse(v, &s->views, link) {       /* oldest first: stable order */
        if (!v->mapped || o->ntask >= MAX_TASKS) continue;
        double x = x0 + i * bw;
        bool act = v == s->focused && !v->minimized;
        slant(cr, x, 7, bw - 6, h - 13, 10);
        cairo_set_source_rgba(cr, vana_theme[act ? 0 : 2][0], vana_theme[act ? 0 : 2][1], vana_theme[act ? 0 : 2][2], act ? 0.22 : 0.10);
        cairo_fill(cr);
        if (act) {
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, x + 2, h - 8, bw - 16, 2.5);
            cairo_fill(cr);
        }
        const char *t = v->xdg->title && *v->xdg->title ? v->xdg->title : (v->xdg->app_id ? v->xdg->app_id : "Window");
        draw_icon(cr, v->xdg->app_id, t, x + 14, (h - 24) / 2.0, 24);
        text(cr, t, "DejaVu Sans 11px", x + 44, h / 2.0, bw - 62, 1, 1, 1, v->minimized ? 0.45 : 0.95, 0);
        o->task[o->ntask].box = (struct wlr_box){ (int)x, 0, bw - 6, h };
        o->task[o->ntask].view = v;
        o->ntask++;
        i++;
    }

    /* clock */
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char hm[16], date[32];
    strftime(hm, sizeof hm, "%H:%M", &tm);
    strftime(date, sizeof date, "%d.%m.%Y", &tm);
    double cx = w - clock_w - 6;
    /* tray: speaker + bell (with the number of notifications); together with the clock it opens quick settings */
    double tx = cx - tray_w - 6;
    o->qs_btn = (struct wlr_box){ (int)tx, 0, (int)(w - tx), h };
    slant(cr, tx, 6, tray_w, h - 10, 12);
    cairo_set_source_rgba(cr, VIOLET, s->qs.open ? 0.45 : 0.14);
    cairo_fill(cr);
    draw_status(cr, s, tx + 6, h / 2.0);
    tx += tray_w - 78;                                  /* speaker + bell after the status glyphs */
    draw_glyph(cr, s->qs.muted || s->qs.volume == 0 ? GLYPH_MUTED : GLYPH_SPEAKER, tx + 12, h / 2.0 - 11, 22, 1, 1, 1, 0.9);
    draw_glyph(cr, s->qs.dnd ? GLYPH_BELL_OFF : GLYPH_BELL, tx + 42, h / 2.0 - 11, 22, 1, 1, 1, 0.9);
    if (s->nnotif && !s->qs.dnd) {
        char num[8];
        snprintf(num, sizeof num, "%d", s->nnotif > 9 ? 9 : s->nnotif);
        cairo_arc(cr, tx + 62, h / 2.0 - 9, 7, 0, 2 * M_PI);
        cairo_set_source_rgb(cr, PINK);
        cairo_fill(cr);
        text(cr, num, "DejaVu Sans Bold 9px", tx + 55, h / 2.0 - 9, 14, 1, 1, 1, 1, 1);
    }
    slant(cr, cx, 6, clock_w, h - 10, 12);
    cairo_set_source_rgba(cr, CYAN, s->qs.open ? 0.25 : 0.10);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, CYAN, 0.6);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    text(cr, hm, "DejaVu Sans Bold Oblique 15px", cx + 18, h / 2.0 - 7, clock_w - 30, CYAN, 1, 1);
    text(cr, date, "DejaVu Sans 10px", cx + 18, h / 2.0 + 10, clock_w - 30, 0.85, 0.80, 1.0, 0.9, 1);
}

void draw_menu(cairo_t *cr, struct vw_menu *m) {
    int w = m->box.width, h = m->box.height, cut = 26;
    /* angular panel: top-right and bottom-left corners cut */
    cairo_new_path(cr);
    cairo_move_to(cr, 0, 0);
    cairo_line_to(cr, w - cut, 0);
    cairo_line_to(cr, w, cut);
    cairo_line_to(cr, w, h);
    cairo_line_to(cr, cut, h);
    cairo_line_to(cr, 0, h - cut);
    cairo_close_path(cr);
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgba(bg, 0, (vana_theme[3][0] * 0.85 + vana_theme[2][0] * 0.15), (vana_theme[3][1] * 0.85 + vana_theme[2][1] * 0.15), (vana_theme[3][2] * 0.85 + vana_theme[2][2] * 0.15), 0.97);
    cairo_pattern_add_color_stop_rgba(bg, 1, NIGHT, 0.97);
    cairo_set_source(cr, bg);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(bg);
    cairo_pattern_t *p = neon_h(0, w, 1);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);

    /* header */
    text(cr, "openVana", "DejaVu Sans Bold Oblique 24px", 24, 40, 0, 0.92, 0.92, 1.0, 1, 0);
    draw_27(cr, 190, 41, 40);
    cairo_set_source_rgba(cr, PINK, 0.8);
    for (int i = 0; i < 3; i++) {                       /* slanted accent stripes */
        cairo_move_to(cr, w - 120 + i * 14, 26);
        cairo_line_to(cr, w - 132 + i * 14, 56);
    }
    cairo_set_line_width(cr, 3);
    cairo_stroke(cr);

    /* search field: typing while the menu is open searches */
    slant(cr, 16, 64, w - 32, 36, 10);
    cairo_set_source_rgba(cr, NIGHT, 0.9);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, CYAN, m->q[0] ? 0.9 : 0.45);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    cairo_set_source_rgba(cr, CYAN, 0.9);                /* magnifier */
    cairo_set_line_width(cr, 2);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 40, 80, 6, 0, 2 * M_PI);
    cairo_move_to(cr, 44.5, 84.5);
    cairo_line_to(cr, 50, 90);
    cairo_stroke(cr);
    if (m->q[0]) {
        char shown[80];
        snprintf(shown, sizeof shown, "%s\u2595", m->q);
        text(cr, shown, "DejaVu Sans 14px", 60, 82, w - 100, 1, 1, 1, 1, 0);
    } else text(cr, "Type to search apps", "DejaVu Sans Oblique 13px", 60, 82, w - 100, 1, 1, 1, 0.5, 0);

    /* apps */
    text(cr, m->q[0] ? "RESULTS" : "APPS", "DejaVu Sans Bold 10px", 24, MENU_HEAD - 8, 0, CYAN, 0.9, 0);
    for (int i = 0; i < m->nvis && i < m->rows; i++) {
        double y = MENU_HEAD + i * MENU_ROW;
        struct vw_app *ap = &m->apps[m->vis[i]];
        if (i == m->hover) {
            slant(cr, 12, y + 2, w - 24, MENU_ROW - 4, 10);
            cairo_set_source_rgba(cr, PINK, 0.22);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, 14, y + 8, 3, MENU_ROW - 16);
            cairo_fill(cr);
        }
        draw_icon(cr, ap->icon, ap->name, 26, y + 6, MENU_ROW - 12);
        text(cr, ap->name, "DejaVu Sans 13px", 72, y + MENU_ROW / 2.0, w - 100, 1, 1, 1, 0.95, 0);
    }
    if (m->nvis == 0)
        text(cr, m->q[0] ? "Nothing found" : "No apps installed yet", "DejaVu Sans Oblique 12px", 24, MENU_HEAD + 20, 0,
             1, 1, 1, 0.6, 0);
    else if (m->nvis > m->rows) {
        char more[48];
        snprintf(more, sizeof more, "%d more — type to search", m->nvis - m->rows);
        text(cr, more, "DejaVu Sans Oblique 11px", 24, MENU_HEAD + m->rows * MENU_ROW + 2, w - 48, 1, 1, 1, 0.55, 0);
    }

    /* power row */
    double py = h - MENU_FOOT;
    cairo_set_source_rgba(cr, VIOLET, 0.5);
    cairo_rectangle(cr, 16, py, w - 32, 1);
    cairo_fill(cr);
    static const char *labels[3] = { "Log out", "Restart", "Shut down" };
    double bw = (w - 48) / 3.0;
    for (int i = 0; i < 3; i++) {
        double x = 16 + i * (bw + 8);
        slant(cr, x, py + 12, bw, MENU_FOOT - 30, 8);
        bool hov = m->hover == -10 - i;
        cairo_set_source_rgba(cr, vana_theme[i == 2 ? 0 : 2][0], vana_theme[i == 2 ? 0 : 2][1], vana_theme[i == 2 ? 0 : 2][2], hov ? 0.45 : 0.15);
        cairo_fill(cr);
        text(cr, labels[i], "DejaVu Sans Bold 11px", x, py + 12 + (MENU_FOOT - 30) / 2.0, bw, 1, 1, 1, 1, 1);
    }
}

/* Window frame (server-side decoration). Drawn into a buffer that is DECO_MARGIN larger on
 * every side (invisible grab area for resizing). fw/fh = frame size. */
void draw_frame(cairo_t *cr, int fw, int fh, const char *title, bool active, int hover_btn) {
    cairo_translate(cr, DECO_MARGIN, DECO_MARGIN);
    int B = BORDER, T = TITLE_H, cut = 14;
    cairo_pattern_t *edge = active ? neon_h(0, fw, 1) : NULL;
    /* outer shape with the top-left corner cut */
    cairo_new_path(cr);
    cairo_move_to(cr, cut, 0);
    cairo_line_to(cr, fw, 0);
    cairo_line_to(cr, fw, fh);
    cairo_line_to(cr, 0, fh);
    cairo_line_to(cr, 0, cut);
    cairo_close_path(cr);
    if (edge) cairo_set_source(cr, edge); else cairo_set_source_rgb(cr, (vana_theme[3][0] * 0.65 + vana_theme[2][0] * 0.35), (vana_theme[3][1] * 0.65 + vana_theme[2][1] * 0.35), (vana_theme[3][2] * 0.65 + vana_theme[2][2] * 0.35));
    cairo_fill(cr);
    /* title bar */
    cairo_new_path(cr);
    cairo_move_to(cr, cut + 1, B);
    cairo_line_to(cr, fw - B, B);
    cairo_line_to(cr, fw - B, T);
    cairo_line_to(cr, B, T);
    cairo_line_to(cr, B, cut + 1);
    cairo_close_path(cr);
    cairo_pattern_t *tb = cairo_pattern_create_linear(0, 0, 0, T);
    cairo_pattern_add_color_stop_rgb(tb, 0, (vana_theme[3][0] * 0.82 + vana_theme[2][0] * 0.18), (vana_theme[3][1] * 0.82 + vana_theme[2][1] * 0.18), (vana_theme[3][2] * 0.82 + vana_theme[2][2] * 0.18));
    cairo_pattern_add_color_stop_rgb(tb, 1, NIGHT);
    cairo_set_source(cr, tb);
    cairo_fill(cr);
    cairo_pattern_destroy(tb);

    /* title tab */
    int btns = 3 * 44 + 10, tw = fw - btns - 60;
    if (tw > 420) tw = 420;
    if (tw > 80) {
        slant(cr, B + 10, B + 4, tw, T - B - 8, 0);
        cairo_new_path(cr);
        cairo_move_to(cr, B + 12, B + 4);
        cairo_line_to(cr, B + 12 + tw, B + 4);
        cairo_line_to(cr, B + tw, T - 4);
        cairo_line_to(cr, B + 4, T - 4);
        cairo_close_path(cr);
        cairo_pattern_t *tp = cairo_pattern_create_linear(B, 0, B + tw, 0);
        cairo_pattern_add_color_stop_rgba(tp, 0, PINK, active ? 0.45 : 0.15);
        cairo_pattern_add_color_stop_rgba(tp, 1, VIOLET, 0.0);
        cairo_set_source(cr, tp);
        cairo_fill(cr);
        cairo_pattern_destroy(tp);
        text(cr, title, "DejaVu Sans Bold Oblique 12px", B + 22, (B + T) / 2.0, tw - 30, 1, 1, 1, active ? 1 : 0.6, 0);
        /* accent stripes after the tab */
        for (int i = 0; i < 3; i++) {
            double ax = B + tw + 18 + i * 9;
            if (ax + 10 > fw - btns) break;
            int k = i == 0 ? 0 : i == 1 ? 2 : 1;          /* pink, violet, cyan of the theme */
            cairo_set_source_rgba(cr, vana_theme[k][0], vana_theme[k][1], vana_theme[k][2], active ? 0.9 : 0.3);
            cairo_move_to(cr, ax + 6, B + 6);
            cairo_line_to(cr, ax, T - 6);
            cairo_set_line_width(cr, 3);
            cairo_stroke(cr);
        }
    }
    /* buttons: minimise (cyan), maximise (violet), close (pink) */
    for (int i = 0; i < 3; i++) {
        double x = fw - B - (3 - i) * 44, y = B + 5, bh = T - B - 10;
        slant(cr, x, y, 40, bh, 8);
        int k = i == 2 ? 0 : i == 1 ? 2 : 1;
        double r = vana_theme[k][0], g = vana_theme[k][1], b = vana_theme[k][2];
        cairo_set_source_rgba(cr, r, g, b, hover_btn == i ? 0.85 : (active ? 0.28 : 0.12));
        cairo_fill(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, active || hover_btn == i ? 1 : 0.5);
        cairo_set_line_width(cr, 1.6);
        double mx = x + 20, my = y + bh / 2.0;
        if (i == 0) { cairo_move_to(cr, mx - 6, my + 4); cairo_line_to(cr, mx + 6, my + 4); }
        if (i == 1) cairo_rectangle(cr, mx - 6, my - 5, 12, 10);
        if (i == 2) { cairo_move_to(cr, mx - 5, my - 5); cairo_line_to(cr, mx + 5, my + 5);
                      cairo_move_to(cr, mx + 5, my - 5); cairo_line_to(cr, mx - 5, my + 5); }
        cairo_stroke(cr);
    }
    if (edge) cairo_pattern_destroy(edge);
}
