/* openVana 27 — the striped "27" logo (used by the desktop and the boot animation) */
#include <math.h>
#include <stdio.h>
#include <cairo.h>
#include "gfx.h"

void draw_27(cairo_t *cr, double cx, double cy, double size);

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

