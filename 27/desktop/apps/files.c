#define _GNU_SOURCE
/* openVana 27 — Files (vana-files): the file explorer.
 * Sidebar with places and drives, back/forward/up, editable path bar, grid or list view,
 * copy/cut/paste, rename, new folder, delete, right-click menus. Windows programs (.exe/.msi)
 * open with Wine, text files with Notepad, pictures/videos/music/web pages in their own Viewer window. */
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "vanaui.h"

#define SIDE_W 210
#define TOP_H  60
#define STATUS_H 30
#define MAXE 4096

enum kind { K_DIR, K_FILE, K_TEXT, K_IMAGE, K_AUDIO, K_VIDEO, K_ARCHIVE, K_EXE, K_SCRIPT, K_DOC };

struct entry { char name[256]; enum kind kind; off_t size; time_t mtime; bool link; };

enum menu_kind { M_NONE, M_ITEM, M_BG };
enum dlg_kind { D_NONE, D_RENAME, D_NEWDIR, D_DELETE, D_INFO };

static struct {
    char cwd[PATH_MAX];
    char hist[64][PATH_MAX];
    int nhist, hpos;
    struct entry *e;
    int n, sel;
    bool hidden, list_view;
    double scroll;
    char pathbuf[PATH_MAX];
    bool path_edit;
    /* clipboard */
    char clip[PATH_MAX];
    bool clip_cut;
    /* context menu */
    enum menu_kind menu;
    double menu_x, menu_y;
    /* dialog */
    enum dlg_kind dlg;
    char dlg_buf[256], dlg_msg[512];
    char status[256];
    /* where things were drawn last frame (for drops) */
    struct { double x, y, w, h; int i; } hit[512];
    int nhit;
    struct { double x, y, w, h; char path[PATH_MAX]; } phit[24];
    int nphit;
    double area_x, area_y, area_w, area_h;
} F;

/* ---------- helpers ---------- */
static const char *ext_of(const char *n) {
    const char *d = strrchr(n, '.');
    return d && d != n ? d + 1 : "";
}
static bool ext_in(const char *e, const char *list) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *t = strtok(buf, " "); t; t = strtok(NULL, " ")) if (!strcasecmp(t, e)) return true;
    return false;
}
static enum kind kind_of(const char *name, bool dir, mode_t mode) {
    if (dir) return K_DIR;
    const char *e = ext_of(name);
    if (ext_in(e, "exe msi bat com")) return K_EXE;
    if (ext_in(e, "png jpg jpeg gif bmp webp svg ico tif tiff")) return K_IMAGE;
    if (ext_in(e, "mp3 wav ogg flac opus m4a aac")) return K_AUDIO;
    if (ext_in(e, "mp4 mkv webm avi mov wmv")) return K_VIDEO;
    if (ext_in(e, "zip tar gz xz zst bz2 7z rar vpm iso")) return K_ARCHIVE;
    if (ext_in(e, "sh py pl rb lua")) return K_SCRIPT;
    if (ext_in(e, "pdf doc docx odt xls xlsx ods ppt pptx odp")) return K_DOC;
    if (ext_in(e, "txt md c h cpp hpp rs go js ts json xml yml yaml toml ini conf cfg log csv html css desktop service list") ||
        !*e) return (mode & 0111) && *e == 0 ? K_FILE : K_TEXT;
    return K_FILE;
}
static void human(off_t s, char *b, size_t n) {
    const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    double v = s;
    int i = 0;
    while (v >= 1024 && i < 4) { v /= 1024; i++; }
    snprintf(b, n, i ? "%.1f %s" : "%.0f %s", v, u[i]);
}
static int ent_cmp(const void *a, const void *b) {
    const struct entry *x = a, *y = b;
    if ((x->kind == K_DIR) != (y->kind == K_DIR)) return x->kind == K_DIR ? -1 : 1;
    return strcasecmp(x->name, y->name);
}
static void join(char *out, size_t n, const char *dir, const char *name) {
    if (!strcmp(dir, "/")) snprintf(out, n, "/%s", name);
    else snprintf(out, n, "%s/%s", dir, name);
}
static void run_bg(const char *const argv[]) {           /* start a program, do not wait */
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) { setsid(); execvp(argv[0], (char *const *)argv); _exit(127); }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static int run_wait(const char *const argv[]) {
    pid_t p = fork();
    if (p == 0) { execvp(argv[0], (char *const *)argv); _exit(127); }
    int st = 1;
    if (p > 0) waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
static bool have(const char *prog) {
    char *path = getenv("PATH"), buf[PATH_MAX];
    if (!path) path = "/usr/bin:/bin";
    char copy[2048];
    snprintf(copy, sizeof copy, "%s", path);
    for (char *d = strtok(copy, ":"); d; d = strtok(NULL, ":")) {
        snprintf(buf, sizeof buf, "%s/%s", d, prog);
        if (access(buf, X_OK) == 0) return true;
    }
    return false;
}

/* ---------- directory ---------- */
static void load(void) {
    DIR *d = opendir(F.cwd);
    F.n = 0;
    F.sel = -1;
    F.scroll = 0;
    if (!d) { snprintf(F.status, sizeof F.status, "Cannot open %s: %s", F.cwd, strerror(errno)); return; }
    struct dirent *de;
    while ((de = readdir(d)) && F.n < MAXE) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        if (de->d_name[0] == '.' && !F.hidden) continue;
        char p[PATH_MAX];
        join(p, sizeof p, F.cwd, de->d_name);
        struct stat st, lst;
        bool ok = stat(p, &st) == 0;
        bool link = lstat(p, &lst) == 0 && S_ISLNK(lst.st_mode);
        struct entry *e = &F.e[F.n++];
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        e->kind = kind_of(de->d_name, ok && S_ISDIR(st.st_mode), ok ? st.st_mode : 0);
        e->size = ok ? st.st_size : 0;
        e->mtime = ok ? st.st_mtime : 0;
        e->link = link;
    }
    closedir(d);
    qsort(F.e, F.n, sizeof F.e[0], ent_cmp);
    snprintf(F.pathbuf, sizeof F.pathbuf, "%s", F.cwd);
    F.status[0] = 0;
}
static void go(const char *path, bool record) {
    char real[PATH_MAX];
    if (!realpath(path, real)) { snprintf(F.status, sizeof F.status, "Not found: %s", path); return; }
    struct stat st;
    if (stat(real, &st) || !S_ISDIR(st.st_mode)) { snprintf(F.status, sizeof F.status, "Not a folder: %s", path); return; }
    snprintf(F.cwd, sizeof F.cwd, "%s", real);
    if (record) {
        if (F.hpos < F.nhist - 1) F.nhist = F.hpos + 1;
        if (F.nhist == 64) { memmove(F.hist[0], F.hist[1], sizeof F.hist[0] * 63); F.nhist--; }
        snprintf(F.hist[F.nhist++], PATH_MAX, "%s", real);
        F.hpos = F.nhist - 1;
    }
    load();
}

/* ---------- opening files ---------- */
static void open_entry(struct entry *e) {
    char p[PATH_MAX];
    join(p, sizeof p, F.cwd, e->name);
    if (e->kind == K_DIR) { go(p, true); return; }
    if (e->kind == K_EXE) {
        if (have("wine")) {
            const char *const a[] = { "wine", p, NULL };
            run_bg(a);
            snprintf(F.status, sizeof F.status, "Starting %s with Wine…", e->name);
        } else {
            F.dlg = D_INFO;
            snprintf(F.dlg_msg, sizeof F.dlg_msg,
                     "\"%s\" is a Windows program. Windows programs open with Wine, which is not installed yet "
                     "(install it in a terminal with: vpm install wine).", e->name);
        }
        return;
    }
    if ((e->kind == K_IMAGE || e->kind == K_VIDEO || e->kind == K_AUDIO ||
         (e->kind == K_TEXT && (ext_in(ext_of(e->name), "html htm xhtml")))) && have("vana-viewer")) {
        const char *const a[] = { "vana-viewer", p, NULL };
        run_bg(a);
        snprintf(F.status, sizeof F.status, "Opening %s…", e->name);
        return;
    }
    if (e->kind == K_TEXT || e->kind == K_SCRIPT) {
        const char *const a[] = { "vana-notepad", p, NULL };
        run_bg(a);
        return;
    }
    if (e->kind == K_AUDIO && have("aplay") && !strcasecmp(ext_of(e->name), "wav")) {
        const char *const a[] = { "aplay", "-q", p, NULL };
        run_bg(a);
        snprintf(F.status, sizeof F.status, "Playing %s", e->name);
        return;
    }
    if (e->kind == K_FILE && access(p, X_OK) == 0) {
        const char *const a[] = { "foot", "-T", e->name, "--hold", p, NULL };
        run_bg(a);
        return;
    }
    F.dlg = D_INFO;
    snprintf(F.dlg_msg, sizeof F.dlg_msg, "There is no app for \"%s\" files yet.", *ext_of(e->name) ? ext_of(e->name) : e->name);
}

/* ---------- file operations ---------- */
/* a free name in dir for base: "photo.png", then "photo (2).png", "photo (3).png", ... */
static void free_name(char *dst, size_t n, const char *dir, const char *base) {
    join(dst, n, dir, base);
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base) dot = base + strlen(base);
    for (int i = 2; access(dst, F_OK) == 0 && i < 1000; i++) {
        char nm[300];
        snprintf(nm, sizeof nm, "%.*s (%d)%s", (int)(dot - base), base, i, dot);
        join(dst, n, dir, nm);
    }
}
static void paste(void) {
    if (!F.clip[0]) return;
    const char *base = strrchr(F.clip, '/');
    base = base ? base + 1 : F.clip;
    char dst[PATH_MAX];
    free_name(dst, sizeof dst, F.cwd, base);
    int rc;
    if (F.clip_cut) {
        if (rename(F.clip, dst) == 0) rc = 0;
        else { const char *const a[] = { "mv", "-n", F.clip, dst, NULL }; rc = run_wait(a); }
        if (rc == 0) F.clip[0] = 0;
    } else {
        const char *const a[] = { "cp", "-a", F.clip, dst, NULL };
        rc = run_wait(a);
    }
    load();
    if (rc) snprintf(F.status, sizeof F.status, "Could not paste %s", base);
}
static void do_delete(void) {
    if (F.sel < 0) return;
    char p[PATH_MAX];
    join(p, sizeof p, F.cwd, F.e[F.sel].name);
    const char *const a[] = { "rm", "-rf", "--", p, NULL };
    int rc = run_wait(a);
    load();
    if (rc) snprintf(F.status, sizeof F.status, "Could not delete everything");
}

/* ---------- icons ---------- */
static void file_icon(cairo_t *cr, struct entry *e, double x, double y, double s) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
    if (e->kind == K_DIR) {
        cairo_new_path(cr);
        cairo_move_to(cr, s * 0.06, s * 0.20);
        cairo_line_to(cr, s * 0.40, s * 0.20);
        cairo_line_to(cr, s * 0.48, s * 0.30);
        cairo_line_to(cr, s * 0.94, s * 0.30);
        cairo_line_to(cr, s * 0.88, s * 0.84);
        cairo_line_to(cr, s * 0.06, s * 0.84);
        cairo_close_path(cr);
        cairo_pattern_t *p = cairo_pattern_create_linear(0, s * 0.2, 0, s * 0.84);
        cairo_pattern_add_color_stop_rgba(p, 0, VIOLET, 0.9);
        cairo_pattern_add_color_stop_rgba(p, 1, 0.35, 0.10, 0.60, 0.9);
        cairo_set_source(cr, p);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(p);
        cairo_set_source_rgb(cr, PINK);
        cairo_set_line_width(cr, fmax(1.2, s * 0.035));
        cairo_stroke(cr);
        cairo_move_to(cr, s * 0.14, s * 0.42);
        cairo_line_to(cr, s * 0.86, s * 0.42);
        cairo_set_source_rgba(cr, CYAN, 0.8);
        cairo_stroke(cr);
    } else {
        double c = s * 0.22;
        cairo_new_path(cr);
        cairo_move_to(cr, s * 0.18, s * 0.06);
        cairo_line_to(cr, s * 0.82 - c, s * 0.06);
        cairo_line_to(cr, s * 0.82, s * 0.06 + c);
        cairo_line_to(cr, s * 0.82, s * 0.94);
        cairo_line_to(cr, s * 0.18, s * 0.94);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 0.16, 0.07, 0.34, 0.95);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, CYAN, 0.85);
        cairo_set_line_width(cr, fmax(1.2, s * 0.03));
        cairo_stroke(cr);
        /* type colour band + short label */
        static const struct { double r, g, b; const char *lbl; } k[] = {
            [K_FILE] = { 0.6, 0.6, 0.8, "" },    [K_TEXT] = { 0.25, 0.84, 1.0, "TXT" },
            [K_IMAGE] = { 1.0, 0.82, 0.25, "IMG" }, [K_AUDIO] = { 0.3, 1.0, 0.6, "SND" },
            [K_VIDEO] = { 1.0, 0.45, 0.3, "VID" }, [K_ARCHIVE] = { 0.8, 0.6, 1.0, "ZIP" },
            [K_EXE] = { 1.0, 0.17, 0.84, "EXE" },  [K_SCRIPT] = { 0.5, 1.0, 0.9, "RUN" },
            [K_DOC] = { 0.9, 0.9, 1.0, "DOC" },
        };
        cairo_rectangle(cr, s * 0.18, s * 0.58, s * 0.64, s * 0.24);
        cairo_set_source_rgba(cr, k[e->kind].r, k[e->kind].g, k[e->kind].b, 0.9);
        cairo_fill(cr);
        char lbl[8];
        snprintf(lbl, sizeof lbl, "%s", k[e->kind].lbl);
        if (!lbl[0] || e->kind == K_TEXT || e->kind == K_ARCHIVE || e->kind == K_IMAGE) {   /* show the real extension */
            const char *x = ext_of(e->name);
            if (*x && strlen(x) <= 4) { snprintf(lbl, sizeof lbl, "%s", x); for (char *q = lbl; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32; }
        }
        if (lbl[0] && s >= 28) {
            char font[48];
            snprintf(font, sizeof font, "DejaVu Sans Bold %dpx", (int)(s * 0.16));
            text(cr, lbl, font, s * 0.18, s * 0.70, s * 0.64, NIGHT, 1, 1);
        }
        if (e->kind == K_TEXT || e->kind == K_SCRIPT || e->kind == K_FILE) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.35);
            for (int i = 0; i < 3; i++) cairo_rectangle(cr, s * 0.28, s * (0.24 + i * 0.09), s * (i == 2 ? 0.25 : 0.4), s * 0.03);
            cairo_fill(cr);
        }
    }
    if (e->link) {                                         /* link arrow */
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_set_line_width(cr, 1.5);
        cairo_move_to(cr, s * 0.08, s * 0.98);
        cairo_line_to(cr, s * 0.28, s * 0.78);
        cairo_line_to(cr, s * 0.16, s * 0.78);
        cairo_move_to(cr, s * 0.28, s * 0.78);
        cairo_line_to(cr, s * 0.28, s * 0.90);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

/* ---------- places ---------- */
struct place { char label[64], path[PATH_MAX]; int glyph; };
static int places(struct place *p, int max) {
    int n = 0;
    const char *home = getenv("HOME");
    if (!home) home = "/root";
    static const char *std[][2] = { { "Home", "" }, { "Desktop", "Desktop" }, { "Documents", "Documents" },
                                    { "Downloads", "Downloads" }, { "Music", "Music" }, { "Pictures", "Pictures" },
                                    { "Videos", "Videos" } };
    for (size_t i = 0; i < sizeof std / sizeof std[0] && n < max; i++) {
        char path[PATH_MAX];
        if (std[i][1][0]) snprintf(path, sizeof path, "%s/%s", home, std[i][1]);
        else snprintf(path, sizeof path, "%s", home);
        if (access(path, F_OK)) continue;
        snprintf(p[n].label, sizeof p[n].label, "%s", std[i][0]);
        snprintf(p[n].path, sizeof p[n].path, "%s", path);
        p[n++].glyph = (int)i;
    }
    snprintf(p[n].label, sizeof p[n].label, "Computer");
    snprintf(p[n].path, sizeof p[n].path, "/");
    p[n++].glyph = 10;
    FILE *m = fopen("/proc/mounts", "r");
    char line[1024];
    while (m && fgets(line, sizeof line, m) && n < max) {
        char dev[256], dir[512];
        if (sscanf(line, "%255s %511s", dev, dir) != 2 || strncmp(dev, "/dev/", 5)) continue;
        if (strncmp(dir, "/media/", 7) && strncmp(dir, "/run/media/", 11) && strncmp(dir, "/mnt/", 5)) continue;
        const char *b = strrchr(dir, '/');
        snprintf(p[n].label, sizeof p[n].label, "%s", b ? b + 1 : dir);
        snprintf(p[n].path, sizeof p[n].path, "%s", dir);
        p[n++].glyph = 11;
    }
    if (m) fclose(m);
    return n;
}

/* ---------- drawing ---------- */
static void dialog(vui *u, cairo_t *cr, int w, int h) {
    cairo_set_source_rgba(cr, NIGHT, 0.6);
    cairo_paint(cr);
    double dw = 460, dh = F.dlg == D_INFO ? 190 : 180, dx = (w - dw) / 2, dy = (h - dh) / 2;
    vui_panel(cr, dx, dy, dw, dh, 18);
    cairo_set_source_rgba(cr, NIGHT, 0.9);
    cairo_rectangle(cr, dx + 2, dy + 2, dw - 4, dh - 4);
    cairo_fill(cr);
    vui_panel(cr, dx, dy, dw, dh, 18);
    const char *title = F.dlg == D_RENAME ? "Rename" : F.dlg == D_NEWDIR ? "New folder" :
                        F.dlg == D_DELETE ? "Delete" : "Files";
    text(cr, title, "DejaVu Sans Bold Oblique 17px", dx + 24, dy + 32, 0, 0.93, 0.93, 1, 1, 0);
    bool ok = false, cancel = vui_key(u, XKB_KEY_Escape);
    if (F.dlg == D_RENAME || F.dlg == D_NEWDIR) {
        vui_focus(u, 900);
        ok = vui_entry(u, cr, 900, dx + 24, dy + 62, dw - 48, 40, F.dlg_buf, sizeof F.dlg_buf, "Name", false);
    } else vui_wrap(cr, F.dlg_msg, dx + 24, dy + 56, dw - 48, 4, 0.9);
    double by = dy + dh - 56;
    if (F.dlg == D_INFO) {
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, "OK", VUI_PRIMARY) || vui_key(u, XKB_KEY_Return)) cancel = true;
    } else {
        if (vui_button(u, cr, dx + dw - 254, by, 110, 36, "Cancel", VUI_NORMAL)) cancel = true;
        const char *lbl = F.dlg == D_DELETE ? "Delete" : F.dlg == D_NEWDIR ? "Create" : "Rename";
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, lbl, F.dlg == D_DELETE ? VUI_DANGER : VUI_PRIMARY)) ok = true;
        if (F.dlg == D_DELETE && vui_key(u, XKB_KEY_Return)) ok = true;
    }
    if (ok) {
        if (F.dlg == D_DELETE) do_delete();
        else if (F.dlg_buf[0] && !strchr(F.dlg_buf, '/')) {
            char p[PATH_MAX];
            join(p, sizeof p, F.cwd, F.dlg_buf);
            if (F.dlg == D_NEWDIR && mkdir(p, 0755)) snprintf(F.status, sizeof F.status, "Cannot create folder: %s", strerror(errno));
            if (F.dlg == D_RENAME && F.sel >= 0) {
                char old[PATH_MAX];
                join(old, sizeof old, F.cwd, F.e[F.sel].name);
                if (rename(old, p)) snprintf(F.status, sizeof F.status, "Cannot rename: %s", strerror(errno));
            }
            char keep[256];
            snprintf(keep, sizeof keep, "%s", F.dlg_buf);
            load();
            for (int i = 0; i < F.n; i++) if (!strcmp(F.e[i].name, keep)) F.sel = i;
        }
        cancel = true;
    }
    if (cancel) { F.dlg = D_NONE; vui_focus(u, 0); }
    vui_redraw(u);
}

static void context_menu(vui *u, cairo_t *cr, int w, int h) {
    static const char *item_labels[] = { "Open", "Rename", "Copy", "Cut", "Delete" };
    static const char *bg_labels[] = { "New folder", "Paste", "Open terminal here", "Show hidden files" };
    const char **labels = F.menu == M_ITEM ? item_labels : bg_labels;
    int n = F.menu == M_ITEM ? 5 : 4;
    double mw = 210, rh = 34, mh = n * rh + 12, x = F.menu_x, y = F.menu_y;
    if (x + mw > w) x = w - mw - 4;
    if (y + mh > h) y = h - mh - 4;
    vui_panel(cr, x, y, mw, mh, 10);
    cairo_set_source_rgba(cr, NIGHT, 0.92);
    cairo_rectangle(cr, x + 2, y + 2, mw - 4, mh - 4);
    cairo_fill(cr);
    vui_panel(cr, x, y, mw, mh, 10);
    int hit = -1;
    for (int i = 0; i < n; i++) {
        double ry = y + 6 + i * rh;
        bool dim = F.menu == M_BG && i == 1 && !F.clip[0];
        if (vui_row(u, cr, x + 4, ry, mw - 8, rh, false) && !dim) hit = i;
        char lbl[64];
        snprintf(lbl, sizeof lbl, "%s", labels[i]);
        if (F.menu == M_BG && i == 3 && F.hidden) snprintf(lbl, sizeof lbl, "Hide hidden files");
        text(cr, lbl, "DejaVu Sans 13px", x + 20, ry + rh / 2, mw - 30, 1, 1, 1, dim ? 0.35 : 0.95, 0);
    }
    bool outside = vui_clicked(u, 0, 0, w, h) && !vui_hover(u, x, y, mw, mh);
    if (hit >= 0 || outside || vui_key(u, XKB_KEY_Escape)) {
        enum menu_kind m = F.menu;
        F.menu = M_NONE;
        char p[PATH_MAX];
        if (m == M_ITEM && F.sel >= 0) {
            join(p, sizeof p, F.cwd, F.e[F.sel].name);
            if (hit == 0) open_entry(&F.e[F.sel]);
            if (hit == 1) { F.dlg = D_RENAME; snprintf(F.dlg_buf, sizeof F.dlg_buf, "%s", F.e[F.sel].name); }
            if (hit == 2 || hit == 3) { snprintf(F.clip, sizeof F.clip, "%s", p); F.clip_cut = hit == 3; }
            if (hit == 4) { F.dlg = D_DELETE; snprintf(F.dlg_msg, sizeof F.dlg_msg, "Delete \"%s\" for good? This cannot be undone.", F.e[F.sel].name); }
        } else if (m == M_BG) {
            if (hit == 0) { F.dlg = D_NEWDIR; snprintf(F.dlg_buf, sizeof F.dlg_buf, "New folder"); }
            if (hit == 1) paste();
            if (hit == 2) { const char *const a[] = { "foot", "-D", F.cwd, NULL }; run_bg(a); }
            if (hit == 3) { F.hidden = !F.hidden; load(); }
        }
    }
    vui_redraw(u);
}

static void sidebar(vui *u, cairo_t *cr, int h) {
    cairo_set_source_rgba(cr, 0.10, 0.04, 0.24, 0.85);
    cairo_rectangle(cr, 0, 0, SIDE_W, h);
    cairo_fill(cr);
    cairo_pattern_t *p = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(p, 0, PINK);
    cairo_pattern_add_color_stop_rgb(p, 1, CYAN);
    cairo_set_source(cr, p);
    cairo_rectangle(cr, SIDE_W - 2, 0, 2, h);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
    text(cr, "Files", "DejaVu Sans Bold Oblique 20px", 22, 30, 0, 0.93, 0.93, 1, 1, 0);
    struct place pl[24];
    int n = places(pl, 24);
    double y = 64;
    bool drives = false;
    for (int i = 0; i < n; i++) {
        if (pl[i].glyph >= 10 && !drives) {
            text(cr, "DEVICES", "DejaVu Sans Bold 10px", 22, y + 14, 0, CYAN, 0.9, 0);
            y += 28;
            drives = true;
        } else if (i == 0) {
            text(cr, "PLACES", "DejaVu Sans Bold 10px", 22, y - 4, 0, CYAN, 0.9, 0);
            y += 6;
        }
        bool cur = !strcmp(F.cwd, pl[i].path);
        double dx, dy;
        if (vui_drop_hover(u, &dx, &dy) && dx >= 8 && dx < SIDE_W - 10 && dy >= y && dy < y + 34) cur = true;
        if (F.nphit < 24) {
            F.phit[F.nphit].x = 8; F.phit[F.nphit].y = y; F.phit[F.nphit].w = SIDE_W - 18; F.phit[F.nphit].h = 34;
            snprintf(F.phit[F.nphit].path, PATH_MAX, "%s", pl[i].path);
            F.nphit++;
        }
        if (vui_row(u, cr, 8, y, SIDE_W - 18, 34, cur) && F.dlg == D_NONE && F.menu == M_NONE) { go(pl[i].path, true); vui_redraw(u); }
        struct entry fake = { .kind = K_DIR };
        if (pl[i].glyph >= 10) {                          /* drive glyph */
            cairo_set_source_rgba(cr, CYAN, 0.9);
            cairo_set_line_width(cr, 1.6);
            cairo_rectangle(cr, 22, y + 11, 20, 13);
            cairo_stroke(cr);
            cairo_arc(cr, 37, y + 17.5, 2, 0, 2 * M_PI);
            cairo_fill(cr);
        } else file_icon(cr, &fake, 20, y + 6, 22);
        text(cr, pl[i].label, "DejaVu Sans 13px", 52, y + 17, SIDE_W - 66, 1, 1, 1, 0.95, 0);
        y += 36;
    }
}

/* ---------- drag and drop ---------- */
static bool inside(double px, double py, double x, double y, double w, double h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}
/* files were dropped on the window: move them (same drive) or copy them (another drive) into the
   folder under the pointer, a sidebar place, or the folder being shown */
static void on_drop(vui *u, double x, double y, const char *uris, void *data) {
    char target[PATH_MAX] = "";
    for (int k = 0; k < F.nphit && !target[0]; k++)
        if (inside(x, y, F.phit[k].x, F.phit[k].y, F.phit[k].w, F.phit[k].h)) snprintf(target, sizeof target, "%s", F.phit[k].path);
    for (int k = 0; k < F.nhit && !target[0]; k++)
        if (inside(x, y, F.hit[k].x, F.hit[k].y, F.hit[k].w, F.hit[k].h) && F.e[F.hit[k].i].kind == K_DIR)
            join(target, sizeof target, F.cwd, F.e[F.hit[k].i].name);
    if (!target[0] && inside(x, y, F.area_x, F.area_y, F.area_w, F.area_h)) snprintf(target, sizeof target, "%s", F.cwd);
    if (!target[0] || F.dlg != D_NONE) return;
    struct stat tst;
    if (stat(target, &tst) || !S_ISDIR(tst.st_mode)) return;
    int moved = 0, copied = 0, failed = 0;
    char **lines = g_strsplit(uris, "\n", -1);
    for (char **l = lines; *l; l++) {
        g_strstrip(*l);
        if (!**l || **l == '#') continue;
        char *src = g_filename_from_uri(*l, NULL, NULL);
        if (!src) { failed++; continue; }
        char *dir = g_path_get_dirname(src), *base = g_path_get_basename(src);
        size_t sl = strlen(src);
        bool into_itself = !strncmp(target, src, sl) && (target[sl] == 0 || target[sl] == '/');
        if (!strcmp(dir, target)) { g_free(src); g_free(dir); g_free(base); continue; }   /* already there */
        if (into_itself) { failed++; g_free(src); g_free(dir); g_free(base); continue; }
        char dst[PATH_MAX];
        free_name(dst, sizeof dst, target, base);
        /* compare the folders' devices: on overlay file systems (the live system) a file can report
           the device of the layer it came from */
        struct stat sst;
        bool same_drive = stat(dir, &sst) == 0 && sst.st_dev == tst.st_dev;
        int rc;
        if (same_drive) {
            rc = rename(src, dst) == 0 ? 0 : ({ const char *const a[] = { "mv", "-n", src, dst, NULL }; run_wait(a); });
            if (!rc) moved++;
        } else {
            const char *const a[] = { "cp", "-a", src, dst, NULL };
            rc = run_wait(a);
            if (!rc) copied++;
        }
        if (rc) failed++;
        g_free(src); g_free(dir); g_free(base);
    }
    g_strfreev(lines);
    load();
    const char *where = strrchr(target, '/');
    where = where && where[1] ? where + 1 : target;
    if (failed) snprintf(F.status, sizeof F.status, "Could not move %d item%s to %s", failed, failed == 1 ? "" : "s", where);
    else if (moved || copied)
        snprintf(F.status, sizeof F.status, "%s %d item%s to %s", copied ? "Copied" : "Moved", moved + copied,
                 moved + copied == 1 ? "" : "s", where);
    vui_redraw(u);
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    vui_background(cr, w, h);
    bool modal = F.dlg != D_NONE || F.menu != M_NONE;
    int cx = SIDE_W, cw = w - SIDE_W;
    F.nhit = F.nphit = 0;
    double dropx = -1, dropy = -1;
    bool dropping = vui_drop_hover(u, &dropx, &dropy);
    sidebar(u, cr, h);

    /* top bar */
    double bx = cx + 14, by = 12, bs = 36;
    bool back = F.hpos > 0, fwd = F.hpos < F.nhist - 1;
    if (vui_button(u, cr, bx, by, bs, bs, "‹", VUI_NORMAL) && back && !modal) { F.hpos--; go(F.hist[F.hpos], false); }
    if (vui_button(u, cr, bx + 40, by, bs, bs, "›", VUI_NORMAL) && fwd && !modal) { F.hpos++; go(F.hist[F.hpos], false); }
    if (vui_button(u, cr, bx + 80, by, bs, bs, "↑", VUI_NORMAL) && !modal) {
        char up[PATH_MAX];
        snprintf(up, sizeof up, "%s", F.cwd);
        char *s = strrchr(up, '/');
        if (s && s != up) *s = 0; else snprintf(up, sizeof up, "/");
        go(up, true);
    }
    double pw = cw - 14 - 124 - 14 - 190;
    if (vui_entry(u, cr, 1, bx + 124, by, pw, bs, F.pathbuf, sizeof F.pathbuf, "Path", false) && !modal) {
        char tmp[PATH_MAX];
        snprintf(tmp, sizeof tmp, "%s", F.pathbuf);
        if (tmp[0] == '~') { snprintf(tmp, sizeof tmp, "%s%s", getenv("HOME") ? getenv("HOME") : "/root", F.pathbuf + 1); }
        go(tmp, true);
        vui_focus(u, 0);
    }
    double rx = cx + cw - 190;
    if (vui_button(u, cr, rx, by, 110, bs, "+ Folder", VUI_PRIMARY) && !modal) {
        F.dlg = D_NEWDIR;
        snprintf(F.dlg_buf, sizeof F.dlg_buf, "New folder");
    }
    if (vui_button(u, cr, rx + 118, by, 58, bs, F.list_view ? "▦" : "☰", VUI_NORMAL) && !modal) F.list_view = !F.list_view;

    /* content */
    double ay = TOP_H, ah = h - TOP_H - STATUS_H;
    F.area_x = cx; F.area_y = ay; F.area_w = cw; F.area_h = ah;
    cairo_save(cr);
    cairo_rectangle(cr, cx, ay, cw, ah);
    cairo_clip(cr);
    double cell_w = 112, cell_h = 118, row_h = 34;
    int cols = F.list_view ? 1 : (int)fmax(1, (cw - 24) / cell_w);
    int rows = (F.n + cols - 1) / cols;
    double content_h = F.list_view ? F.n * row_h + 40 : rows * cell_h + 16;
    if (!modal) F.scroll -= vui_wheel(u, cx, ay, cw, ah);
    double maxs = fmax(0, content_h - ah);
    F.scroll = fmin(fmax(F.scroll, 0), maxs);
    bool item_hit = false;
    if (F.list_view) {
        text(cr, "Name", "DejaVu Sans Bold 11px", cx + 56, ay + 16, 0, CYAN, 0.9, 0);
        text(cr, "Size", "DejaVu Sans Bold 11px", cx + cw - 280, ay + 16, 0, CYAN, 0.9, 0);
        text(cr, "Modified", "DejaVu Sans Bold 11px", cx + cw - 170, ay + 16, 0, CYAN, 0.9, 0);
    }
    for (int i = 0; i < F.n; i++) {
        struct entry *e = &F.e[i];
        double x, y, iw, ih;
        if (F.list_view) { x = cx + 12; y = ay + 32 + i * row_h - F.scroll; iw = cw - 24; ih = row_h; }
        else { x = cx + 12 + (i % cols) * cell_w; y = ay + 10 + (i / cols) * cell_h - F.scroll; iw = cell_w - 8; ih = cell_h - 8; }
        if (y + ih < ay || y > ay + ah) continue;
        bool vis_hit = !modal && vui_hover(u, cx, ay, cw, ah);
        if (F.nhit < 512) { F.hit[F.nhit].x = x; F.hit[F.nhit].y = y; F.hit[F.nhit].w = iw; F.hit[F.nhit].h = ih; F.hit[F.nhit].i = i; F.nhit++; }
        bool drop_here = dropping && e->kind == K_DIR && dropx >= x && dropx < x + iw && dropy >= y && dropy < y + ih;
        if (vui_row(u, cr, x, y, iw, ih, F.sel == i || drop_here) && vis_hit) { F.sel = i; item_hit = true; }
        if (vis_hit && vui_drag_from(u, x, y, iw, ih)) {     /* drag the file to a folder, the sidebar or another window */
            char path[PATH_MAX];
            join(path, sizeof path, F.cwd, e->name);
            char *uri = g_filename_to_uri(path, NULL, NULL);
            if (uri) {
                char *list = g_strconcat(uri, "\r\n", NULL);
                vui_start_drag(u, list);
                g_free(list);
                g_free(uri);
            }
            F.sel = i;
        }
        if (vis_hit && vui_dclicked(u, x, y, iw, ih)) { open_entry(e); vui_redraw(u); cairo_restore(cr); return; }
        if (vis_hit && vui_rclicked(u, x, y, iw, ih)) {
            F.sel = i; F.menu = M_ITEM; F.menu_x = vui_mouse_x(u); F.menu_y = vui_mouse_y(u); item_hit = true;
        }
        if (F.list_view) {
            file_icon(cr, e, x + 12, y + 4, 26);
            text(cr, e->name, "DejaVu Sans 13px", x + 44, y + ih / 2, iw - 360, 1, 1, 1, 0.95, 0);
            char sz[32] = "", tm[32];
            if (e->kind != K_DIR) human(e->size, sz, sizeof sz);
            struct tm t;
            localtime_r(&e->mtime, &t);
            strftime(tm, sizeof tm, "%d.%m.%Y %H:%M", &t);
            text(cr, sz, "DejaVu Sans 12px", cx + cw - 280, y + ih / 2, 100, 1, 1, 1, 0.75, 0);
            text(cr, tm, "DejaVu Sans 12px", cx + cw - 170, y + ih / 2, 160, 1, 1, 1, 0.75, 0);
        } else {
            file_icon(cr, e, x + (iw - 60) / 2, y + 6, 60);
            PangoLayout *l = pango_cairo_create_layout(cr);
            PangoFontDescription *fd = pango_font_description_from_string("DejaVu Sans 12px");
            pango_layout_set_font_description(l, fd);
            pango_layout_set_text(l, e->name, -1);
            pango_layout_set_width(l, (int)((iw - 8) * PANGO_SCALE));
            pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
            pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
            pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
            pango_layout_set_height(l, -2);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
            cairo_move_to(cr, x + 4, y + 72);
            pango_cairo_show_layout(cr, l);
            pango_font_description_free(fd);
            g_object_unref(l);
        }
    }
    if (F.n == 0) text(cr, "This folder is empty", "DejaVu Sans Oblique 14px", cx, ay + 60, cw, 1, 1, 1, 0.5, 1);
    if (!modal && !item_hit) {
        if (vui_clicked(u, cx, ay, cw, ah)) F.sel = -1;
        if (vui_rclicked(u, cx, ay, cw, ah)) { F.sel = -1; F.menu = M_BG; F.menu_x = vui_mouse_x(u); F.menu_y = vui_mouse_y(u); }
    }
    cairo_restore(cr);
    if (dropping && dropx >= cx && dropy >= ay && dropy < ay + ah) {   /* files dragged over the folder view */
        cairo_set_source_rgba(cr, CYAN, 0.8);
        cairo_set_line_width(cr, 2);
        cairo_rectangle(cr, cx + 3, ay + 2, cw - 6, ah - 4);
        cairo_stroke(cr);
    }
    if (maxs > 0) {                                        /* scrollbar */
        double th = ah * ah / content_h, ty = ay + (ah - th) * F.scroll / maxs;
        cairo_set_source_rgba(cr, PINK, 0.6);
        cairo_rectangle(cr, w - 6, ty, 4, th);
        cairo_fill(cr);
    }

    /* status bar */
    cairo_set_source_rgba(cr, 0.10, 0.04, 0.24, 0.9);
    cairo_rectangle(cr, cx, h - STATUS_H, cw, STATUS_H);
    cairo_fill(cr);
    char st[512], fr[32] = "";
    struct statvfs vfs;
    if (statvfs(F.cwd, &vfs) == 0) human((off_t)vfs.f_bavail * vfs.f_frsize, fr, sizeof fr);
    if (F.status[0]) snprintf(st, sizeof st, "%s", F.status);
    else if (F.sel >= 0) {
        char sz[32] = "folder";
        if (F.e[F.sel].kind != K_DIR) human(F.e[F.sel].size, sz, sizeof sz);
        snprintf(st, sizeof st, "\"%s\" — %s", F.e[F.sel].name, sz);
    } else snprintf(st, sizeof st, "%d items", F.n);
    text(cr, st, "DejaVu Sans 12px", cx + 14, h - STATUS_H / 2.0, cw - 200, 1, 1, 1, 0.8, 0);
    char free_s[64];
    snprintf(free_s, sizeof free_s, "%s free", fr);
    text(cr, free_s, "DejaVu Sans 12px", w - 190, h - STATUS_H / 2.0, 176, CYAN, 0.85, 2);

    /* keys */
    if (!modal) {
        if (vui_key(u, XKB_KEY_F2) && F.sel >= 0) { F.dlg = D_RENAME; snprintf(F.dlg_buf, sizeof F.dlg_buf, "%s", F.e[F.sel].name); }
        if (vui_key(u, XKB_KEY_Delete) && F.sel >= 0) {
            F.dlg = D_DELETE;
            snprintf(F.dlg_msg, sizeof F.dlg_msg, "Delete \"%s\" for good? This cannot be undone.", F.e[F.sel].name);
        }
        if (vui_ctrl(u)) {
            for (int cut = 0; cut < 2; cut++)
                if (vui_key(u, cut ? XKB_KEY_x : XKB_KEY_c) && F.sel >= 0) {
                    join(F.clip, sizeof F.clip, F.cwd, F.e[F.sel].name);
                    F.clip_cut = cut;
                    snprintf(F.status, sizeof F.status, "%s \"%s\" — paste with Ctrl+V", cut ? "Cut" : "Copied", F.e[F.sel].name);
                }
            if (vui_key(u, XKB_KEY_v)) paste();
            if (vui_key(u, XKB_KEY_h)) { F.hidden = !F.hidden; load(); }
            if (vui_key(u, XKB_KEY_l)) vui_focus(u, 1);
        }
        if (vui_key(u, XKB_KEY_Return) && F.sel >= 0) open_entry(&F.e[F.sel]);
        int step = F.list_view ? 1 : cols;
        if (vui_key(u, XKB_KEY_Down)) F.sel = F.sel < 0 ? 0 : fmin(F.n - 1, F.sel + step);
        if (vui_key(u, XKB_KEY_Up)) F.sel = F.sel < 0 ? 0 : fmax(0, F.sel - step);
        if (vui_key(u, XKB_KEY_Right) && !F.list_view) F.sel = fmin(F.n - 1, F.sel + 1);
        if (vui_key(u, XKB_KEY_Left) && !F.list_view) F.sel = fmax(0, F.sel - 1);
        if (vui_key(u, XKB_KEY_BackSpace) && F.hpos > 0) { F.hpos--; go(F.hist[F.hpos], false); }
    }
    if (F.menu != M_NONE) context_menu(u, cr, w, h);
    if (F.dlg != D_NONE) dialog(u, cr, w, h);
    vui_set_title(u, F.cwd);
}

int main(int argc, char **argv) {
    signal(SIGCHLD, SIG_DFL);
    F.e = calloc(MAXE, sizeof *F.e);
    const char *home = getenv("HOME");
    if (!home) home = "/root";
    static const char *std[] = { "Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos" };
    for (size_t i = 0; i < sizeof std / sizeof std[0]; i++) {     /* standard folders on first start */
        char p[PATH_MAX];
        snprintf(p, sizeof p, "%s/%s", home, std[i]);
        mkdir(p, 0755);
    }
    go(argc > 1 ? argv[1] : home, true);
    vui *u = vui_create("vana-files", "Files", 980, 620);
    vui_on_drop(u, on_drop);
    vui_run(u, draw, NULL);
    return 0;
}
