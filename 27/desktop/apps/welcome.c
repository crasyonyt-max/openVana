#define _GNU_SOURCE
/* openVana 27 — Welcome (vana-welcome): shown once on the first login. A short tour: pick a look,
 * connect to the internet, learn the keys, and where to find programs. Writes
 * ~/.config/openvana/welcome-done at the end so it does not come back (it stays in the start menu). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "vanaui.h"
#include "../vanawm/gfx.h"

enum { PG_HELLO, PG_LOOK, PG_NET, PG_KEYS, PG_APPS, PG_DONE, PG_COUNT };
static int page, theme;
static char cfg[512];

static void launch(const char *a, const char *b) {
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) {
            if (!strcmp(a, "pkill")) execlp(a, a, "-USR1", "-x", "vanawm", (char *)NULL);
            execlp(a, a, b, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static void set_theme(int n) {
    theme = n;
    vana_theme_set(n);
    char p[600];
    snprintf(p, sizeof p, "%s/theme", cfg);
    FILE *f = fopen(p, "w");
    if (f) { fprintf(f, "%s\n", vana_theme_names[n]); fclose(f); }
    launch("pkill", NULL);                               /* vanawm reloads its colours */
}
static void finish(vui *u) {
    char p[600];
    snprintf(p, sizeof p, "%s/welcome-done", cfg);
    FILE *f = fopen(p, "w");
    if (f) fclose(f);
    vui_quit(u);
}

static bool online(void) {
    FILE *f = fopen("/proc/net/route", "r");
    char line[256];
    bool r = false;
    while (f && fgets(line, sizeof line, f)) {
        char ifc[32];
        unsigned long dst;
        if (sscanf(line, "%31s %lx", ifc, &dst) == 2 && dst == 0 && strcmp(ifc, "lo")) r = true;
    }
    if (f) fclose(f);
    return r;
}

static void keyrow(cairo_t *cr, const char *k, const char *what, double x, double y, double w) {
    double kw = 200;
    vui_panel(cr, x, y - 15, kw, 30, 6);
    text(cr, k, "DejaVu Sans Mono Bold 13px", x, y, kw, CYAN, 1, 1);
    text(cr, what, "DejaVu Sans 14px", x + kw + 20, y, w - kw - 20, 1, 1, 1, 0.9, 0);
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    double cx = w / 2.0, top = 60, cw = w - 120;

    switch (page) {
    case PG_HELLO: {
        draw_27(cr, cx, h * 0.33, 150);
        text(cr, "Welcome to openVana 27", "DejaVu Sans Bold Italic 30px", 0, h * 0.58, w, 1, 1, 1, 1, 1);
        char *user = getenv("USER");
        char m[256];
        snprintf(m, sizeof m, "Hi%s%s! Let's get your new desktop ready. It only takes a minute.", user ? " " : "", user ? user : "");
        text(cr, m, "DejaVu Sans 15px", 60, h * 0.58 + 44, w - 120, 1, 1, 1, 0.75, 1);
        break;
    }
    case PG_LOOK: {
        vui_heading(cr, "Pick your look", 60, top);
        vui_text(cr, "The colours of the whole desktop. You can change it later in Settings → Appearance.", 60, top + 36, cw, 0.7);
        double tw = (cw - 3 * 20) / 4, th = tw * 0.7, ty = top + 80;
        for (int i = 0; i < VANA_THEMES; i++) {
            double tx = 60 + i * (tw + 20);
            vana_theme_set(i);
            cairo_pattern_t *g = cairo_pattern_create_linear(0, ty, 0, ty + th);
            cairo_pattern_add_color_stop_rgb(g, 0, NIGHT);
            cairo_pattern_add_color_stop_rgb(g, 1, VIOLET);
            cairo_save(cr);
            cairo_rectangle(cr, tx, ty, tw, th);
            cairo_clip_preserve(cr);
            cairo_set_source(cr, g);
            cairo_fill(cr);
            cairo_pattern_destroy(g);
            cairo_new_path(cr);
            cairo_arc(cr, tx + tw / 2, ty + th * 0.62, th * 0.3, 3.14159, 0);
            cairo_set_source_rgb(cr, SUN);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, PINK);
            cairo_rectangle(cr, tx, ty + th * 0.62, tw, 3);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, CYAN, 0.8);
            cairo_set_line_width(cr, 1);
            for (int k = 1; k < 6; k++) {
                cairo_move_to(cr, tx + tw / 2, ty + th * 0.62);
                cairo_line_to(cr, tx + tw * k / 6.0 * 1.6 - tw * 0.3, ty + th);
            }
            cairo_stroke(cr);
            cairo_restore(cr);
            vana_theme_set(theme);
            cairo_rectangle(cr, tx, ty, tw, th);
            cairo_set_line_width(cr, i == theme ? 4 : 1);
            if (i == theme) cairo_set_source_rgb(cr, CYAN); else cairo_set_source_rgba(cr, 1, 1, 1, 0.3);
            cairo_stroke(cr);
            text(cr, vana_theme_names[i], i == theme ? "DejaVu Sans Bold 14px" : "DejaVu Sans 14px", tx, ty + th + 22, tw, 1, 1, 1, 1, 1);
            if (vui_clicked(u, tx, ty, tw, th + 36)) set_theme(i);
        }
        break;
    }
    case PG_NET: {
        vui_heading(cr, "Get online", 60, top);
        bool on = online();
        vui_wrap(cr, on ? "You are connected to the internet. Updates and new programs can be downloaded."
                        : "You are not connected yet. A network cable works by itself; for Wi-Fi, open the network settings "
                          "and pick your network.", 60, top + 50, cw, 3, 0.85);
        vui_panel(cr, 60, top + 120, 360, 70, 12);
        cairo_new_path(cr);
        cairo_arc(cr, 95, top + 155, 9, 0, 6.2832);
        if (on) cairo_set_source_rgb(cr, CYAN); else cairo_set_source_rgb(cr, PINK);
        cairo_fill(cr);
        text(cr, on ? "Connected" : "Not connected", "DejaVu Sans Bold 16px", 120, top + 155, 280, 1, 1, 1, 1, 0);
        if (vui_button(u, cr, 60, top + 220, 220, 36, "Open network settings", on ? VUI_NORMAL : VUI_PRIMARY))
            launch("vana-settings", "network");
        break;
    }
    case PG_KEYS: {
        vui_heading(cr, "Handy keys", 60, top);
        static const char *K[][2] = {
            { "Super", "Open the start menu, then type to search" },
            { "Super + Enter", "Terminal" },
            { "Super + E", "Files" },
            { "Super + ← / →", "Put a window on the left or right half" },
            { "Super + ↑ / ↓", "Maximise / minimise" },
            { "Alt + Tab", "Switch windows" },
            { "Super + Q", "Close the window" },
            { "Print", "Screenshot (Shift + Print: an area)" },
            { "Super + L", "Lock the screen" },
        };
        for (unsigned i = 0; i < sizeof K / sizeof K[0]; i++) keyrow(cr, K[i][0], K[i][1], 60, top + 60 + i * 42, cw);
        break;
    }
    case PG_APPS: {
        vui_heading(cr, "Your programs", 60, top);
        static const char *A[][3] = {
            { "vana-browser", "Browser", "the web" }, { "vana-files", "Files", "your folders" },
            { "vana-software", "Software", "get more programs" }, { "vana-music", "Music", "songs in Music" },
            { "vana-notepad", "Notepad", "text and code" }, { "vana-monitor", "System Monitor", "what's running" },
            { "vana-settings", "Settings", "set it up your way" }, { "foot", "Terminal", "commands" },
        };
        double tw = (cw - 3 * 20) / 4, th = 120;
        for (int i = 0; i < 8; i++) {
            double tx = 60 + (i % 4) * (tw + 20), ty = top + 50 + (i / 4) * (th + 20);
            bool hov = vui_hover(u, tx, ty, tw, th);
            vui_panel(cr, tx, ty, tw, th, 12);
            if (hov) { cairo_rectangle(cr, tx, ty, tw, th); cairo_set_source_rgba(cr, CYAN, 0.08); cairo_fill(cr); }
            draw_icon(cr, A[i][0], A[i][1], tx + tw / 2 - 22, ty + 14, 44);
            text(cr, A[i][1], "DejaVu Sans Bold 13px", tx, ty + 78, tw, 1, 1, 1, 1, 1);
            text(cr, A[i][2], "DejaVu Sans 11px", tx, ty + 98, tw, 1, 1, 1, 0.55, 1);
            if (vui_clicked(u, tx, ty, tw, th)) launch(A[i][0], NULL);
        }
        vui_text(cr, "Click one to open it. They are all in the start menu too.", 60, top + 340, cw, 0.6);
        break;
    }
    case PG_DONE:
        draw_27(cr, cx, h * 0.33, 110);
        text(cr, "You're all set!", "DejaVu Sans Bold Italic 30px", 0, h * 0.56, w, 1, 1, 1, 1, 1);
        text(cr, "Enjoy openVana 27. This tour is in the start menu as \"Welcome\" if you want to see it again.",
             "DejaVu Sans 14px", 60, h * 0.56 + 42, w - 120, 1, 1, 1, 0.7, 1);
        break;
    }

    /* dots + buttons */
    double by = h - 60;
    for (int i = 0; i < PG_COUNT; i++) {
        cairo_new_path(cr);
        cairo_arc(cr, cx - (PG_COUNT - 1) * 9 + i * 18, by + 18, i == page ? 5 : 3.5, 0, 6.2832);
        if (i == page) cairo_set_source_rgb(cr, PINK); else cairo_set_source_rgba(cr, 1, 1, 1, 0.3);
        cairo_fill(cr);
    }
    if (page > 0 && vui_button(u, cr, 40, by, 120, 36, "Back", VUI_NORMAL)) page--;
    if (page < PG_DONE && page > 0 && vui_button(u, cr, w - 40 - 120 - 130, by, 120, 36, "Skip tour", VUI_NORMAL)) finish(u);
    bool go = vui_key(u, XKB_KEY_Return);
    if (vui_button(u, cr, w - 40 - 120, by, 120, 36, page == PG_HELLO ? "Let's go" : page == PG_DONE ? "Finish" : "Next", VUI_PRIMARY) || go) {
        if (page == PG_DONE) finish(u); else page++;
    }
    if (vui_key(u, XKB_KEY_Escape)) finish(u);
}

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    snprintf(cfg, sizeof cfg, "%s/.config/openvana", home ? home : "/root");
    char p[512];
    snprintf(p, sizeof p, "%s/.config", home ? home : "/root");
    mkdir(p, 0755);
    mkdir(cfg, 0755);
    theme = vana_theme_load();
    if (argc > 1) page = atoi(argv[1]) % PG_COUNT;           /* for screenshots */
    vui *u = vui_create("vana-welcome", "Welcome", 900, 600);
    vui_every(u, 2000);                                      /* refresh the online state */
    vui_run(u, draw, NULL);
    return 0;
}
