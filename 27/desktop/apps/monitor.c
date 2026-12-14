#define _GNU_SOURCE
/* openVana 27 — System Monitor (vana-monitor): CPU, memory, disk and network at a glance, with
 * neon graphs of the last minute, and the running programs (sorted by CPU or memory) that can be ended. */
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include "vanaui.h"
#include "../vanawm/gfx.h"

#define HIST 60
#define MAXP 512

struct proc { int pid; char name[64], user[32]; double cpu; long rss_kb; unsigned long long ticks; };

static struct {
    double cpu[HIST], mem[HIST], rx[HIST], tx[HIST];   /* cpu/mem 0..1, net bytes per second */
    int n;
    unsigned long long last_total, last_idle, last_rx, last_tx;
    long mem_total, mem_used, swap_total, swap_used;
    int ncpu;
    char cpu_name[128];
    struct proc p[MAXP], prev[MAXP];
    int np, nprev;
    bool by_mem;
    int sel;                       /* pid */
    double scroll;
    char msg[160];
    long uptime;
} M;

static void push(double *a, double v) {
    if (M.n < HIST) { a[M.n] = v; return; }
    memmove(a, a + 1, (HIST - 1) * sizeof *a);
    a[HIST - 1] = v;
}
static int cmp_proc(const void *x, const void *y) {
    const struct proc *a = x, *b = y;
    if (M.by_mem) return (b->rss_kb > a->rss_kb) - (b->rss_kb < a->rss_kb);
    if (b->cpu != a->cpu) return b->cpu > a->cpu ? 1 : -1;
    return (b->rss_kb > a->rss_kb) - (b->rss_kb < a->rss_kb);
}

static void sample(void) {
    /* CPU */
    FILE *f = fopen("/proc/stat", "r");
    unsigned long long u = 0, ni = 0, sy = 0, id = 0, io = 0, irq = 0, sirq = 0, st = 0;
    if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &u, &ni, &sy, &id, &io, &irq, &sirq, &st) < 4) u = 0; fclose(f); }
    unsigned long long total = u + ni + sy + id + io + irq + sirq + st, idle = id + io;
    double cpu = 0;
    unsigned long long dtotal = total - M.last_total;
    if (M.last_total && dtotal) cpu = 1.0 - (double)(idle - M.last_idle) / dtotal;
    M.last_total = total;
    M.last_idle = idle;
    /* memory */
    long mt = 0, ma = 0, stt = 0, sf = 0;
    char line[256];
    if ((f = fopen("/proc/meminfo", "r"))) {
        while (fgets(line, sizeof line, f)) {
            sscanf(line, "MemTotal: %ld", &mt);
            sscanf(line, "MemAvailable: %ld", &ma);
            sscanf(line, "SwapTotal: %ld", &stt);
            sscanf(line, "SwapFree: %ld", &sf);
        }
        fclose(f);
    }
    M.mem_total = mt; M.mem_used = mt - ma; M.swap_total = stt; M.swap_used = stt - sf;
    /* network: all interfaces except lo */
    unsigned long long rx = 0, tx = 0;
    if ((f = fopen("/proc/net/dev", "r"))) {
        for (int i = 0; fgets(line, sizeof line, f); i++) {
            if (i < 2) continue;
            char *c = strchr(line, ':');
            if (!c) continue;
            *c = 0;
            char *nm = line;
            while (*nm == ' ') nm++;
            if (!strcmp(nm, "lo")) continue;
            unsigned long long r, t;
            if (sscanf(c + 1, "%llu %*u %*u %*u %*u %*u %*u %*u %llu", &r, &t) == 2) { rx += r; tx += t; }
        }
        fclose(f);
    }
    double drx = M.last_rx ? (double)(rx - M.last_rx) : 0, dtx = M.last_tx ? (double)(tx - M.last_tx) : 0;
    M.last_rx = rx; M.last_tx = tx;
    push(M.cpu, cpu);
    push(M.mem, mt ? (double)M.mem_used / mt : 0);
    push(M.rx, drx);
    push(M.tx, dtx);
    if (M.n < HIST) M.n++;
    if ((f = fopen("/proc/uptime", "r"))) { double up; if (fscanf(f, "%lf", &up) == 1) M.uptime = (long)up; fclose(f); }

    /* processes */
    memcpy(M.prev, M.p, sizeof(struct proc) * M.np);
    M.nprev = M.np;
    M.np = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    while (d && (e = readdir(d)) && M.np < MAXP) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char p[300], buf[1024];
        snprintf(p, sizeof p, "/proc/%s/stat", e->d_name);
        FILE *sf2 = fopen(p, "r");
        if (!sf2) continue;
        size_t n = fread(buf, 1, sizeof buf - 1, sf2);
        fclose(sf2);
        buf[n] = 0;
        char *l = strchr(buf, '('), *r = strrchr(buf, ')');
        if (!l || !r) continue;
        struct proc *pr = &M.p[M.np];
        memset(pr, 0, sizeof *pr);
        pr->pid = atoi(buf);
        snprintf(pr->name, sizeof pr->name, "%.*s", (int)(r - l - 1), l + 1);
        unsigned long long ut = 0, stm = 0;
        long rss = 0;
        /* fields after ")": state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime ... rss(24th) */
        if (sscanf(r + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
                   &ut, &stm, &rss) != 3) continue;
        if (rss == 0) continue;                              /* kernel threads */
        pr->ticks = ut + stm;
        pr->rss_kb = rss * page_kb;
        for (int k = 0; k < M.nprev; k++)
            if (M.prev[k].pid == pr->pid) {
                double dt = dtotal ? (double)dtotal / (M.ncpu ? M.ncpu : 1) : 0;
                pr->cpu = dt > 0 ? (double)(pr->ticks - M.prev[k].ticks) / dt : 0;
                break;
            }
        struct stat stt2;
        snprintf(p, sizeof p, "/proc/%s", e->d_name);
        if (stat(p, &stt2) == 0) {
            struct passwd *pw = getpwuid(stt2.st_uid);
            snprintf(pr->user, sizeof pr->user, "%s", pw ? pw->pw_name : "?");
        }
        M.np++;
    }
    if (d) closedir(d);
    qsort(M.p, M.np, sizeof M.p[0], cmp_proc);
}

static void human(double v, char *b, size_t n, bool rate) {
    const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    int i = 0;
    while (v >= 1024 && i < 4) { v /= 1024; i++; }
    snprintf(b, n, i ? "%.1f %s%s" : "%.0f %s%s", v, u[i], rate ? "/s" : "");
}

static void graph(cairo_t *cr, double x, double y, double w, double h, const double *a, const double *b, double max,
                  bool pct) {
    vui_panel(cr, x, y, w, h, 12);
    cairo_save(cr);
    cairo_rectangle(cr, x + 2, y + 2, w - 4, h - 4);
    cairo_clip(cr);
    cairo_set_source_rgba(cr, VIOLET, 0.18);                /* grid */
    cairo_set_line_width(cr, 1);
    for (int i = 1; i < 4; i++) { cairo_move_to(cr, x, y + h * i / 4); cairo_line_to(cr, x + w, y + h * i / 4); }
    for (int i = 1; i < 6; i++) { cairo_move_to(cr, x + w * i / 6, y); cairo_line_to(cr, x + w * i / 6, y + h); }
    cairo_stroke(cr);
    for (int s = 0; s < (b ? 2 : 1); s++) {
        const double *v = s ? b : a;
        if (M.n < 2) break;
        cairo_new_path(cr);
        for (int i = 0; i < M.n; i++) {
            double px = x + w - (M.n - 1 - i) * (w / (HIST - 1)), py = y + h - 4 - (h - 10) * fmin(1, v[i] / max);
            if (i == 0) cairo_move_to(cr, px, py); else cairo_line_to(cr, px, py);
        }
        cairo_path_t *line = cairo_copy_path(cr);
        cairo_line_to(cr, x + w, y + h);
        cairo_line_to(cr, x + w - (M.n - 1) * (w / (HIST - 1)), y + h);
        cairo_close_path(cr);
        cairo_pattern_t *g = cairo_pattern_create_linear(0, y, 0, y + h);
        if (s) { cairo_pattern_add_color_stop_rgba(g, 0, CYAN, 0.35); cairo_pattern_add_color_stop_rgba(g, 1, CYAN, 0.02); }
        else { cairo_pattern_add_color_stop_rgba(g, 0, PINK, 0.45); cairo_pattern_add_color_stop_rgba(g, 1, PINK, 0.02); }
        cairo_set_source(cr, g);
        cairo_fill(cr);
        cairo_pattern_destroy(g);
        cairo_new_path(cr);
        cairo_append_path(cr, line);
        cairo_path_destroy(line);
        if (s) cairo_set_source_rgb(cr, CYAN); else cairo_set_source_rgb(cr, PINK);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    (void)pct;
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    vui_heading(cr, "System Monitor", 28, 34);
    long d = M.uptime / 86400, hh = M.uptime / 3600 % 24, mm = M.uptime / 60 % 60;
    char up[96];
    if (d) snprintf(up, sizeof up, "up %ld day%s, %ld:%02ld", d, d == 1 ? "" : "s", hh, mm);
    else snprintf(up, sizeof up, "up %ld:%02ld", hh, mm);
    char info[256];
    snprintf(info, sizeof info, "%s  ·  %d cores  ·  %s", M.cpu_name, M.ncpu, up);
    text(cr, info, "DejaVu Sans 12px", 260, 34, w - 290, 1, 1, 1, 0.6, 2);

    double gw = (w - 56 - 32) / 3.0, gy = 74, gh = 130;
    char a[64], b[64], c[160];
    double cur_cpu = M.n ? M.cpu[M.n - 1] : 0;
    snprintf(c, sizeof c, "%.0f %%", cur_cpu * 100);
    text(cr, "CPU", "DejaVu Sans Bold 13px", 28, gy, 0, CYAN, 1, 0);
    text(cr, c, "DejaVu Sans Bold 13px", 28, gy, gw, 1, 1, 1, 1, 2);
    graph(cr, 28, gy + 14, gw, gh, M.cpu, NULL, 1, true);

    double mx = 28 + gw + 16;
    human(M.mem_used * 1024.0, a, sizeof a, false);
    human(M.mem_total * 1024.0, b, sizeof b, false);
    snprintf(c, sizeof c, "%s of %s", a, b);
    text(cr, "Memory", "DejaVu Sans Bold 13px", mx, gy, 0, CYAN, 1, 0);
    text(cr, c, "DejaVu Sans Bold 13px", mx, gy, gw, 1, 1, 1, 1, 2);
    graph(cr, mx, gy + 14, gw, gh, M.mem, NULL, 1, true);

    double nx = mx + gw + 16, maxr = 1024;
    for (int i = 0; i < M.n; i++) maxr = fmax(maxr, fmax(M.rx[i], M.tx[i]));
    human(M.n ? M.rx[M.n - 1] : 0, a, sizeof a, true);
    human(M.n ? M.tx[M.n - 1] : 0, b, sizeof b, true);
    snprintf(c, sizeof c, "↓ %s   ↑ %s", a, b);
    text(cr, "Network", "DejaVu Sans Bold 13px", nx, gy, 0, CYAN, 1, 0);
    text(cr, c, "DejaVu Sans Bold 12px", nx, gy, gw, 1, 1, 1, 1, 2);
    graph(cr, nx, gy + 14, gw, gh, M.rx, M.tx, maxr * 1.15, false);

    /* disk */
    double dy = gy + gh + 34;
    struct statvfs vfs;
    if (statvfs("/", &vfs) == 0) {
        double tot = (double)vfs.f_blocks * vfs.f_frsize, fr = (double)vfs.f_bavail * vfs.f_frsize;
        human(tot - fr, a, sizeof a, false);
        human(tot, b, sizeof b, false);
        snprintf(c, sizeof c, "Disk  %s of %s used", a, b);
        text(cr, c, "DejaVu Sans Bold 12px", 28, dy, 0, 1, 1, 1, 0.9, 0);
        vui_progress(cr, 250, dy - 6, w - 278 - (M.swap_total ? 260 : 0), 12, tot > 0 ? (tot - fr) / tot : 0);
    }
    if (M.swap_total) {
        human(M.swap_used * 1024.0, a, sizeof a, false);
        snprintf(c, sizeof c, "Swap %s used", a);
        text(cr, c, "DejaVu Sans 12px", w - 260, dy, 232, 1, 1, 1, 0.7, 2);
    }

    /* processes */
    double py = dy + 28, rh = 28;
    text(cr, "Running programs", "DejaVu Sans Bold 14px", 28, py + 12, 0, 1, 1, 1, 1, 0);
    if (vui_button(u, cr, w - 28 - 300, py, 96, 28, "By CPU", M.by_mem ? VUI_NORMAL : VUI_PRIMARY)) { M.by_mem = false; qsort(M.p, M.np, sizeof M.p[0], cmp_proc); }
    if (vui_button(u, cr, w - 28 - 196, py, 96, 28, "By memory", M.by_mem ? VUI_PRIMARY : VUI_NORMAL)) { M.by_mem = true; qsort(M.p, M.np, sizeof M.p[0], cmp_proc); }
    bool sel_ok = false;
    for (int i = 0; i < M.np; i++) if (M.p[i].pid == M.sel) sel_ok = true;
    if (vui_button(u, cr, w - 28 - 92, py, 92, 28, "End", sel_ok ? VUI_DANGER : VUI_NORMAL) && sel_ok) {
        if (kill(M.sel, SIGTERM) == 0) snprintf(M.msg, sizeof M.msg, "Asked program %d to end.", M.sel);
        else snprintf(M.msg, sizeof M.msg, "Could not end program %d (it belongs to another user?).", M.sel);
        M.sel = 0;
    }
    double ly = py + 40, lh = h - ly - (M.msg[0] ? 40 : 12);
    text(cr, "Name", "DejaVu Sans Bold 11px", 40, ly + 6, 0, CYAN, 0.9, 0);
    text(cr, "User", "DejaVu Sans Bold 11px", w - 380, ly + 6, 0, CYAN, 0.9, 0);
    text(cr, "CPU", "DejaVu Sans Bold 11px", w - 250, ly + 6, 80, CYAN, 0.9, 2);
    text(cr, "Memory", "DejaVu Sans Bold 11px", w - 150, ly + 6, 110, CYAN, 0.9, 2);
    ly += 16;
    lh -= 16;
    int rows = (int)(lh / rh);
    M.scroll -= vui_wheel(u, 28, ly, w - 56, lh) / rh;
    if (M.scroll > M.np - rows) M.scroll = M.np - rows;
    if (M.scroll < 0) M.scroll = 0;
    for (int r = 0; r < rows && (int)M.scroll + r < M.np; r++) {
        struct proc *p = &M.p[(int)M.scroll + r];
        double ry = ly + r * rh;
        if (vui_row(u, cr, 28, ry, w - 56, rh - 2, p->pid == M.sel)) M.sel = p->pid;
        char pid[16];
        snprintf(pid, sizeof pid, "%d", p->pid);
        text(cr, p->name, "DejaVu Sans 12px", 40, ry + rh / 2 - 1, w - 520, 1, 1, 1, 0.95, 0);
        text(cr, pid, "DejaVu Sans 11px", w - 470, ry + rh / 2 - 1, 70, 1, 1, 1, 0.45, 2);
        text(cr, p->user, "DejaVu Sans 12px", w - 380, ry + rh / 2 - 1, 120, 1, 1, 1, 0.75, 0);
        snprintf(c, sizeof c, "%.1f %%", p->cpu * 100);
        text(cr, c, "DejaVu Sans 12px", w - 250, ry + rh / 2 - 1, 80, 1, 1, 1, 0.85, 2);
        human(p->rss_kb * 1024.0, a, sizeof a, false);
        text(cr, a, "DejaVu Sans 12px", w - 150, ry + rh / 2 - 1, 110, 1, 1, 1, 0.85, 2);
    }
    if (M.msg[0]) text(cr, M.msg, "DejaVu Sans 12px", 28, h - 20, w - 56, PINK, 1, 0);
}

static void frame(vui *u, cairo_t *cr, int w, int h, void *data) {
    static struct timespec last;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if ((now.tv_sec - last.tv_sec) * 1000 + (now.tv_nsec - last.tv_nsec) / 1000000 >= 950) { sample(); last = now; }
    draw(u, cr, w, h, data);
}

int main(void) {
    signal(SIGCHLD, SIG_DFL);
    M.ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
    FILE *f = fopen("/proc/cpuinfo", "r");
    char line[256];
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "model name", 10)) {
            char *c = strchr(line, ':');
            if (c) { snprintf(M.cpu_name, sizeof M.cpu_name, "%s", c + 2); M.cpu_name[strcspn(M.cpu_name, "\n")] = 0; }
            break;
        }
    if (f) fclose(f);
    if (!M.cpu_name[0]) snprintf(M.cpu_name, sizeof M.cpu_name, "CPU");
    sample();
    vui *u = vui_create("vana-monitor", "System Monitor", 960, 660);
    vui_every(u, 1000);
    vui_run(u, frame, NULL);
    return 0;
}
