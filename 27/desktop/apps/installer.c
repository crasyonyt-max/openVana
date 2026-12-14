#define _GNU_SOURCE
/* openVana 27 — Installer (vana-installer): installs the live system onto a disk.
 * Steps: Welcome + keyboard, Disk, Your account (+ time zone), Summary, Installing, Done.
 * The work is done by the vana-install script; this app shows its progress. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>
#include "vanaui.h"

#define STEP_W 240

enum step { S_WELCOME, S_DISK, S_USER, S_SUMMARY, S_INSTALL, S_DONE, S_COUNT };
static const char *step_names[] = { "Welcome", "Disk", "Your account", "Summary", "Installing", "Done" };

static const struct { const char *label, *keymap, *xkb; } layouts[] = {
    { "English (US)", "us", "us" },       { "German", "de-latin1", "de" },     { "English (UK)", "uk", "gb" },
    { "French", "fr-latin1", "fr" },       { "Spanish", "es", "es" },            { "Italian", "it", "it" },
    { "Swiss German", "sg-latin1", "ch" }, { "Dutch", "nl", "nl" },              { "Polish", "pl2", "pl" },
    { "Portuguese", "pt-latin1", "pt" },   { "Swedish", "se-latin1", "se" },     { "Turkish", "trq", "tr" },
};
#define NLAYOUTS (int)(sizeof layouts / sizeof layouts[0])

struct disk { char name[64], model[96]; unsigned long long size; bool removable; };

static struct {
    enum step step;
    int layout;
    struct disk disks[16];
    int ndisks, disk;
    char fullname[64], user[32], pw1[128], pw2[128], host[64];
    bool user_edited, autologin;
    char (*zones)[64];
    int nzones;
    char tz[64], tzsearch[64];
    double tzscroll;
    char err[256];
    /* installing */
    int progress;
    char status[160], fail[256];
    int fd;
    char linebuf[512];
    size_t linelen;
    pid_t pid;
    bool uefi;
} I;

static void human(unsigned long long b, char *out, size_t n) {
    double v = b;
    const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    int i = 0;
    while (v >= 1000 && i < 4) { v /= 1000; i++; }
    snprintf(out, n, "%.0f %s", v, u[i]);
}

/* ---------- data ---------- */
static void load_disks(void) {
    I.ndisks = 0;
    I.disk = -1;
    FILE *p = popen("lsblk -dnbPo NAME,SIZE,MODEL,TYPE,RO,RM 2>/dev/null", "r");
    if (!p) return;
    char line[512];
    char livedisk[64] = "";
    FILE *m = popen("d=$(blkid -L OPENVANA27 2>/dev/null) && { lsblk -no PKNAME \"$d\" | head -1; basename \"$d\"; } | grep . | head -1", "r");
    if (m) { if (fgets(livedisk, sizeof livedisk, m)) livedisk[strcspn(livedisk, "\n")] = 0; pclose(m); }
    while (fgets(line, sizeof line, p) && I.ndisks < 16) {
        char name[64] = "", model[96] = "", type[16] = "", ro[4] = "", rm[4] = "", size[32] = "";
        for (char *s = line; (s = strchr(s, '=')); ) {
            char *k = s;
            while (k > line && k[-1] != ' ') k--;
            char key[16];
            snprintf(key, sizeof key, "%.*s", (int)(s - k), k);
            char *v = s + 2, *e = strchr(v, '"');
            if (!e) break;
            char val[128];
            snprintf(val, sizeof val, "%.*s", (int)(e - v), v);
            if (!strcmp(key, "NAME")) snprintf(name, sizeof name, "%s", val);
            else if (!strcmp(key, "SIZE")) snprintf(size, sizeof size, "%s", val);
            else if (!strcmp(key, "MODEL")) snprintf(model, sizeof model, "%s", val);
            else if (!strcmp(key, "TYPE")) snprintf(type, sizeof type, "%s", val);
            else if (!strcmp(key, "RO")) snprintf(ro, sizeof ro, "%s", val);
            else if (!strcmp(key, "RM")) snprintf(rm, sizeof rm, "%s", val);
            s = e + 1;
        }
        if (strcmp(type, "disk") || !strcmp(ro, "1") || !strncmp(name, "zram", 4) || !strcmp(name, livedisk)) continue;
        unsigned long long sz = strtoull(size, NULL, 10);
        if (sz < 8ULL * 1000 * 1000 * 1000) continue;                 /* at least 8 GB */
        struct disk *d = &I.disks[I.ndisks++];
        snprintf(d->name, sizeof d->name, "/dev/%s", name);
        snprintf(d->model, sizeof d->model, "%s", model[0] ? model : "Disk");
        for (char *c = d->model; *c; c++) if (*c == '\\') *c = ' ';
        d->size = sz;
        d->removable = !strcmp(rm, "1");
    }
    pclose(p);
    if (I.ndisks == 1) I.disk = 0;
}
static int zcmp(const void *a, const void *b) { return strcmp(a, b); }
static void load_zones(void) {
    I.zones = calloc(700, sizeof *I.zones);
    static const char *regions[] = { "Africa", "America", "Asia", "Atlantic", "Australia", "Europe", "Indian", "Pacific" };
    snprintf(I.zones[I.nzones++], 64, "UTC");
    for (size_t r = 0; r < sizeof regions / sizeof regions[0]; r++) {
        char dir[128];
        snprintf(dir, sizeof dir, "/usr/share/zoneinfo/%s", regions[r]);
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && (e = readdir(d)) && I.nzones < 700)
            if (e->d_name[0] != '.' && e->d_type != DT_DIR) snprintf(I.zones[I.nzones++], 64, "%s/%s", regions[r], e->d_name);
        if (d) closedir(d);
    }
    qsort(I.zones + 1, I.nzones - 1, sizeof *I.zones, zcmp);
}

/* ---------- running the installation ---------- */
static void on_output(vui *u, int fd, void *data) {
    char buf[256];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n <= 0) {                                         /* finished */
        close(fd);
        vui_watch_fd(u, -1, NULL, NULL);
        int st = 1;
        waitpid(I.pid, &st, 0);
        if (WIFEXITED(st) && WEXITSTATUS(st) == 0 && !I.fail[0]) I.step = S_DONE;
        else if (!I.fail[0]) snprintf(I.fail, sizeof I.fail, "The installation stopped unexpectedly.");
        vui_every(u, 0);
        return;
    }
    for (ssize_t i = 0; i < n; i++) {
        if (buf[i] != '\n') { if (I.linelen < sizeof I.linebuf - 1) I.linebuf[I.linelen++] = buf[i]; continue; }
        I.linebuf[I.linelen] = 0;
        I.linelen = 0;
        if (I.linebuf[0] == 'P' && I.linebuf[1] == ' ') {
            char *rest;
            I.progress = (int)strtol(I.linebuf + 2, &rest, 10);
            snprintf(I.status, sizeof I.status, "%s", *rest == ' ' ? rest + 1 : rest);
        } else if (I.linebuf[0] == 'E' && I.linebuf[1] == ' ') snprintf(I.fail, sizeof I.fail, "%s", I.linebuf + 2);
    }
}
static void start_install(vui *u) {
    int out[2], in[2];
    if (pipe2(out, O_CLOEXEC) || pipe2(in, O_CLOEXEC)) { snprintf(I.fail, sizeof I.fail, "Could not start: %s", strerror(errno)); return; }
    I.progress = 0;
    I.fail[0] = 0;
    snprintf(I.status, sizeof I.status, "Starting");
    I.pid = fork();
    if (I.pid == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) dup2(devnull, 2);
        setenv("VI_DISK", I.disks[I.disk].name, 1);
        setenv("VI_USER", I.user, 1);
        setenv("VI_FULLNAME", I.fullname[0] ? I.fullname : I.user, 1);
        setenv("VI_HOST", I.host, 1);
        setenv("VI_AUTOLOGIN", I.autologin ? "1" : "0", 1);
        setenv("VI_TZ", I.tz, 1);
        setenv("VI_KEYMAP", layouts[I.layout].keymap, 1);
        setenv("VI_XKB", layouts[I.layout].xkb, 1);
        execlp("vana-install", "vana-install", (char *)NULL);
        printf("E vana-install is missing\n");
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    char line[160];
    snprintf(line, sizeof line, "%s\n", I.pw1);
    if (write(in[1], line, strlen(line)) < 0) {}
    explicit_bzero(line, sizeof line);
    close(in[1]);
    I.fd = out[0];
    vui_watch_fd(u, I.fd, on_output, NULL);
    vui_every(u, 500);
}

/* ---------- pages ---------- */
static bool next_btn(vui *u, cairo_t *cr, int w, int h, const char *label, int style, bool enabled) {
    double bw = 200, x = w - bw - 32, y = h - 64;
    if (!enabled) {
        cairo_save(cr);
        cairo_push_group(cr);
    }
    bool c = vui_button(u, cr, x, y, bw, 42, label, style);
    if (!enabled) {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, 0.35);
        cairo_restore(cr);
        return false;
    }
    return c || (style != VUI_DANGER && vui_key(u, XKB_KEY_Return));
}
static bool back_btn(vui *u, cairo_t *cr, int h) {
    return vui_button(u, cr, STEP_W + 32, h - 64, 130, 42, "Back", VUI_NORMAL);
}

static void page_welcome(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    draw_27(cr, x + 70, y + 60, 90);
    text(cr, "Install openVana 27", "DejaVu Sans Bold Oblique 26px", x + 150, y + 44, 0, 0.95, 0.95, 1, 1, 0);
    vui_wrap(cr, "This puts openVana 27 on your computer's disk, so it starts without the USB stick. It takes "
             "about 10 minutes.", x + 152, y + 64, w - 160, 3, 0.85);
    text(cr, "Keyboard layout", "DejaVu Sans Bold 14px", x, y + 150, 0, 1, 1, 1, 1, 0);
    int cols = 3;
    double cw = w / cols, rh = 38;
    for (int i = 0; i < NLAYOUTS; i++) {
        double cx = x + (i % cols) * cw, cy = y + 170 + (i / cols) * rh;
        if (vui_row(u, cr, cx, cy, cw - 8, rh - 4, I.layout == i)) I.layout = i;
        text(cr, layouts[i].label, "DejaVu Sans 13px", cx + 16, cy + (rh - 4) / 2, cw - 30, 1, 1, 1, 0.95, 0);
    }
    if (next_btn(u, cr, W, H, "Next", VUI_PRIMARY, true)) { I.step = S_DISK; load_disks(); }
}

static void page_disk(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    vui_heading(cr, "Where should openVana 27 go?", x, y + 10);
    vui_wrap(cr, "Choose a disk. Everything on it will be erased: other systems, files and partitions.",
             x, y + 34, w, 2, 0.8);
    double ry = y + 80;
    for (int i = 0; i < I.ndisks; i++) {
        struct disk *d = &I.disks[i];
        if (vui_row(u, cr, x, ry, w, 64, I.disk == i)) I.disk = i;
        cairo_set_source_rgb(cr, CYAN);
        cairo_set_line_width(cr, 2);
        cairo_rectangle(cr, x + 20, ry + 18, 36, 26);
        cairo_stroke(cr);
        cairo_arc(cr, x + 48, ry + 31, 3, 0, 6.3);
        cairo_fill(cr);
        char sz[32], line2[160];
        human(d->size, sz, sizeof sz);
        text(cr, d->model, "DejaVu Sans Bold 14px", x + 76, ry + 22, w - 200, 1, 1, 1, 1, 0);
        snprintf(line2, sizeof line2, "%s  ·  %s%s", d->name, sz, d->removable ? "  ·  removable" : "");
        text(cr, line2, "DejaVu Sans 12px", x + 76, ry + 44, w - 200, CYAN, 0.9, 0);
        ry += 70;
    }
    if (!I.ndisks) {
        vui_panel(cr, x, ry, w, 80, 12);
        vui_wrap(cr, "No disk of 8 GB or more was found. Connect a disk and press Refresh.", x + 20, ry + 20, w - 40, 2, 0.85);
    }
    if (vui_button(u, cr, x, ry + (I.ndisks ? 6 : 100), 130, 36, "Refresh", VUI_NORMAL)) load_disks();
    if (back_btn(u, cr, H)) I.step = S_WELCOME;
    if (next_btn(u, cr, W, H, "Next", VUI_PRIMARY, I.disk >= 0)) {
        I.step = S_USER;
        for (int i = 0; i < I.nzones; i++) if (!strcmp(I.zones[i], I.tz)) I.tzscroll = i * 28 - 56;   /* show the chosen zone */
    }
}

static void page_user(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    vui_heading(cr, "Your account", x, y + 10);
    double fy = y + 50, fw = (w - 16) / 2;
    text(cr, "Your name", "DejaVu Sans Bold 12px", x, fy, 0, CYAN, 0.9, 0);
    text(cr, "User name", "DejaVu Sans Bold 12px", x + fw + 16, fy, 0, CYAN, 0.9, 0);
    char before[64];
    snprintf(before, sizeof before, "%s", I.fullname);
    vui_entry(u, cr, 1, x, fy + 14, fw, 38, I.fullname, sizeof I.fullname, "e.g. Alex Example", false);
    char ubefore[32];
    snprintf(ubefore, sizeof ubefore, "%s", I.user);
    vui_entry(u, cr, 2, x + fw + 16, fy + 14, fw, 38, I.user, sizeof I.user, "e.g. alex", false);
    if (strcmp(ubefore, I.user)) I.user_edited = true;
    if (!I.user_edited && strcmp(before, I.fullname)) {      /* suggest a user name from the first name */
        size_t n = 0;
        for (const char *c = I.fullname; *c && *c != ' ' && n < sizeof I.user - 1; c++)
            if (isalnum((unsigned char)*c)) I.user[n++] = tolower((unsigned char)*c);
        I.user[n] = 0;
    }
    fy += 70;
    text(cr, "Password", "DejaVu Sans Bold 12px", x, fy, 0, CYAN, 0.9, 0);
    text(cr, "Repeat password", "DejaVu Sans Bold 12px", x + fw + 16, fy, 0, CYAN, 0.9, 0);
    vui_entry(u, cr, 3, x, fy + 14, fw, 38, I.pw1, sizeof I.pw1, "password", true);
    vui_entry(u, cr, 4, x + fw + 16, fy + 14, fw, 38, I.pw2, sizeof I.pw2, "password again", true);
    fy += 70;
    text(cr, "Computer name", "DejaVu Sans Bold 12px", x, fy, 0, CYAN, 0.9, 0);
    vui_entry(u, cr, 5, x, fy + 14, fw, 38, I.host, sizeof I.host, "openvana", false);
    vui_toggle(u, cr, x + fw + 16, fy + 20, &I.autologin);
    text(cr, "Log in automatically", "DejaVu Sans 13px", x + fw + 76, fy + 33, fw - 70, 1, 1, 1, 0.9, 0);
    fy += 70;
    text(cr, "Time zone", "DejaVu Sans Bold 12px", x, fy, 0, CYAN, 0.9, 0);
    text(cr, I.tz, "DejaVu Sans Bold 12px", x + 90, fy, 0, PINK, 1, 0);
    vui_entry(u, cr, 6, x + fw + 16, fy - 18, fw, 34, I.tzsearch, sizeof I.tzsearch, "Search: city", false);
    double ly = fy + 20, lh = H - 80 - ly, rh = 28;
    cairo_save(cr);
    cairo_rectangle(cr, x, ly, w, lh);
    cairo_clip(cr);
    I.tzscroll -= vui_wheel(u, x, ly, w, lh);
    if (I.tzscroll < 0) I.tzscroll = 0;
    int shown = 0;
    for (int i = 0; i < I.nzones; i++) {
        if (I.tzsearch[0] && !strcasestr(I.zones[i], I.tzsearch)) continue;
        double ry = ly + shown * rh - I.tzscroll;
        shown++;
        if (ry + rh < ly || ry > ly + lh) continue;
        if (vui_row(u, cr, x, ry, w, rh, !strcmp(I.tz, I.zones[i]))) snprintf(I.tz, sizeof I.tz, "%s", I.zones[i]);
        char lbl[64];
        snprintf(lbl, sizeof lbl, "%s", I.zones[i]);
        for (char *c = lbl; *c; c++) if (*c == '_') *c = ' ';
        text(cr, lbl, "DejaVu Sans 12px", x + 16, ry + rh / 2, w - 30, 1, 1, 1, 0.9, 0);
    }
    if (I.tzscroll > shown * rh - lh) I.tzscroll = shown * rh > lh ? shown * rh - lh : 0;
    cairo_restore(cr);

    /* checks */
    I.err[0] = 0;
    bool uok = I.user[0] && islower((unsigned char)I.user[0]);
    for (char *c = I.user; *c; c++) if (!islower((unsigned char)*c) && !isdigit((unsigned char)*c) && *c != '-' && *c != '_') uok = false;
    if (!strcmp(I.user, "root")) uok = false;
    bool hok = I.host[0];
    for (char *c = I.host; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') hok = false;
    if (I.user[0] && !uok) snprintf(I.err, sizeof I.err, "User name: small letters and digits, starting with a letter.");
    else if (I.pw2[0] && strcmp(I.pw1, I.pw2)) snprintf(I.err, sizeof I.err, "The passwords do not match.");
    else if (I.host[0] && !hok) snprintf(I.err, sizeof I.err, "Computer name: letters, digits and '-' only.");
    if (I.err[0]) text(cr, I.err, "DejaVu Sans 12px", STEP_W + 180, H - 43, W - STEP_W - 420, 1, 0.45, 0.6, 1, 0);
    bool ok = uok && hok && I.pw1[0] && !strcmp(I.pw1, I.pw2);
    if (back_btn(u, cr, H)) I.step = S_DISK;
    if (next_btn(u, cr, W, H, "Next", VUI_PRIMARY, ok)) { I.step = S_SUMMARY; vui_focus(u, 0); }
}

static void page_summary(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    vui_heading(cr, "Ready to install", x, y + 10);
    if (I.disk < 0 || I.disk >= I.ndisks) { I.step = S_DISK; return; }
    struct disk *d = &I.disks[I.disk];
    char sz[32], v[256];
    human(d->size, sz, sizeof sz);
    double ry = y + 60;
    vui_panel(cr, x, ry - 20, w, 210, 14);
    const char *k[] = { "Disk", "Account", "Computer name", "Time zone", "Keyboard", "Start-up" };
    for (int i = 0; i < 6; i++) {
        switch (i) {
        case 0: snprintf(v, sizeof v, "%s  (%s, %s)", d->model, d->name, sz); break;
        case 1: snprintf(v, sizeof v, "%s  (%s)", I.fullname[0] ? I.fullname : I.user, I.user); break;
        case 2: snprintf(v, sizeof v, "%s", I.host); break;
        case 3: snprintf(v, sizeof v, "%s", I.tz); break;
        case 4: snprintf(v, sizeof v, "%s", layouts[I.layout].label); break;
        case 5: snprintf(v, sizeof v, "%s", I.uefi ? "UEFI" : "BIOS (legacy)"); break;
        }
        text(cr, k[i], "DejaVu Sans Bold 12px", x + 24, ry + i * 30, 150, CYAN, 0.9, 0);
        text(cr, v, "DejaVu Sans 13px", x + 180, ry + i * 30, w - 200, 1, 1, 1, 0.95, 0);
    }
    ry += 210;
    cairo_set_source_rgba(cr, 1, 0.17, 0.5, 0.18);
    cairo_rectangle(cr, x, ry, w, 54);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 0.3, 0.5);
    cairo_rectangle(cr, x, ry, 4, 54);
    cairo_fill(cr);
    char warn[256];
    snprintf(warn, sizeof warn, "Everything on %s (%s) will be erased. This cannot be undone.", d->model, sz);
    vui_wrap(cr, warn, x + 18, ry + 8, w - 30, 2, 0.95);
    if (back_btn(u, cr, H)) I.step = S_USER;
    if (next_btn(u, cr, W, H, "Erase disk and install", VUI_DANGER, true)) { I.step = S_INSTALL; start_install(u); }
}

static void page_install(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    vui_heading(cr, I.fail[0] ? "Installation failed" : "Installing openVana 27", x, y + 10);
    double py = y + 90;
    vui_progress(cr, x, py, w, 22, I.progress / 100.0);
    char pct[16];
    snprintf(pct, sizeof pct, "%d%%", I.progress);
    text(cr, pct, "DejaVu Sans Bold Oblique 28px", x, py + 62, 0, PINK, 1, 0);
    text(cr, I.status, "DejaVu Sans 14px", x + 100, py + 62, w - 100, 1, 1, 1, 0.9, 0);
    if (I.fail[0]) {
        vui_panel(cr, x, py + 110, w, 90, 12);
        vui_wrap(cr, I.fail, x + 20, py + 128, w - 40, 3, 0.95);
        if (back_btn(u, cr, H)) { I.step = S_DISK; load_disks(); }
    } else {
        /* the striped 27 pulses while it works */
        draw_27(cr, x + w / 2, py + 230, 110);
        vui_wrap(cr, "Please keep the computer on. You can keep using the live system meanwhile.",
                 x, h + y - 40, w, 2, 0.6);
    }
}

static void page_done(vui *u, cairo_t *cr, double x, double y, double w, double h, int W, int H) {
    draw_27(cr, x + 70, y + 60, 90);
    text(cr, "All done!", "DejaVu Sans Bold Oblique 28px", x + 150, y + 44, 0, 0.95, 0.95, 1, 1, 0);
    vui_wrap(cr, "openVana 27 is installed. Restart, remove the USB stick when the screen goes dark, and log in "
             "on the login screen with your password.", x + 152, y + 64, w - 160, 4, 0.85);
    if (vui_button(u, cr, STEP_W + 32, H - 64, 200, 42, "Keep trying", VUI_NORMAL)) vui_quit(u);
    if (next_btn(u, cr, W, H, "Restart now", VUI_PRIMARY, true)) {
        const char *const a[] = { "systemctl", "reboot", NULL };
        if (fork() == 0) { execvp(a[0], (char *const *)a); _exit(127); }
    }
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    /* step list */
    cairo_set_source_rgba(cr, 0.10, 0.04, 0.24, 0.85);
    cairo_rectangle(cr, 0, 0, STEP_W, h);
    cairo_fill(cr);
    cairo_pattern_t *p = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(p, 0, PINK);
    cairo_pattern_add_color_stop_rgb(p, 1, CYAN);
    cairo_set_source(cr, p);
    cairo_rectangle(cr, STEP_W - 2, 0, 2, h);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
    draw_27(cr, 58, 46, 40);
    text(cr, "Installer", "DejaVu Sans Bold Oblique 18px", 98, 46, 0, 0.93, 0.93, 1, 1, 0);
    for (int i = 0; i < S_COUNT; i++) {
        double y = 100 + i * 50;
        bool cur = I.step == (enum step)i, done = I.step > (enum step)i;
        cairo_new_path(cr);
        cairo_move_to(cr, 30, y);
        cairo_line_to(cr, 52, y);
        cairo_line_to(cr, 46, y + 22);
        cairo_line_to(cr, 24, y + 22);
        cairo_close_path(cr);
        if (cur || done) {
            cairo_pattern_t *g = neon_h(24, 52, 1);
            cairo_set_source(cr, g);
            cairo_fill(cr);
            cairo_pattern_destroy(g);
        } else {
            cairo_set_source_rgba(cr, VIOLET, 0.7);
            cairo_set_line_width(cr, 1.4);
            cairo_stroke(cr);
        }
        if (i < S_COUNT - 1) {
            cairo_set_source_rgba(cr, VIOLET, done ? 0.9 : 0.35);
            cairo_rectangle(cr, 37, y + 26, 2, 20);
            cairo_fill(cr);
        }
        text(cr, step_names[i], cur ? "DejaVu Sans Bold 14px" : "DejaVu Sans 14px", 66, y + 11, STEP_W - 80,
             1, 1, 1, cur ? 1 : done ? 0.8 : 0.5, 0);
    }
    double x = STEP_W + 32, y = 28, cw = w - STEP_W - 64, ch = h - 120;
    switch (I.step) {
    case S_WELCOME: page_welcome(u, cr, x, y, cw, ch, w, h); break;
    case S_DISK: page_disk(u, cr, x, y, cw, ch, w, h); break;
    case S_USER: page_user(u, cr, x, y, cw, ch, w, h); break;
    case S_SUMMARY: page_summary(u, cr, x, y, cw, ch, w, h); break;
    case S_INSTALL: page_install(u, cr, x, y, cw, ch, w, h); break;
    case S_DONE: page_done(u, cr, x, y, cw, ch, w, h); break;
    default: break;
    }
}

int main(int argc, char **argv) {
    signal(SIGCHLD, SIG_DFL);
    if (geteuid() != 0) {
        fprintf(stderr, "vana-installer: needs administrator rights (run it from the live system)\n");
        const char *const a[] = { "vana-notify", "-a", "Installer", "-i", "vana-27", "Installer needs administrator rights",
                                  "Start it from the openVana 27 live system.", NULL };
        execvp(a[0], (char *const *)a);
        return 1;
    }
    I.uefi = access("/sys/firmware/efi", F_OK) == 0;
    I.disk = -1;
    snprintf(I.host, sizeof I.host, "openvana");
    snprintf(I.tz, sizeof I.tz, "Europe/Berlin");
    char km[64] = "";
    FILE *f = fopen("/etc/vconsole.conf", "r");
    char line[128];
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, "KEYMAP=", 7)) { snprintf(km, sizeof km, "%s", line + 7); km[strcspn(km, "\n\"")] = 0; }
    if (f) fclose(f);
    for (int i = 0; i < NLAYOUTS; i++) if (!strcmp(km, layouts[i].keymap)) I.layout = i;
    load_zones();
    if (argc > 1 && !strcmp(argv[1], "--page")) I.step = argc > 2 ? atoi(argv[2]) : 0;   /* docs/tests */
    if (I.step >= S_DISK) load_disks();
    vui *u = vui_create("vana-installer", "Install openVana 27", 920, 640);
    vui_run(u, draw, NULL);
    return 0;
}
