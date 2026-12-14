#define _GNU_SOURCE
/* openVana 27 desktop — app logos.
 * Core apps get built-in synthwave logos drawn as vectors (sharp at any size).
 * Other apps use their own PNG from the icon theme; if there is none, a slanted
 * neon tile with the app's first letter is drawn. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <stdbool.h>
#include <cairo.h>

#include "gfx.h"

void draw_27(cairo_t *cr, double cx, double cy, double size);
void draw_icon(cairo_t *cr, const char *icon, const char *label, double x, double y, double size);

enum { IC_NONE, IC_TERMINAL, IC_EDITOR, IC_FILES, IC_SETTINGS, IC_BROWSER, IC_VANA, IC_MUSIC, IC_MONITOR, IC_SOFTWARE };

static int builtin_for(const char *name) {
    static const struct { const char *n; int id; } map[] = {
        { "foot", IC_TERMINAL }, { "terminal", IC_TERMINAL }, { "utilities-terminal", IC_TERMINAL },
        { "org.codeberg.dnkl.foot", IC_TERMINAL },
        { "gvim", IC_EDITOR }, { "vim", IC_EDITOR }, { "text-editor", IC_EDITOR },
        { "accessories-text-editor", IC_EDITOR }, { "vana-notepad", IC_EDITOR },
        { "system-file-manager", IC_FILES }, { "vana-files", IC_FILES }, { "folder", IC_FILES },
        { "preferences-system", IC_SETTINGS }, { "vana-settings", IC_SETTINGS },
        { "vana-27", IC_VANA }, { "openvana", IC_VANA }, { "vana-installer", IC_VANA },
        { "web-browser", IC_BROWSER }, { "vana-browser", IC_BROWSER },
        { "multimedia-audio-player", IC_MUSIC }, { "vana-music", IC_MUSIC },
        { "utilities-system-monitor", IC_MONITOR }, { "vana-monitor", IC_MONITOR },
        { "system-software-install", IC_SOFTWARE }, { "vana-software", IC_SOFTWARE },
        { "vana-welcome", IC_VANA },
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcasecmp(name, map[i].n)) return map[i].id;
    return IC_NONE;
}

/* the shared logo base: a dark tile with the top-left corner cut and a neon edge */
static void tile(cairo_t *cr, double s) {
    double c = s * 0.24;
    cairo_new_path(cr);
    cairo_move_to(cr, c, 0);
    cairo_line_to(cr, s, 0);
    cairo_line_to(cr, s, s - c * 0.5);
    cairo_line_to(cr, s - c * 0.5, s);
    cairo_line_to(cr, 0, s);
    cairo_line_to(cr, 0, c);
    cairo_close_path(cr);
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, s);
    cairo_pattern_add_color_stop_rgb(bg, 0, 0.16, 0.05, 0.36);
    cairo_pattern_add_color_stop_rgb(bg, 1, NIGHT);
    cairo_set_source(cr, bg);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(bg);
    cairo_pattern_t *e = cairo_pattern_create_linear(0, 0, s, s);
    cairo_pattern_add_color_stop_rgb(e, 0, PINK);
    cairo_pattern_add_color_stop_rgb(e, 1, CYAN);
    cairo_set_source(cr, e);
    cairo_set_line_width(cr, fmax(1.2, s * 0.05));
    cairo_stroke(cr);
    cairo_pattern_destroy(e);
}

static void neon_stroke(cairo_t *cr, double s, double w, double r, double g, double b) {
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
    cairo_set_source_rgba(cr, r, g, b, 0.30);      /* glow */
    cairo_set_line_width(cr, s * w * 2.4);
    cairo_stroke_preserve(cr);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_set_line_width(cr, s * w);
    cairo_stroke(cr);
}

static void draw_builtin(cairo_t *cr, int id, double s) {
    tile(cr, s);
    switch (id) {
    case IC_TERMINAL:                                  /* >_ prompt */
        cairo_move_to(cr, s * 0.24, s * 0.32);
        cairo_line_to(cr, s * 0.44, s * 0.50);
        cairo_line_to(cr, s * 0.24, s * 0.68);
        neon_stroke(cr, s, 0.075, CYAN);
        cairo_move_to(cr, s * 0.52, s * 0.70);
        cairo_line_to(cr, s * 0.78, s * 0.70);
        neon_stroke(cr, s, 0.075, PINK);
        break;
    case IC_EDITOR:                                    /* page lines + slanted pen */
        for (int i = 0; i < 3; i++) {
            cairo_move_to(cr, s * 0.22, s * (0.32 + i * 0.16));
            cairo_line_to(cr, s * (i == 2 ? 0.46 : 0.60), s * (0.32 + i * 0.16));
        }
        neon_stroke(cr, s, 0.055, CYAN);
        cairo_move_to(cr, s * 0.82, s * 0.24);
        cairo_line_to(cr, s * 0.56, s * 0.74);
        neon_stroke(cr, s, 0.09, PINK);
        break;
    case IC_FILES:                                     /* angular folder */
        cairo_move_to(cr, s * 0.18, s * 0.30);
        cairo_line_to(cr, s * 0.42, s * 0.30);
        cairo_line_to(cr, s * 0.50, s * 0.38);
        cairo_line_to(cr, s * 0.82, s * 0.38);
        cairo_line_to(cr, s * 0.76, s * 0.76);
        cairo_line_to(cr, s * 0.18, s * 0.76);
        cairo_close_path(cr);
        neon_stroke(cr, s, 0.06, PINK);
        cairo_move_to(cr, s * 0.26, s * 0.52);
        cairo_line_to(cr, s * 0.72, s * 0.52);
        neon_stroke(cr, s, 0.05, CYAN);
        break;
    case IC_SETTINGS:                                  /* sliders */
        for (int i = 0; i < 3; i++) {
            double y = s * (0.32 + i * 0.18), k = s * (0.34 + ((i * 7) % 5) * 0.09);
            cairo_move_to(cr, s * 0.20, y);
            cairo_line_to(cr, s * 0.80, y);
            neon_stroke(cr, s, 0.04, CYAN);
            cairo_rectangle(cr, k - s * 0.05, y - s * 0.06, s * 0.10, s * 0.12);
            cairo_set_source_rgb(cr, PINK);
            cairo_fill(cr);
        }
        break;
    case IC_VANA:
        draw_27(cr, s * 0.5, s * 0.52, s * 0.58);
        break;
    case IC_BROWSER:                                   /* globe with a horizon grid */
        cairo_arc(cr, s * 0.5, s * 0.52, s * 0.28, 0, 2 * M_PI);
        neon_stroke(cr, s, 0.055, CYAN);
        cairo_save(cr);
        cairo_translate(cr, s * 0.5, s * 0.52);
        cairo_scale(cr, 0.45, 1);
        cairo_arc(cr, 0, 0, s * 0.28, 0, 2 * M_PI);
        cairo_restore(cr);
        neon_stroke(cr, s, 0.04, PINK);
        cairo_move_to(cr, s * 0.22, s * 0.52);
        cairo_line_to(cr, s * 0.78, s * 0.52);
        neon_stroke(cr, s, 0.04, PINK);
        break;
    case IC_MUSIC:                                     /* double note */
        cairo_move_to(cr, s * 0.40, s * 0.66);
        cairo_line_to(cr, s * 0.40, s * 0.26);
        cairo_line_to(cr, s * 0.76, s * 0.20);
        cairo_line_to(cr, s * 0.76, s * 0.60);
        neon_stroke(cr, s, 0.055, CYAN);
        for (int i = 0; i < 2; i++) {
            cairo_save(cr);
            cairo_translate(cr, s * (i ? 0.67 : 0.31), s * (i ? 0.62 : 0.68));
            cairo_scale(cr, 1.25, 1);
            cairo_arc(cr, 0, 0, s * 0.08, 0, 2 * M_PI);
            cairo_restore(cr);
            cairo_set_source_rgb(cr, PINK);
            cairo_fill(cr);
        }
        break;
    case IC_MONITOR:                                   /* pulse line */
        cairo_move_to(cr, s * 0.16, s * 0.56);
        cairo_line_to(cr, s * 0.34, s * 0.56);
        cairo_line_to(cr, s * 0.44, s * 0.28);
        cairo_line_to(cr, s * 0.56, s * 0.76);
        cairo_line_to(cr, s * 0.66, s * 0.46);
        cairo_line_to(cr, s * 0.84, s * 0.46);
        neon_stroke(cr, s, 0.06, PINK);
        cairo_move_to(cr, s * 0.18, s * 0.80);
        cairo_line_to(cr, s * 0.82, s * 0.80);
        neon_stroke(cr, s, 0.035, CYAN);
        break;
    case IC_SOFTWARE:                                  /* box with a down arrow */
        cairo_move_to(cr, s * 0.20, s * 0.46);
        cairo_line_to(cr, s * 0.20, s * 0.78);
        cairo_line_to(cr, s * 0.80, s * 0.78);
        cairo_line_to(cr, s * 0.80, s * 0.46);
        neon_stroke(cr, s, 0.055, CYAN);
        cairo_move_to(cr, s * 0.50, s * 0.18);
        cairo_line_to(cr, s * 0.50, s * 0.60);
        neon_stroke(cr, s, 0.06, PINK);
        cairo_move_to(cr, s * 0.36, s * 0.46);
        cairo_line_to(cr, s * 0.50, s * 0.60);
        cairo_line_to(cr, s * 0.64, s * 0.46);
        neon_stroke(cr, s, 0.06, PINK);
        break;
    }
}

/* --- PNG logos from the icon theme, cached by name --- */
#define CACHE_N 64
static struct { char name[96]; cairo_surface_t *img; bool tried; } cache[CACHE_N];

static cairo_surface_t *load_png(const char *name) {
    for (int i = 0; i < CACHE_N; i++)
        if (cache[i].tried && !strcmp(cache[i].name, name)) return cache[i].img;
    cairo_surface_t *img = NULL;
    char path[512];
    static const char *sizes[] = { "128x128", "96x96", "64x64", "256x256", "48x48", "512x512", "32x32" };
    if (name[0] == '/') {
        size_t n = strlen(name);
        if (n > 4 && !strcmp(name + n - 4, ".png")) img = cairo_image_surface_create_from_png(name);
    } else {
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0] && !img; i++) {
            snprintf(path, sizeof path, "/usr/share/icons/hicolor/%s/apps/%s.png", sizes[i], name);
            if (access(path, R_OK) == 0) img = cairo_image_surface_create_from_png(path);
        }
        if (!img) {
            snprintf(path, sizeof path, "/usr/share/pixmaps/%s.png", name);
            if (access(path, R_OK) == 0) img = cairo_image_surface_create_from_png(path);
        }
    }
    if (img && cairo_surface_status(img) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(img);
        img = NULL;
    }
    for (int i = 0; i < CACHE_N; i++)
        if (!cache[i].tried) {
            snprintf(cache[i].name, sizeof cache[i].name, "%s", name);
            cache[i].img = img;
            cache[i].tried = true;
            break;
        }
    return img;
}

static void draw_letter(cairo_t *cr, const char *label, double s) {
    tile(cr, s);
    char ini[2] = { '?', 0 };                 /* first ASCII letter or digit (cairo needs valid UTF-8) */
    for (const char *p = label; p && *p; p++)
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')) { ini[0] = *p; break; }
    if (ini[0] >= 'a' && ini[0] <= 'z') ini[0] -= 32;
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_OBLIQUE, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, s * 0.52);
    cairo_text_extents_t te;
    cairo_text_extents(cr, ini, &te);
    cairo_pattern_t *g = cairo_pattern_create_linear(0, s * 0.25, 0, s * 0.8);
    cairo_pattern_add_color_stop_rgb(g, 0, CYAN);
    cairo_pattern_add_color_stop_rgb(g, 1, PINK);
    cairo_set_source(cr, g);
    cairo_move_to(cr, (s - te.width) / 2 - te.x_bearing, (s - te.height) / 2 - te.y_bearing);
    cairo_show_text(cr, ini);
    cairo_pattern_destroy(g);
}

void draw_icon(cairo_t *cr, const char *icon, const char *label, double x, double y, double size) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    int id = icon && *icon ? builtin_for(icon) : IC_NONE;
    cairo_surface_t *img = !id && icon && *icon ? load_png(icon) : NULL;
    if (id) {
        draw_builtin(cr, id, size);
    } else if (img) {
        int iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img);
        double k = size / (iw > ih ? iw : ih);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, img, (size / k - iw) / 2, (size / k - ih) / 2);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
    } else {
        draw_letter(cr, label, size);
    }
    cairo_restore(cr);
}
