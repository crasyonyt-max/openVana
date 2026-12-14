#define _GNU_SOURCE
/* openVana 27 — Music (vana-music): plays the songs in ~/Music (and its folders) with GStreamer.
 * Click a song to play it; play/pause, previous/next, shuffle, repeat, seek and volume. Space pauses. */
#include <dirent.h>
#include <gst/gst.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "vanaui.h"
#include "../vanawm/gfx.h"

#define MAXS 4000

struct song { char *path, *name, *folder; };
static struct song S[MAXS];
static int ns, cur = -1, sel = -1;
static GstElement *play;
static bool playing, shuffle, repeat;
static int volume = 80;
static double scroll;
static char artist[160], title[200], filter[128];
static gint64 dur, pos;

static bool is_audio(const char *n) {
    const char *e = strrchr(n, '.');
    if (!e) return false;
    const char *ok[] = { ".mp3", ".ogg", ".oga", ".opus", ".flac", ".wav", ".m4a", ".aac", ".wma", NULL };
    for (int i = 0; ok[i]; i++) if (!strcasecmp(e, ok[i])) return true;
    return false;
}
static void scan(const char *dir, const char *folder, int depth) {
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && ns < MAXS) {
        if (e->d_name[0] == '.') continue;
        char p[4096];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 3) scan(p, e->d_name, depth + 1); continue; }
        if (!is_audio(e->d_name)) continue;
        S[ns].path = strdup(p);
        S[ns].name = strdup(e->d_name);
        *strrchr(S[ns].name, '.') = 0;
        for (char *c = S[ns].name; *c; c++) if (*c == '_') *c = ' ';
        S[ns].folder = strdup(folder ? folder : "");
        ns++;
    }
    if (d) closedir(d);
}
static int by_path(const void *a, const void *b) {
    return strcasecmp(((const struct song *)a)->path, ((const struct song *)b)->path);
}

static void start(int i) {
    if (i < 0 || i >= ns) return;
    cur = sel = i;
    artist[0] = title[0] = 0;
    dur = pos = 0;
    gst_element_set_state(play, GST_STATE_READY);
    gchar *uri = gst_filename_to_uri(S[i].path, NULL);
    g_object_set(play, "uri", uri, NULL);
    g_free(uri);
    gst_element_set_state(play, GST_STATE_PLAYING);
    playing = true;
}
static void next(int dir) {
    if (!ns) return;
    if (shuffle && ns > 1) { int r; do r = rand() % ns; while (r == cur); start(r); return; }
    int n = cur + dir;
    if (n >= ns) { if (!repeat) { gst_element_set_state(play, GST_STATE_READY); playing = false; cur = -1; return; } n = 0; }
    if (n < 0) n = ns - 1;
    start(n);
}
static void toggle(void) {
    if (cur < 0) { start(sel >= 0 ? sel : 0); return; }
    playing = !playing;
    gst_element_set_state(play, playing ? GST_STATE_PLAYING : GST_STATE_PAUSED);
}

static void poll_bus(void) {
    GstBus *bus = gst_element_get_bus(play);
    GstMessage *m;
    while ((m = gst_bus_pop(bus))) {
        switch (GST_MESSAGE_TYPE(m)) {
        case GST_MESSAGE_EOS: next(1); break;
        case GST_MESSAGE_ERROR: {
            GError *err = NULL;
            gst_message_parse_error(m, &err, NULL);
            snprintf(artist, sizeof artist, "Can't play: %s", err ? err->message : "unknown error");
            if (err) g_error_free(err);
            gst_element_set_state(play, GST_STATE_READY);
            playing = false;
            break;
        }
        case GST_MESSAGE_TAG: {
            GstTagList *t;
            gst_message_parse_tag(m, &t);
            gchar *s;
            if (gst_tag_list_get_string(t, GST_TAG_ARTIST, &s)) { snprintf(artist, sizeof artist, "%s", s); g_free(s); }
            if (gst_tag_list_get_string(t, GST_TAG_TITLE, &s)) { snprintf(title, sizeof title, "%s", s); g_free(s); }
            gst_tag_list_unref(t);
            break;
        }
        default: break;
        }
        gst_message_unref(m);
    }
    gst_object_unref(bus);
    if (cur >= 0) {
        gst_element_query_position(play, GST_FORMAT_TIME, &pos);
        gst_element_query_duration(play, GST_FORMAT_TIME, &dur);
    }
}

static void fmt(gint64 t, char *b, size_t n) {
    long s = t > 0 ? (long)(t / GST_SECOND) : 0;
    snprintf(b, n, "%ld:%02ld", s / 60, s % 60);
}

/* round neon button with a drawn symbol: 0 play, 1 pause, 2 previous, 3 next */
static bool round_btn(vui *u, cairo_t *cr, double cx, double cy, double r, int sym, bool big) {
    bool hov = vui_hover(u, cx - r, cy - r, 2 * r, 2 * r);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
    if (big) {
        cairo_pattern_t *g = cairo_pattern_create_linear(cx - r, cy - r, cx + r, cy + r);
        cairo_pattern_add_color_stop_rgb(g, 0, PINK);
        cairo_pattern_add_color_stop_rgb(g, 1, VIOLET);
        cairo_set_source(cr, g);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(g);
    } else {
        cairo_set_source_rgba(cr, 1, 1, 1, hov ? 0.14 : 0.06);
        cairo_fill_preserve(cr);
    }
    cairo_set_source_rgba(cr, CYAN, hov ? 1 : 0.6);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    double s = r * 0.42;
    if (sym == 0) { cairo_move_to(cr, cx - s * 0.7, cy - s); cairo_line_to(cr, cx + s, cy); cairo_line_to(cr, cx - s * 0.7, cy + s); }
    if (sym == 1) { cairo_rectangle(cr, cx - s * 0.8, cy - s, s * 0.55, 2 * s); cairo_rectangle(cr, cx + s * 0.25, cy - s, s * 0.55, 2 * s); }
    for (int k = 0; k < 2 && sym >= 2; k++) {
        double d = sym == 3 ? 1 : -1, ox = cx + d * (k ? s * 0.1 : -s * 0.9);
        cairo_move_to(cr, ox, cy - s * 0.8);
        cairo_line_to(cr, ox + d * s * 0.9, cy);
        cairo_line_to(cr, ox, cy + s * 0.8);
    }
    cairo_fill(cr);
    return vui_clicked(u, cx - r, cy - r, 2 * r, 2 * r);
}

static bool matches(int i) {
    if (!filter[0]) return true;
    return strcasestr(S[i].name, filter) || strcasestr(S[i].folder, filter);
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    poll_bus();
    vui_background(cr, w, h);
    if (vui_key(u, XKB_KEY_space)) toggle();
    if (vui_key(u, XKB_KEY_Right) && cur >= 0) gst_element_seek_simple(play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH, pos + 5 * GST_SECOND);
    if (vui_key(u, XKB_KEY_Left) && cur >= 0) gst_element_seek_simple(play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH, pos > 5 * GST_SECOND ? pos - 5 * GST_SECOND : 0);

    /* now playing card */
    double cx = 28, cw = 300, cy = 28;
    vui_panel(cr, cx, cy, cw, h - 56, 18);
    double art = cw - 60, ax = cx + 30, ay = cy + 30;
    cairo_pattern_t *g = cairo_pattern_create_linear(ax, ay, ax, ay + art);
    cairo_pattern_add_color_stop_rgb(g, 0, SUN);
    cairo_pattern_add_color_stop_rgb(g, 0.55, PINK);
    cairo_pattern_add_color_stop_rgb(g, 1, VIOLET);
    cairo_rectangle(cr, ax, ay, art, art);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    /* sun stripes + equaliser bars that move while playing */
    cairo_set_source_rgba(cr, NIGHT, 1);
    for (int i = 0; i < 6; i++) cairo_rectangle(cr, ax, ay + art * 0.35 + i * i * 3.2 + i * 6, art, 2 + i);
    cairo_fill(cr);
    double t = g_get_monotonic_time() / 1e6;
    for (int i = 0; i < 12; i++) {
        double v = playing ? 0.25 + 0.6 * fabs(sin(t * (2.1 + i * 0.37) + i)) : 0.12;
        cairo_rectangle(cr, ax + 12 + i * (art - 24) / 12.0, ay + art - 10 - v * art * 0.45, (art - 24) / 12.0 - 5, v * art * 0.45);
    }
    cairo_set_source_rgba(cr, CYAN, 0.9);
    cairo_fill(cr);

    double ty = ay + art + 30;
    const char *tt = cur < 0 ? "Nothing playing" : title[0] ? title : S[cur].name;
    text(cr, tt, "DejaVu Sans Bold 16px", cx + 20, ty, cw - 40, 1, 1, 1, 1, 1);
    const char *aa = cur < 0 ? (ns ? "Pick a song on the right" : "") : artist[0] ? artist : S[cur].folder;
    text(cr, aa, "DejaVu Sans 13px", cx + 20, ty + 24, cw - 40, CYAN, 0.9, 1);

    /* seek bar */
    double by = ty + 56, bx = cx + 24, bw = cw - 48;
    vui_progress(cr, bx, by, bw, 8, dur > 0 ? (double)pos / dur : 0);
    if (dur > 0 && vui_clicked(u, bx, by - 8, bw, 24)) {
        double f = (vui_mouse_x(u) - bx) / bw;
        gst_element_seek_simple(play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH, (gint64)(fmax(0, fmin(1, f)) * dur));
    }
    char a[32], b[32];
    fmt(pos, a, sizeof a);
    fmt(dur, b, sizeof b);
    text(cr, a, "DejaVu Sans 11px", bx, by + 22, 0, 1, 1, 1, 0.6, 0);
    text(cr, b, "DejaVu Sans 11px", bx, by + 22, bw, 1, 1, 1, 0.6, 2);

    double my = by + 70, mx = cx + cw / 2;
    if (round_btn(u, cr, mx - 70, my, 22, 2, false)) { if (pos > 3 * GST_SECOND) gst_element_seek_simple(play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH, 0); else next(-1); }
    if (round_btn(u, cr, mx, my, 32, playing ? 1 : 0, true)) toggle();
    if (round_btn(u, cr, mx + 70, my, 22, 3, false)) next(1);
    if (vui_button(u, cr, cx + 24, my + 50, (cw - 58) / 2, 30, "Shuffle", shuffle ? VUI_PRIMARY : VUI_NORMAL)) shuffle = !shuffle;
    if (vui_button(u, cr, cx + 34 + (cw - 58) / 2, my + 50, (cw - 58) / 2, 30, "Repeat", repeat ? VUI_PRIMARY : VUI_NORMAL)) repeat = !repeat;
    text(cr, "Volume", "DejaVu Sans 12px", cx + 24, my + 112, 0, 1, 1, 1, 0.7, 0);
    if (vui_slider(u, cr, 2, cx + 90, my + 104, cw - 114, &volume)) g_object_set(play, "volume", volume / 100.0, NULL);

    /* song list */
    double lx = cx + cw + 24, lw = w - lx - 28;
    vui_heading(cr, "Music", lx, 46);
    char cnt[64];
    snprintf(cnt, sizeof cnt, "%d song%s", ns, ns == 1 ? "" : "s");
    text(cr, cnt, "DejaVu Sans 12px", lx + 100, 48, 0, 1, 1, 1, 0.5, 0);
    vui_entry(u, cr, 1, lx + lw - 240, 30, 240, 34, filter, sizeof filter, "Search", false);
    double ly = 84, rh = 44, lh = h - ly - 28;
    if (!ns) {
        vui_wrap(cr, "No songs yet. Put music files (MP3, OGG, FLAC, WAV, M4A…) in the Music folder of your home "
                     "folder and open this app again.", lx, ly + 20, lw, 4, 0.8);
        return;
    }
    int idx[MAXS], nv = 0;
    for (int i = 0; i < ns; i++) if (matches(i)) idx[nv++] = i;
    int rows = (int)(lh / rh);
    scroll -= vui_wheel(u, lx, ly, lw, lh) / rh;
    if (scroll > nv - rows) scroll = nv - rows;
    if (scroll < 0) scroll = 0;
    for (int r = 0; r < rows && (int)scroll + r < nv; r++) {
        int i = idx[(int)scroll + r];
        double ry = ly + r * rh;
        if (vui_row(u, cr, lx, ry, lw, rh - 4, i == sel)) sel = i;
        if (vui_dclicked(u, lx, ry, lw, rh - 4)) start(i);
        bool now = i == cur;
        if (now) {
            cairo_set_source_rgb(cr, PINK);
            for (int k = 0; k < 3; k++) {
                double v = playing ? 0.3 + 0.7 * fabs(sin(t * (3 + k) + k)) : 0.4;
                cairo_rectangle(cr, lx + 14 + k * 5, ry + rh / 2 + 6 - 14 * v, 3, 14 * v);
            }
            cairo_fill(cr);
        } else {
            char nb[16];
            snprintf(nb, sizeof nb, "%d", i + 1);
            text(cr, nb, "DejaVu Sans 11px", lx + 4, ry + rh / 2 - 2, 26, 1, 1, 1, 0.4, 2);
        }
        if (now) text(cr, S[i].name, "DejaVu Sans Bold 13px", lx + 40, ry + rh / 2 - 9, lw - 60, PINK, 1, 0);
        else text(cr, S[i].name, "DejaVu Sans 13px", lx + 40, ry + rh / 2 - 9, lw - 60, 1, 1, 1, 0.95, 0);
        text(cr, S[i].folder[0] ? S[i].folder : "Music", "DejaVu Sans 11px", lx + 40, ry + rh / 2 + 9, lw - 60, 1, 1, 1, 0.5, 0);
    }
    if (vui_key(u, XKB_KEY_Return) && sel >= 0) start(sel);
    if (vui_key(u, XKB_KEY_Down) && sel < ns - 1) sel++;
    if (vui_key(u, XKB_KEY_Up) && sel > 0) sel--;
}

int main(int argc, char **argv) {
    gst_init(&argc, &argv);
    play = gst_element_factory_make("playbin", NULL);
    if (!play) { fprintf(stderr, "vana-music: GStreamer playbin is missing\n"); return 1; }
    g_object_set(play, "flags", 0x2 | 0x10, NULL);           /* audio + soft volume, no video window */
    g_object_set(play, "volume", volume / 100.0, NULL);
    const char *home = getenv("HOME");
    char dir[4096];
    snprintf(dir, sizeof dir, "%s/Music", home ? home : "/root");
    mkdir(dir, 0755);
    scan(dir, NULL, 0);
    qsort(S, ns, sizeof S[0], by_path);
    int first = -1;                                          /* a file given on the command line plays first */
    for (int i = 1; i < argc && first < 0; i++) {
        char *rp = realpath(argv[i], NULL);
        if (!rp || !is_audio(rp)) { free(rp); continue; }
        for (int k = 0; k < ns; k++) if (!strcmp(S[k].path, rp)) first = k;
        if (first < 0 && ns < MAXS) {
            const char *b = strrchr(rp, '/');
            S[ns] = (struct song){ rp, strdup(b + 1), strdup("") };
            *strrchr(S[ns].name, '.') = 0;
            first = ns++;
        } else free(rp);
    }
    srand((unsigned)g_get_monotonic_time());
    vui *u = vui_create("vana-music", "Music", 980, 640);
    vui_every(u, 100);
    if (first >= 0) start(first);
    vui_run(u, draw, NULL);
    gst_element_set_state(play, GST_STATE_NULL);
    return 0;
}
