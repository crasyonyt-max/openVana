#define _GNU_SOURCE
/* openVana 27 — Files (vana-files): the file explorer.
 * Sidebar with places, Trash and drives, back/forward/up, editable path bar, grid or list view with
 * thumbnails, copy/cut/paste, rename, new folder / text file, Trash (freedesktop layout, restore),
 * zip / tar archives (extract, compress), properties, drag and drop, right-click menus.
 * Windows programs (.exe/.msi) open with Wine, text files with Notepad, pictures/videos/music/web
 * pages in their own Viewer window.  "vana-files --open FILE" opens a file the same way (desktop icons). */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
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
#include <gdk-pixbuf/gdk-pixbuf.h>
#include "vanaui.h"

#define SIDE_W 210
#define TOP_H  60
#define STATUS_H 30
#define MAXE 4096

enum kind { K_DIR, K_FILE, K_TEXT, K_IMAGE, K_AUDIO, K_VIDEO, K_ARCHIVE, K_EXE, K_SCRIPT, K_DOC };

struct entry { char name[256]; enum kind kind; off_t size; time_t mtime; bool link; };

enum menu_kind { M_NONE, M_ITEM, M_BG };
enum dlg_kind { D_NONE, D_RENAME, D_NEWDIR, D_NEWFILE, D_DELETE, D_INFO, D_PROPS, D_EMPTY };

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
static void do_delete(void) {                            /* for good */
    if (F.sel < 0) return;
    char p[PATH_MAX];
    join(p, sizeof p, F.cwd, F.e[F.sel].name);
    const char *const a[] = { "rm", "-rf", "--", p, NULL };
    int rc = run_wait(a);
    load();
    if (rc) snprintf(F.status, sizeof F.status, "Could not delete everything");
}

/* ---------- Trash (freedesktop.org layout: ~/.local/share/Trash/files and info/NAME.trashinfo) ---------- */
static void trash_path(char *out, size_t n, const char *sub) {
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.local/share/Trash%s%s", home ? home : "/root", *sub ? "/" : "", sub);
}
static bool in_trash(void) {
    char t[PATH_MAX];
    trash_path(t, sizeof t, "files");
    return !strcmp(F.cwd, t);
}
static int to_trash(const char *path) {
    char files[PATH_MAX], info[PATH_MAX], dst[PATH_MAX], ipath[PATH_MAX + 32];
    trash_path(files, sizeof files, "files");
    trash_path(info, sizeof info, "info");
    const char *const mk[] = { "mkdir", "-p", files, info, NULL };
    run_wait(mk);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    free_name(dst, sizeof dst, files, base);
    const char *name = strrchr(dst, '/') + 1;
    snprintf(ipath, sizeof ipath, "%s/%s.trashinfo", info, name);
    FILE *f = fopen(ipath, "w");
    if (!f) return 1;
    char *esc = g_uri_escape_string(path, "/", FALSE), date[32];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &tm);
    fprintf(f, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", esc, date);
    fclose(f);
    g_free(esc);
    int rc = rename(path, dst) == 0 ? 0 : ({ const char *const a[] = { "mv", "-n", path, dst, NULL }; run_wait(a); });
    if (rc) unlink(ipath);
    return rc;
}
static void trash_selected(void) {
    if (F.sel < 0) return;
    char p[PATH_MAX], name[256];
    join(p, sizeof p, F.cwd, F.e[F.sel].name);
    snprintf(name, sizeof name, "%s", F.e[F.sel].name);
    int rc = to_trash(p);
    load();
    if (rc) snprintf(F.status, sizeof F.status, "Could not move \"%s\" to the Trash", name);
    else snprintf(F.status, sizeof F.status, "Moved \"%s\" to the Trash", name);
}
static void trash_info_path(char *out, size_t n, const char *name) {
    char info[PATH_MAX];
    trash_path(info, sizeof info, "info");
    snprintf(out, n, "%s/%s.trashinfo", info, name);
}
static bool trash_origin(const char *name, char *out, size_t n) {    /* where a trashed item came from */
    char ip[PATH_MAX + 32], line[PATH_MAX * 3];
    trash_info_path(ip, sizeof ip, name);
    FILE *f = fopen(ip, "r");
    bool ok = false;
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "Path=", 5)) {
            line[strcspn(line, "\r\n")] = 0;
            char *raw = g_uri_unescape_string(line + 5, NULL);
            if (raw) { snprintf(out, n, "%s", raw); ok = true; g_free(raw); }
        }
    if (f) fclose(f);
    return ok;
}
static void trash_restore(void) {
    if (F.sel < 0) return;
    char name[256], orig[PATH_MAX], src[PATH_MAX], dst[PATH_MAX], ip[PATH_MAX + 32];
    snprintf(name, sizeof name, "%s", F.e[F.sel].name);
    if (!trash_origin(name, orig, sizeof orig)) { snprintf(F.status, sizeof F.status, "Do not know where \"%s\" came from", name); return; }
    char *dir = g_path_get_dirname(orig), *base = g_path_get_basename(orig);
    const char *const mk[] = { "mkdir", "-p", dir, NULL };
    run_wait(mk);
    join(src, sizeof src, F.cwd, name);
    free_name(dst, sizeof dst, dir, base);
    int rc = rename(src, dst) == 0 ? 0 : ({ const char *const a[] = { "mv", "-n", src, dst, NULL }; run_wait(a); });
    if (!rc) { trash_info_path(ip, sizeof ip, name); unlink(ip); }
    load();
    snprintf(F.status, sizeof F.status, rc ? "Could not restore \"%s\"" : "Restored \"%s\" to %s", name, dir);
    g_free(dir);
    g_free(base);
}
static void trash_empty(void) {
    char t[PATH_MAX], files[PATH_MAX], info[PATH_MAX];
    trash_path(t, sizeof t, "");
    trash_path(files, sizeof files, "files");
    trash_path(info, sizeof info, "info");
    const char *const a[] = { "rm", "-rf", "--", files, info, NULL };
    run_wait(a);
    const char *const mk[] = { "mkdir", "-p", files, info, NULL };
    run_wait(mk);
    load();
    snprintf(F.status, sizeof F.status, "The Trash is empty");
}
static int trash_count(void) {
    char files[PATH_MAX];
    trash_path(files, sizeof files, "files");
    DIR *d = opendir(files);
    int n = 0;
    struct dirent *de;
    while (d && (de = readdir(d))) if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) n++;
    if (d) closedir(d);
    return n;
}

/* ---------- archives ---------- */
static int archive_type(const char *name) {               /* 1 zip, 2 tar (any compression), 0 none */
    const char *e = ext_of(name);
    if (!strcasecmp(e, "zip")) return 1;
    if (ext_in(e, "tar tgz txz tbz tbz2 tzst") || strcasestr(name, ".tar.")) return 2;
    return 0;
}
static void extract(struct entry *e) {
    char p[PATH_MAX], stem[256], dst[PATH_MAX];
    join(p, sizeof p, F.cwd, e->name);
    snprintf(stem, sizeof stem, "%s", e->name);
    char *t = strcasestr(stem, ".tar.");
    if (t) *t = 0;
    else if ((t = strrchr(stem, '.')) && t != stem) *t = 0;
    free_name(dst, sizeof dst, F.cwd, stem);
    if (mkdir(dst, 0755)) { snprintf(F.status, sizeof F.status, "Cannot create %s", dst); return; }
    int rc;
    if (archive_type(e->name) == 1) { const char *const a[] = { "python3", "-m", "zipfile", "-e", p, dst, NULL }; rc = run_wait(a); }
    else { const char *const a[] = { "tar", "-xf", p, "-C", dst, NULL }; rc = run_wait(a); }
    const char *b = strrchr(dst, '/') + 1;
    char keep[256];
    snprintf(keep, sizeof keep, "%s", b);
    load();
    for (int i = 0; i < F.n; i++) if (!strcmp(F.e[i].name, keep)) F.sel = i;
    snprintf(F.status, sizeof F.status, rc ? "Could not extract everything from \"%s\"" : "Extracted \"%s\" to %s", e->name, keep);
}
static void compress(struct entry *e) {
    char src[PATH_MAX], zipname[300], dst[PATH_MAX];
    join(src, sizeof src, F.cwd, e->name);
    snprintf(zipname, sizeof zipname, "%s.zip", e->name);
    free_name(dst, sizeof dst, F.cwd, zipname);
    const char *const a[] = { "python3", "-m", "zipfile", "-c", dst, src, NULL };
    int rc = run_wait(a);
    char keep[256];
    snprintf(keep, sizeof keep, "%s", strrchr(dst, '/') + 1);
    load();
    for (int i = 0; i < F.n; i++) if (!strcmp(F.e[i].name, keep)) F.sel = i;
    snprintf(F.status, sizeof F.status, rc ? "Could not compress \"%s\"" : "Made %s", rc ? e->name : keep);
}

/* ---------- thumbnails (pictures: gdk-pixbuf, videos: a frame from ffmpeg, cached in ~/.cache) ---------- */
struct thumb { char path[PATH_MAX]; time_t mtime; cairo_surface_t *s; bool failed, pending; };
static struct thumb TH[192];
static int nth_next;
static bool thumbs_pending;
static cairo_surface_t *pixbuf_surface(GdkPixbuf *pb) {
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), ch = gdk_pixbuf_get_n_channels(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *px = gdk_pixbuf_read_pixels(pb);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    unsigned char *d = cairo_image_surface_get_data(s);
    int ds = cairo_image_surface_get_stride(s);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar *p = px + y * rs + x * ch;
            unsigned a = ch == 4 ? p[3] : 255;
            uint32_t v = a << 24 | (p[0] * a / 255) << 16 | (p[1] * a / 255) << 8 | (p[2] * a / 255);
            *(uint32_t *)(d + y * ds + x * 4) = v;
        }
    cairo_surface_mark_dirty(s);
    return s;
}
static void thumb_cache_file(char *out, size_t n, const char *path, time_t mtime) {
    char key[PATH_MAX + 32];
    snprintf(key, sizeof key, "%s:%ld", path, (long)mtime);
    char *md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, key, -1);
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.cache/vana-thumbs/%s.png", home ? home : "/root", md5);
    g_free(md5);
}
static cairo_surface_t *thumb_get(const char *path, struct entry *e, int *budget) {
    if (e->kind != K_IMAGE && e->kind != K_VIDEO) return NULL;
    for (int i = 0; i < (int)(sizeof TH / sizeof TH[0]); i++) {
        struct thumb *t = &TH[i];
        if (t->mtime != e->mtime || strcmp(t->path, path)) continue;
        if (t->pending) {                                  /* ffmpeg still working? */
            char cf[PATH_MAX];
            thumb_cache_file(cf, sizeof cf, path, e->mtime);
            if (access(cf, R_OK) == 0) {
                t->pending = false;
                t->s = cairo_image_surface_create_from_png(cf);
                if (cairo_surface_status(t->s)) { cairo_surface_destroy(t->s); t->s = NULL; t->failed = true; }
            } else thumbs_pending = true;
        }
        return t->s;
    }
    if (*budget <= 0) { thumbs_pending = true; return NULL; }
    (*budget)--;
    struct thumb *t = &TH[nth_next];
    nth_next = (nth_next + 1) % (int)(sizeof TH / sizeof TH[0]);
    if (t->s) cairo_surface_destroy(t->s);
    memset(t, 0, sizeof *t);
    snprintf(t->path, sizeof t->path, "%s", path);
    t->mtime = e->mtime;
    if (e->kind == K_IMAGE) {
        if (e->size > 40 << 20) { t->failed = true; return NULL; }
        GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(path, 144, 120, TRUE, NULL);
        if (!pb) { t->failed = true; return NULL; }
        GdkPixbuf *o = gdk_pixbuf_apply_embedded_orientation(pb);
        t->s = pixbuf_surface(o ? o : pb);
        if (o) g_object_unref(o);
        g_object_unref(pb);
        return t->s;
    }
    char cf[PATH_MAX];
    thumb_cache_file(cf, sizeof cf, path, e->mtime);
    if (access(cf, R_OK) == 0) {
        t->s = cairo_image_surface_create_from_png(cf);
        if (cairo_surface_status(t->s)) { cairo_surface_destroy(t->s); t->s = NULL; t->failed = true; }
        return t->s;
    }
    if (!have("ffmpeg")) { t->failed = true; return NULL; }
    char dir[PATH_MAX], tmp[PATH_MAX + 8];
    snprintf(dir, sizeof dir, "%s", cf);
    *strrchr(dir, '/') = 0;
    const char *const mk[] = { "mkdir", "-p", dir, NULL };
    run_wait(mk);
    snprintf(tmp, sizeof tmp, "%s.tmp.png", cf);
    char cmd[PATH_MAX * 4];
    char *qp = g_shell_quote(path), *qt = g_shell_quote(tmp), *qc = g_shell_quote(cf);
    snprintf(cmd, sizeof cmd, "ffmpeg -nostdin -loglevel quiet -y -ss 1 -i %s -frames:v 1 -vf scale=160:-2 %s "
             "|| ffmpeg -nostdin -loglevel quiet -y -i %s -frames:v 1 -vf scale=160:-2 %s; mv -f %s %s 2>/dev/null || touch %s",
             qp, qt, qp, qt, qt, qc, qc);
    g_free(qp); g_free(qt); g_free(qc);
    const char *const a[] = { "sh", "-c", cmd, NULL };
    run_bg(a);
    t->pending = true;
    thumbs_pending = true;
    return NULL;
}
static void draw_thumb(cairo_t *cr, cairo_surface_t *s, double x, double y, double bw, double bh) {
    double iw = cairo_image_surface_get_width(s), ih = cairo_image_surface_get_height(s);
    if (iw < 1 || ih < 1) return;
    double sc = fmin(bw / iw, bh / ih), dw = iw * sc, dh = ih * sc, dx = x + (bw - dw) / 2, dy = y + (bh - dh) / 2;
    cairo_save(cr);
    cairo_rectangle(cr, dx, dy, dw, dh);
    cairo_clip(cr);
    cairo_translate(cr, dx, dy);
    cairo_scale(cr, sc, sc);
    cairo_set_source_surface(cr, s, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_set_source_rgba(cr, CYAN, 0.7);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, dx + 0.5, dy + 0.5, dw - 1, dh - 1);
    cairo_stroke(cr);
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
    if (n < max) {
        snprintf(p[n].label, sizeof p[n].label, "Trash");
        trash_path(p[n].path, sizeof p[n].path, "files");
        const char *const mk[] = { "mkdir", "-p", p[n].path, NULL };
        if (access(p[n].path, F_OK)) run_wait(mk);
        p[n++].glyph = 9;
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
static void props_dialog(vui *u, cairo_t *cr, int w, int h);
static void dialog(vui *u, cairo_t *cr, int w, int h) {
    if (F.dlg == D_PROPS) { props_dialog(u, cr, w, h); return; }
    cairo_set_source_rgba(cr, NIGHT, 0.6);
    cairo_paint(cr);
    double dw = 460, dh = F.dlg == D_INFO ? 190 : 180, dx = (w - dw) / 2, dy = (h - dh) / 2;
    vui_panel(cr, dx, dy, dw, dh, 18);
    cairo_set_source_rgba(cr, NIGHT, 0.9);
    cairo_rectangle(cr, dx + 2, dy + 2, dw - 4, dh - 4);
    cairo_fill(cr);
    vui_panel(cr, dx, dy, dw, dh, 18);
    const char *title = F.dlg == D_RENAME ? "Rename" : F.dlg == D_NEWDIR ? "New folder" :
                        F.dlg == D_NEWFILE ? "New text file" : F.dlg == D_DELETE ? "Delete" :
                        F.dlg == D_EMPTY ? "Empty Trash" : "Files";
    text(cr, title, "DejaVu Sans Bold Oblique 17px", dx + 24, dy + 32, 0, 0.93, 0.93, 1, 1, 0);
    bool ok = false, cancel = vui_key(u, XKB_KEY_Escape);
    if (F.dlg == D_RENAME || F.dlg == D_NEWDIR || F.dlg == D_NEWFILE) {
        vui_focus(u, 900);
        ok = vui_entry(u, cr, 900, dx + 24, dy + 62, dw - 48, 40, F.dlg_buf, sizeof F.dlg_buf, "Name", false);
    } else vui_wrap(cr, F.dlg_msg, dx + 24, dy + 56, dw - 48, 4, 0.9);
    double by = dy + dh - 56;
    if (F.dlg == D_INFO) {
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, "OK", VUI_PRIMARY) || vui_key(u, XKB_KEY_Return)) cancel = true;
    } else {
        if (vui_button(u, cr, dx + dw - 254, by, 110, 36, "Cancel", VUI_NORMAL)) cancel = true;
        bool danger = F.dlg == D_DELETE || F.dlg == D_EMPTY;
        const char *lbl = F.dlg == D_DELETE ? "Delete" : F.dlg == D_EMPTY ? "Empty" :
                          F.dlg == D_NEWDIR || F.dlg == D_NEWFILE ? "Create" : "Rename";
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, lbl, danger ? VUI_DANGER : VUI_PRIMARY)) ok = true;
        if (danger && vui_key(u, XKB_KEY_Return)) ok = true;
    }
    if (ok) {
        if (F.dlg == D_DELETE) {
            char ip[PATH_MAX + 32], name[256];
            snprintf(name, sizeof name, "%s", F.sel >= 0 ? F.e[F.sel].name : "");
            bool t = in_trash();
            do_delete();
            if (t && name[0]) { trash_info_path(ip, sizeof ip, name); unlink(ip); }
        } else if (F.dlg == D_EMPTY) trash_empty();
        else if (F.dlg_buf[0] && !strchr(F.dlg_buf, '/')) {
            char p[PATH_MAX];
            join(p, sizeof p, F.cwd, F.dlg_buf);
            if (F.dlg == D_NEWDIR && mkdir(p, 0755)) snprintf(F.status, sizeof F.status, "Cannot create folder: %s", strerror(errno));
            if (F.dlg == D_NEWFILE) {
                int fd = open(p, O_WRONLY | O_CREAT | O_EXCL, 0644);
                if (fd < 0) snprintf(F.status, sizeof F.status, "Cannot create file: %s", strerror(errno));
                else close(fd);
            }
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

enum act { A_OPEN, A_NOTEPAD, A_VIEWER, A_BROWSER, A_TERMINAL, A_RENAME, A_COPY, A_CUT, A_COPYPATH, A_COMPRESS,
           A_EXTRACT, A_TRASH, A_DELETE, A_PROPS, A_RESTORE, A_NEWDIR, A_NEWFILE, A_PASTE, A_TERMHERE, A_HIDDEN,
           A_EMPTY, A_SEP };
static void ask_delete(void) {
    F.dlg = D_DELETE;
    snprintf(F.dlg_msg, sizeof F.dlg_msg, "Delete \"%s\" for good? This cannot be undone.", F.e[F.sel].name);
}
static void act(vui *u, enum act a) {
    char p[PATH_MAX] = "";
    struct entry *e = F.sel >= 0 ? &F.e[F.sel] : NULL;
    if (e) join(p, sizeof p, F.cwd, e->name);
    switch (a) {
    case A_OPEN: if (e) open_entry(e); break;
    case A_NOTEPAD: { const char *const v[] = { "vana-notepad", p, NULL }; run_bg(v); break; }
    case A_VIEWER: { const char *const v[] = { "vana-viewer", p, NULL }; run_bg(v); break; }
    case A_BROWSER: {
        char *uri = g_filename_to_uri(p, NULL, NULL);
        const char *const v[] = { "vana-browser", uri ? uri : p, NULL };
        run_bg(v);
        g_free(uri);
        break;
    }
    case A_TERMINAL: { const char *const v[] = { "foot", "-D", F.cwd, "--hold", p, NULL }; run_bg(v); break; }
    case A_RENAME: F.dlg = D_RENAME; snprintf(F.dlg_buf, sizeof F.dlg_buf, "%s", e->name); break;
    case A_COPY: case A_CUT:
        snprintf(F.clip, sizeof F.clip, "%s", p);
        F.clip_cut = a == A_CUT;
        snprintf(F.status, sizeof F.status, "%s \"%s\" — paste with Ctrl+V", a == A_CUT ? "Cut" : "Copied", e->name);
        break;
    case A_COPYPATH: vui_copy(u, p); snprintf(F.status, sizeof F.status, "Copied the path: %s", p); break;
    case A_COMPRESS: compress(e); break;
    case A_EXTRACT: extract(e); break;
    case A_TRASH: trash_selected(); break;
    case A_DELETE: ask_delete(); break;
    case A_PROPS: F.dlg = D_PROPS; break;
    case A_RESTORE: trash_restore(); break;
    case A_NEWDIR: F.dlg = D_NEWDIR; snprintf(F.dlg_buf, sizeof F.dlg_buf, "New folder"); break;
    case A_NEWFILE: F.dlg = D_NEWFILE; snprintf(F.dlg_buf, sizeof F.dlg_buf, "New text file.txt"); break;
    case A_PASTE: paste(); break;
    case A_TERMHERE: { const char *const v[] = { "foot", "-D", F.cwd, NULL }; run_bg(v); break; }
    case A_HIDDEN: F.hidden = !F.hidden; load(); break;
    case A_EMPTY:
        F.dlg = D_EMPTY;
        snprintf(F.dlg_msg, sizeof F.dlg_msg, "Delete everything in the Trash for good? This cannot be undone.");
        break;
    case A_SEP: break;
    }
}
static void context_menu(vui *u, cairo_t *cr, int w, int h) {
    struct { const char *label; enum act a; bool dim; } it[24];
    int n = 0;
#define ADD(l, x, d) do { it[n].label = (l); it[n].a = (x); it[n].dim = (d); n++; } while (0)
    struct entry *e = F.sel >= 0 ? &F.e[F.sel] : NULL;
    bool trash = in_trash();
    if (F.menu == M_ITEM && e) {
        if (trash) {
            ADD("Restore", A_RESTORE, false);
            ADD("Delete for good", A_DELETE, false);
            ADD("", A_SEP, false);
            ADD("Properties", A_PROPS, false);
        } else {
            ADD(e->kind == K_DIR ? "Open" : e->kind == K_EXE ? "Run with Wine" : "Open", A_OPEN, false);
            bool html = ext_in(ext_of(e->name), "html htm xhtml svg");
            if (e->kind != K_DIR && (e->kind == K_TEXT || e->kind == K_SCRIPT || e->kind == K_FILE || html))
                ADD("Open with Notepad", A_NOTEPAD, false);
            if (e->kind == K_IMAGE || e->kind == K_VIDEO || e->kind == K_AUDIO) ADD("Open in Viewer", A_VIEWER, false);
            if (html || e->kind == K_IMAGE || !strcasecmp(ext_of(e->name), "pdf")) ADD("Open in Browser", A_BROWSER, false);
            if ((e->kind == K_SCRIPT || e->kind == K_FILE) && access(F.cwd, R_OK) == 0) ADD("Run in terminal", A_TERMINAL, false);
            if (archive_type(e->name)) ADD("Extract here", A_EXTRACT, false);
            ADD("", A_SEP, false);
            ADD("Cut", A_CUT, false);
            ADD("Copy", A_COPY, false);
            ADD("Copy path", A_COPYPATH, false);
            ADD("Rename", A_RENAME, false);
            if (!archive_type(e->name) || e->kind == K_DIR) ADD("Compress to .zip", A_COMPRESS, false);
            ADD("", A_SEP, false);
            ADD("Move to Trash", A_TRASH, false);
            ADD("Delete for good", A_DELETE, false);
            ADD("Properties", A_PROPS, false);
        }
    } else if (trash) {
        ADD("Empty Trash", A_EMPTY, trash_count() == 0);
        ADD(F.hidden ? "Hide hidden files" : "Show hidden files", A_HIDDEN, false);
    } else {
        ADD("New folder", A_NEWDIR, false);
        ADD("New text file", A_NEWFILE, false);
        ADD("Paste", A_PASTE, !F.clip[0]);
        ADD("", A_SEP, false);
        ADD("Open terminal here", A_TERMHERE, false);
        ADD(F.hidden ? "Hide hidden files" : "Show hidden files", A_HIDDEN, false);
    }
#undef ADD
    double mw = 220, rh = 32, sh = 9, mh = 12;
    for (int i = 0; i < n; i++) mh += it[i].a == A_SEP ? sh : rh;
    double x = F.menu_x, y = F.menu_y;
    if (x + mw > w) x = w - mw - 4;
    if (y + mh > h) y = h - mh - 4;
    if (y < 4) y = 4;
    vui_panel(cr, x, y, mw, mh, 10);
    cairo_set_source_rgba(cr, NIGHT, 0.94);
    cairo_rectangle(cr, x + 2, y + 2, mw - 4, mh - 4);
    cairo_fill(cr);
    vui_panel(cr, x, y, mw, mh, 10);
    int hit = -1;
    double ry = y + 6;
    for (int i = 0; i < n; i++) {
        if (it[i].a == A_SEP) {
            cairo_set_source_rgba(cr, CYAN, 0.25);
            cairo_rectangle(cr, x + 14, ry + sh / 2, mw - 28, 1);
            cairo_fill(cr);
            ry += sh;
            continue;
        }
        if (vui_row(u, cr, x + 4, ry, mw - 8, rh, false) && !it[i].dim) hit = i;
        bool danger = it[i].a == A_DELETE || it[i].a == A_EMPTY;
        text(cr, it[i].label, "DejaVu Sans 13px", x + 20, ry + rh / 2, mw - 30, danger ? 1.0 : 1, danger ? 0.45 : 1,
             danger ? 0.7 : 1, it[i].dim ? 0.35 : 0.95, 0);
        ry += rh;
    }
    bool outside = (vui_clicked(u, 0, 0, w, h) || vui_rclicked(u, 0, 0, w, h)) && !vui_hover(u, x, y, mw, mh);
    if (hit >= 0 || outside || vui_key(u, XKB_KEY_Escape)) {
        F.menu = M_NONE;
        if (hit >= 0) act(u, it[hit].a);
    }
    vui_redraw(u);
}

/* properties of the selected item */
static void props_dialog(vui *u, cairo_t *cr, int w, int h) {
    struct entry *e = F.sel >= 0 ? &F.e[F.sel] : NULL;
    if (!e) { F.dlg = D_NONE; return; }
    static char cached[PATH_MAX];
    static char dsize[64];
    char p[PATH_MAX];
    join(p, sizeof p, F.cwd, e->name);
    if (strcmp(cached, p)) {                                /* folder size: du once per item */
        snprintf(cached, sizeof cached, "%s", p);
        dsize[0] = 0;
        if (e->kind == K_DIR) {
            char *q = g_shell_quote(p), cmd[PATH_MAX + 64];
            snprintf(cmd, sizeof cmd, "du -sb %s 2>/dev/null; find %s -mindepth 1 2>/dev/null | wc -l", q, q);
            g_free(q);
            FILE *f = popen(cmd, "r");
            long long bytes = 0, items = 0;
            if (f) { if (fscanf(f, "%lld%*[^\n]%lld", &bytes, &items) < 1) bytes = 0; pclose(f); }
            char hb[32];
            human((off_t)bytes, hb, sizeof hb);
            snprintf(dsize, sizeof dsize, "%s (%lld items)", hb, items);
        }
    }
    struct stat st;
    bool ok = lstat(p, &st) == 0;
    static const char *kinds[] = { [K_DIR] = "Folder", [K_FILE] = "File", [K_TEXT] = "Text", [K_IMAGE] = "Picture",
                                   [K_AUDIO] = "Music / sound", [K_VIDEO] = "Video", [K_ARCHIVE] = "Archive",
                                   [K_EXE] = "Windows program", [K_SCRIPT] = "Script", [K_DOC] = "Document" };
    char size[64], mod[64] = "", perm[16] = "----------", owner[96] = "", where[PATH_MAX] = "";
    if (e->kind == K_DIR) snprintf(size, sizeof size, "%s", dsize);
    else { human(e->size, size, sizeof size); char b[32]; snprintf(b, sizeof b, " (%lld bytes)", (long long)e->size); strncat(size, b, sizeof size - strlen(size) - 1); }
    if (ok) {
        struct tm t;
        localtime_r(&st.st_mtime, &t);
        strftime(mod, sizeof mod, "%A, %d. %B %Y, %H:%M", &t);
        const char *c = "rwxrwxrwx";
        perm[0] = S_ISDIR(st.st_mode) ? 'd' : S_ISLNK(st.st_mode) ? 'l' : '-';
        for (int i = 0; i < 9; i++) perm[i + 1] = st.st_mode & (0400 >> i) ? c[i] : '-';
        struct passwd *pw = getpwuid(st.st_uid);
        struct group *gr = getgrgid(st.st_gid);
        snprintf(owner, sizeof owner, "%s / %s", pw ? pw->pw_name : "?", gr ? gr->gr_name : "?");
    }
    if (in_trash()) trash_origin(e->name, where, sizeof where);
    else snprintf(where, sizeof where, "%s", F.cwd);
    cairo_set_source_rgba(cr, NIGHT, 0.6);
    cairo_paint(cr);
    double dw = 520, dh = 330, dx = (w - dw) / 2, dy = (h - dh) / 2;
    vui_panel(cr, dx, dy, dw, dh, 18);
    cairo_set_source_rgba(cr, NIGHT, 0.94);
    cairo_rectangle(cr, dx + 2, dy + 2, dw - 4, dh - 4);
    cairo_fill(cr);
    vui_panel(cr, dx, dy, dw, dh, 18);
    file_icon(cr, e, dx + 22, dy + 18, 52);
    text(cr, e->name, "DejaVu Sans Bold Oblique 17px", dx + 88, dy + 44, dw - 110, 0.93, 0.93, 1, 1, 0);
    const char *lab[] = { "Type", "Size", "Modified", in_trash() ? "Came from" : "Folder", "Owner", "Permissions" };
    const char *val[] = { e->link ? "Link" : kinds[e->kind], size, mod, where, owner, perm };
    for (int i = 0; i < 6; i++) {
        text(cr, lab[i], "DejaVu Sans Bold 12px", dx + 28, dy + 100 + i * 30, 110, CYAN, 0.9, 0);
        text(cr, val[i], i == 5 ? "DejaVu Sans Mono 12px" : "DejaVu Sans 12px", dx + 140, dy + 100 + i * 30, dw - 170, 1, 1, 1, 0.92, 0);
    }
    if (vui_button(u, cr, dx + dw - 134, dy + dh - 56, 110, 36, "Close", VUI_PRIMARY) || vui_key(u, XKB_KEY_Escape) ||
        vui_key(u, XKB_KEY_Return)) { F.dlg = D_NONE; cached[0] = 0; }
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
        } else if (pl[i].glyph == 9) {                    /* trash can */
            bool full = trash_count() > 0;
            cairo_set_source_rgba(cr, full ? 1.0 : 0.25, full ? 0.17 : 0.84, full ? 0.84 : 1.0, 0.95);
            cairo_set_line_width(cr, 1.6);
            cairo_move_to(cr, 22, y + 11); cairo_line_to(cr, 42, y + 11);
            cairo_move_to(cr, 28, y + 11); cairo_line_to(cr, 29, y + 8); cairo_line_to(cr, 35, y + 8); cairo_line_to(cr, 36, y + 11);
            cairo_move_to(cr, 24, y + 13); cairo_line_to(cr, 26, y + 28); cairo_line_to(cr, 38, y + 28); cairo_line_to(cr, 40, y + 13);
            cairo_move_to(cr, 30, y + 16); cairo_line_to(cr, 30, y + 25);
            cairo_move_to(cr, 34, y + 16); cairo_line_to(cr, 34, y + 25);
            cairo_stroke(cr);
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
    int budget = 4;                                        /* thumbnails made per frame (the rest next frame) */
    thumbs_pending = false;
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
        char tp[PATH_MAX];
        join(tp, sizeof tp, F.cwd, e->name);
        cairo_surface_t *th = thumb_get(tp, e, &budget);
        if (F.list_view) {
            if (th) draw_thumb(cr, th, x + 10, y + 3, 30, 28);
            else file_icon(cr, e, x + 12, y + 4, 26);
            text(cr, e->name, "DejaVu Sans 13px", x + 44, y + ih / 2, iw - 360, 1, 1, 1, 0.95, 0);
            char sz[32] = "", tm[32];
            if (e->kind != K_DIR) human(e->size, sz, sizeof sz);
            struct tm t;
            localtime_r(&e->mtime, &t);
            strftime(tm, sizeof tm, "%d.%m.%Y %H:%M", &t);
            text(cr, sz, "DejaVu Sans 12px", cx + cw - 280, y + ih / 2, 100, 1, 1, 1, 0.75, 0);
            text(cr, tm, "DejaVu Sans 12px", cx + cw - 170, y + ih / 2, 160, 1, 1, 1, 0.75, 0);
        } else {
            if (th) {
                draw_thumb(cr, th, x + 6, y + 4, iw - 12, 64);
                if (e->kind == K_VIDEO) {                    /* play mark on video thumbnails */
                    double mx = x + iw / 2, my = y + 36;
                    cairo_arc(cr, mx, my, 12, 0, 2 * M_PI);
                    cairo_set_source_rgba(cr, NIGHT, 0.7);
                    cairo_fill(cr);
                    cairo_move_to(cr, mx - 4, my - 6); cairo_line_to(cr, mx + 7, my); cairo_line_to(cr, mx - 4, my + 6);
                    cairo_close_path(cr);
                    cairo_set_source_rgb(cr, 1, 1, 1);
                    cairo_fill(cr);
                }
            } else file_icon(cr, e, x + (iw - 60) / 2, y + 6, 60);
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
    if (thumbs_pending) vui_every(u, 400); else vui_every(u, 0);
    if (F.n == 0 && in_trash()) text(cr, "The Trash is empty",  "DejaVu Sans Oblique 14px", cx, ay + 60, cw, 1, 1, 1, 0.5, 1);
    else if (F.n == 0) text(cr, "This folder is empty", "DejaVu Sans Oblique 14px", cx, ay + 60, cw, 1, 1, 1, 0.5, 1);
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
            if (in_trash()) ask_delete();
            else trash_selected();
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
            if (vui_key(u, XKB_KEY_n)) act(u, A_NEWDIR);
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
    if (in_trash()) vui_set_title(u, "Trash");
    else {
        const char *home = getenv("HOME");
        size_t hl = home ? strlen(home) : 0;
        char t[PATH_MAX + 2];
        if (hl > 1 && !strncmp(F.cwd, home, hl) && (F.cwd[hl] == '/' || !F.cwd[hl])) snprintf(t, sizeof t, "~%s", F.cwd + hl);
        else snprintf(t, sizeof t, "%s", F.cwd);
        vui_set_title(u, t);
    }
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
    if (argc > 2 && !strcmp(argv[1], "--open")) {          /* open one file like a double click, no window */
        char *dir = g_path_get_dirname(argv[2]), *base = g_path_get_basename(argv[2]);
        snprintf(F.cwd, sizeof F.cwd, "%s", dir);
        struct stat st;
        struct entry e = {0};
        snprintf(e.name, sizeof e.name, "%s", base);
        bool ok = stat(argv[2], &st) == 0;
        e.kind = kind_of(base, ok && S_ISDIR(st.st_mode), ok ? st.st_mode : 0);
        e.size = ok ? st.st_size : 0;
        g_free(dir);
        g_free(base);
        if (e.kind == K_DIR) { const char *const a[] = { "vana-files", argv[2], NULL }; run_bg(a); return 0; }
        open_entry(&e);
        if (F.dlg == D_INFO) { const char *const a[] = { "vana-notify", "Files", F.dlg_msg, NULL }; run_bg(a); }
        return 0;
    }
    go(argc > 1 ? argv[1] : home, true);
    vui *u = vui_create("vana-files", "Files", 980, 620);
    vui_on_drop(u, on_drop);
    vui_run(u, draw, NULL);
    return 0;
}
