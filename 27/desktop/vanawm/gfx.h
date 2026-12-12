/* openVana 27 desktop — shared drawing helpers (Cairo + Pango) and the synthwave colours */
#ifndef VANA_GFX_H
#define VANA_GFX_H
#include <pango/pangocairo.h>

#define PINK   1.000, 0.169, 0.839
#define CYAN   0.247, 0.843, 1.000
#define VIOLET 0.541, 0.231, 1.000
#define NIGHT  0.043, 0.016, 0.125
#define SUN    1.000, 0.824, 0.247

static inline void text(cairo_t *cr, const char *s, const char *font, double x, double y,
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
static inline void slant(cairo_t *cr, double x, double y, double w, double h, double skew) {
    cairo_new_path(cr);
    cairo_move_to(cr, x + skew, y);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x + w - skew, y + h);
    cairo_line_to(cr, x, y + h);
    cairo_close_path(cr);
}

static inline cairo_pattern_t *neon_h(double x0, double x1, double a) {
    cairo_pattern_t *p = cairo_pattern_create_linear(x0, 0, x1, 0);
    cairo_pattern_add_color_stop_rgba(p, 0.0, PINK, a);
    cairo_pattern_add_color_stop_rgba(p, 0.5, VIOLET, a);
    cairo_pattern_add_color_stop_rgba(p, 1.0, CYAN, a);
    return p;
}

#endif
