#define _GNU_SOURCE
/* openVana 27 — Settings (vana-settings).
 * Pages: System (about + computer name), Sound, Keyboard, Date & time, Network, Users, Software Update.
 * Changes to the system (/etc) need administrator rights: in the live system the desktop runs
 * as root; otherwise "Unlock" asks for the password once and the changes run through sudo
 * (members of the wheel group). Wi-Fi goes through iwd (busctl to list, iwctl to connect). */
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <math.h>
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
enum page { P_NETWORK, P_BLUETOOTH, P_SOUND, P_APPEARANCE, P_PRINTERS, P_UPDATES, P_KEYBOARD, P_TIME, P_USERS, P_SYSTEM,
           P_COUNT };
static const char *page_names[P_COUNT] = { "Network", "Bluetooth", "Sound", "Appearance", "Printers", "Software Update", "Keyboard",
                                           "Date & time", "Users", "System" };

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
    /* administrator rights through sudo (not root) */
    bool unlocked, unlocking;
    char adminpw[128];
    /* Wi-Fi (iwd) */
    bool have_iwd;
    char wdev[32];
    struct { char path[128], name[64], type[16]; int dbm; bool connected, known; } nets[32];
    int nnets, wsel;
    char wpass[128];
    /* Bluetooth (bluetoothctl) */
    bool have_bt, bt_on;
    struct { char mac[18], name[64]; bool paired, connected; } bt[32];
    int nbt, btsel;
    time_t bt_scan_until, bt_last;
    /* printers (CUPS) */
    bool have_cups;
    struct { char name[64], state[96]; bool def; } pr[16];
    int npr, prsel;
    char praddr[128], prname[64];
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
static bool is_root(void) { return geteuid() == 0; }
static bool admin(void) { return is_root() || S.unlocked; }
#define LOCKED_MSG "Click \"Unlock\" at the top right first."
/* run a command with administrator rights: directly as root, otherwise through sudo with the
   password from the Unlock prompt (sudo reads it from the first line of stdin) */
static int prun(const char *const argv[], const char *input) {
    if (is_root()) return run(argv, input);
    const char *a[24] = { "sudo", "-S", "-p", "", "--" };
    int n = 5;
    for (int i = 0; argv[i] && n < 23; i++) a[n++] = argv[i];
    a[n] = NULL;
    size_t len = strlen(S.adminpw) + (input ? strlen(input) : 0) + 2;
    char *in = malloc(len);
    if (!in) return 1;
    snprintf(in, len, "%s\n%s", S.adminpw, input ? input : "");
    int r = run(a, in);
    explicit_bzero(in, len);
    free(in);
    return r;
}
/* run a command and keep its output (stdout) */
static bool capture(const char *const argv[], char *out, size_t n) {
    int fd[2];
    if (pipe(fd)) return false;
    pid_t p = fork();
    if (p == 0) {
        dup2(fd[1], 1); close(fd[0]); close(fd[1]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) dup2(devnull, 2);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    close(fd[1]);
    size_t got = 0;
    ssize_t r;
    while (got + 1 < n && (r = read(fd[0], out + got, n - 1 - got)) > 0) got += r;
    out[got] = 0;
    close(fd[0]);
    int st = 1;
    if (p > 0) waitpid(p, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

/* ---------- Wi-Fi through iwd ---------- */
static bool iwd_prop(const char *path, const char *iface, const char *prop, char *out, size_t n) {
    char full[64], buf[512];
    snprintf(full, sizeof full, "net.connman.iwd.%s", iface);
    const char *const a[] = { "busctl", "get-property", "net.connman.iwd", path, full, prop, NULL };
    if (!capture(a, buf, sizeof buf)) return false;
    buf[strcspn(buf, "\n")] = 0;
    char *v = strchr(buf, ' ');                           /* 's "name"', 'b true', 'o "/path"' */
    if (!v) return false;
    v++;
    if (*v == '"') { v++; size_t l = strlen(v); if (l && v[l - 1] == '"') v[l - 1] = 0; }
    snprintf(out, n, "%s", v);
    return true;
}
static void load_wifi(void) {
    S.have_iwd = false;
    S.nnets = 0;
    static char buf[65536];
    const char *const t[] = { "busctl", "tree", "--list", "net.connman.iwd", NULL };
    if (!capture(t, buf, sizeof buf)) return;
    char station[128] = "";
    for (char *l = strtok(buf, "\n"); l; l = strtok(NULL, "\n")) {
        int a, b, len = 0;
        char tmp[32];
        if (sscanf(l, "/net/connman/iwd/%d/%d%n", &a, &b, &len) == 2 && l[len] == 0 &&
            iwd_prop(l, "Station", "State", tmp, sizeof tmp)) {
            snprintf(station, sizeof station, "%s", l);
            break;
        }
    }
    S.have_iwd = true;
    if (!station[0] || !iwd_prop(station, "Device", "Name", S.wdev, sizeof S.wdev)) { S.wdev[0] = 0; return; }
    const char *const g[] = { "busctl", "call", "net.connman.iwd", station, "net.connman.iwd.Station", "GetOrderedNetworks", NULL };
    if (!capture(g, buf, sizeof buf)) return;
    char *q = strchr(buf, ' ');                           /* a(on) N "path" dbm*100 "path" ... */
    if (q) q = strchr(q + 1, ' ');
    while (q && S.nnets < 32) {
        char *p1 = strchr(q, '"'); if (!p1) break;
        char *p2 = strchr(p1 + 1, '"'); if (!p2) break;
        *p2 = 0;
        int i = S.nnets;
        snprintf(S.nets[i].path, sizeof S.nets[i].path, "%s", p1 + 1);
        S.nets[i].dbm = atoi(p2 + 1) / 100;
        q = strchr(p2 + 2, ' ');
        char v[128];
        if (!iwd_prop(S.nets[i].path, "Network", "Name", S.nets[i].name, sizeof S.nets[i].name)) continue;
        if (!iwd_prop(S.nets[i].path, "Network", "Type", S.nets[i].type, sizeof S.nets[i].type)) S.nets[i].type[0] = 0;
        S.nets[i].connected = iwd_prop(S.nets[i].path, "Network", "Connected", v, sizeof v) && !strcmp(v, "true");
        S.nets[i].known = iwd_prop(S.nets[i].path, "Network", "KnownNetwork", v, sizeof v) && strcmp(v, "/");
        S.nnets++;
    }
}

/* ---------- loading ---------- */
static void load_system(void) {
    if (!read_line("/etc/os-release", "PRETTY_NAME=", S.os, sizeof S.os)) snprintf(S.os, sizeof S.os, "openVana 27");
    struct utsname u;
    uname(&u);
    char vkv[16], vkl[32];                                   /* VanaKernel describes itself in /sys/kernel/vanakernel */
    if (read_line("/sys/kernel/vanakernel/version", NULL, vkv, sizeof vkv) && read_line("/sys/kernel/vanakernel/linux", NULL, vkl, sizeof vkl))
        snprintf(S.kernel, sizeof S.kernel, "VanaKernel %s (Linux %s)", vkv, vkl);
    else snprintf(S.kernel, sizeof S.kernel, "%s %s", u.sysname, u.release);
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

/* ---------- Bluetooth ---------- */
static bool capture(const char *const argv[], char *out, size_t n);
static void load_bt(void) {
    static char buf[8192];
    const char *const show[] = { "bluetoothctl", "--timeout", "2", "show", NULL };
    S.have_bt = access("/usr/bin/bluetoothctl", X_OK) == 0 && capture(show, buf, sizeof buf) && strstr(buf, "Controller");
    S.bt_on = S.have_bt && strstr(buf, "Powered: yes");
    S.nbt = 0;
    if (!S.have_bt) return;
    const char *const all[] = { "bluetoothctl", "devices", NULL }, *const paired[] = { "bluetoothctl", "devices", "Paired", NULL },
                      *const conn[] = { "bluetoothctl", "devices", "Connected", NULL };
    static char pb[4096], cb[4096];
    capture(paired, pb, sizeof pb);
    capture(conn, cb, sizeof cb);
    capture(all, buf, sizeof buf);
    for (char *l = strtok(buf, "\n"); l && S.nbt < 32; l = strtok(NULL, "\n")) {
        char mac[18], name[64] = "";
        if (sscanf(l, "Device %17s %63[^\n]", mac, name) < 1) continue;
        snprintf(S.bt[S.nbt].mac, sizeof S.bt[0].mac, "%s", mac);
        snprintf(S.bt[S.nbt].name, sizeof S.bt[0].name, "%s", name[0] ? name : mac);
        S.bt[S.nbt].paired = strstr(pb, mac) != NULL;
        S.bt[S.nbt].connected = strstr(cb, mac) != NULL;
        S.nbt++;
    }
    /* paired and connected first */
    for (int i = 0; i < S.nbt; i++)
        for (int j = i + 1; j < S.nbt; j++)
            if (S.bt[j].connected * 2 + S.bt[j].paired > S.bt[i].connected * 2 + S.bt[i].paired) {
                __typeof__(S.bt[0]) t = S.bt[i]; S.bt[i] = S.bt[j]; S.bt[j] = t;
            }
    S.bt_last = time(NULL);
}

/* ---------- printers ---------- */
static void load_printers(void) {
    static char buf[8192], def[256];
    S.have_cups = access("/usr/bin/lpstat", X_OK) == 0;
    S.npr = 0;
    if (!S.have_cups) return;
    const char *const d[] = { "lpstat", "-d", NULL }, *const p[] = { "lpstat", "-p", NULL };
    def[0] = 0;
    capture(d, def, sizeof def);                            /* "system default destination: NAME" */
    char *dn = strstr(def, ": ");
    dn = dn ? dn + 2 : NULL;
    if (dn) dn[strcspn(dn, "\n")] = 0;
    if (!capture(p, buf, sizeof buf)) buf[0] = 0;
    for (char *l = strtok(buf, "\n"); l && S.npr < 16; l = strtok(NULL, "\n")) {
        char name[64];
        if (sscanf(l, "printer %63s", name) != 1) continue;
        snprintf(S.pr[S.npr].name, sizeof S.pr[0].name, "%s", name);
        const char *st = strstr(l, " is idle") ? "Ready" : strstr(l, "printing") ? "Printing…" : strstr(l, "disabled") ? "Paused" : "";
        snprintf(S.pr[S.npr].state, sizeof S.pr[0].state, "%s", st);
        S.pr[S.npr].def = dn && !strcmp(dn, name);
        S.npr++;
    }
}

/* Software Update state (the page is further down) */
enum { UPD_IDLE, UPD_CHECKING, UPD_LIST, UPD_CURRENT, UPD_ERROR, UPD_RUNNING, UPD_DONE, UPD_FAILED };
#define MAXUPD 256
static struct {
    int state;
    struct { char name[64], from[48], to[48], desc[160]; long size; bool added; } it[MAXUPD];
    int n;
    char index[72], err[256], phase[160], kept[4][200];
    int nkept;
    long download, need, avail;
    bool restart, asking, got_ok;
    time_t checked;
    double frac, scroll;
    pid_t pid;
    int fd;
    char buf[4096];
    size_t blen;
} U = { .fd = -1 };

static void load_page(enum page p) {
    S.msg[0] = 0;
    if (p == P_SYSTEM) load_system();
    if (p == P_SOUND) load_sound();
    if (p == P_KEYBOARD) load_keyboard();
    if (p == P_TIME) load_time();
    if (p == P_NETWORK) { S.wsel = -1; load_wifi(); }
    if (p == P_BLUETOOTH) { S.btsel = -1; load_bt(); }
    if (p == P_PRINTERS) { S.prsel = -1; load_printers(); }
    if (p == P_UPDATES) {
        load_system();
        if ((U.state == UPD_CURRENT || U.state == UPD_LIST || U.state == UPD_ERROR || U.state == UPD_FAILED) &&
            !U.pid && time(NULL) - U.checked > 300) U.state = UPD_IDLE;      /* check again when it was a while ago */
    }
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
        else if (!admin()) say(true, LOCKED_MSG);
        else {
            const char *const a[] = { "hostnamectl", "set-hostname", S.hostbuf, NULL };
            if (prun(a, NULL)) {
                char line[80];
                snprintf(line, sizeof line, "%s\n", S.hostbuf);
                const char *const w[] = { "tee", "/etc/hostname", NULL };
                const char *const h[] = { "hostname", S.hostbuf, NULL };
                if (!prun(w, line)) prun(h, NULL);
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
            if (!admin()) say(true, LOCKED_MSG);
            else {
                char conf[128];
                snprintf(conf, sizeof conf, "KEYMAP=%s\nXKBLAYOUT=%s\n", layouts[i].keymap, layouts[i].xkb);
                const char *const w[] = { "tee", "/etc/vconsole.conf", NULL };
                if (prun(w, conf) == 0) {
                    S.layout = i;
                    const char *const a[] = { "loadkeys", layouts[i].keymap, NULL };
                    prun(a, NULL);
                    say(false, "%s is set. The desktop uses it from the next login (log out and in again).", layouts[i].label);
                } else say(true, "Could not write /etc/vconsole.conf.");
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
        if (!admin()) say(true, LOCKED_MSG);
        else {
            const char *const a[] = { "timedatectl", "set-ntp", ntp ? "true" : "false", NULL };
            if (prun(a, NULL) == 0) S.ntp = ntp; else say(true, "Could not change automatic time.");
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
            if (!admin()) say(true, LOCKED_MSG);
            else {
                const char *const a[] = { "timedatectl", "set-timezone", S.zones[i], NULL };
                if (prun(a, NULL)) {
                    char target[128];
                    snprintf(target, sizeof target, "/usr/share/zoneinfo/%s", S.zones[i]);
                    const char *const l[] = { "ln", "-sf", target, "/etc/localtime", NULL };
                    prun(l, NULL);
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
        if (!i->ifa_name || !strcmp(i->ifa_name, "lo") || !strncmp(i->ifa_name, "ifb", 3) || !strncmp(i->ifa_name, "dummy", 5) || !strncmp(i->ifa_name, "veth", 4) || !strncmp(i->ifa_name, "docker", 6) ||
            !strncmp(i->ifa_name, "sit", 3) || !strncmp(i->ifa_name, "hwsim", 5) || !strncmp(i->ifa_name, "tun", 3) ||
            !strncmp(i->ifa_name, "wl", 2)) continue;           /* Wi-Fi has its own list below */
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
        vui_panel(cr, x, ry, w, 62, 10);
        text(cr, wifi ? "Wi-Fi" : "Wired network", "DejaVu Sans Bold 14px", x + 24, ry + 20, 0, 1, 1, 1, 1, 0);
        text(cr, i->ifa_name, "DejaVu Sans 11px", x + 170, ry + 21, 0, 1, 1, 1, 0.5, 0);
        cairo_arc(cr, x + w - 120, ry + 20, 6, 0, 6.3);
        if (up) cairo_set_source_rgb(cr, 0.3, 1, 0.6); else cairo_set_source_rgba(cr, 1, 1, 1, 0.3);
        cairo_fill(cr);
        text(cr, up ? "Connected" : "Not connected", "DejaVu Sans 12px", x + w - 106, ry + 20, 100, 1, 1, 1, 0.9, 0);
        text(cr, addrs[0] ? addrs : "No address", "DejaVu Sans 12px", x + 24, ry + 44, w - 48, CYAN, 0.9, 0);
        ry += 72;
    }
    if (ifa) freeifaddrs(ifa);
    if (!ns && !S.wdev[0]) text(cr, "No network adapter found.", "DejaVu Sans Oblique 13px", x + 8, ry + 10, 0, 1, 1, 1, 0.7, 0);
    ry += 6;
    if (!S.have_iwd || !S.wdev[0]) {
        vui_wrap(cr, S.have_iwd ? "Wired networks connect automatically. No Wi-Fi adapter was found."
                                : "Wired networks connect automatically. The Wi-Fi service (iwd) is not running.",
                 x + 8, ry, w - 16, 2, 0.6);
        return;
    }
    text(cr, "Wi-Fi networks", "DejaVu Sans Bold 14px", x + 8, ry + 12, 0, 1, 1, 1, 1, 0);
    if (vui_button(u, cr, x + w - 120, ry - 4, 120, 32, "Scan", VUI_NORMAL)) {
        const char *const a[] = { "iwctl", "station", S.wdev, "scan", NULL };
        run(a, NULL);
        usleep(3000000);                                  /* a scan takes a few seconds */
        load_wifi();
        S.wsel = -1;
    }
    ry += 38;
    double lh = y + h - ry, rh = 40;
    if (!S.nnets) text(cr, "No networks found yet. Click Scan.", "DejaVu Sans Oblique 13px", x + 8, ry + 12, 0, 1, 1, 1, 0.7, 0);
    for (int k = 0; k < S.nnets && ry + rh <= y + h; k++) {
        bool sel = S.wsel == k;
        double rhk = sel && !S.nets[k].connected ? rh + 50 : rh;
        if (vui_row(u, cr, x, ry, w, rh - 4, sel || S.nets[k].connected)) {
            S.wsel = sel ? -1 : k;
            S.wpass[0] = 0;
            vui_focus(u, 0);
        }
        /* signal: four bars */
        int bars = S.nets[k].dbm >= -55 ? 4 : S.nets[k].dbm >= -67 ? 3 : S.nets[k].dbm >= -78 ? 2 : 1;
        for (int b = 0; b < 4; b++) {
            cairo_rectangle(cr, x + 16 + b * 5, ry + 24 - b * 4, 3, 4 + b * 4);
            if (b < bars) cairo_set_source_rgb(cr, CYAN); else cairo_set_source_rgba(cr, 1, 1, 1, 0.2);
            cairo_fill(cr);
        }
        text(cr, S.nets[k].name, "DejaVu Sans Bold 13px", x + 48, ry + 18, w - 300, 1, 1, 1, 1, 0);
        const char *sec = !strcmp(S.nets[k].type, "open") ? "Open" : !strcmp(S.nets[k].type, "8021x") ? "Enterprise" : "Secured";
        char info[64];
        snprintf(info, sizeof info, "%s%s", S.nets[k].connected ? "Connected · " : S.nets[k].known ? "Saved · " : "", sec);
        text(cr, info, "DejaVu Sans 12px", x + w - 230, ry + 18, 220, S.nets[k].connected ? 0.3 : 1, 1, S.nets[k].connected ? 0.6 : 1, 0.8, 0);
        if (sel) {
            double by = ry + rh;
            bool go = false;
            if (S.nets[k].connected) {
                if (vui_button(u, cr, x + w - 150, ry + 2, 140, 32, "Disconnect", VUI_NORMAL)) {
                    const char *const a[] = { "iwctl", "station", S.wdev, "disconnect", NULL };
                    if (run(a, NULL)) say(true, "Could not disconnect."); else say(false, "Disconnected from %s.", S.nets[k].name);
                    load_wifi();
                    S.wsel = -1;
                }
            } else if (!strcmp(S.nets[k].type, "psk") && !S.nets[k].known) {
                go = vui_entry(u, cr, 60, x + 48, by, w - 220, 38, S.wpass, sizeof S.wpass, "Wi-Fi password", true);
                go |= vui_button(u, cr, x + w - 160, by, 160, 38, "Connect", VUI_PRIMARY);
            } else {
                go = vui_button(u, cr, x + 48, by, 160, 38, "Connect", VUI_PRIMARY);
            }
            if (go && !strcmp(S.nets[k].type, "8021x")) say(true, "Enterprise networks are not supported here yet.");
            else if (go) {
                char name[64];
                snprintf(name, sizeof name, "%s", S.nets[k].name);
                const char *const a[] = { "iwctl", "--dont-ask", "--passphrase", S.wpass, "station", S.wdev, "connect", name, NULL };
                const char *const b[] = { "iwctl", "--dont-ask", "station", S.wdev, "connect", name, NULL };
                int r = run(S.wpass[0] ? a : b, NULL);
                explicit_bzero(S.wpass, sizeof S.wpass);
                if (r) say(true, "Could not connect to %s. Is the password right?", name);
                else say(false, "Connected to %s.", name);
                load_wifi();
                S.wsel = -1;
            }
        }
        ry += rhk;
    }
    (void)lh;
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
        else if (!admin()) say(true, LOCKED_MSG " (Or use the passwd command in a terminal.)");
        else {
            char line[256];
            snprintf(line, sizeof line, "%s:%s\n", me ? me->pw_name : "root", S.pw1);
            const char *const a[] = { "chpasswd", NULL };
            if (prun(a, line)) say(true, "Could not change the password.");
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
        else if (!admin()) say(true, LOCKED_MSG);
        else {
            const char *const a1[] = { "useradd", "-m", "-G", S.newadmin ? "wheel,audio,video,input,seat" : "audio,video,input,seat",
                                       "-s", "/bin/bash", S.newuser, NULL };
            if (prun(a1, NULL)) say(true, "Could not add %s (does the name exist already?).", S.newuser);
            else {
                char line[256];
                snprintf(line, sizeof line, "%s:%s\n", S.newuser, S.newpw);
                const char *const a2[] = { "chpasswd", NULL };
                prun(a2, line);
                explicit_bzero(line, sizeof line);
                say(false, "%s can now log in.", S.newuser);
                S.newuser[0] = 0;
            }
        }
        explicit_bzero(S.newpw, sizeof S.newpw);
    }
    /* automatic login: vana-login skips the login screen for this person after boot */
    ry += 62;
    text(cr, "Login", "DejaVu Sans Bold 14px", x + 8, ry, 0, 1, 1, 1, 1, 0);
    ry += 16;
    char cur[64] = "";
    FILE *f = fopen("/etc/openvana/autologin", "r");
    if (f) { if (fgets(cur, sizeof cur, f)) cur[strcspn(cur, "\r\n ")] = 0; fclose(f); }
    bool on = me && !strcmp(cur, me->pw_name), was = on;
    vui_toggle(u, cr, x + 8, ry + 6, &on);
    text(cr, "Log in automatically (skip the login screen after the computer starts)", "DejaVu Sans 13px",
         x + 70, ry + 19, w - 80, 1, 1, 1, 0.9, 0);
    if (on != was && me) {
        if (!admin()) say(true, LOCKED_MSG);
        else if (on) {
            char line[80];
            snprintf(line, sizeof line, "%s\n", me->pw_name);
            const char *const a0[] = { "mkdir", "-p", "/etc/openvana", NULL };
            const char *const a[] = { "tee", "/etc/openvana/autologin", NULL };
            prun(a0, NULL);
            if (prun(a, line)) say(true, "Could not turn on automatic login.");
            else say(false, "%s is logged in automatically after the computer starts.", me->pw_name);
        } else {
            const char *const a[] = { "rm", "-f", "/etc/openvana/autologin", NULL };
            if (prun(a, NULL)) say(true, "Could not turn off automatic login.");
            else say(false, "The login screen asks for your password after the computer starts.");
        }
    }
}

/* ---------- appearance: colour theme, wallpaper, automatic lock ---------- */
static void cfg_path(char *out, size_t n, const char *name) {
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.config/openvana/%s", home ? home : "/root", name);
}
static void cfg_read(const char *name, char *out, size_t n) {
    char p[512];
    cfg_path(p, sizeof p, name);
    out[0] = 0;
    FILE *f = fopen(p, "r");
    if (f) { if (fgets(out, n, f)) out[strcspn(out, "\r\n")] = 0; fclose(f); }
}
static void cfg_write(const char *name, const char *val) {
    char p[512];
    const char *home = getenv("HOME");
    snprintf(p, sizeof p, "%s/.config", home ? home : "/root");
    mkdir(p, 0755);
    strncat(p, "/openvana", sizeof p - strlen(p) - 1);
    mkdir(p, 0755);
    cfg_path(p, sizeof p, name);
    FILE *f = fopen(p, "w");
    if (f) { fprintf(f, "%s\n", val); fclose(f); }
}
static void tell_desktop(void) {                       /* vanawm draws everything again */
    const char *const a[] = { "pkill", "-USR1", "-x", "vanawm", NULL };
    run(a, NULL);
}
static int find_pictures(char (*out)[512], int max) {
    const char *home = getenv("HOME");
    char dirs[3][512];
    snprintf(dirs[0], 512, "/usr/share/backgrounds/openvana");
    snprintf(dirs[1], 512, "%s/Pictures", home ? home : "/root");
    snprintf(dirs[2], 512, "%s/Pictures/Screenshots", home ? home : "/root");
    int n = 0;
    for (int d = 0; d < 3; d++) {
        DIR *dir = opendir(dirs[d]);
        struct dirent *e;
        while (dir && (e = readdir(dir)) && n < max) {
            const char *x = strrchr(e->d_name, '.');
            if (e->d_name[0] == '.' || !x || !strcasestr(".png.jpg.jpeg.webp.bmp.", x)) continue;
            if (x[1] == 0) continue;
            snprintf(out[n++], 512, "%s/%s", dirs[d], e->d_name);
        }
        if (dir) closedir(dir);
    }
    return n;
}
static void page_appearance(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    text(cr, "Colours", "DejaVu Sans Bold 14px", x + 8, y + 10, 0, 1, 1, 1, 1, 0);
    int cur = vana_theme_load();
    double sw = (w - 8 - 3 * 12) / 4.0;
    for (int i = 0; i < VANA_THEMES; i++) {
        double sx = x + 8 + i * (sw + 12), sy = y + 28;
        double keep[5][3];
        memcpy(keep, vana_theme, sizeof keep);
        vana_theme_set(i);                                  /* preview in that theme's colours */
        slant(cr, sx, sy, sw, 72, 12);
        cairo_pattern_t *g = cairo_pattern_create_linear(sx, sy, sx, sy + 72);
        cairo_pattern_add_color_stop_rgb(g, 0, NIGHT);
        cairo_pattern_add_color_stop_rgb(g, 0.6, VIOLET);
        cairo_pattern_add_color_stop_rgb(g, 1, PINK);
        cairo_set_source(cr, g);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(g);
        if (i == cur) cairo_set_source_rgb(cr, 1, 1, 1);
        else cairo_set_source_rgba(cr, CYAN, 0.6);
        cairo_set_line_width(cr, i == cur ? 3 : 1.5);
        cairo_stroke(cr);
        cairo_arc(cr, sx + sw / 2, sy + 44, 16, M_PI, 2 * M_PI);       /* little sun */
        cairo_set_source_rgb(cr, SUN);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, CYAN);
        cairo_rectangle(cr, sx + 6, sy + 46, sw - 12, 2);
        cairo_fill(cr);
        memcpy(vana_theme, keep, sizeof keep);
        text(cr, vana_theme_names[i], i == cur ? "DejaVu Sans Bold 13px" : "DejaVu Sans 13px", sx, sy + 88, sw, 1, 1, 1,
             0.95, 1);
        if (vui_clicked(u, sx, sy, sw, 96) && i != cur) {
            cfg_write("theme", vana_theme_names[i]);
            vana_theme_set(i);
            tell_desktop();
            say(false, "Colour theme: %s. Apps you open from now on use it too.", vana_theme_names[i]);
            vui_redraw(u);
        }
    }

    double wy = y + 144;
    text(cr, "Wallpaper", "DejaVu Sans Bold 14px", x + 8, wy, 0, 1, 1, 1, 1, 0);
    char curwp[512];
    cfg_read("wallpaper", curwp, sizeof curwp);
    static char pics[40][512];
    int np = find_pictures(pics, 40);
    double ly = wy + 16, rh = 32, lh = h - (ly - y) - 70;
    int rows = (int)(lh / rh);
    static double scroll;
    scroll -= vui_wheel(u, x, ly, w, lh) / rh;
    if (scroll > np + 1 - rows) scroll = np + 1 - rows;
    if (scroll < 0) scroll = 0;
    for (int r = 0; r < rows && (int)scroll + r <= np; r++) {
        int i = (int)scroll + r - 1;                      /* -1 = the built-in picture */
        double ry = ly + r * rh;
        bool sel = i < 0 ? !curwp[0] : !strcmp(curwp, pics[i]);
        if (vui_row(u, cr, x, ry, w, rh - 2, sel) && !sel) {
            cfg_write("wallpaper", i < 0 ? "" : pics[i]);
            tell_desktop();
            say(false, i < 0 ? "Wallpaper: the openVana sunset (it follows the colour theme)." : "Wallpaper changed.");
        }
        const char *label = i < 0 ? "openVana sunset (follows the colour theme)" : strrchr(pics[i], '/') + 1;
        text(cr, label, sel ? "DejaVu Sans Bold 13px" : "DejaVu Sans 13px", x + 16, ry + rh / 2 - 1, w - 260, 1, 1, 1, 0.95, 0);
        if (i >= 0) {
            char where[64];
            snprintf(where, sizeof where, "%s", strstr(pics[i], "/Screenshots/") ? "Screenshots" :
                     strstr(pics[i], "/backgrounds/") ? "openVana" : "Pictures");
            text(cr, where, "DejaVu Sans 11px", x + w - 220, ry + rh / 2 - 1, 200, 1, 1, 1, 0.55, 2);
        }
    }
    if (np == 0) text(cr, "Put pictures in your Pictures folder to use them as wallpaper.", "DejaVu Sans Oblique 12px",
                      x + 16, ly + rh + 14, w - 32, 1, 1, 1, 0.6, 0);

    /* automatic lock */
    double ky = y + h - 40;
    text(cr, "Lock the screen after", "DejaVu Sans Bold 13px", x + 8, ky + 17, 200, 1, 1, 1, 1, 0);
    char cur_l[16];
    cfg_read("idle-lock", cur_l, sizeof cur_l);
    int mins = cur_l[0] ? atoi(cur_l) : 10;
    static const int opts[] = { 5, 10, 30, 0 };
    static const char *names[] = { "5 min", "10 min", "30 min", "Never" };
    for (int i = 0; i < 4; i++) {
        if (vui_button(u, cr, x + 200 + i * 104, ky, 96, 34, names[i], mins == opts[i] ? VUI_PRIMARY : VUI_NORMAL)) {
            char b[8];
            snprintf(b, sizeof b, "%d", opts[i]);
            cfg_write("idle-lock", b);
            say(false, opts[i] ? "The screen locks after %s without input." : "The screen does not lock by itself.", names[i]);
        }
    }
}

/* ---------- Software Update ----------
 * Like on a phone: opening the page checks for updates by itself (no password needed), the list
 * shows every package that changes (installed version -> new version), and one button installs
 * them all. The work is done by "vpm check --tsv" and "vpm upgrade"; vpm never touches home
 * folders, keeps configuration files the user changed (the new one goes next to it as .vpmnew)
 * and only deletes files that a package itself installed. */

static void fmt_size(long b, char *out, size_t n) {
    if (b < 1000000) snprintf(out, n, "%ld kB", (b + 999) / 1000);
    else if (b < 1000000000) snprintf(out, n, "%.1f MB", b / 1e6);
    else snprintf(out, n, "%.2f GB", b / 1e9);
}
static int split_tabs(char *line, char **f, int max) {
    int n = 0;
    f[n++] = line;
    for (char *c = line; *c && n < max; c++)
        if (*c == '\t') { *c = 0; f[n++] = c + 1; }
    return n;
}
static void upd_line(char *l) {
    char *f[8];
    if (U.state == UPD_CHECKING) {
        int n = split_tabs(l, f, 8);
        if (!strcmp(f[0], "ok") && n >= 6) {
            snprintf(U.index, sizeof U.index, "%s", f[1]);
            U.download = atol(f[2]); U.need = atol(f[3]); U.avail = atol(f[4]); U.restart = f[5][0] == '1';
            U.got_ok = true;
        } else if ((!strcmp(f[0], "update") || !strcmp(f[0], "new")) && n >= 6 && U.n < MAXUPD) {
            typeof(&U.it[0]) k = &U.it[U.n++];
            snprintf(k->name, sizeof k->name, "%s", f[1]);
            snprintf(k->from, sizeof k->from, "%s", f[2]);
            snprintf(k->to, sizeof k->to, "%s", f[3]);
            k->size = atol(f[4]);
            snprintf(k->desc, sizeof k->desc, "%s", f[5]);
            k->added = !strcmp(f[0], "new");
        } else if (!strcmp(f[0], "error") && n >= 2) snprintf(U.err, sizeof U.err, "%s", f[1]);
        else if (!strncmp(l, "vpm: ", 5)) snprintf(U.err, sizeof U.err, "%s", l + 5);
        return;
    }
    int i, n;                                              /* the upgrade */
    char name[64];
    if (sscanf(l, "@download %d/%d %63s", &i, &n, name) == 3 && n > 0) {
        U.frac = 0.5 * (i - 1) / n;
        snprintf(U.phase, sizeof U.phase, "Downloading %s (%d of %d)…", name, i, n);
    } else if (sscanf(l, "@install %d/%d %63s", &i, &n, name) == 3 && n > 0) {
        U.frac = 0.5 + 0.5 * (i - 1) / n;
        snprintf(U.phase, sizeof U.phase, "Installing %s (%d of %d)…", name, i, n);
    } else if (!strncmp(l, "kept your changed ", 18) || !strncmp(l, "saved your own ", 15)) {
        if (U.nkept < 4) snprintf(U.kept[U.nkept++], sizeof U.kept[0], "%s", l);
    } else if (!strncmp(l, "vpm: ", 5)) snprintf(U.err, sizeof U.err, "%s", l + 5);
    else if (!strncmp(l, "sudo: ", 6)) snprintf(U.err, sizeof U.err, "%s", l + 6);
}
static void upd_read(vui *u, int fd, void *data) {
    size_t used = U.blen < sizeof U.buf - 1 ? U.blen : 0;   /* an endless line: drop it */
    ssize_t r = read(fd, U.buf + used, sizeof U.buf - 1 - used);
    if (r > 0) {
        U.blen = used + (size_t)r;
        U.buf[U.blen] = 0;
        char *s = U.buf, *nl;
        while ((nl = strchr(s, '\n'))) { *nl = 0; upd_line(s); s = nl + 1; }
        U.blen = strlen(s);
        memmove(U.buf, s, U.blen + 1);
        vui_redraw(u);
        return;
    }
    if (r < 0 && errno == EINTR) return;
    close(fd);
    U.fd = -1;
    vui_watch_fd(u, -1, NULL, NULL);
    vui_every(u, 30000);
    int st = 0;
    waitpid(U.pid, &st, 0);
    U.pid = 0;
    int code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    if (U.state == UPD_CHECKING) {
        U.checked = time(NULL);
        if (code == 0 && U.got_ok) U.state = U.n ? UPD_LIST : UPD_CURRENT;
        else {
            if (code == 127) snprintf(U.err, sizeof U.err, "vpm, the package manager, is missing.");
            else if (!U.err[0]) snprintf(U.err, sizeof U.err, "vpm stopped with an error (%d).", code);
            U.state = UPD_ERROR;
        }
    } else if (code == 0) { U.state = UPD_DONE; U.frac = 1; }
    else {
        if (!U.err[0]) snprintf(U.err, sizeof U.err, "vpm stopped with an error (%d).", code);
        U.state = UPD_FAILED;
    }
    vui_redraw(u);
}
/* start vpm in the background (through sudo with the Unlock password when not root); it gets its
   own session, so it finishes its work even when Settings is closed */
static void upd_spawn(vui *u, const char *const args[], bool privileged) {
    const char *a[16];
    int n = 0;
    bool sudo = privileged && !is_root();
    if (sudo) { a[n++] = "sudo"; a[n++] = "-S"; a[n++] = "-p"; a[n++] = ""; a[n++] = "--"; }
    a[n++] = getenv("VANA_VPM") ? getenv("VANA_VPM") : "vpm";
    for (int i = 0; args[i] && n < 15; i++) a[n++] = args[i];
    a[n] = NULL;
    int out[2], in[2];
    if (pipe(out)) return;
    if (pipe(in)) { close(out[0]); close(out[1]); return; }
    U.blen = 0;
    U.err[0] = 0;
    pid_t p = fork();
    if (p == 0) {
        setsid();
        dup2(in[0], 0); dup2(out[1], 1); dup2(out[1], 2);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        setenv("LANG", "C", 1);
        execvp(a[0], (char *const *)a);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (sudo && p > 0) dprintf(in[1], "%s\n", S.adminpw);
    close(in[1]);
    if (p < 0) { close(out[0]); return; }
    U.pid = p;
    U.fd = out[0];
    vui_watch_fd(u, U.fd, upd_read, NULL);
    vui_every(u, 60);                                      /* the spinner and the progress bar move */
}
static void upd_check(vui *u) {
    if (U.pid) return;
    U.state = UPD_CHECKING;
    U.n = 0; U.nkept = 0; U.got_ok = false; U.scroll = 0; U.asking = false;
    const char *const a[] = { "check", "--tsv", NULL };
    upd_spawn(u, a, false);
}
static void upd_install(vui *u) {
    if (U.pid) return;
    U.state = UPD_RUNNING;
    U.frac = 0; U.nkept = 0; U.asking = false;
    snprintf(U.phase, sizeof U.phase, "Getting ready…");
    /* --expect: install exactly what was shown, or nothing (when the list changed meanwhile) */
    const char *const a[] = { "upgrade", "--refresh", "--expect", U.index, "--progress", NULL };
    upd_spawn(u, a, true);
}
static bool upd_on_close(vui *u, void *data) {
    if (U.state != UPD_RUNNING) return true;
    S.page = P_UPDATES;
    say(true, "Please wait until the update is finished.");
    vui_redraw(u);
    return false;
}

static void spinner(cairo_t *cr, double cx, double cy, double r) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double a = fmod(ts.tv_sec + ts.tv_nsec / 1e9, 1.0) * 6.2832;
    cairo_new_path(cr);
    cairo_set_line_width(cr, 3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_source_rgba(cr, CYAN, 0.9);
    cairo_arc(cr, cx, cy, r, a, a + 4.2);
    cairo_stroke(cr);
}
static void check_badge(cairo_t *cr, double cx, double cy, double r) {
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, 0, 6.2832);
    cairo_set_source_rgba(cr, 0.25, 0.84, 0.55, 0.95);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_line_width(cr, r * 0.22);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, cx - r * 0.45, cy + r * 0.02);
    cairo_line_to(cr, cx - r * 0.12, cy + r * 0.35);
    cairo_line_to(cr, cx + r * 0.48, cy - r * 0.32);
    cairo_stroke(cr);
}
static int upd_keys(void) {
    int nk = 0;
    DIR *kd = opendir("/etc/vpm/keys");
    struct dirent *e;
    while (kd && (e = readdir(kd)))
        if (strstr(e->d_name, ".pem")) nk++;
    if (kd) closedir(kd);
    return nk;
}

static void page_updates(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    if (U.state == UPD_IDLE) upd_check(u);                 /* check as soon as the page opens */
    char s1[200], s2[64];

    /* the system and its state */
    vui_panel(cr, x, y, w, 96, 14);
    draw_27(cr, x + 50, y + 48, 46);
    text(cr, S.os, "DejaVu Sans Bold 16px", x + 96, y + 30, w - 260, 1, 1, 1, 1, 0);
    text(cr, S.kernel, "DejaVu Sans 12px", x + 96, y + 52, w - 260, 1, 1, 1, 0.65, 0);
    struct tm tm;
    localtime_r(&U.checked, &tm);
    strftime(s2, sizeof s2, "%H:%M", &tm);
    switch (U.state) {
    case UPD_CHECKING: snprintf(s1, sizeof s1, "Checking for updates…"); break;
    case UPD_LIST: snprintf(s1, sizeof s1, "%d update%s available", U.n, U.n == 1 ? "" : "s"); break;
    case UPD_CURRENT: snprintf(s1, sizeof s1, "Up to date · checked at %s", s2); break;
    case UPD_RUNNING: snprintf(s1, sizeof s1, "Updating…"); break;
    case UPD_DONE: snprintf(s1, sizeof s1, "Updated"); break;
    case UPD_ERROR: snprintf(s1, sizeof s1, "Could not check for updates"); break;
    case UPD_FAILED: snprintf(s1, sizeof s1, "The update did not finish"); break;
    default: s1[0] = 0;
    }
    bool bad = U.state == UPD_ERROR || U.state == UPD_FAILED;
    text(cr, s1, "DejaVu Sans Bold 12px", x + 96, y + 74, w - 260, bad ? 1 : 0.3, bad ? 0.45 : 0.85, bad ? 0.6 : 1, 1, 0);
    if (U.state == UPD_CHECKING || U.state == UPD_RUNNING) spinner(cr, x + w - 40, y + 48, 12);
    else if (vui_button(u, cr, x + w - 160, y + 31, 140, 34, "Check again", VUI_NORMAL)) upd_check(u);

    double ly = y + 112, bottom = y + h - 44;
    if (U.state == UPD_LIST || U.state == UPD_RUNNING) {
        long total = 0;
        for (int i = 0; i < U.n; i++) total += U.it[i].size;
        if (U.state == UPD_LIST) {
            fmt_size(U.download ? U.download : total, s2, sizeof s2);
            snprintf(s1, sizeof s1, "%d update%s · %s to download", U.n, U.n == 1 ? "" : "s", s2);
            text(cr, s1, "DejaVu Sans Bold 14px", x + 4, ly + 12, w - (U.asking ? 345 : 230), 1, 1, 1, 1, 0);
            bool full = U.avail > 0 && U.need > U.avail;
            if (full) {
                char a[32], b[32];
                fmt_size(U.need, a, sizeof a);
                fmt_size(U.avail, b, sizeof b);
                snprintf(s1, sizeof s1, "Not enough free space: the update needs about %s, %s is free.", a, b);
                text(cr, s1, "DejaVu Sans 12px", x + 4, ly + 36, w - 230, 1, 0.45, 0.6, 1, 0);
            } else
                text(cr, U.restart && !U.asking ? "Your files and changed settings are kept. Restart afterwards."
                                                : "Your files and changed settings are kept.",
                     "DejaVu Sans 12px", x + 4, ly + 36, w - (U.asking ? 345 : 230), 0.3, 1, 0.65, 0.95, 0);
            if (!U.asking) {
                if (vui_button(u, cr, x + w - 200, ly, 200, 44, "Update Now", full ? VUI_NORMAL : VUI_PRIMARY) && !full) {
                    if (admin()) upd_install(u);
                    else { U.asking = true; vui_focus(u, 81); }
                }
            } else {                                       /* the password, right where the button was */
                bool go = vui_entry(u, cr, 81, x + w - 330, ly + 4, 210, 36, S.adminpw, sizeof S.adminpw, "Your password", true);
                go |= vui_button(u, cr, x + w - 110, ly + 4, 110, 36, "Update", VUI_PRIMARY);
                if (vui_key(u, XKB_KEY_Escape)) { U.asking = false; explicit_bzero(S.adminpw, sizeof S.adminpw); }
                else if (go && S.adminpw[0]) {
                    char in[140];
                    snprintf(in, sizeof in, "%s\n", S.adminpw);
                    const char *const v[] = { "sudo", "-S", "-k", "-p", "", "-v", NULL };
                    int r = run(v, in);
                    explicit_bzero(in, sizeof in);
                    if (r == 0) { S.unlocked = true; S.msg[0] = 0; upd_install(u); }
                    else { explicit_bzero(S.adminpw, sizeof S.adminpw); say(true, "Wrong password, or your account is not an administrator."); }
                }
                text(cr, "To install updates, type your password.", "DejaVu Sans 11px", x + w - 330, ly + 52, 330, 1, 1, 1, 0.6, 0);
            }
        } else {
            text(cr, U.phase, "DejaVu Sans Bold 14px", x + 4, ly + 12, w - 8, 1, 1, 1, 1, 0);
            vui_progress(cr, x + 4, ly + 28, w - 8, 10, U.frac);
            text(cr, "Your files are not touched. Please keep the computer on until it is done.", "DejaVu Sans 12px",
                 x + 4, ly + 54, w - 8, 1, 1, 1, 0.65, 0);
        }

        /* what changes */
        double ry0 = ly + 72, rh = 52, lh = bottom - ry0;
        int rows = (int)(lh / rh);
        U.scroll -= vui_wheel(u, x, ry0, w, lh) / rh;
        if (U.scroll > U.n - rows) U.scroll = U.n - rows;
        if (U.scroll < 0) U.scroll = 0;
        double dim = U.state == UPD_RUNNING ? 0.6 : 1;
        for (int r = 0; r < rows && (int)U.scroll + r < U.n; r++) {
            typeof(&U.it[0]) k = &U.it[(int)U.scroll + r];
            double ry = ry0 + r * rh, cy = ry + (rh - 6) / 2;
            vui_panel(cr, x, ry, w, rh - 6, 8);
            unsigned hsh = 0;
            for (const char *c = k->name; *c; c++) hsh = hsh * 31 + (unsigned char)*c;
            cairo_new_path(cr);
            cairo_arc(cr, x + 30, cy, 15, 0, 6.2832);
            switch (hsh % 3) { case 0: cairo_set_source_rgba(cr, PINK, 0.85 * dim); break;
                               case 1: cairo_set_source_rgba(cr, CYAN, 0.85 * dim); break;
                               default: cairo_set_source_rgba(cr, VIOLET, 0.95 * dim); }
            cairo_fill(cr);
            char L[2] = { (char)toupper((unsigned char)k->name[0]), 0 };
            text(cr, L, "DejaVu Sans Bold 14px", x + 15, cy, 30, 1, 1, 1, dim, 1);
            text(cr, k->name, "DejaVu Sans Bold 13px", x + 58, cy - 9, w - 290, 1, 1, 1, dim, 0);
            text(cr, k->desc[0] ? k->desc : "-", "DejaVu Sans 12px", x + 58, cy + 10, w - 290, 1, 1, 1, 0.6 * dim, 0);
            if (k->added) snprintf(s1, sizeof s1, "new: %s", k->to);
            else snprintf(s1, sizeof s1, "%s → %s", k->from, k->to);
            text(cr, s1, "DejaVu Sans 12px", x + w - 236, cy - 8, 220, CYAN, 0.95 * dim, 2);
            fmt_size(k->size, s2, sizeof s2);
            text(cr, s2, "DejaVu Sans 11px", x + w - 236, cy + 10, 220, 1, 1, 1, 0.5 * dim, 2);
        }
        if (U.n > rows) {
            snprintf(s1, sizeof s1, "%d–%d of %d (scroll for more)", (int)U.scroll + 1, (int)U.scroll + rows, U.n);
            text(cr, s1, "DejaVu Sans 11px", x, bottom + 4, w, 1, 1, 1, 0.5, 2);
        }
    } else if (U.state == UPD_CURRENT || U.state == UPD_DONE) {
        double cx = x + w / 2, cy = ly + 64;
        check_badge(cr, cx, cy, 30);
        text(cr, U.state == UPD_DONE ? "Update complete" : "openVana is up to date", "DejaVu Sans Bold 17px",
             x, cy + 54, w, 1, 1, 1, 1, 1);
        if (U.state == UPD_DONE) {
            snprintf(s1, sizeof s1, "%d package%s updated. Your files were not changed.", U.n, U.n == 1 ? "" : "s");
            text(cr, s1, "DejaVu Sans 13px", x, cy + 80, w, 1, 1, 1, 0.75, 1);
            for (int i = 0; i < U.nkept; i++) {
                U.kept[i][0] = (char)toupper((unsigned char)U.kept[i][0]);
                text(cr, U.kept[i], "DejaVu Sans 11px", x, cy + 104 + i * 18, w, 0.3, 1, 0.65, 0.9, 1);
            }
            if (U.restart) {
                double by = cy + 112 + U.nkept * 18;
                text(cr, "Restart the computer to finish the update.", "DejaVu Sans 12px", x, by, w, 1, 1, 1, 0.75, 1);
                if (vui_button(u, cr, cx - 170, by + 18, 160, 38, "Restart now", VUI_PRIMARY)) {
                    const char *const a[] = { "systemctl", "reboot", NULL };
                    run_bg(a);
                }
                if (vui_button(u, cr, cx + 10, by + 18, 160, 38, "Later", VUI_NORMAL)) U.restart = false;
            }
        } else
            text(cr, "Updates are checked every time you open this page.", "DejaVu Sans 12px", x, cy + 80, w, 1, 1, 1, 0.6, 1);
    } else if (bad) {
        vui_panel(cr, x, ly, w, 150, 12);
        text(cr, U.state == UPD_ERROR ? "Unable to check for updates" : "The update did not finish", "DejaVu Sans Bold 14px",
             x + 20, ly + 26, w - 40, 1, 0.45, 0.6, 1, 0);
        vui_wrap(cr, U.err[0] ? U.err : "Unknown error.", x + 20, ly + 44, w - 40, 2, 0.85);
        if (U.state == UPD_FAILED)
            vui_wrap(cr, U.frac < 0.5 ? "Nothing was changed. Your files are safe."
                                      : "Your files are safe. The packages updated so far work; try again to finish.",
                     x + 20, ly + 84, w - 40, 2, 0.7);
        if (vui_button(u, cr, x + 20, ly + 104, 140, 34, "Try again", VUI_PRIMARY)) upd_check(u);
    }

    /* signing keys + the package list */
    int nk = upd_keys();
    snprintf(s1, sizeof s1, nk ? "\xe2\x9c\x93  Updates are signed (%d trusted key%s)" : "No trusted signing keys: updates are refused",
             nk, nk == 1 ? "" : "s");
    text(cr, s1, "DejaVu Sans 12px", x, y + h - 14, w - 200, nk ? 0.25 : 1, nk ? 0.84 : 0.4, nk ? 1 : 0.5, 0.9, 0);
    if (vui_button(u, cr, x + w - 180, y + h - 32, 180, 34, "Installed packages", VUI_NORMAL)) {
        const char *const a[] = { "foot", "-T", "Packages", "sh", "-c", "vpm list | less", NULL };
        run_bg(a);
    }
}


static void page_bluetooth(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    if (!S.have_bt) {
        vui_wrap(cr, access("/usr/bin/bluetoothctl", X_OK) ? "Bluetooth is not installed. Install the \"bluez\" package in Software."
                                                           : "No Bluetooth adapter was found (or the Bluetooth service is not running).",
                 x + 8, y + 10, w - 16, 3, 0.7);
        return;
    }
    vui_panel(cr, x, y, w, 64, 10);
    text(cr, "Bluetooth", "DejaVu Sans Bold 15px", x + 24, y + 32, 0, 1, 1, 1, 1, 0);
    text(cr, S.bt_on ? "On — other devices can find this computer while this page is open" : "Off", "DejaVu Sans 12px",
         x + 130, y + 33, w - 240, 1, 1, 1, 0.6, 0);
    bool on = S.bt_on;
    if (vui_toggle(u, cr, x + w - 80, y + 20, &on)) {
        const char *const a[] = { "bluetoothctl", "power", on ? "on" : "off", NULL };
        run(a, NULL);
        load_bt();
    }
    if (!S.bt_on) return;
    double ry = y + 84;
    time_t now = time(NULL);
    bool scanning = now < S.bt_scan_until;
    if (scanning && now - S.bt_last >= 2) load_bt();
    if (!scanning && S.bt_scan_until && now - S.bt_scan_until < 3) { load_bt(); S.bt_scan_until = 0; vui_every(u, 30000); }
    text(cr, "Devices", "DejaVu Sans Bold 14px", x + 8, ry + 12, 0, 1, 1, 1, 1, 0);
    if (vui_button(u, cr, x + w - 160, ry - 4, 160, 32, scanning ? "Searching…" : "Search for devices", scanning ? VUI_NORMAL : VUI_PRIMARY) && !scanning) {
        const char *const a[] = { "bluetoothctl", "--timeout", "15", "scan", "on", NULL };
        run_bg(a);
        S.bt_scan_until = now + 15;
        vui_every(u, 1000);
    }
    ry += 40;
    if (!S.nbt) {
        vui_wrap(cr, scanning ? "Looking for devices nearby… Make sure your device is in pairing mode."
                              : "No devices yet. Put your headphones, mouse or keyboard in pairing mode and click \"Search for devices\".",
                 x + 8, ry, w - 16, 2, 0.65);
        return;
    }
    int rows = (int)((h - (ry - y) - 50) / 50);
    for (int i = 0; i < S.nbt && i < rows; i++) {
        double r = ry + i * 50;
        if (vui_row(u, cr, x, r, w, 46, S.btsel == i)) S.btsel = i;
        text(cr, S.bt[i].name, "DejaVu Sans Bold 13px", x + 20, r + 15, w - 360, 1, 1, 1, 1, 0);
        text(cr, S.bt[i].connected ? "Connected" : S.bt[i].paired ? "Paired" : S.bt[i].mac, "DejaVu Sans 11px", x + 20, r + 33,
             w - 360, S.bt[i].connected ? 0.3 : 1, 1, S.bt[i].connected ? 0.6 : 1, S.bt[i].connected ? 1 : 0.5, 0);
        const char *mac = S.bt[i].mac;
        if (S.bt[i].connected) {
            if (vui_button(u, cr, x + w - 150, r + 7, 140, 32, "Disconnect", VUI_NORMAL)) {
                const char *const a[] = { "bluetoothctl", "disconnect", mac, NULL };
                run(a, NULL);
                load_bt();
            }
        } else if (S.bt[i].paired) {
            if (vui_button(u, cr, x + w - 300, r + 7, 140, 32, "Connect", VUI_PRIMARY)) {
                const char *const a[] = { "bluetoothctl", "--timeout", "15", "connect", mac, NULL };
                int r = run(a, NULL);
                say(r != 0, r == 0 ? "Connected." : "Could not connect. Is the device switched on?");
                load_bt();
            }
            if (vui_button(u, cr, x + w - 150, r + 7, 140, 32, "Forget", VUI_DANGER)) {
                const char *const a[] = { "bluetoothctl", "remove", mac, NULL };
                run(a, NULL);
                say(false, "The device was forgotten.");
                load_bt();
            }
        } else if (vui_button(u, cr, x + w - 150, r + 7, 140, 32, "Pair", VUI_PRIMARY)) {
            const char *const p[] = { "bluetoothctl", "--timeout", "20", "pair", mac, NULL };
            const char *const t[] = { "bluetoothctl", "trust", mac, NULL };
            const char *const c[] = { "bluetoothctl", "--timeout", "15", "connect", mac, NULL };
            run(p, NULL);
            run(t, NULL);
            run(c, NULL);
            load_bt();
            bool ok = false;
            for (int k = 0; k < S.nbt; k++) if (!strcmp(S.bt[k].mac, mac)) ok = S.bt[k].paired;
            say(!ok, ok ? "Paired." : "Pairing did not work. Put the device in pairing mode and try again.");
        }
    }
}

static void page_printers(vui *u, cairo_t *cr, double x, double y, double w, double h) {
    if (!S.have_cups) {
        vui_wrap(cr, "Printing is not installed. Install the \"cups\" package in Software.", x + 8, y + 10, w - 16, 2, 0.7);
        return;
    }
    double ry = y;
    if (!S.npr) {
        vui_wrap(cr, "No printers yet. Most network printers (IPP Everywhere / AirPrint, nearly every printer made "
                     "since 2015) work without drivers: type the printer's address below.", x + 8, ry, w - 16, 3, 0.7);
        ry += 70;
    }
    for (int i = 0; i < S.npr; i++) {
        if (vui_row(u, cr, x, ry, w, 54, S.prsel == i)) S.prsel = i;
        text(cr, S.pr[i].name, "DejaVu Sans Bold 14px", x + 20, ry + 17, w - 480, 1, 1, 1, 1, 0);
        char st[128];
        snprintf(st, sizeof st, "%s%s", S.pr[i].state, S.pr[i].def ? (S.pr[i].state[0] ? "  ·  Default" : "Default") : "");
        text(cr, st, "DejaVu Sans 11px", x + 20, ry + 38, w - 480, CYAN, 0.85, 0);
        const char *name = S.pr[i].name;
        if (vui_button(u, cr, x + w - 450, ry + 11, 140, 32, "Test page", VUI_PRIMARY)) {
            const char *const a[] = { "lp", "-d", name, "/usr/share/cups/data/testprint", NULL };
            int r = run(a, NULL);
            say(r != 0, r == 0 ? "The test page was sent." : "Could not send the test page.");
        }
        if (!S.pr[i].def && vui_button(u, cr, x + w - 300, ry + 11, 140, 32, "Make default", VUI_NORMAL)) {
            const char *const a[] = { "lpadmin", "-d", name, NULL };
            if (!admin()) say(true, LOCKED_MSG);
            else { prun(a, NULL); load_printers(); }
        }
        if (vui_button(u, cr, x + w - 150, ry + 11, 140, 32, "Remove", VUI_DANGER)) {
            const char *const a[] = { "lpadmin", "-x", name, NULL };
            if (!admin()) say(true, LOCKED_MSG);
            else { prun(a, NULL); load_printers(); say(false, "The printer was removed."); }
        }
        ry += 60;
    }
    ry += 14;
    vui_panel(cr, x, ry, w, 132, 12);
    text(cr, "Add a network printer", "DejaVu Sans Bold 14px", x + 20, ry + 24, 0, 1, 1, 1, 1, 0);
    text(cr, "Address (IP or name)", "DejaVu Sans 12px", x + 20, ry + 60, 0, 1, 1, 1, 0.7, 0);
    vui_entry(u, cr, 80, x + 180, ry + 44, w - 380, 32, S.praddr, sizeof S.praddr, "192.168.1.50", false);
    text(cr, "Name", "DejaVu Sans 12px", x + 20, ry + 100, 0, 1, 1, 1, 0.7, 0);
    vui_entry(u, cr, 81, x + 180, ry + 84, w - 380, 32, S.prname, sizeof S.prname, "Office", false);
    if (vui_button(u, cr, x + w - 180, ry + 64, 160, 36, "Add printer", VUI_PRIMARY)) {
        char name[64] = "", uri[256];
        size_t nl = 0;
        for (const char *c = S.prname[0] ? S.prname : S.praddr; *c && nl < sizeof name - 1; c++)
            name[nl++] = isalnum((unsigned char)*c) || *c == '-' || *c == '_' ? *c : '_';
        name[nl] = 0;
        if (strstr(S.praddr, "://")) snprintf(uri, sizeof uri, "%s", S.praddr);
        else snprintf(uri, sizeof uri, "ipp://%s/ipp/print", S.praddr);
        if (!S.praddr[0]) say(true, "Type the printer's address first.");
        else if (!admin()) say(true, LOCKED_MSG);
        else {
            const char *const a[] = { "lpadmin", "-p", name, "-E", "-v", uri, "-m", "everywhere", NULL };
            if (prun(a, NULL) == 0) {
                if (!S.npr) { const char *const d[] = { "lpadmin", "-d", name, NULL }; prun(d, NULL); }
                say(false, "Added %s.", name);
                S.praddr[0] = S.prname[0] = 0;
            } else say(true, "The printer did not answer at %s. Check the address and that it is switched on.", S.praddr);
            load_printers();
        }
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
    case P_BLUETOOTH: cairo_move_to(cr, 5, 6); cairo_line_to(cr, 15, 14); cairo_line_to(cr, 10, 18); cairo_line_to(cr, 10, 2);
        cairo_line_to(cr, 15, 6); cairo_line_to(cr, 5, 14); break;
    case P_PRINTERS: cairo_rectangle(cr, 5, 1, 10, 5); cairo_rectangle(cr, 1, 6, 18, 8); cairo_rectangle(cr, 5, 11, 10, 7); break;
    case P_APPEARANCE: cairo_new_sub_path(cr); cairo_arc(cr, 10, 10, 8, 0, 6.3); cairo_new_sub_path(cr); cairo_arc(cr, 7, 8, 1.6, 0, 6.3);
        cairo_new_sub_path(cr); cairo_arc(cr, 12, 6, 1.6, 0, 6.3); cairo_new_sub_path(cr); cairo_arc(cr, 14, 11, 1.6, 0, 6.3); break;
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
    /* Unlock: pages that change the system ask for the administrator password once */
    bool needs_admin = S.page == P_PRINTERS || S.page == P_SYSTEM || S.page == P_KEYBOARD || S.page == P_TIME || S.page == P_USERS;
    if (needs_admin && !is_root()) {
        if (S.unlocked) text(cr, "Unlocked", "DejaVu Sans Bold 12px", x + cw - 90, y + 6, 90, 0.3, 1, 0.6, 1, 0);
        else if (!S.unlocking) {
            if (vui_button(u, cr, x + cw - 120, y - 12, 120, 34, "Unlock", VUI_PRIMARY)) { S.unlocking = true; vui_focus(u, 70); }
        } else {
            bool go = vui_entry(u, cr, 70, x + cw - 380, y - 12, 250, 34, S.adminpw, sizeof S.adminpw, "Your password", true);
            go |= vui_button(u, cr, x + cw - 120, y - 12, 120, 34, "OK", VUI_PRIMARY);
            if (vui_key(u, XKB_KEY_Escape)) { S.unlocking = false; explicit_bzero(S.adminpw, sizeof S.adminpw); }
            else if (go) {
                char in[140];
                snprintf(in, sizeof in, "%s\n", S.adminpw);
                const char *const v[] = { "sudo", "-S", "-k", "-p", "", "-v", NULL };   /* -k: really check it */
                int r = run(v, in);
                explicit_bzero(in, sizeof in);
                if (r == 0) { S.unlocked = true; S.unlocking = false; say(false, "Unlocked. You can change system settings now."); }
                else { explicit_bzero(S.adminpw, sizeof S.adminpw); say(true, "Wrong password, or your account is not an administrator."); }
            }
        }
    }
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
    case P_APPEARANCE: page_appearance(u, cr, x, y, cw, ch); break;
    case P_BLUETOOTH: page_bluetooth(u, cr, x, y, cw, ch); break;
    case P_PRINTERS: page_printers(u, cr, x, y, cw, ch); break;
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
    if (argc > 1 && !strncasecmp(argv[1], "update", 6)) S.page = P_UPDATES;
    load_page(S.page);
    vui *u = vui_create("vana-settings", "Settings", 960, 640);
    vui_every(u, 30000);                                   /* keep the clock on the time page fresh */
    vui_on_close(u, upd_on_close);                         /* not in the middle of an update */
    vui_run(u, draw, NULL);
    explicit_bzero(S.adminpw, sizeof S.adminpw);
    return 0;
}
