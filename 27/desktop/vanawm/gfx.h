/* openVana 27 desktop — shared drawing helpers (Cairo + Pango) and the synthwave colours */
#ifndef VANA_GFX_H
#define VANA_GFX_H
#include <pango/pangocairo.h>

/* The colours come from the chosen theme (~/.config/openvana/theme, see theme.c):
 * vana_theme[0] pink accent, [1] cyan accent, [2] violet, [3] night background, [4] sun. */
extern double vana_theme[5][3];
#define PINK   vana_theme[0][0], vana_theme[0][1], vana_theme[0][2]
#define CYAN   vana_theme[1][0], vana_theme[1][1], vana_theme[1][2]
#define VIOLET vana_theme[2][0], vana_theme[2][1], vana_theme[2][2]
#define NIGHT  vana_theme[3][0], vana_theme[3][1], vana_theme[3][2]
#define SUN    vana_theme[4][0], vana_theme[4][1], vana_theme[4][2]
#define VANA_THEMES 4
extern const char *const vana_theme_names[VANA_THEMES];
int vana_theme_load(void);                  /* reads the setting, returns the theme number */
void vana_theme_set(int n);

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
