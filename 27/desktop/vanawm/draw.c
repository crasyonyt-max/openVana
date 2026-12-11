#define _GNU_SOURCE
/* openVana 27 desktop — drawing: wallpaper, taskbar, start menu, window frames.
 * Everything is drawn with Cairo + Pango in the synthwave style:
 * neon pink #FF2BD6, cyan #3FD7FF, violet #8A3BFF on night blue #0B0420, angular / slanted shapes. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pango/pangocairo.h>
#include "vanawm.h"

#define PINK   1.000, 0.169, 0.839
#define CYAN   0.247, 0.843, 1.000
#define VIOLET 0.541, 0.231, 1.000
#define NIGHT  0.043, 0.016, 0.125
#define SUN    1.000, 0.824, 0.247

static void text(cairo_t *cr, const char *s, const char *font, double x, double y,
                 double maxw, double r, double g, double b, double a, int align) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, s, -1);
    if (maxw > 0) {
        pango_layout_set_width(l, (int)(maxw * PANGO_SCALE));
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        if (align == 1) pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
        if (align == 2) pango_layout_set_alignment(l, PANGO_ALIGN_RIGHT);
    }
    int lw, lh;
    pango_layout_get_pixel_size(l, &lw, &lh);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, x, y - lh / 2.0);          /* y is the vertical centre */
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(fd);
    g_object_unref(l);
}

/* parallelogram leaning right: bottom edge shifted left by `skew` */
static void slant(cairo_t *cr, double x, double y, double w, double h, double skew) {
    cairo_new_path(cr);
    cairo_move_to(cr, x + skew, y);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x + w - skew, y + h);
    cairo_line_to(cr, x, y + h);
    cairo_close_path(cr);
}

static cairo_pattern_t *neon_h(double x0, double x1, double a) {
    cairo_pattern_t *p = cairo_pattern_create_linear(x0, 0, x1, 0);
    cairo_pattern_add_color_stop_rgba(p, 0.0, PINK, a);
    cairo_pattern_add_color_stop_rgba(p, 0.5, VIOLET, a);
    cairo_pattern_add_color_stop_rgba(p, 1.0, CYAN, a);
    return p;
}

/* The striped "27" from the openVana 27 logo: chrome-neon gradient, cut by horizontal
 * stripes that get wider towards the bottom (retro sunset style). */
void draw_27(cairo_t *cr, double cx, double cy, double size) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    char font[64];
    snprintf(font, sizeof font, "DejaVu Sans Bold Oblique %dpx", (int)size);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, "27", -1);
    PangoRectangle ink, log;
    pango_layout_get_pixel_extents(l, &ink, &log);
    double x = cx - ink.x - ink.width / 2.0, y = cy - ink.y - ink.height / 2.0;
    double top = cy - ink.height / 2.0, h = ink.height;

    /* glow */
    cairo_save(cr);
    cairo_move_to(cr, x, y);
    pango_cairo_layout_path(cr, l);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_source_rgba(cr, PINK, 0.25);
    cairo_set_line_width(cr, size * 0.12);
    cairo_stroke(cr);
    cairo_restore(cr);

    /* stripes: draw the gradient only on the bands between the gaps */
    cairo_save(cr);
    cairo_move_to(cr, x, y);
    pango_cairo_layout_path(cr, l);
    cairo_clip(cr);
    cairo_pattern_t *g = cairo_pattern_create_linear(0, top, 0, top + h);
    cairo_pattern_add_color_stop_rgb(g, 0.00, 1.0, 0.95, 1.0);
    cairo_pattern_add_color_stop_rgb(g, 0.30, PINK);
    cairo_pattern_add_color_stop_rgb(g, 0.65, VIOLET);
    cairo_pattern_add_color_stop_rgb(g, 1.00, CYAN);
    cairo_set_source(cr, g);
    double yy = top - 1;
    int i = 0;
    while (yy < top + h + 1) {
        double band = h * (0.16 - 0.018 * i), gap = h * (0.03 + 0.016 * i);
        if (band < h * 0.05) band = h * 0.05;
        cairo_rectangle(cr, cx - size * 2, yy, size * 4, band);
        yy += band + gap;
        i++;
    }
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    cairo_restore(cr);
    pango_font_description_free(fd);
    g_object_unref(l);
}

static unsigned rnd_state;
static double rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return ((rnd_state >> 8) & 0xffff) / 65535.0; }

void draw_wallpaper(cairo_t *cr, int w, int h) {
    double hy = h * 0.64;                                   /* horizon */
    /* sky */
    cairo_pattern_t *sky = cairo_pattern_create_linear(0, 0, 0, hy);
    cairo_pattern_add_color_stop_rgb(sky, 0.00, NIGHT);
    cairo_pattern_add_color_stop_rgb(sky, 0.45, 0.14, 0.03, 0.30);
    cairo_pattern_add_color_stop_rgb(sky, 0.80, 0.45, 0.07, 0.55);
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
        cairo_set_source_rgb(cr, 0.08, 0.02, 0.18);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, VIOLET, 0.9);
        cairo_set_line_width(cr, 1.5);
        cairo_stroke(cr);
    }

    /* ground */
    cairo_pattern_t *gr = cairo_pattern_create_linear(0, hy, 0, h);
    cairo_pattern_add_color_stop_rgb(gr, 0, 0.10, 0.02, 0.22);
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
    int clock_w = 150, x0 = 104, avail = w - x0 - clock_w - 16;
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
        cairo_set_source_rgba(cr, act ? 1.0 : 0.54, act ? 0.17 : 0.23, act ? 0.84 : 1.0, act ? 0.22 : 0.10);
        cairo_fill(cr);
        if (act) {
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, x + 2, h - 8, bw - 16, 2.5);
            cairo_fill(cr);
        }
        const char *t = v->xdg->title && *v->xdg->title ? v->xdg->title : (v->xdg->app_id ? v->xdg->app_id : "Window");
        text(cr, t, "DejaVu Sans 11px", x + 16, h / 2.0, bw - 34, 1, 1, 1, v->minimized ? 0.45 : 0.95, 0);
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
    slant(cr, cx, 6, clock_w, h - 10, 12);
    cairo_set_source_rgba(cr, CYAN, 0.10);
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
    cairo_pattern_add_color_stop_rgba(bg, 0, 0.09, 0.03, 0.22, 0.97);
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

    /* apps */
    text(cr, "APPS", "DejaVu Sans Bold 10px", 24, MENU_HEAD - 8, 0, CYAN, 0.9, 0);
    for (int i = 0; i < m->napps; i++) {
        double y = MENU_HEAD + i * MENU_ROW;
        if (i == m->hover) {
            slant(cr, 12, y + 2, w - 24, MENU_ROW - 4, 10);
            cairo_set_source_rgba(cr, PINK, 0.22);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, 14, y + 8, 3, MENU_ROW - 16);
            cairo_fill(cr);
        }
        /* app badge: slanted tile with the first letter */
        slant(cr, 26, y + 7, 34, MENU_ROW - 14, 6);
        cairo_pattern_t *bp = cairo_pattern_create_linear(26, y, 60, y + MENU_ROW);
        cairo_pattern_add_color_stop_rgb(bp, 0, VIOLET);
        cairo_pattern_add_color_stop_rgb(bp, 1, PINK);
        cairo_set_source(cr, bp);
        cairo_fill(cr);
        cairo_pattern_destroy(bp);
        char ini[8] = {0};
        ini[0] = m->apps[i].name[0];
        text(cr, ini, "DejaVu Sans Bold 14px", 26, y + MENU_ROW / 2.0, 34, 1, 1, 1, 1, 1);
        text(cr, m->apps[i].name, "DejaVu Sans 13px", 72, y + MENU_ROW / 2.0, w - 100, 1, 1, 1, 0.95, 0);
    }
    if (m->napps == 0)
        text(cr, "No apps installed yet", "DejaVu Sans Oblique 12px", 24, MENU_HEAD + 20, 0, 1, 1, 1, 0.6, 0);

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
        cairo_set_source_rgba(cr, i == 2 ? 1.0 : 0.54, i == 2 ? 0.17 : 0.23, i == 2 ? 0.84 : 1.0, hov ? 0.45 : 0.15);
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
    if (edge) cairo_set_source(cr, edge); else cairo_set_source_rgb(cr, 0.23, 0.11, 0.43);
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
    cairo_pattern_add_color_stop_rgb(tb, 0, 0.12, 0.04, 0.28);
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
            cairo_set_source_rgba(cr, i == 0 ? 1.0 : (i == 1 ? 0.54 : 0.25), i == 0 ? 0.17 : (i == 1 ? 0.23 : 0.84),
                                  i == 0 ? 0.84 : 1.0, active ? 0.9 : 0.3);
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
        double r = i == 2 ? 1.0 : (i == 1 ? 0.54 : 0.25), g = i == 2 ? 0.17 : (i == 1 ? 0.23 : 0.84),
               b = i == 2 ? 0.84 : 1.0;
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
