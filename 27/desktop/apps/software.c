#define _GNU_SOURCE
/* openVana 27 — Software (vana-software): browse the package index of vpm, search it, and install,
 * update or remove programs. The work is done by "vpm" (through sudo when not root), its output is
 * shown live at the bottom. */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "vanaui.h"
#include "../vanawm/gfx.h"

#define MAXP 2000

struct pkg { char name[64], ver[48], inst[48], desc[200]; bool sys; };
static struct pkg P[MAXP];
static int np, sel = -1, tab;              /* tab: 0 all, 1 installed, 2 updates */
static char search[128], pw[128], log_[4096], status[200];
static double scroll;
static pid_t job;
static int jobfd = -1;
static char pending[3][128];               /* action waiting for the password: verb, package */
static bool asking, has_index;

/* the index and the installed list, as "name\tversion\tinstalled\tdescription" lines, by python */
static const char *LIST_PY =
    "import json,os\n"
    "db='/var/lib/vpm'\n"
    "idx={}\n"
    "try:\n"
    "  idx={p['name']:p for p in json.load(open(db+'/index.json'))['packages']}\n"
    "except Exception: print('#noindex')\n"
    "inst={}\n"
    "d=db+'/installed'\n"
    "for n in (os.listdir(d) if os.path.isdir(d) else []):\n"
    "  try: inst[n]=json.load(open(d+'/'+n+'/info.json'))\n"
    "  except Exception: pass\n"
    "need={d for i in inst.values() for d in i.get('depends',[])}|{'vanawm','vana-apps','vpm','linux-firmware','sudo'}\n"
    "for n in sorted(set(idx)|set(inst)):\n"
    "  p=idx.get(n) or inst[n]\n"
    "  t=lambda s:str(s).replace('\\t',' ').replace('\\n',' ')\n"
    "  print(t(n),t(p.get('version','')),t(inst[n]['version']) if n in inst else '',t(p.get('description','')),int(n in need),sep='\\t')\n";

static void load(void) {
    int fd[2];
    if (pipe(fd)) return;
    pid_t p = fork();
    if (p == 0) {
        dup2(fd[1], 1); close(fd[0]); close(fd[1]);
        execlp("python3", "python3", "-c", LIST_PY, (char *)NULL);
        _exit(127);
    }
    close(fd[1]);
    FILE *f = fdopen(fd[0], "r");
    char line[1024];
    np = 0;
    has_index = true;
    while (f && fgets(line, sizeof line, f) && np < MAXP) {
        line[strcspn(line, "\n")] = 0;
        if (!strcmp(line, "#noindex")) { has_index = false; continue; }
        char *c[5] = { line };
        for (int i = 1; i < 5; i++) { c[i] = c[i - 1] ? strchr(c[i - 1], '\t') : NULL; if (c[i]) *c[i]++ = 0; }
        if (!c[4]) continue;
        struct pkg *k = &P[np++];
        snprintf(k->name, sizeof k->name, "%s", c[0]);
        snprintf(k->ver, sizeof k->ver, "%s", c[1]);
        snprintf(k->inst, sizeof k->inst, "%s", c[2]);
        snprintf(k->desc, sizeof k->desc, "%s", c[3]);
        k->sys = c[4][0] == '1';
    }
    if (f) fclose(f);
    waitpid(p, NULL, 0);
}

static bool newer(const struct pkg *k) { return k->inst[0] && strcmp(k->inst, k->ver); }

static void job_out(vui *u, int fd, void *data) {
    char b[512];
    ssize_t r = read(fd, b, sizeof b - 1);
    if (r > 0) {
        b[r] = 0;
        size_t l = strlen(log_);
        if (l + r >= sizeof log_) { memmove(log_, log_ + l / 2, l - l / 2 + 1); l = strlen(log_); }
        memcpy(log_ + l, b, r + 1);
        vui_redraw(u);
        return;
    }
    close(fd);
    jobfd = -1;
    vui_watch_fd(u, -1, NULL, NULL);
    int st = 0;
    waitpid(job, &st, 0);
    job = 0;
    bool ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (!ok && strstr(log_, "incorrect password")) { pw[0] = 0; snprintf(status, sizeof status, "Wrong password."); }
    else snprintf(status, sizeof status, ok ? "Done: %s %s." : "%s %s failed, see the messages below.", pending[0], pending[1]);
    load();
}

/* start "vpm VERB [PKG]" in the background */
static void run_vpm(vui *u, const char *verb, const char *pkg) {
    if (job) return;
    snprintf(pending[0], sizeof pending[0], "%s", verb);
    snprintf(pending[1], sizeof pending[1], "%s", pkg ? pkg : "");
    if (geteuid() != 0 && !pw[0]) { asking = true; vui_focus(u, 2); return; }
    int out[2], in[2];
    if (pipe(out) || pipe(in)) return;
    log_[0] = 0;
    job = fork();
    if (job == 0) {
        dup2(in[0], 0); dup2(out[1], 1); dup2(out[1], 2);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        setenv("LANG", "C", 1);
        if (geteuid() == 0) execlp("vpm", "vpm", verb, pkg, (char *)NULL);
        else execlp("sudo", "sudo", "-S", "-p", "", "--", "vpm", verb, pkg, (char *)NULL);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (geteuid() != 0) { dprintf(in[1], "%s\n", pw); }
    close(in[1]);
    jobfd = out[0];
    vui_watch_fd(u, jobfd, job_out, NULL);
    snprintf(status, sizeof status, "Working: %s %s…", verb, pkg ? pkg : "");
}

static bool visible(const struct pkg *k) {
    if (tab == 1 && !k->inst[0]) return false;
    if (tab == 2 && !newer(k)) return false;
    return !search[0] || strcasestr(k->name, search) || strcasestr(k->desc, search);
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    vui_heading(cr, "Software", 28, 38);
    int nupd = 0, ninst = 0;
    for (int i = 0; i < np; i++) { nupd += newer(&P[i]); ninst += P[i].inst[0] != 0; }

    const char *tabs[] = { "All", "Installed", "Updates" };
    for (int i = 0; i < 3; i++) {
        char lb[48];
        if (i == 2 && nupd) snprintf(lb, sizeof lb, "Updates (%d)", nupd);
        else snprintf(lb, sizeof lb, "%s", tabs[i]);
        if (vui_button(u, cr, 200 + i * 128, 22, 120, 32, lb, tab == i ? VUI_PRIMARY : VUI_NORMAL)) { tab = i; scroll = 0; }
    }
    vui_entry(u, cr, 1, w - 28 - 260, 22, 260, 32, search, sizeof search, "Search programs", false);

    double ly = 72, logh = (log_[0] || job) ? 120 : 0, by = h - 52 - logh;
    double rh = 58, lh = by - ly - 8, lw = w - 56;
    int idx[MAXP], nv = 0;
    for (int i = 0; i < np; i++) if (visible(&P[i])) idx[nv++] = i;
    if (has_index && !nv) vui_text(cr, tab == 2 ? "Everything is up to date." : "Nothing found.", 28, ly + 24, lw, 0.7);
    int rows = (int)(lh / rh);
    scroll -= vui_wheel(u, 28, ly, lw, lh) / rh;
    if (scroll > nv - rows) scroll = nv - rows;
    if (scroll < 0) scroll = 0;
    for (int r = 0; r < rows && (int)scroll + r < nv; r++) {
        struct pkg *k = &P[idx[(int)scroll + r]];
        double ry = ly + r * rh;
        int ki = (int)(k - P);
        if (vui_row(u, cr, 28, ry, lw, rh - 6, ki == sel)) sel = ki;
        /* letter badge */
        double bx = 44, bcy = ry + (rh - 6) / 2;
        cairo_new_path(cr);
        cairo_arc(cr, bx + 16, bcy, 16, 0, 6.2832);
        unsigned hsh = 0;
        for (const char *c = k->name; *c; c++) hsh = hsh * 31 + (unsigned char)*c;
        switch (hsh % 3) { case 0: cairo_set_source_rgba(cr, PINK, 0.85); break; case 1: cairo_set_source_rgba(cr, CYAN, 0.85); break; default: cairo_set_source_rgba(cr, VIOLET, 0.95); }
        cairo_fill(cr);
        char L[2] = { (char)(k->name[0] >= 'a' && k->name[0] <= 'z' ? k->name[0] - 32 : k->name[0]), 0 };
        text(cr, L, "DejaVu Sans Bold 15px", bx, bcy, 32, 1, 1, 1, 1, 1);

        double tx = bx + 46, bw2 = 110, tw = lw - (tx - 28) - 2 * bw2 - 40;
        text(cr, k->name, "DejaVu Sans Bold 13px", tx, bcy - 9, tw, 1, 1, 1, 1, 0);
        text(cr, k->desc[0] ? k->desc : "-", "DejaVu Sans 12px", tx, bcy + 10, tw, 1, 1, 1, 0.6, 0);
        char vv[120];
        if (newer(k)) snprintf(vv, sizeof vv, "%s → %s", k->inst, k->ver);
        else snprintf(vv, sizeof vv, "%s", k->inst[0] ? k->inst : k->ver);
        text(cr, vv, "DejaVu Sans 11px", w - 28 - 2 * bw2 - 230, bcy, 200, 1, 1, 1, 0.5, 2);
        double b1 = w - 28 - 2 * bw2 - 20, b2 = w - 28 - bw2 - 10;
        if (!k->inst[0]) {
            if (vui_button(u, cr, b2, bcy - 15, bw2, 30, "Install", VUI_PRIMARY)) run_vpm(u, "install", k->name);
        } else {
            if (newer(k) && vui_button(u, cr, b1, bcy - 15, bw2, 30, "Update", VUI_PRIMARY)) run_vpm(u, "install", k->name);
            if (k->sys) text(cr, "Part of the system", "DejaVu Sans 11px", b2 - 20, bcy, bw2 + 20, CYAN, 0.7, 2);
            else if (vui_button(u, cr, b2, bcy - 15, bw2, 30, "Remove", VUI_DANGER)) run_vpm(u, "remove", k->name);
        }
    }

    /* bottom bar */
    char info[160];
    snprintf(info, sizeof info, "%d programs, %d installed", np, ninst);
    if (!has_index && !status[0]) snprintf(info, sizeof info, "Only installed programs are shown. Click Refresh to get the full list (needs the internet).");
    vui_text(cr, status[0] ? status : info, 28, by + 26, w - 340, status[0] ? 1 : 0.6);
    if (vui_button(u, cr, w - 28 - 260, by + 10, 120, 32, "Refresh", VUI_NORMAL)) run_vpm(u, "update", NULL);
    if (vui_button(u, cr, w - 28 - 130, by + 10, 130, 32, nupd ? "Update all" : "Up to date", nupd ? VUI_PRIMARY : VUI_NORMAL) && nupd)
        run_vpm(u, "upgrade", NULL);
    if (logh) {
        double y = h - logh - 4;
        vui_panel(cr, 28, y, w - 56, logh - 8, 10);
        const char *s = log_ + strlen(log_);                /* the last 5 lines */
        for (int n = 0; s > log_ && n < 6; ) { s--; if (*s == '\n' && s[1]) n++; }
        if (*s == '\n') s++;
        vui_wrap(cr, s, 42, y + 12, w - 84, 5, 0.75);
    }

    /* password prompt */
    if (asking) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0.6);
        cairo_paint(cr);
        double dw = 420, dh = 190, dx = (w - dw) / 2, dy = (h - dh) / 2;
        vui_panel(cr, dx, dy, dw, dh, 16);
        text(cr, "Administrator password", "DejaVu Sans Bold 15px", dx + 24, dy + 32, 0, 1, 1, 1, 1, 0);
        char m[200];
        snprintf(m, sizeof m, "To %s %s, type your password.", pending[0], pending[1][0] ? pending[1] : "the programs");
        vui_text(cr, m, dx + 24, dy + 60, dw - 48, 0.75);
        bool go = vui_entry(u, cr, 2, dx + 24, dy + 82, dw - 48, 34, pw, sizeof pw, "Password", true);
        if (vui_button(u, cr, dx + dw - 24 - 230, dy + dh - 50, 110, 32, "Cancel", VUI_NORMAL) || vui_key(u, XKB_KEY_Escape)) {
            asking = false; explicit_bzero(pw, sizeof pw);
        }
        if ((vui_button(u, cr, dx + dw - 24 - 110, dy + dh - 50, 110, 32, "OK", VUI_PRIMARY) || go) && pw[0]) {
            asking = false;
            char v[128], k[128];
            snprintf(v, sizeof v, "%s", pending[0]);
            snprintf(k, sizeof k, "%s", pending[1]);
            run_vpm(u, v, k[0] ? k : NULL);
        }
    }
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    load();
    if (argc > 1) snprintf(search, sizeof search, "%s", argv[1]);
    vui *u = vui_create("vana-software", "Software", 1000, 680);
    vui_run(u, draw, NULL);
    explicit_bzero(pw, sizeof pw);
    return 0;
}
