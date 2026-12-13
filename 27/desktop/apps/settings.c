#define _GNU_SOURCE
/* openVana 27 — Settings (vana-settings).
 * Pages: System (about + computer name), Sound, Keyboard, Date & time, Network, Users, Updates.
 * Changes to the system (/etc) need administrator rights: in the live system the desktop runs
 * as root; otherwise the page says so. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pwd.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "vanaui.h"

#define NAV_W 230

/* most used first */
enum page { P_NETWORK, P_SOUND, P_UPDATES, P_KEYBOARD, P_TIME, P_USERS, P_SYSTEM, P_COUNT };
static const char *page_names[P_COUNT] = { "Network", "Sound", "Updates", "Keyboard", "Date & time", "Users", "System" };

static const struct { const char *label, *keymap, *xkb; } layouts[] = {
    { "English (US)", "us", "us" },          { "German", "de-latin1", "de" },       { "English (UK)", "uk", "gb" },
    { "French", "fr-latin1", "fr" },          { "Spanish", "es", "es" },              { "Italian", "it", "it" },
    { "Swiss German", "sg-latin1", "ch" },    { "Dutch", "nl", "nl" },                { "Polish", "pl2", "pl" },
    { "Portuguese", "pt-latin1", "pt" },      { "Swedish", "se-latin1", "se" },       { "Norwegian", "no-latin1", "no" },
    { "Danish", "dk-latin1", "dk" },          { "Finnish", "fi", "fi" },              { "Czech", "cz-lat2", "cz" },
    { "Turkish", "trq", "tr" },               { "Russian", "ru", "ru" },
};
#define NLAYOUTS (int)(sizeof layouts / sizeof layouts[0])

static struct {
    enum page page;
    char msg[256];
    bool msg_err;
    /* system */
    char os[128], kernel[128], cpu[128], host[64], hostbuf[64];
    long ram_mb;
    /* sound */
    int volume;
    bool muted, have_sound;
    /* keyboard */
    int layout;
    char test[128];
    /* time */
    char (*zones)[64];
    int nzones;
    char tz[64], tzsearch[64];
    double tzscroll;
    bool ntp;
    /* users */
    char pw1[128], pw2[128], newuser[32], newpw[128];
    bool newadmin;
} S;

static void say(bool err, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.msg, sizeof S.msg, fmt, ap);
    va_end(ap);
    S.msg_err = err;
}
static int run(const char *const argv[], const char *input) {
    int in[2] = { -1, -1 };
    if (input && pipe(in)) return 1;
    pid_t p = fork();
    if (p == 0) {
        if (input) { dup2(in[0], 0); close(in[0]); close(in[1]); }
        int devnull = open("/dev/null", 1);
        if (devnull >= 0) { dup2(devnull, 1); dup2(devnull, 2); }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    if (input) {
        close(in[0]);
        if (write(in[1], input, strlen(input)) < 0) {}
        close(in[1]);
    }
    int st = 1;
    if (p > 0) waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
static void run_bg(const char *const argv[]) {
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) { setsid(); execvp(argv[0], (char *const *)argv); _exit(127); }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static bool read_line(const char *path, const char *key, char *out, size_t n) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[512];
    size_t kl = key ? strlen(key) : 0;
    bool ok = false;
    while (fgets(line, sizeof line, f)) {
        if (key && strncmp(line, key, kl)) continue;
        char *v = line + kl;
        v[strcspn(v, "\n")] = 0;
        if (*v == '"') { v++; char *e = strrchr(v, '"'); if (e) *e = 0; }
        snprintf(out, n, "%s", v);
        ok = true;
        break;
    }
    fclose(f);
    return ok;
}
static bool admin(void) { return geteuid() == 0; }

/* ---------- loading ---------- */
static void load_system(void) {
    if (!read_line("/etc/os-release", "PRETTY_NAME=", S.os, sizeof S.os)) snprintf(S.os, sizeof S.os, "openVana 27");
    struct utsname u;
    uname(&u);
    snprintf(S.kernel, sizeof S.kernel, "%s %s", u.sysname, u.release);
    snprintf(S.host, sizeof S.host, "%s", u.nodename);
    snprintf(S.hostbuf, sizeof S.hostbuf, "%s", u.nodename);
    char cpu[160] = "";
    if (read_line("/proc/cpuinfo", "model name\t: ", cpu, sizeof cpu)) snprintf(S.cpu, sizeof S.cpu, "%s", cpu);
    int cores = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (cores > 0) snprintf(S.cpu + strlen(S.cpu), sizeof S.cpu - strlen(S.cpu), " (%d cores)", cores);
    char mem[64];
    if (read_line("/proc/meminfo", "MemTotal:", mem, sizeof mem)) S.ram_mb = atol(mem) / 1024;
}
static void load_sound(void) {
    FILE *p = popen("amixer get Master 2>/dev/null", "r");
    S.have_sound = false;
    if (!p) return;
    char line[256];
    while (fgets(line, sizeof line, p)) {
        char *b = strchr(line, '[');
        if (!b || !strstr(line, "Playback")) continue;
        S.volume = atoi(b + 1);
        S.muted = strstr(line, "[off]") != NULL;
        S.have_sound = true;
    }
    pclose(p);
}
static void load_keyboard(void) {
    char km[64] = "us";
    read_line("/etc/vconsole.conf", "KEYMAP=", km, sizeof km);
    S.layout = 0;
    for (int i = 0; i < NLAYOUTS; i++) if (!strcmp(layouts[i].keymap, km)) S.layout = i;
}
static int zcmp(const void *a, const void *b) { return strcmp(a, b); }
static void load_time(void) {
    char link[PATH_MAX];
    ssize_t n = readlink("/etc/localtime", link, sizeof link - 1);
    if (n > 0) {
        link[n] = 0;
        char *z = strstr(link, "zoneinfo/");
        snprintf(S.tz, sizeof S.tz, "%s", z ? z + 9 : link);
    } else snprintf(S.tz, sizeof S.tz, "UTC");
    FILE *p = popen("timedatectl show -p NTP --value 2>/dev/null", "r");
    char v[16] = "";
    if (p) { if (fgets(v, sizeof v, p)) {} pclose(p); }
    S.ntp = !strncmp(v, "yes", 3);
    if (S.zones) return;
    S.zones = calloc(700, sizeof *S.zones);
    static const char *regions[] = { "Africa", "America", "Antarctica", "Asia", "Atlantic", "Australia", "Europe",
                                     "Indian", "Pacific" };
    snprintf(S.zones[S.nzones++], 64, "UTC");
    for (size_t r = 0; r < sizeof regions / sizeof regions[0]; r++) {
        char dir[128];
        snprintf(dir, sizeof dir, "/usr/share/zoneinfo/%s", regions[r]);
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && (e = readdir(d)) && S.nzones < 700) {
            if (e->d_name[0] == '.' || e->d_type == DT_DIR) continue;
            snprintf(S.zones[S.nzones++], 64, "%s/%s", regions[r], e->d_name);
        }
        if (d) closedir(d);
    }
    qsort(S.zones + 1, S.nzones - 1, sizeof *S.zones, zcmp);
}
static void load_page(enum page p) {
    S.msg[0] = 0;
    if (p == P_SYSTEM) load_system();
    if (p == P_SOUND) load_sound();
    if (p == P_KEYBOARD) load_keyboard();
    if (p == P_TIME) load_time();
}

/* ---------- pages ---------- */
static void row_label(cairo_t *cr, const char *k, const char *v, double x, double y, double w) {
    text(cr, k, "DejaVu Sans Bold 12px", x, y, 150, CYAN, 0.9, 0);
    text(cr, v, "DejaVu Sans 13px", x + 160, y, w - 170, 1, 1, 1, 0.95, 0);
}

static void page_system(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    vui_panel(cr, x, y, w, 150, 18);
    draw_27(cr, x + 90, y + 75, 78);
    text(cr, "openVana 27", "DejaVu Sans Bold Oblique 26px", x + 180, y + 58, 0, 0.95, 0.95, 1, 1, 0);
    text(cr, S.os, "DejaVu Sans 13px", x + 182, y + 92, w - 200, CYAN, 0.95, 0);
    double ry = y + 186;
    row_label(cr, "Processor", S.cpu, x + 8, ry, w); ry += 32;
    char ram[64];
    snprintf(ram, sizeof ram, "%.1f GB", S.ram_mb / 1024.0);
    row_label(cr, "Memory", ram, x + 8, ry, w); ry += 32;
    struct statvfs v;
    char disk[96] = "";
    if (statvfs("/", &v) == 0)
        snprintf(disk, sizeof disk, "%.1f GB free of %.1f GB", v.f_bavail * (double)v.f_frsize / 1e9,
                 v.f_blocks * (double)v.f_frsize / 1e9);
    row_label(cr, "Storage", disk, x + 8, ry, w); ry += 32;
    row_label(cr, "Kernel", S.kernel, x + 8, ry, w); ry += 32;
    row_label(cr, "Desktop", "openVana 27 (vanawm, Wayland)", x + 8, ry, w); ry += 48;

    text(cr, "Computer name", "DejaVu Sans Bold 12px", x + 8, ry, 0, CYAN, 0.9, 0);
    ry += 18;
    bool enter = vui_entry(u, cr, 10, x + 8, ry, 300, 38, S.hostbuf, sizeof S.hostbuf, "computer name", false);
    if ((vui_button(u, cr, x + 320, ry, 110, 38, "Save", VUI_PRIMARY) || enter) && strcmp(S.hostbuf, S.host)) {
        bool valid = S.hostbuf[0] != 0;
        for (char *c = S.hostbuf; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') valid = false;
        if (!valid) say(true, "Use only letters, digits and '-'.");
        else if (!admin()) say(true, "Changing the computer name needs administrator rights.");
        else {
            const char *const a[] = { "hostnamectl", "set-hostname", S.hostbuf, NULL };
            if (run(a, NULL)) {
                FILE *f = fopen("/etc/hostname", "w");
                if (f) { fprintf(f, "%s\n", S.hostbuf); fclose(f); sethostname(S.hostbuf, strlen(S.hostbuf)); }
            }
            load_system();
            say(false, "Computer name is now \"%s\".", S.host);
        }
    }
}

static void set_volume(void) {
    char v[16];
    snprintf(v, sizeof v, "%d%%", S.volume);
    const char *const a[] = { "amixer", "-q", "sset", "Master", v, S.muted ? "mute" : "unmute", NULL };
    run(a, NULL);
}
static void page_sound(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    if (!S.have_sound) {
        vui_wrap(cr, "No sound card was found. If your computer has one, its driver may be missing from the kernel.",
                 x + 8, y + 10, w - 16, 3, 0.8);
        return;
    }
    vui_panel(cr, x, y, w, 150, 14);
    text(cr, "Volume", "DejaVu Sans Bold 14px", x + 24, y + 34, 0, 1, 1, 1, 1, 0);
    if (vui_slider(u, cr, 20, x + 24, y + 58, w - 140, &S.volume)) { if (S.muted) S.muted = false; set_volume(); }
    char pct[16];
    snprintf(pct, sizeof pct, "%d%%", S.volume);
    text(cr, pct, "DejaVu Sans Bold 14px", x + w - 100, y + 71, 70, CYAN, 1, 2);
    text(cr, "Mute", "DejaVu Sans 13px", x + 24, y + 118, 0, 1, 1, 1, 0.9, 0);
    if (vui_toggle(u, cr, x + 90, y + 105, &S.muted)) set_volume();
    if (vui_button(u, cr, x, y + 180, 200, 40, "Play test sound", VUI_PRIMARY)) {
        const char *const a[] = { "aplay", "-q", "/usr/share/sounds/openvana/startup.wav", NULL };
        run_bg(a);
    }
}

static void page_keyboard(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    text(cr, "Keyboard layout", "DejaVu Sans Bold 14px", x + 8, y + 10, 0, 1, 1, 1, 1, 0);
    int cols = 3;
    double cw = (w - 16) / cols, rh = 40;
    for (int i = 0; i < NLAYOUTS; i++) {
        double cx = x + (i % cols) * cw, cy = y + 30 + (i / cols) * rh;
        if (vui_row(u, cr, cx, cy, cw - 8, rh - 4, S.layout == i)) {
            if (!admin()) say(true, "Changing the keyboard layout needs administrator rights.");
            else {
                S.layout = i;
                FILE *f = fopen("/etc/vconsole.conf", "w");
                if (f) {
                    fprintf(f, "KEYMAP=%s\nXKBLAYOUT=%s\n", layouts[i].keymap, layouts[i].xkb);
                    fclose(f);
                    const char *const a[] = { "loadkeys", layouts[i].keymap, NULL };
                    run(a, NULL);
                    say(false, "%s is set. The desktop uses it from the next login (log out and in again).", layouts[i].label);
                } else say(true, "Could not write /etc/vconsole.conf: %s", strerror(errno));
            }
        }
        text(cr, layouts[i].label, "DejaVu Sans 13px", cx + 16, cy + (rh - 4) / 2, cw - 30, 1, 1, 1, 0.95, 0);
    }
    double ty = y + 40 + ((NLAYOUTS + cols - 1) / cols) * rh + 10;
    text(cr, "Try typing here", "DejaVu Sans Bold 12px", x + 8, ty, 0, CYAN, 0.9, 0);
    vui_entry(u, cr, 30, x + 8, ty + 16, w - 16, 38, S.test, sizeof S.test, "Test the keyboard…", false);
}

static void page_time(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char big[32], date[64];
    strftime(big, sizeof big, "%H:%M", &tm);
    strftime(date, sizeof date, "%A, %d. %B %Y", &tm);
    vui_panel(cr, x, y, w, 110, 14);
    text(cr, big, "DejaVu Sans Bold Oblique 44px", x + 24, y + 46, 0, 0.95, 0.95, 1, 1, 0);
    text(cr, date, "DejaVu Sans 14px", x + 26, y + 88, 0, CYAN, 1, 0);
    text(cr, "Set time automatically (internet)", "DejaVu Sans 13px", x + w - 340, y + 46, 260, 1, 1, 1, 0.9, 0);
    bool ntp = S.ntp;
    if (vui_toggle(u, cr, x + w - 76, y + 33, &ntp)) {
        if (!admin()) say(true, "Needs administrator rights.");
        else {
            const char *const a[] = { "timedatectl", "set-ntp", ntp ? "true" : "false", NULL };
            if (run(a, NULL) == 0) S.ntp = ntp; else say(true, "Could not change automatic time.");
        }
    }
    double ly = y + 130;
    text(cr, "Time zone", "DejaVu Sans Bold 14px", x + 8, ly, 0, 1, 1, 1, 1, 0);
    text(cr, S.tz, "DejaVu Sans Bold 13px", x + 110, ly, 300, PINK, 1, 0);
    vui_entry(u, cr, 40, x + w - 280, ly - 19, 280, 38, S.tzsearch, sizeof S.tzsearch, "Search: city or region", false);
    double lt = ly + 30, lh = h - (lt - y), rh = 32;
    cairo_save(cr);
    cairo_rectangle(cr, x, lt, w, lh);
    cairo_clip(cr);
    int shown = 0;
    S.tzscroll -= vui_wheel(u, x, lt, w, lh);
    if (S.tzscroll < 0) S.tzscroll = 0;
    for (int i = 0; i < S.nzones; i++) {
        if (S.tzsearch[0] && !strcasestr(S.zones[i], S.tzsearch)) continue;
        double ry = lt + shown * rh - S.tzscroll;
        shown++;
        if (ry + rh < lt || ry > lt + lh) continue;
        if (vui_row(u, cr, x, ry, w - 10, rh, !strcmp(S.zones[i], S.tz))) {
            if (!admin()) say(true, "Changing the time zone needs administrator rights.");
            else {
                const char *const a[] = { "timedatectl", "set-timezone", S.zones[i], NULL };
                if (run(a, NULL)) {
                    char target[128];
                    snprintf(target, sizeof target, "/usr/share/zoneinfo/%s", S.zones[i]);
                    unlink("/etc/localtime");
                    if (symlink(target, "/etc/localtime")) {}
                }
                snprintf(S.tz, sizeof S.tz, "%s", S.zones[i]);
                setenv("TZ", S.tz, 1);
                tzset();
                say(false, "Time zone is now %s.", S.tz);
            }
        }
        char lbl[64];
        snprintf(lbl, sizeof lbl, "%s", S.zones[i]);
        for (char *c = lbl; *c; c++) if (*c == '_') *c = ' ';
        text(cr, lbl, "DejaVu Sans 13px", x + 16, ry + rh / 2, w - 40, 1, 1, 1, 0.92, 0);
    }
    double maxs = shown * rh - lh;
    if (S.tzscroll > maxs) S.tzscroll = maxs > 0 ? maxs : 0;
    cairo_restore(cr);
}

static void page_network(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    struct ifaddrs *ifa = NULL, *i;
    getifaddrs(&ifa);
    char seen[16][IF_NAMESIZE];
    int ns = 0;
    double ry = y;
    for (i = ifa; i; i = i->ifa_next) {
        if (!i->ifa_name || !strcmp(i->ifa_name, "lo") || !strncmp(i->ifa_name, "ifb", 3) || !strncmp(i->ifa_name, "dummy", 5) || !strncmp(i->ifa_name, "veth", 4) || !strncmp(i->ifa_name, "docker", 6)) continue;
        bool dup = false;
        for (int k = 0; k < ns; k++) if (!strcmp(seen[k], i->ifa_name)) dup = true;
        if (dup || ns >= 16) continue;
        snprintf(seen[ns++], IF_NAMESIZE, "%s", i->ifa_name);
        bool up = i->ifa_flags & IFF_RUNNING;
        char addrs[256] = "";
        for (struct ifaddrs *j = ifa; j; j = j->ifa_next) {
            if (!j->ifa_addr || strcmp(j->ifa_name, i->ifa_name)) continue;
            char a[INET6_ADDRSTRLEN] = "";
            if (j->ifa_addr->sa_family == AF_INET)
                inet_ntop(AF_INET, &((struct sockaddr_in *)j->ifa_addr)->sin_addr, a, sizeof a);
            else if (j->ifa_addr->sa_family == AF_INET6 && !IN6_IS_ADDR_LINKLOCAL(&((struct sockaddr_in6 *)j->ifa_addr)->sin6_addr))
                inet_ntop(AF_INET6, &((struct sockaddr_in6 *)j->ifa_addr)->sin6_addr, a, sizeof a);
            if (a[0] && strlen(addrs) + strlen(a) + 4 < sizeof addrs) {
                if (addrs[0]) strcat(addrs, "   ");
                strcat(addrs, a);
            }
        }
        bool wifi = !strncmp(i->ifa_name, "wl", 2);
        vui_panel(cr, x, ry, w, 84, 12);
        text(cr, wifi ? "Wi-Fi" : "Wired network", "DejaVu Sans Bold 14px", x + 24, ry + 26, 0, 1, 1, 1, 1, 0);
        text(cr, i->ifa_name, "DejaVu Sans 11px", x + 170, ry + 27, 0, 1, 1, 1, 0.5, 0);
        cairo_arc(cr, x + w - 120, ry + 26, 6, 0, 6.3);
        if (up) cairo_set_source_rgb(cr, 0.3, 1, 0.6); else cairo_set_source_rgba(cr, 1, 1, 1, 0.3);
        cairo_fill(cr);
        text(cr, up ? "Connected" : "Not connected", "DejaVu Sans 12px", x + w - 106, ry + 26, 100, 1, 1, 1, 0.9, 0);
        text(cr, addrs[0] ? addrs : "No address", "DejaVu Sans 12px", x + 24, ry + 58, w - 48, CYAN, 0.9, 0);
        ry += 96;
    }
    if (ifa) freeifaddrs(ifa);
    if (!ns) text(cr, "No network adapter found.", "DejaVu Sans Oblique 13px", x + 8, ry + 10, 0, 1, 1, 1, 0.7, 0);
    vui_wrap(cr, "Wired networks connect automatically. Choosing Wi-Fi networks here comes in a later update.",
             x + 8, ry + 8, w - 16, 2, 0.6);
}

static void page_users(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    struct passwd *me = getpwuid(getuid());
    text(cr, "Accounts", "DejaVu Sans Bold 14px", x + 8, y + 10, 0, 1, 1, 1, 1, 0);
    double ry = y + 30;
    setpwent();
    struct passwd *p;
    while ((p = getpwent()) && ry < y + 200) {
        if (p->pw_uid != 0 && (p->pw_uid < 1000 || p->pw_uid >= 60000)) continue;
        vui_row(u, cr, x, ry, w / 2, 34, me && p->pw_uid == me->pw_uid);
        text(cr, p->pw_name, "DejaVu Sans Bold 13px", x + 18, ry + 17, 160, 1, 1, 1, 1, 0);
        text(cr, p->pw_uid == 0 ? "administrator" : p->pw_dir, "DejaVu Sans 11px", x + 180, ry + 17, w / 2 - 190, 1, 1, 1, 0.6, 0);
        ry += 36;
    }
    endpwent();

    ry += 16;
    text(cr, "Change your password", "DejaVu Sans Bold 14px", x + 8, ry, 0, 1, 1, 1, 1, 0);
    ry += 16;
    vui_entry(u, cr, 50, x + 8, ry, 240, 38, S.pw1, sizeof S.pw1, "New password", true);
    vui_entry(u, cr, 51, x + 258, ry, 240, 38, S.pw2, sizeof S.pw2, "Repeat password", true);
    if (vui_button(u, cr, x + 508, ry, 110, 38, "Change", VUI_PRIMARY)) {
        if (!S.pw1[0] || strcmp(S.pw1, S.pw2)) say(true, "The passwords are empty or do not match.");
        else if (!admin()) say(true, "Use the passwd command in the terminal to change it.");
        else {
            char line[256];
            snprintf(line, sizeof line, "%s:%s\n", me ? me->pw_name : "root", S.pw1);
            const char *const a[] = { "chpasswd", NULL };
            if (run(a, line)) say(true, "Could not change the password.");
            else say(false, "Password changed. The lock screen uses it from now on.");
            explicit_bzero(line, sizeof line);
        }
        explicit_bzero(S.pw1, sizeof S.pw1);
        explicit_bzero(S.pw2, sizeof S.pw2);
    }
    ry += 62;
    text(cr, "Add a person", "DejaVu Sans Bold 14px", x + 8, ry, 0, 1, 1, 1, 1, 0);
    ry += 16;
    vui_entry(u, cr, 52, x + 8, ry, 170, 38, S.newuser, sizeof S.newuser, "user name", false);
    vui_entry(u, cr, 53, x + 188, ry, 170, 38, S.newpw, sizeof S.newpw, "password", true);
    text(cr, "Administrator", "DejaVu Sans 12px", x + 372, ry + 19, 0, 1, 1, 1, 0.9, 0);
    vui_toggle(u, cr, x + 468, ry + 6, &S.newadmin);
    if (vui_button(u, cr, x + 536, ry, 110, 38, "Add", VUI_PRIMARY)) {
        bool valid = S.newuser[0] && islower((unsigned char)S.newuser[0]);
        for (char *c = S.newuser; *c; c++) if (!islower((unsigned char)*c) && !isdigit((unsigned char)*c) && *c != '-' && *c != '_') valid = false;
        if (!valid) say(true, "User names use small letters, digits, '-' and '_', starting with a letter.");
        else if (!S.newpw[0]) say(true, "Choose a password.");
        else if (!admin()) say(true, "Adding people needs administrator rights.");
        else {
            const char *const a1[] = { "useradd", "-m", "-G", S.newadmin ? "wheel,audio,video,input,seat" : "audio,video,input,seat",
                                       "-s", "/bin/bash", S.newuser, NULL };
            if (run(a1, NULL)) say(true, "Could not add %s (does the name exist already?).", S.newuser);
            else {
                char line[256];
                snprintf(line, sizeof line, "%s:%s\n", S.newuser, S.newpw);
                const char *const a2[] = { "chpasswd", NULL };
                run(a2, line);
                explicit_bzero(line, sizeof line);
                say(false, "%s can now log in.", S.newuser);
                S.newuser[0] = 0;
            }
        }
        explicit_bzero(S.newpw, sizeof S.newpw);
    }
}

static void page_updates(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    vui_panel(cr, x, y, w, 120, 14);
    text(cr, "Software updates", "DejaVu Sans Bold 16px", x + 24, y + 32, 0, 1, 1, 1, 1, 0);
    vui_wrap(cr, "openVana 27 gets updates through vpm, its package manager. Updating opens a terminal that shows "
             "what is installed.", x + 24, y + 52, w - 48, 3, 0.8);
    if (vui_button(u, cr, x, y + 140, 220, 42, "Update now", VUI_PRIMARY)) {
        const char *const a[] = { "foot", "-T", "Updates", "sh", "-c",
                                  "vpm update && vpm upgrade; echo; echo 'Done. Press Enter to close.'; read x", NULL };
        run_bg(a);
    }
    if (vui_button(u, cr, x + 232, y + 140, 220, 42, "Installed packages", VUI_NORMAL)) {
        const char *const a[] = { "foot", "-T", "Packages", "sh", "-c", "vpm list | less", NULL };
        run_bg(a);
    }
}

/* ---------- window ---------- */
static void nav_glyph(cairo_t *cr, int p, double x, double y) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_set_source_rgb(cr, CYAN);
    cairo_set_line_width(cr, 1.8);
    cairo_new_path(cr);
    switch (p) {
    case P_SYSTEM: cairo_rectangle(cr, 2, 3, 16, 11); cairo_move_to(cr, 6, 18); cairo_line_to(cr, 14, 18); break;
    case P_SOUND: cairo_move_to(cr, 2, 7); cairo_line_to(cr, 6, 7); cairo_line_to(cr, 11, 2); cairo_line_to(cr, 11, 18);
        cairo_line_to(cr, 6, 13); cairo_line_to(cr, 2, 13); cairo_close_path(cr); cairo_move_to(cr, 15, 6); cairo_line_to(cr, 15, 14); break;
    case P_KEYBOARD: cairo_rectangle(cr, 1, 5, 18, 11); for (int i = 0; i < 4; i++) { cairo_move_to(cr, 4 + i * 4, 9); cairo_line_to(cr, 5 + i * 4, 9); }
        cairo_move_to(cr, 6, 13); cairo_line_to(cr, 14, 13); break;
    case P_TIME: cairo_new_sub_path(cr); cairo_arc(cr, 10, 10, 8, 0, 6.3); cairo_move_to(cr, 10, 10); cairo_line_to(cr, 10, 5); cairo_move_to(cr, 10, 10); cairo_line_to(cr, 14, 12); break;
    case P_NETWORK: cairo_rectangle(cr, 7, 1, 6, 5); cairo_rectangle(cr, 1, 14, 6, 5); cairo_rectangle(cr, 13, 14, 6, 5);
        cairo_move_to(cr, 10, 6); cairo_line_to(cr, 10, 10); cairo_move_to(cr, 4, 14); cairo_line_to(cr, 4, 10); cairo_line_to(cr, 16, 10); cairo_line_to(cr, 16, 14); break;
    case P_USERS: cairo_new_sub_path(cr); cairo_arc(cr, 10, 6, 4, 0, 6.3); cairo_move_to(cr, 2, 19); cairo_curve_to(cr, 2, 11, 18, 11, 18, 19); break;
    case P_UPDATES: cairo_new_sub_path(cr); cairo_arc(cr, 10, 10, 7, -2.6, 2.2); cairo_move_to(cr, 3, 2); cairo_line_to(cr, 4, 6); cairo_line_to(cr, 8, 5); break;
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    cairo_set_source_rgba(cr, 0.10, 0.04, 0.24, 0.85);
    cairo_rectangle(cr, 0, 0, NAV_W, h);
    cairo_fill(cr);
    cairo_pattern_t *p = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(p, 0, PINK);
    cairo_pattern_add_color_stop_rgb(p, 1, CYAN);
    cairo_set_source(cr, p);
    cairo_rectangle(cr, NAV_W - 2, 0, 2, h);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
    text(cr, "Settings", "DejaVu Sans Bold Oblique 20px", 22, 32, 0, 0.93, 0.93, 1, 1, 0);
    for (int i = 0; i < P_COUNT; i++) {
        double y = 70 + i * 42;
        if (vui_row(u, cr, 8, y, NAV_W - 18, 38, S.page == (enum page)i) && S.page != (enum page)i) {
            S.page = i;
            vui_focus(u, 0);
            load_page(S.page);
            vui_redraw(u);
        }
        nav_glyph(cr, i, 24, y + 9);
        text(cr, page_names[i], "DejaVu Sans 14px", 56, y + 19, NAV_W - 70, 1, 1, 1, 0.95, 0);
    }
    double x = NAV_W + 32, y = 28, cw = w - NAV_W - 64;
    vui_heading(cr, page_names[S.page], x, y + 6);
    y += 40;
    double ch = h - y - 60;
    switch (S.page) {
    case P_SYSTEM: page_system(u, cr, x, y, cw, ch); break;
    case P_SOUND: page_sound(u, cr, x, y, cw, ch); break;
    case P_KEYBOARD: page_keyboard(u, cr, x, y, cw, ch); break;
    case P_TIME: page_time(u, cr, x, y, cw, ch); break;
    case P_NETWORK: page_network(u, cr, x, y, cw, ch); break;
    case P_USERS: page_users(u, cr, x, y, cw, ch); break;
    case P_UPDATES: page_updates(u, cr, x, y, cw, ch); break;
    default: break;
    }
    if (S.msg[0]) {
        double my = h - 46;
        vui_panel(cr, x, my, cw, 34, 10);
        text(cr, S.msg, "DejaVu Sans 12px", x + 16, my + 17, cw - 32, S.msg_err ? 1.0 : 0.3, S.msg_err ? 0.45 : 1.0,
             S.msg_err ? 0.6 : 0.65, 1, 0);
    }
}

int main(int argc, char **argv) {
    signal(SIGCHLD, SIG_DFL);
    S.page = P_NETWORK;
    if (argc > 1)
        for (int i = 0; i < P_COUNT; i++)
            if (!strcasecmp(argv[1], page_names[i]) || (argv[1][0] && !strncasecmp(argv[1], page_names[i], strlen(argv[1]))))
                S.page = i;
    load_page(S.page);
    vui *u = vui_create("vana-settings", "Settings", 960, 640);
    vui_every(u, 30000);                                   /* keep the clock on the time page fresh */
    vui_run(u, draw, NULL);
    return 0;
}
