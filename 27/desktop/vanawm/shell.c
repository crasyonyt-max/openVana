#define _GNU_SOURCE
/* openVana 27 desktop — stage 4 shell parts:
 *   quick settings panel (volume, brightness, do not disturb, lock, notification list),
 *   notifications (D-Bus server org.freedesktop.Notifications + synthwave cards),
 *   lock screen (password checked by the vana-checkpass helper),
 *   desktop sounds (startup / notification). */
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
#include <systemd/sd-bus.h>
#include <wlr/util/log.h>
#include "vanawm.h"
#include "gfx.h"

#define SOUND_DIR "/usr/share/sounds/openvana"

/* ---------- small drawing helpers ---------- */
static void text_block(cairo_t *cr, const char *s, const char *font, double x, double y, double w,
                       int lines, double r, double g, double b, double a) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, s, -1);
    pango_layout_set_width(l, (int)(w * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(l, -lines);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_move_to(cr, x, y);                      /* y is the top here */
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(fd);
    g_object_unref(l);
}

/* angular card: top-left and bottom-right corners cut */
static void card(cairo_t *cr, double w, double h, double cut, double alpha) {
    cairo_new_path(cr);
    cairo_move_to(cr, cut, 1);
    cairo_line_to(cr, w - 1, 1);
    cairo_line_to(cr, w - 1, h - cut);
    cairo_line_to(cr, w - cut, h - 1);
    cairo_line_to(cr, 1, h - 1);
    cairo_line_to(cr, 1, cut);
    cairo_close_path(cr);
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgba(bg, 0, 0.10, 0.04, 0.24, alpha);
    cairo_pattern_add_color_stop_rgba(bg, 1, NIGHT, alpha);
    cairo_set_source(cr, bg);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(bg);
    cairo_pattern_t *p = neon_h(0, w, 1);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);
}

/* line icons for the tray, quick settings and lock screen */
void draw_glyph(cairo_t *cr, int which, double x, double y, double s, double r, double g, double b, double a) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_set_line_width(cr, fmax(1.5, s * 0.09));
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    switch (which) {
    case GLYPH_SPEAKER: case GLYPH_MUTED:
        cairo_move_to(cr, s * 0.10, s * 0.38);
        cairo_line_to(cr, s * 0.28, s * 0.38);
        cairo_line_to(cr, s * 0.52, s * 0.16);
        cairo_line_to(cr, s * 0.52, s * 0.84);
        cairo_line_to(cr, s * 0.28, s * 0.62);
        cairo_line_to(cr, s * 0.10, s * 0.62);
        cairo_close_path(cr);
        cairo_fill(cr);
        if (which == GLYPH_MUTED) {
            cairo_move_to(cr, s * 0.64, s * 0.36); cairo_line_to(cr, s * 0.90, s * 0.64);
            cairo_move_to(cr, s * 0.90, s * 0.36); cairo_line_to(cr, s * 0.64, s * 0.64);
            cairo_stroke(cr);
        } else {
            cairo_arc(cr, s * 0.52, s * 0.5, s * 0.20, -0.9, 0.9);
            cairo_stroke(cr);
            cairo_arc(cr, s * 0.52, s * 0.5, s * 0.36, -0.9, 0.9);
            cairo_stroke(cr);
        }
        break;
    case GLYPH_BELL: case GLYPH_BELL_OFF:
        cairo_move_to(cr, s * 0.18, s * 0.74);
        cairo_line_to(cr, s * 0.28, s * 0.58);
        cairo_line_to(cr, s * 0.28, s * 0.40);
        cairo_curve_to(cr, s * 0.28, s * 0.14, s * 0.72, s * 0.14, s * 0.72, s * 0.40);
        cairo_line_to(cr, s * 0.72, s * 0.58);
        cairo_line_to(cr, s * 0.82, s * 0.74);
        cairo_close_path(cr);
        cairo_stroke(cr);
        cairo_move_to(cr, s * 0.42, s * 0.86);
        cairo_line_to(cr, s * 0.58, s * 0.86);
        cairo_stroke(cr);
        if (which == GLYPH_BELL_OFF) {
            cairo_move_to(cr, s * 0.12, s * 0.12);
            cairo_line_to(cr, s * 0.88, s * 0.88);
            cairo_stroke(cr);
        }
        break;
    case GLYPH_LOCK:
        cairo_rectangle(cr, s * 0.22, s * 0.46, s * 0.56, s * 0.42);
        cairo_fill(cr);
        cairo_arc(cr, s * 0.5, s * 0.42, s * 0.18, M_PI, 2 * M_PI);
        cairo_line_to(cr, s * 0.68, s * 0.48);
        cairo_move_to(cr, s * 0.32, s * 0.42);
        cairo_line_to(cr, s * 0.32, s * 0.48);
        cairo_stroke(cr);
        break;
    case GLYPH_SUN:
        cairo_arc(cr, s * 0.5, s * 0.5, s * 0.17, 0, 2 * M_PI);
        cairo_fill(cr);
        for (int i = 0; i < 8; i++) {
            double an = i * M_PI / 4;
            cairo_move_to(cr, s * (0.5 + cos(an) * 0.29), s * (0.5 + sin(an) * 0.29));
            cairo_line_to(cr, s * (0.5 + cos(an) * 0.42), s * (0.5 + sin(an) * 0.42));
        }
        cairo_stroke(cr);
        break;
    }
    cairo_restore(cr);
}

static void time_ago(long when, char *buf, size_t n) {
    long d = time(NULL) - when;
    if (d < 60) snprintf(buf, n, "now");
    else if (d < 3600) snprintf(buf, n, "%ld min", d / 60);
    else {
        struct tm tm;
        time_t t = when;
        localtime_r(&t, &tm);
        strftime(buf, n, "%H:%M", &tm);
    }
}

/* ---------- sound ---------- */
void sound_play(struct vw_server *s, const char *name) {
    if (s->qs.muted) return;
    char path[256], cmd[320];
    snprintf(path, sizeof path, SOUND_DIR "/%s.wav", name);
    if (access(path, R_OK) || access("/usr/bin/aplay", X_OK)) return;
    snprintf(cmd, sizeof cmd, "exec aplay -q '%s' 2>/dev/null", path);
    spawn(cmd);
}

/* ---------- volume (ALSA mixer) ---------- */
static snd_mixer_t *mixer_open(snd_mixer_elem_t **elem) {
    snd_mixer_t *m;
    *elem = NULL;
    if (snd_mixer_open(&m, 0) < 0) return NULL;
    if (snd_mixer_attach(m, "default") < 0 || snd_mixer_selem_register(m, NULL, NULL) < 0 || snd_mixer_load(m) < 0) {
        snd_mixer_close(m);
        return NULL;
    }
    static const char *names[] = { "Master", "PCM", "Speaker", "Headphone" };
    for (size_t i = 0; i < sizeof names / sizeof names[0] && !*elem; i++) {
        snd_mixer_selem_id_t *sid;
        snd_mixer_selem_id_alloca(&sid);
        snd_mixer_selem_id_set_name(sid, names[i]);
        snd_mixer_elem_t *e = snd_mixer_find_selem(m, sid);
        if (e && snd_mixer_selem_has_playback_volume(e)) *elem = e;
    }
    for (snd_mixer_elem_t *e = snd_mixer_first_elem(m); e && !*elem; e = snd_mixer_elem_next(e))
        if (snd_mixer_selem_has_playback_volume(e)) *elem = e;
    if (!*elem) { snd_mixer_close(m); return NULL; }
    return m;
}
static void volume_read(struct vw_server *s) {
    snd_mixer_elem_t *e;
    snd_mixer_t *m = mixer_open(&e);
    if (!m) { s->qs.volume = -1; return; }
    long lo, hi, v = 0;
    snd_mixer_selem_get_playback_volume_range(e, &lo, &hi);
    snd_mixer_selem_get_playback_volume(e, SND_MIXER_SCHN_FRONT_LEFT, &v);
    s->qs.volume = hi > lo ? (int)lround((v - lo) * 100.0 / (hi - lo)) : 0;
    int sw = 1;
    if (snd_mixer_selem_has_playback_switch(e)) snd_mixer_selem_get_playback_switch(e, SND_MIXER_SCHN_FRONT_LEFT, &sw);
    s->qs.muted = !sw;
    snd_mixer_close(m);
}
static void volume_write(struct vw_server *s) {
    snd_mixer_elem_t *e;
    snd_mixer_t *m = mixer_open(&e);
    if (!m) return;
    long lo, hi;
    snd_mixer_selem_get_playback_volume_range(e, &lo, &hi);
    snd_mixer_selem_set_playback_volume_all(e, lo + lround((hi - lo) * s->qs.volume / 100.0));
    if (snd_mixer_selem_has_playback_switch(e)) snd_mixer_selem_set_playback_switch_all(e, !s->qs.muted);
    snd_mixer_close(m);
}

/* ---------- screen brightness (/sys/class/backlight) ---------- */
static bool backlight_path(char *dir, size_t n) {
    DIR *d = opendir("/sys/class/backlight");
    if (!d) return false;
    struct dirent *e;
    bool ok = false;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.') { snprintf(dir, n, "/sys/class/backlight/%s", e->d_name); ok = true; break; }
    closedir(d);
    return ok;
}
static long read_long(const char *dir, const char *f) {
    char p[320];
    snprintf(p, sizeof p, "%s/%s", dir, f);
    FILE *fp = fopen(p, "r");
    long v = -1;
    if (fp) { if (fscanf(fp, "%ld", &v) != 1) v = -1; fclose(fp); }
    return v;
}
static void bright_read(struct vw_server *s) {
    char dir[256];
    s->qs.bright = -1;
    if (!backlight_path(dir, sizeof dir)) return;
    long cur = read_long(dir, "brightness"), max = read_long(dir, "max_brightness");
    if (cur >= 0 && max > 0) s->qs.bright = (int)lround(cur * 100.0 / max);
}
static void bright_write(struct vw_server *s) {
    char dir[256], p[320];
    if (!backlight_path(dir, sizeof dir)) return;
    long max = read_long(dir, "max_brightness");
    if (max <= 0) return;
    int pct = s->qs.bright < 5 ? 5 : s->qs.bright;             /* never fully black */
    snprintf(p, sizeof p, "%s/brightness", dir);
    FILE *fp = fopen(p, "w");
    if (fp) { fprintf(fp, "%ld\n", lround(max * pct / 100.0)); fclose(fp); }
}

/* ---------- quick settings panel ---------- */
#define QS_HEAD   58
#define QS_TILE   70
#define QS_SLIDER 46
#define QS_ITEM_H 54
#define QS_MAXITEMS 4

static int qs_height(struct vw_server *s) {
    int items = s->nnotif > QS_MAXITEMS ? QS_MAXITEMS : s->nnotif;
    return QS_HEAD + QS_TILE + 16 + QS_SLIDER * (s->qs.bright >= 0 ? 2 : 1) + 18 + 34 +
           (items ? items * QS_ITEM_H : 44) + 18;
}
static void add_hit(struct vw_qs *q, double x, double y, double w, double h, int id) {
    if (q->nhit >= (int)(sizeof q->hit / sizeof q->hit[0])) return;
    q->hit[q->nhit].box = (struct wlr_box){ (int)x, (int)y, (int)w, (int)h };
    q->hit[q->nhit].id = id;
    q->nhit++;
}

static void slider(cairo_t *cr, struct vw_qs *q, double y, int glyph, int value, int id, double w) {
    double x0 = 64, x1 = w - 70, cy = y + QS_SLIDER / 2.0;
    draw_glyph(cr, glyph, 24, cy - 13, 26, CYAN, 1);
    slant(cr, x0, cy - 4, x1 - x0, 8, 4);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_fill(cr);
    double fx = x0 + (x1 - x0) * value / 100.0;
    if (value > 0) {
        slant(cr, x0, cy - 4, fx - x0, 8, 4);
        cairo_pattern_t *p = neon_h(x0, x1, 1);
        cairo_set_source(cr, p);
        cairo_fill(cr);
        cairo_pattern_destroy(p);
    }
    slant(cr, fx - 8, cy - 11, 16, 22, 5);                /* knob */
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, PINK);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    char pct[8];
    snprintf(pct, sizeof pct, "%d%%", value);
    text(cr, pct, "DejaVu Sans Bold 12px", x1 + 14, cy, 44, 1, 1, 1, 0.9, 2);
    add_hit(q, x0 - 10, y, x1 - x0 + 20, QS_SLIDER, id);
}

static void tile_btn(cairo_t *cr, struct vw_qs *q, double x, double y, double w, double h,
                     int glyph, const char *label, bool on, int id) {
    slant(cr, x, y, w, h, 10);
    bool hov = q->hover == id;
    if (on) {
        cairo_pattern_t *p = cairo_pattern_create_linear(x, y, x + w, y + h);
        cairo_pattern_add_color_stop_rgba(p, 0, PINK, hov ? 1 : 0.85);
        cairo_pattern_add_color_stop_rgba(p, 1, VIOLET, hov ? 1 : 0.85);
        cairo_set_source(cr, p);
        cairo_fill(cr);
        cairo_pattern_destroy(p);
    } else {
        cairo_set_source_rgba(cr, VIOLET, hov ? 0.40 : 0.20);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, VIOLET, 0.7);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }
    draw_glyph(cr, glyph, x + w / 2 - 11, y + 10, 22, 1, 1, 1, 1);
    text(cr, label, "DejaVu Sans Bold 10px", x + 6, y + h - 16, w - 12, 1, 1, 1, 0.95, 1);
    add_hit(q, x, y, w, h, id);
}

static void draw_qs(cairo_t *cr, struct vw_server *s) {
    struct vw_qs *q = &s->qs;
    int w = q->box.width, h = q->box.height;
    q->nhit = 0;
    card(cr, w, h, 24, 0.97);
    text(cr, "Quick settings", "DejaVu Sans Bold Oblique 18px", 24, 30, 0, 0.92, 0.92, 1, 1, 0);
    char date[64];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(date, sizeof date, "%A, %d.%m.%Y", &tm);
    text(cr, date, "DejaVu Sans 11px", w - 220, 30, 196, CYAN, 0.9, 2);

    double y = QS_HEAD, tw = (w - 48 - 16) / 3.0;
    tile_btn(cr, q, 24, y, tw, QS_TILE - 8, q->dnd ? GLYPH_BELL_OFF : GLYPH_BELL, "Do not disturb", q->dnd, QS_DND);
    tile_btn(cr, q, 24 + tw + 8, y, tw, QS_TILE - 8, q->muted ? GLYPH_MUTED : GLYPH_SPEAKER,
             q->muted ? "Muted" : "Sound", q->muted, QS_MUTE);
    tile_btn(cr, q, 24 + 2 * (tw + 8), y, tw, QS_TILE - 8, GLYPH_LOCK, "Lock", false, QS_LOCK);
    y += QS_TILE + 16;

    if (q->volume >= 0) slider(cr, q, y, q->muted ? GLYPH_MUTED : GLYPH_SPEAKER, q->volume, QS_VOL, w);
    else text(cr, "No sound card found", "DejaVu Sans Oblique 12px", 64, y + QS_SLIDER / 2.0, 0, 1, 1, 1, 0.6, 0);
    y += QS_SLIDER;
    if (q->bright >= 0) { slider(cr, q, y, GLYPH_SUN, q->bright, QS_BRI, w); y += QS_SLIDER; }

    y += 10;
    cairo_set_source_rgba(cr, VIOLET, 0.5);
    cairo_rectangle(cr, 16, y, w - 32, 1);
    cairo_fill(cr);
    y += 8;
    text(cr, "NOTIFICATIONS", "DejaVu Sans Bold 10px", 24, y + 14, 0, CYAN, 0.9, 0);
    if (s->nnotif) {
        text(cr, "Clear all", "DejaVu Sans Bold 11px", w - 120, y + 14, 96, PINK, q->hover == QS_CLEAR ? 1 : 0.75, 2);
        add_hit(q, w - 120, y, 96, 28, QS_CLEAR);
    }
    y += 34;
    if (!s->nnotif) {
        text(cr, "No new notifications", "DejaVu Sans Oblique 12px", 24, y + 18, 0, 1, 1, 1, 0.55, 0);
        return;
    }
    for (int i = 0; i < s->nnotif && i < QS_MAXITEMS; i++) {
        struct vw_notif *n = &s->notif[i];
        if (q->hover == QS_ITEM + i) {
            slant(cr, 12, y + 2, w - 24, QS_ITEM_H - 4, 10);
            cairo_set_source_rgba(cr, PINK, 0.18);
            cairo_fill(cr);
        }
        draw_icon(cr, n->icon[0] ? n->icon : n->app, n->app[0] ? n->app : n->summary, 24, y + 11, 32);
        text(cr, n->summary, "DejaVu Sans Bold 12px", 68, y + 17, w - 150, 1, 1, 1, 0.95, 0);
        text(cr, n->body[0] ? n->body : n->app, "DejaVu Sans 11px", 68, y + 36, w - 100, 0.85, 0.82, 1, 0.8, 0);
        char ago[16];
        time_ago(n->when, ago, sizeof ago);
        text(cr, ago, "DejaVu Sans 10px", w - 84, y + 17, 60, CYAN, 0.8, 2);
        add_hit(q, 12, y, w - 24, QS_ITEM_H, QS_ITEM + i);
        y += QS_ITEM_H;
    }
}

static void qs_redraw(struct vw_server *s) {
    if (!s->qs.open) return;
    cairo_t *cr;
    struct cbuf *c = cbuf_new(s->qs.box.width, s->qs.box.height, &cr);
    draw_qs(cr, s);
    s->qs.buf = cbuf_show(c, cr, s->qs.buf, s->layer_menu);
    wlr_scene_node_set_position(&s->qs.buf->node, s->qs.box.x, s->qs.box.y);
    wlr_scene_node_set_enabled(&s->qs.buf->node, true);
}
static void qs_place(struct vw_server *s) {
    struct vw_output *o = output_at(s, s->cursor->x, s->cursor->y);
    if (!o) return;
    int h = qs_height(s);
    s->qs.box = (struct wlr_box){ o->box.x + o->box.width - QS_W - 6, o->box.y + o->box.height - TASKBAR_H - h - 6, QS_W, h };
}
void qs_close(struct vw_server *s) {
    if (!s->qs.open) return;
    s->qs.open = false;
    if (s->qs.buf) wlr_scene_node_set_enabled(&s->qs.buf->node, false);
    redraw_taskbars(s);
}
void qs_toggle(struct vw_server *s) {
    if (s->qs.open) { qs_close(s); return; }
    menu_close(s);
    volume_read(s);
    bright_read(s);
    s->qs.open = true;
    s->qs.hover = s->qs.slider = QS_NONE;
    qs_place(s);
    qs_redraw(s);
    redraw_taskbars(s);
}
static int qs_hit(struct vw_server *s) {
    double lx = s->cursor->x - s->qs.box.x, ly = s->cursor->y - s->qs.box.y;
    for (int i = 0; i < s->qs.nhit; i++)
        if (wlr_box_contains_point(&s->qs.hit[i].box, lx, ly)) return s->qs.hit[i].id;
    return QS_NONE;
}
static bool slider_set(struct vw_server *s, int id) {
    for (int i = 0; i < s->qs.nhit; i++) {
        if (s->qs.hit[i].id != id) continue;
        struct wlr_box *b = &s->qs.hit[i].box;
        double x0 = b->x + 10, x1 = b->x + b->width - 10;
        int v = (int)lround((s->cursor->x - s->qs.box.x - x0) * 100.0 / (x1 - x0));
        v = v < 0 ? 0 : v > 100 ? 100 : v;
        if (id == QS_VOL) {
            if (v == s->qs.volume) return false;
            s->qs.volume = v;
            if (s->qs.muted && v > 0) s->qs.muted = false;
            volume_write(s);
        } else {
            if (v == s->qs.bright) return false;
            s->qs.bright = v;
            bright_write(s);
        }
        return true;
    }
    return false;
}
bool qs_motion(struct vw_server *s) {
    if (!s->qs.open) return false;
    if (s->mode == CUR_SLIDER) {
        if (slider_set(s, s->qs.slider)) { qs_redraw(s); redraw_taskbars(s); }
        return true;
    }
    bool inside = wlr_box_contains_point(&s->qs.box, s->cursor->x, s->cursor->y);
    int h = inside ? qs_hit(s) : QS_NONE;
    if (h != s->qs.hover) { s->qs.hover = h; qs_redraw(s); }
    return inside;
}
static void notif_remove(struct vw_server *s, int i, uint32_t reason);
bool qs_button(struct vw_server *s, bool pressed) {
    if (!s->qs.open) return false;
    if (!pressed) {
        if (s->mode == CUR_SLIDER) {
            s->mode = CUR_PASS;
            if (s->qs.slider == QS_VOL) sound_play(s, "notify");    /* hear the new level */
            s->qs.slider = QS_NONE;
            return true;
        }
        return false;
    }
    if (!wlr_box_contains_point(&s->qs.box, s->cursor->x, s->cursor->y)) return false;
    int h = qs_hit(s);
    switch (h) {
    case QS_DND: s->qs.dnd = !s->qs.dnd; break;
    case QS_MUTE: s->qs.muted = !s->qs.muted; volume_write(s); break;
    case QS_LOCK: qs_close(s); lock_screen(s); return true;
    case QS_VOL: case QS_BRI:
        s->mode = CUR_SLIDER;
        s->qs.slider = h;
        slider_set(s, h);
        break;
    case QS_CLEAR: while (s->nnotif) notif_remove(s, 0, 2); qs_place(s); break;
    default:
        if (h >= QS_ITEM && h - QS_ITEM < s->nnotif) { notif_remove(s, h - QS_ITEM, 2); qs_place(s); }
        break;
    }
    qs_redraw(s);
    redraw_taskbars(s);
    return true;
}
bool qs_key(struct vw_server *s, xkb_keysym_t sym) {
    if (sym == XKB_KEY_Escape) { qs_close(s); return true; }
    return false;
}

/* ---------- notifications ---------- */
static void notif_draw(struct vw_server *s, struct vw_notif *n) {
    cairo_t *cr;
    struct cbuf *c = cbuf_new(NOTIF_W, NOTIF_H, &cr);
    card(cr, NOTIF_W, NOTIF_H, 18, 0.96);
    cairo_set_source_rgb(cr, PINK);                         /* neon accent bar */
    cairo_rectangle(cr, 1, 24, 4, NOTIF_H - 40);
    cairo_fill(cr);
    draw_icon(cr, n->icon[0] ? n->icon : n->app, n->app[0] ? n->app : n->summary, 18, 20, 44);
    char head[96];
    snprintf(head, sizeof head, "%s", n->app[0] ? n->app : "openVana");
    for (char *p = head; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    text(cr, head, "DejaVu Sans Bold 9px", 76, 18, NOTIF_W - 120, CYAN, 0.9, 0);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.5);                            /* close mark */
    cairo_set_line_width(cr, 1.6);
    cairo_move_to(cr, NOTIF_W - 26, 12); cairo_line_to(cr, NOTIF_W - 16, 22);
    cairo_move_to(cr, NOTIF_W - 16, 12); cairo_line_to(cr, NOTIF_W - 26, 22);
    cairo_stroke(cr);
    text(cr, n->summary, "DejaVu Sans Bold 14px", 76, 38, NOTIF_W - 96, 1, 1, 1, 1, 0);
    if (n->body[0]) text_block(cr, n->body, "DejaVu Sans 12px", 76, 50, NOTIF_W - 96, 2, 0.88, 0.85, 1, 0.85);
    n->buf = cbuf_show(c, cr, n->buf, s->layer_notif);
}
void notif_relayout(struct vw_server *s) {
    if (wl_list_empty(&s->outputs)) return;
    struct vw_output *o = wl_container_of(s->outputs.next, o, link);
    int y = o->box.y + 14;
    for (int i = 0; i < s->nnotif; i++) {
        struct vw_notif *n = &s->notif[i];
        if (!n->buf) continue;
        bool show = n->toast && !s->lock.on && y + NOTIF_H < o->box.y + o->box.height - TASKBAR_H;
        n->box = (struct wlr_box){ o->box.x + o->box.width - NOTIF_W - 14, y, NOTIF_W, NOTIF_H };
        wlr_scene_node_set_position(&n->buf->node, n->box.x, n->box.y);
        wlr_scene_node_set_enabled(&n->buf->node, show);
        if (show) y += NOTIF_H + 10;
    }
}
static void notif_hide(struct vw_notif *n) {
    n->toast = false;
    if (n->timer) { wl_event_source_remove(n->timer); n->timer = NULL; }
    free(n->timer_ctx);
    n->timer_ctx = NULL;
    if (n->buf) { wlr_scene_node_destroy(&n->buf->node); n->buf = NULL; }
}
static void emit_closed(struct vw_server *s, uint32_t id, uint32_t reason) {
    if (s->bus)
        sd_bus_emit_signal(s->bus, "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                           "NotificationClosed", "uu", id, reason);
}
static void notif_remove(struct vw_server *s, int i, uint32_t reason) {
    notif_hide(&s->notif[i]);
    emit_closed(s, s->notif[i].id, reason);
    memmove(&s->notif[i], &s->notif[i + 1], (s->nnotif - i - 1) * sizeof s->notif[0]);
    s->nnotif--;
    notif_relayout(s);
    redraw_taskbars(s);
}
struct timer_ctx { struct vw_server *s; uint32_t id; };
static int notif_expire(void *data) {
    struct timer_ctx *t = data;
    struct vw_server *s = t->s;
    for (int i = 0; i < s->nnotif; i++) {
        if (s->notif[i].id != t->id) continue;
        notif_hide(&s->notif[i]);                          /* frees t and removes this timer */
        emit_closed(s, s->notif[i].id, 1);
        break;
    }
    notif_relayout(s);
    return 0;
}
static uint32_t notify_full(struct vw_server *s, uint32_t replaces, const char *app, const char *icon,
                            const char *summary, const char *body, int timeout_ms) {
    struct vw_notif *n = NULL;
    for (int i = 0; replaces && i < s->nnotif; i++)
        if (s->notif[i].id == replaces) n = &s->notif[i];
    if (!n) {
        if (s->nnotif == MAX_NOTIF) { notif_hide(&s->notif[MAX_NOTIF - 1]); s->nnotif--; }
        memmove(&s->notif[1], &s->notif[0], s->nnotif * sizeof s->notif[0]);
        s->nnotif++;
        n = &s->notif[0];
        memset(n, 0, sizeof *n);
        n->id = ++s->next_notif_id;
    }
    snprintf(n->app, sizeof n->app, "%s", app ? app : "");
    snprintf(n->icon, sizeof n->icon, "%s", icon ? icon : "");
    snprintf(n->summary, sizeof n->summary, "%s", summary && *summary ? summary : "Notification");
    snprintf(n->body, sizeof n->body, "%s", body ? body : "");
    for (char *p = n->body; *p; p++) if (*p == '<') { *p = 0; break; }     /* no markup support: cut tags */
    n->when = time(NULL);
    notif_hide(n);
    if (!s->qs.dnd) {
        n->toast = true;
        notif_draw(s, n);
        if (timeout_ms != 0) {
            struct timer_ctx *t = malloc(sizeof *t);
            t->s = s;
            t->id = n->id;
            n->timer_ctx = t;
            n->timer = wl_event_loop_add_timer(wl_display_get_event_loop(s->display), notif_expire, t);
            wl_event_source_timer_update(n->timer, timeout_ms < 0 ? 6000 : timeout_ms);
        }
        sound_play(s, "notify");
    }
    uint32_t id = n->id;
    notif_relayout(s);
    redraw_taskbars(s);
    if (s->qs.open) { qs_place(s); qs_redraw(s); }
    return id;
}
uint32_t notify(struct vw_server *s, const char *app, const char *icon, const char *summary, const char *body,
                int timeout_ms) {
    return notify_full(s, 0, app, icon, summary, body, timeout_ms);
}
bool notif_button(struct vw_server *s) {
    for (int i = 0; i < s->nnotif; i++) {
        struct vw_notif *n = &s->notif[i];
        if (n->buf && n->toast && wlr_box_contains_point(&n->box, s->cursor->x, s->cursor->y)) {
            notif_hide(n);                                 /* dismiss the card, keep it in quick settings */
            emit_closed(s, n->id, 2);
            notif_relayout(s);
            return true;
        }
    }
    return false;
}

/* D-Bus: org.freedesktop.Notifications on the session bus */
static int m_notify(sd_bus_message *m, void *ud, sd_bus_error *err) {
    struct vw_server *s = ud;
    const char *app, *icon, *summary, *body;
    uint32_t replaces;
    int32_t timeout;
    int r = sd_bus_message_read(m, "susss", &app, &replaces, &icon, &summary, &body);
    if (r < 0) return r;
    if ((r = sd_bus_message_skip(m, "as")) < 0) return r;
    if ((r = sd_bus_message_skip(m, "a{sv}")) < 0) return r;
    if ((r = sd_bus_message_read(m, "i", &timeout)) < 0) return r;
    char ic[96];
    snprintf(ic, sizeof ic, "%s", icon);
    if (!strncmp(ic, "file://", 7)) memmove(ic, ic + 7, strlen(ic + 7) + 1);
    return sd_bus_reply_method_return(m, "u", notify_full(s, replaces, app, ic, summary, body, timeout));
}
static int m_close(sd_bus_message *m, void *ud, sd_bus_error *err) {
    struct vw_server *s = ud;
    uint32_t id;
    int r = sd_bus_message_read(m, "u", &id);
    if (r < 0) return r;
    for (int i = 0; i < s->nnotif; i++)
        if (s->notif[i].id == id) { notif_remove(s, i, 3); break; }
    return sd_bus_reply_method_return(m, "");
}
static int m_caps(sd_bus_message *m, void *ud, sd_bus_error *err) {
    sd_bus_message *r;
    int ret = sd_bus_message_new_method_return(m, &r);
    if (ret < 0) return ret;
    sd_bus_message_append(r, "as", 2, "body", "persistence");
    ret = sd_bus_send(NULL, r, NULL);
    sd_bus_message_unref(r);
    return ret;
}
static int m_info(sd_bus_message *m, void *ud, sd_bus_error *err) {
    return sd_bus_reply_method_return(m, "ssss", "vanawm", "openVana", "27", "1.2");
}
static const sd_bus_vtable notif_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", m_notify, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("CloseNotification", "u", "", m_close, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetCapabilities", "", "as", m_caps, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetServerInformation", "", "ssss", m_info, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
    SD_BUS_SIGNAL("ActionInvoked", "us", 0),
    SD_BUS_VTABLE_END
};
static int bus_ready(int fd, uint32_t mask, void *data) {
    struct vw_server *s = data;
    if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
        wlr_log(WLR_ERROR, "vanawm: session bus closed");
        wl_event_source_remove(s->bus_src);
        s->bus_src = NULL;
        sd_bus_flush_close_unref(s->bus);
        s->bus = NULL;
        return 0;
    }
    while (sd_bus_process(s->bus, NULL) > 0) {}
    sd_bus_flush(s->bus);
    return 0;
}
static void bus_init(struct vw_server *s) {
    sd_bus *bus = NULL;
    if (!getenv("DBUS_SESSION_BUS_ADDRESS") || sd_bus_open_user(&bus) < 0) {
        wlr_log(WLR_INFO, "vanawm: no session bus, notifications only from the desktop itself");
        return;
    }
    if (sd_bus_add_object_vtable(bus, NULL, "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                                 notif_vtable, s) < 0 ||
        sd_bus_request_name(bus, "org.freedesktop.Notifications", 0) < 0) {
        wlr_log(WLR_ERROR, "vanawm: could not register the notification service");
        sd_bus_unref(bus);
        return;
    }
    s->bus = bus;
    s->bus_src = wl_event_loop_add_fd(wl_display_get_event_loop(s->display), sd_bus_get_fd(bus),
                                      WL_EVENT_READABLE, bus_ready, s);
    bus_ready(0, 0, s);
}

/* ---------- lock screen ---------- */
extern FILE *greeter_out;
static const char *lock_user(struct vw_server *s) {
    if (s->lock.greeter) return s->lock.nusers ? s->lock.users[s->lock.cur] : "root";
    const char *u = getenv("USER");
    return u && *u ? u : "openVana";
}
static const char *lock_name(struct vw_server *s) {
    if (s->lock.greeter && s->lock.nusers && s->lock.names[s->lock.cur][0]) return s->lock.names[s->lock.cur];
    return lock_user(s);
}
/* people who can log in: uid 1000..59999 with a real shell; the live system has only root */
static void greeter_users(struct vw_server *s) {
    FILE *f = fopen("/etc/passwd", "r");
    char line[512];
    s->lock.nusers = 0;
    while (f && fgets(line, sizeof line, f) && s->lock.nusers < 16) {
        char *fld[7] = {0}, *p = line;
        for (int i = 0; i < 7 && p; i++) { fld[i] = p; p = strchr(p, ':'); if (p) *p++ = 0; }
        if (!fld[6]) continue;
        fld[6][strcspn(fld[6], "\r\n")] = 0;
        long uid = strtol(fld[2], NULL, 10);
        if (uid < 1000 || uid >= 60000 || strstr(fld[6], "nologin") || strstr(fld[6], "false")) continue;
        snprintf(s->lock.users[s->lock.nusers], 64, "%s", fld[0]);
        char *comma = strchr(fld[4], ',');
        if (comma) *comma = 0;
        snprintf(s->lock.names[s->lock.nusers], 64, "%s", fld[4]);
        s->lock.nusers++;
    }
    if (f) fclose(f);
    if (!s->lock.nusers) { strcpy(s->lock.users[0], "root"); s->lock.names[0][0] = 0; s->lock.nusers = 1; }
    /* start with the person who logged in last */
    FILE *l = fopen("/var/lib/openvana/last-user", "r");
    if (l) {
        char last[64] = "";
        if (fgets(last, sizeof last, l)) last[strcspn(last, "\n")] = 0;
        fclose(l);
        for (int i = 0; i < s->lock.nusers; i++) if (!strcmp(s->lock.users[i], last)) s->lock.cur = i;
    }
}
static void lock_nopass(struct vw_server *s) {      /* does the account have no password at all? */
    signal(SIGCHLD, SIG_DFL);                           /* (children are normally reaped automatically) */
    pid_t c = fork();
    if (c == 0) {
        if (s->lock.greeter) execl("/usr/bin/vana-checkpass", "vana-checkpass", "-u", lock_user(s), "-e", (char *)NULL);
        else execl("/usr/bin/vana-checkpass", "vana-checkpass", "-e", (char *)NULL);
        _exit(127);
    }
    int st = 1;
    if (c > 0) waitpid(c, &st, 0);
    signal(SIGCHLD, SIG_IGN);
    s->lock.nopass = c > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
static void greeter_switch(struct vw_server *s, int d) {
    if (s->lock.nusers < 2) return;
    s->lock.cur = (s->lock.cur + d + s->lock.nusers) % s->lock.nusers;
    explicit_bzero(s->lock.pw, sizeof s->lock.pw);
    s->lock.len = 0;
    s->lock.failed = false;
    lock_nopass(s);
    lock_redraw(s);
}
static void lock_button(cairo_t *cr, double x, double y, double w, double h, const char *label, bool hover) {
    slant(cr, x, y, w, h, 10);
    cairo_set_source_rgba(cr, NIGHT, hover ? 0.95 : 0.7);
    cairo_fill_preserve(cr);
    if (hover) cairo_set_source_rgb(cr, PINK);
    else cairo_set_source_rgba(cr, CYAN, 0.6);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    text(cr, label, "DejaVu Sans Bold 13px", x, y + h / 2 - 8, w, 1, 1, 1, hover ? 1 : 0.85, 1);
}
static void lock_draw_output(struct vw_server *s, struct vw_output *o) {
    int w = o->box.width, h = o->box.height;
    if (w <= 0) return;
    if (!o->lockbg) {
        o->lockbg = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t *bc = cairo_create(o->lockbg);
        draw_wallpaper(bc, w, h);
        cairo_set_source_rgba(bc, NIGHT, 0.55);
        cairo_paint(bc);
        cairo_destroy(bc);
    }
    cairo_t *cr;
    struct cbuf *c = cbuf_new(w, h, &cr);
    cairo_set_source_surface(cr, o->lockbg, 0, 0);
    cairo_paint(cr);

    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char hm[16], date[64];
    strftime(hm, sizeof hm, "%H:%M", &tm);
    strftime(date, sizeof date, "%A, %d. %B", &tm);
    double cy = h * 0.30;
    text(cr, hm, "DejaVu Sans Bold Oblique 112px", 4, cy + 4, w, PINK, 0.55, 1);   /* neon shadow */
    text(cr, hm, "DejaVu Sans Bold Oblique 112px", 0, cy, w, 0.93, 0.95, 1, 1, 1);
    text(cr, date, "DejaVu Sans 22px", 0, cy + 82, w, CYAN, 0.95, 1);

    /* user card */
    double bw = 360, bx = (w - bw) / 2, by = h * 0.58;
    slant(cr, w / 2.0 - 46, by - 110, 92, 80, 14);
    cairo_set_source_rgba(cr, NIGHT, 0.85);
    cairo_fill_preserve(cr);
    cairo_pattern_t *p = neon_h(w / 2.0 - 46, w / 2.0 + 46, 1);
    cairo_set_source(cr, p);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    cairo_pattern_destroy(p);
    draw_27(cr, w / 2.0, by - 70, 50);
    text(cr, lock_name(s), "DejaVu Sans Bold 18px", 0, by - 10, w, 1, 1, 1, 1, 1);
    bool first = o == wl_container_of(s->outputs.next, o, link);     /* buttons live on the first screen */
    if (s->lock.greeter && s->lock.nusers > 1) {                     /* ‹ name › to pick another person */
        lock_button(cr, w / 2.0 - 190, by - 22, 44, 34, "\u2039", s->lock.hover == 0);
        lock_button(cr, w / 2.0 + 146, by - 22, 44, 34, "\u203a", s->lock.hover == 1);
        if (first) {
            s->lock.hit[0] = (struct wlr_box){ o->box.x + w / 2 - 190, o->box.y + (int)by - 22, 44, 34 };
            s->lock.hit[1] = (struct wlr_box){ o->box.x + w / 2 + 146, o->box.y + (int)by - 22, 44, 34 };
        }
    }
    if (s->lock.greeter) {
        text(cr, "openVana 27", "DejaVu Sans Bold Oblique 16px", 28, h - 46, 300, PINK, 0.9, 0);
        lock_button(cr, w - 300, h - 58, 130, 38, "Restart", s->lock.hover == 2);
        lock_button(cr, w - 160, h - 58, 130, 38, "Shut down", s->lock.hover == 3);
        if (first) {
            s->lock.hit[2] = (struct wlr_box){ o->box.x + w - 300, o->box.y + h - 58, 130, 38 };
            s->lock.hit[3] = (struct wlr_box){ o->box.x + w - 160, o->box.y + h - 58, 130, 38 };
        }
    }

    /* password field */
    double fy = by + 18;
    slant(cr, bx, fy, bw, 46, 12);
    cairo_set_source_rgba(cr, NIGHT, 0.9);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, s->lock.failed ? 1.0 : 0.25, s->lock.failed ? 0.17 : 0.84, s->lock.failed ? 0.84 : 1.0, 1);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    draw_glyph(cr, GLYPH_LOCK, bx + 18, fy + 11, 24, CYAN, 0.9);
    int dots = s->lock.len > 24 ? 24 : s->lock.len;
    for (int i = 0; i < dots; i++) {
        slant(cr, bx + 56 + i * 12, fy + 17, 9, 12, 3);
        cairo_set_source_rgb(cr, PINK);
        cairo_fill(cr);
    }
    const char *hint = s->lock.checking ? "Checking…" :
                       s->lock.failed ? "Wrong password — try again" :
                       s->lock.nopass ? "No password set — press Enter to unlock" :
                                        "Type your password and press Enter";
    text(cr, hint, "DejaVu Sans 13px", 0, fy + 74, w, s->lock.failed ? 1.0 : 0.9, s->lock.failed ? 0.45 : 0.9,
         1, 0.9, 1);
    o->lockbuf = cbuf_show(c, cr, o->lockbuf, s->layer_lock);
    wlr_scene_node_set_position(&o->lockbuf->node, o->box.x, o->box.y);
    wlr_scene_node_set_enabled(&o->lockbuf->node, true);
}
void lock_redraw(struct vw_server *s) {
    if (!s->lock.on) return;
    struct vw_output *o;
    wl_list_for_each(o, &s->outputs, link) lock_draw_output(s, o);
}
void lock_screen(struct vw_server *s) {
    if (s->lock.on) return;
    menu_close(s);
    qs_close(s);
    s->lock.on = true;
    s->lock.len = 0;
    s->lock.failed = s->lock.checking = false;
    s->lock.hover = -1;
    lock_nopass(s);
    wlr_seat_keyboard_clear_focus(s->seat);
    wlr_seat_pointer_clear_focus(s->seat);
    notif_relayout(s);
    lock_redraw(s);
}
static void unlock(struct vw_server *s) {
    s->lock.on = false;
    explicit_bzero(s->lock.pw, sizeof s->lock.pw);
    s->lock.len = 0;
    struct vw_output *o;
    wl_list_for_each(o, &s->outputs, link) {
        if (o->lockbuf) { wlr_scene_node_destroy(&o->lockbuf->node); o->lockbuf = NULL; }
        if (o->lockbg) { cairo_surface_destroy(o->lockbg); o->lockbg = NULL; }
    }
    if (s->focused) {
        struct wlr_keyboard *kb = wlr_seat_get_keyboard(s->seat);
        if (kb) wlr_seat_keyboard_notify_enter(s->seat, s->focused->xdg->base->surface, kb->keycodes,
                                               kb->num_keycodes, &kb->modifiers);
    }
    notif_relayout(s);
}
static int check_done(int fd, uint32_t mask, void *data) {
    struct vw_server *s = data;
    char buf[8] = {0};
    ssize_t n = read(fd, buf, sizeof buf - 1);
    wl_event_source_remove(s->lock.check);
    s->lock.check = NULL;
    close(fd);
    s->lock.checking = false;
    if (n >= 2 && !strncmp(buf, "ok", 2)) {
        if (s->lock.greeter) {                       /* tell vana-login who it is, then end */
            mkdir("/var/lib/openvana", 0755);
            FILE *l = fopen("/var/lib/openvana/last-user", "w");
            if (l) { fprintf(l, "%s\n", lock_user(s)); fclose(l); }
            if (greeter_out) { fprintf(greeter_out, "%s\n", lock_user(s)); fflush(greeter_out); }
            wl_display_terminate(s->display);
            return 0;
        }
        unlock(s);
        return 0;
    }
    s->lock.failed = true;
    explicit_bzero(s->lock.pw, sizeof s->lock.pw);
    s->lock.len = 0;
    lock_redraw(s);
    return 0;
}
static void lock_check(struct vw_server *s) {
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC)) return;
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGCHLD, SIG_DFL);
        dup2(in[0], 0);
        dup2(out[1], 1);
        if (s->lock.greeter) {
            const char *u = lock_user(s);
            close(in[1]);                            /* or the helper never sees the end of the password */
            close(out[0]);
            /* exec the helper directly (no shell): the user name is never parsed */
            int okfd = 1;
            pid_t c = fork();
            if (c == 0) { execl("/usr/bin/vana-checkpass", "vana-checkpass", "-u", u, (char *)NULL); _exit(127); }
            int st = 0;
            waitpid(c, &st, 0);
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0 && write(okfd, "ok\n", 3) < 0) {}
            _exit(0);
        }
        execl("/bin/sh", "/bin/sh", "-c", "/usr/bin/vana-checkpass && echo ok", (char *)NULL);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (s->lock.len && write(in[1], s->lock.pw, s->lock.len) < 0) { /* helper will fail */ }
    close(in[1]);
    explicit_bzero(s->lock.pw, sizeof s->lock.pw);
    s->lock.checking = true;
    s->lock.check = wl_event_loop_add_fd(wl_display_get_event_loop(s->display), out[0],
                                         WL_EVENT_READABLE, check_done, s);
    lock_redraw(s);
}
void lock_motion(struct vw_server *s, double x, double y) {
    int h = -1;
    for (int i = 0; i < 4; i++)
        if (s->lock.hit[i].width && wlr_box_contains_point(&s->lock.hit[i], x, y)) h = i;
    if (h != s->lock.hover) { s->lock.hover = h; lock_redraw(s); }
}
void lock_click(struct vw_server *s, double x, double y) {
    lock_motion(s, x, y);
    if (s->lock.checking || !s->lock.greeter) return;
    switch (s->lock.hover) {
    case 0: greeter_switch(s, -1); break;
    case 1: greeter_switch(s, 1); break;
    case 2: spawn("systemctl reboot"); break;
    case 3: spawn("systemctl poweroff"); break;
    }
}
void lock_key(struct vw_server *s, xkb_keysym_t sym, uint32_t ch) {
    if (s->lock.checking) return;
    if (s->lock.greeter && (sym == XKB_KEY_Up || sym == XKB_KEY_Down || sym == XKB_KEY_Tab)) {
        greeter_switch(s, sym == XKB_KEY_Up ? -1 : 1);
        return;
    }
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) { lock_check(s); return; }
    if (sym == XKB_KEY_Escape) s->lock.len = 0;
    else if (sym == XKB_KEY_BackSpace) {
        while (s->lock.len > 0 && (s->lock.pw[--s->lock.len] & 0xC0) == 0x80) {}   /* whole UTF-8 char */
    } else if (ch >= 0x20 && ch != 0x7f) {
        char u[4];
        int n = ch < 0x80 ? (u[0] = ch, 1) :
                ch < 0x800 ? (u[0] = 0xC0 | ch >> 6, u[1] = 0x80 | (ch & 0x3F), 2) :
                ch < 0x10000 ? (u[0] = 0xE0 | ch >> 12, u[1] = 0x80 | ((ch >> 6) & 0x3F), u[2] = 0x80 | (ch & 0x3F), 3) :
                (u[0] = 0xF0 | ch >> 18, u[1] = 0x80 | ((ch >> 12) & 0x3F), u[2] = 0x80 | ((ch >> 6) & 0x3F),
                 u[3] = 0x80 | (ch & 0x3F), 4);
        if (s->lock.len + n < (int)sizeof s->lock.pw) { memcpy(s->lock.pw + s->lock.len, u, n); s->lock.len += n; }
    } else return;
    s->lock.failed = false;
    lock_redraw(s);
}

/* ---------- start-up ---------- */
static int startup_done(void *data) {
    struct vw_server *s = data;
    sound_play(s, "startup");
    notify_full(s, 0, "openVana 27", "vana-27", "Welcome to openVana 27",
                "Press Super for the start menu. Click the clock for quick settings.", 8000);
    return 0;
}
void shell_init(struct vw_server *s) {
    s->qs.hover = s->qs.slider = QS_NONE;
    s->layer_notif = wlr_scene_tree_create(&s->scene->tree);
    s->layer_lock = wlr_scene_tree_create(&s->scene->tree);
    volume_read(s);
    bus_init(s);
    if (s->lock.greeter) {                       /* login screen: nothing else */
        greeter_users(s);
        lock_screen(s);
        return;
    }
    if (access("/etc/openvana/login-lock", F_OK) == 0) lock_screen(s);   /* older installs: log in here */
    s->startup_timer = wl_event_loop_add_timer(wl_display_get_event_loop(s->display), startup_done, s);
    wl_event_source_timer_update(s->startup_timer, 1200);
}
void shell_finish(struct vw_server *s) {
    while (s->nnotif) notif_hide(&s->notif[--s->nnotif]);
    if (s->startup_timer) wl_event_source_remove(s->startup_timer);
    if (s->lock.check) wl_event_source_remove(s->lock.check);
    if (s->bus_src) wl_event_source_remove(s->bus_src);
    if (s->bus) sd_bus_flush_close_unref(s->bus);
}
