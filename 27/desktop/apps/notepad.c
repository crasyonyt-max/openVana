/* openVana 27 — Notepad: the text editor of the desktop.
 * Line numbers, selection with mouse and keyboard, the shared clipboard, undo/redo,
 * find, auto-indent, and a "save changes?" question before closing. */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "vanaui.h"

#define FONT "DejaVu Sans Mono 14px"
#define TAB 4
#define LINE_H 21.0
#define TOP 58.0          /* toolbar height */
#define BOTTOM 30.0       /* status bar height */
#define MAXUNDO 200

typedef struct { char *s; int n, cap; } line;

enum { D_NONE, D_OPEN, D_SAVEAS, D_ASK_CLOSE, D_ASK_NEW, D_ASK_OPEN, D_INFO };

static struct {
    line *l;
    int nl, capl;
    int cl, cc;                 /* cursor: line, byte offset */
    int al, ac;                 /* selection anchor */
    bool sel;
    int want_col;               /* column kept while moving up/down */
    double sx, sy;              /* scroll (px) */
    double cw;                  /* character width */
    char path[PATH_MAX];
    bool modified;
    char *undo[MAXUNDO]; int ucur[MAXUNDO][2]; int nundo;
    char *redo[MAXUNDO]; int rcur[MAXUNDO][2]; int nredo;
    int last_edit;              /* 1 typing, 2 deleting, 0 other (groups undo steps) */
    time_t last_edit_t;
    bool find_open, find_focus;
    char find[256];
    int dlg;
    char dlg_buf[PATH_MAX];
    char dlg_msg[512];
    char status[256];
    bool dragging;
    bool closing;
} E;

/* ---------- buffer ---------- */
static void line_reserve(line *ln, int n) {
    if (n + 1 <= ln->cap) return;
    ln->cap = (n + 1) * 2 < 32 ? 32 : (n + 1) * 2;
    ln->s = realloc(ln->s, ln->cap);
}
static void insert_lines(int at, int count) {
    if (E.nl + count > E.capl) {
        E.capl = (E.nl + count) * 2;
        E.l = realloc(E.l, E.capl * sizeof *E.l);
    }
    memmove(E.l + at + count, E.l + at, (E.nl - at) * sizeof *E.l);
    for (int i = 0; i < count; i++) { E.l[at + i] = (line){0}; line_reserve(&E.l[at + i], 0); E.l[at + i].s[0] = 0; }
    E.nl += count;
}
static void remove_lines(int at, int count) {
    for (int i = 0; i < count; i++) free(E.l[at + i].s);
    memmove(E.l + at, E.l + at + count, (E.nl - at - count) * sizeof *E.l);
    E.nl -= count;
}
static void set_text(const char *t) {
    for (int i = 0; i < E.nl; i++) free(E.l[i].s);
    E.nl = 0;
    insert_lines(0, 1);
    int cur = 0;
    for (const char *p = t; *p; p++) {
        if (*p == '\n') { insert_lines(++cur, 1); continue; }
        if (*p == '\r' && p[1] == '\n') continue;
        line *ln = &E.l[cur];
        line_reserve(ln, ln->n + 1);
        ln->s[ln->n++] = *p;
        ln->s[ln->n] = 0;
    }
}
static char *get_range(int l1, int c1, int l2, int c2) {
    size_t total = 1;
    for (int i = l1; i <= l2; i++) total += E.l[i].n + 1;
    char *out = malloc(total), *o = out;
    for (int i = l1; i <= l2; i++) {
        int a = i == l1 ? c1 : 0, b = i == l2 ? c2 : E.l[i].n;
        memcpy(o, E.l[i].s + a, b - a);
        o += b - a;
        if (i < l2) *o++ = '\n';
    }
    *o = 0;
    return out;
}
static char *get_text(void) { return get_range(0, 0, E.nl - 1, E.l[E.nl - 1].n); }

static void sel_bounds(int *l1, int *c1, int *l2, int *c2) {
    if (E.al < E.cl || (E.al == E.cl && E.ac < E.cc)) { *l1 = E.al; *c1 = E.ac; *l2 = E.cl; *c2 = E.cc; }
    else { *l1 = E.cl; *c1 = E.cc; *l2 = E.al; *c2 = E.ac; }
}
static bool has_sel(void) { return E.sel && (E.al != E.cl || E.ac != E.cc); }

/* ---------- undo ---------- */
static void push_state(char **stack, int (*cur)[2], int *n) {
    if (*n == MAXUNDO) { free(stack[0]); memmove(stack, stack + 1, (MAXUNDO - 1) * sizeof *stack);
                         memmove(cur, cur + 1, (MAXUNDO - 1) * sizeof *cur); (*n)--; }
    stack[*n] = get_text();
    cur[*n][0] = E.cl; cur[*n][1] = E.cc;
    (*n)++;
}
static void before_edit(int kind) {
    time_t now = time(NULL);
    if (kind == 0 || kind != E.last_edit || now - E.last_edit_t > 2 || E.nundo == 0) {
        push_state(E.undo, E.ucur, &E.nundo);
        for (int i = 0; i < E.nredo; i++) free(E.redo[i]);
        E.nredo = 0;
    }
    E.last_edit = kind;
    E.last_edit_t = now;
    E.modified = true;
}
static void restore(char **from, int (*fc)[2], int *nf, char **to, int (*tc)[2], int *nt) {
    if (!*nf) return;
    push_state(to, tc, nt);
    (*nf)--;
    set_text(from[*nf]);
    free(from[*nf]);
    E.cl = fc[*nf][0] < E.nl ? fc[*nf][0] : E.nl - 1;
    E.cc = fc[*nf][1] <= E.l[E.cl].n ? fc[*nf][1] : E.l[E.cl].n;
    E.sel = false;
    E.last_edit = 0;
    E.modified = true;
}

/* ---------- editing ---------- */
static void delete_range(int l1, int c1, int l2, int c2) {
    line *a = &E.l[l1], *b = &E.l[l2];
    int tail = b->n - c2;
    line_reserve(a, c1 + tail);
    memmove(a->s + c1, b->s + c2, tail);
    a->n = c1 + tail;
    a->s[a->n] = 0;
    if (l2 > l1) remove_lines(l1 + 1, l2 - l1);
    E.cl = l1; E.cc = c1;
}
static bool delete_sel(void) {
    if (!has_sel()) { E.sel = false; return false; }
    int l1, c1, l2, c2;
    sel_bounds(&l1, &c1, &l2, &c2);
    delete_range(l1, c1, l2, c2);
    E.sel = false;
    return true;
}
static void insert_text(const char *t) {
    for (const char *p = t; *p; p++) {
        if (*p == '\r') continue;
        line *ln = &E.l[E.cl];
        if (*p == '\n') {
            insert_lines(E.cl + 1, 1);
            ln = &E.l[E.cl];
            line *nx = &E.l[E.cl + 1];
            int rest = ln->n - E.cc;
            line_reserve(nx, rest);
            memcpy(nx->s, ln->s + E.cc, rest);
            nx->n = rest; nx->s[rest] = 0;
            ln->n = E.cc; ln->s[E.cc] = 0;
            E.cl++; E.cc = 0;
            continue;
        }
        line_reserve(ln, ln->n + 1);
        memmove(ln->s + E.cc + 1, ln->s + E.cc, ln->n - E.cc + 1);
        ln->s[E.cc++] = *p;
        ln->n++;
    }
}
static int prev_char(const char *s, int c) { if (c <= 0) return 0; do c--; while (c > 0 && ((unsigned char)s[c] & 0xC0) == 0x80); return c; }
static int next_char(const char *s, int n, int c) { if (c >= n) return n; do c++; while (c < n && ((unsigned char)s[c] & 0xC0) == 0x80); return c; }
static bool word_ch(unsigned char ch) { return ch == '_' || ch >= 0x80 || (ch >= '0' && ch <= '9') || ((ch | 32) >= 'a' && (ch | 32) <= 'z'); }

/* display column of a byte offset (tabs expanded) and back */
static int col_of(int l, int c) {
    int col = 0;
    for (int i = 0; i < c && i < E.l[l].n; i++) {
        unsigned char ch = E.l[l].s[i];
        if (ch == '\t') col = (col / TAB + 1) * TAB;
        else if ((ch & 0xC0) != 0x80) col++;
    }
    return col;
}
static int off_of(int l, int want) {
    int col = 0, i = 0;
    line *ln = &E.l[l];
    while (i < ln->n) {
        int w = ln->s[i] == '\t' ? (col / TAB + 1) * TAB - col : 1;
        if (col + w / 2.0 >= want + 0.5 && w > 1) break;
        if (col >= want) break;
        col += w;
        i = next_char(ln->s, ln->n, i);
    }
    return i;
}

/* ---------- files ---------- */
static void title(vui *u) {
    char t[PATH_MAX + 40];
    const char *base = E.path[0] ? strrchr(E.path, '/') ? strrchr(E.path, '/') + 1 : E.path : "Untitled";
    snprintf(t, sizeof t, "%s%s — Notepad", E.modified ? "• " : "", base);
    static char last[PATH_MAX + 40];
    if (strcmp(t, last)) { snprintf(last, sizeof last, "%s", t); vui_set_title(u, t); }
}
static void clear_history(void) {
    for (int i = 0; i < E.nundo; i++) free(E.undo[i]);
    for (int i = 0; i < E.nredo; i++) free(E.redo[i]);
    E.nundo = E.nredo = 0;
    E.last_edit = 0;
}
static bool load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (errno == ENOENT) {                                 /* a new file with this name */
            set_text("");
            snprintf(E.path, sizeof E.path, "%s", path);
            goto done;
        }
        snprintf(E.status, sizeof E.status, "Cannot open %s: %s", path, strerror(errno));
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 64L * 1024 * 1024) { fclose(f); snprintf(E.status, sizeof E.status, "This file is too big for Notepad"); return false; }
    char *buf = malloc(sz + 1);
    size_t got = fread(buf, 1, sz, f);
    fclose(f);
    buf[got] = 0;
    if (memchr(buf, 0, got)) {
        free(buf);
        snprintf(E.status, sizeof E.status, "This doesn't look like a text file");
        return false;
    }
    if (got && buf[got - 1] == '\n') buf[got - 1] = 0;     /* the last newline belongs to the file, not a line */
    set_text(buf);
    free(buf);
    if (path != E.path) snprintf(E.path, sizeof E.path, "%s", path);
done:
    E.cl = E.cc = 0; E.sel = false; E.sx = E.sy = 0;
    E.modified = false;
    clear_history();
    E.status[0] = 0;
    return true;
}
static bool save_file(void) {
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.~notepad", E.path);
    struct stat st;
    bool had = stat(E.path, &st) == 0;
    FILE *f = fopen(tmp, "wb");
    if (!f) f = fopen(E.path, "wb"), tmp[0] = 0;          /* folder not writable: write in place */
    if (!f) { snprintf(E.status, sizeof E.status, "Cannot save: %s", strerror(errno)); return false; }
    for (int i = 0; i < E.nl; i++) {
        fwrite(E.l[i].s, 1, E.l[i].n, f);
        fputc('\n', f);
    }
    if (fclose(f) != 0) { snprintf(E.status, sizeof E.status, "Cannot save: %s", strerror(errno)); return false; }
    if (tmp[0]) {
        if (had) chmod(tmp, st.st_mode & 07777);
        if (rename(tmp, E.path)) { unlink(tmp); snprintf(E.status, sizeof E.status, "Cannot save: %s", strerror(errno)); return false; }
    }
    E.modified = false;
    snprintf(E.status, sizeof E.status, "Saved");
    return true;
}
static void open_dialog(int kind) {
    E.dlg = kind;
    if (E.path[0]) {
        snprintf(E.dlg_buf, sizeof E.dlg_buf, "%s", E.path);
        if (kind == D_OPEN) { char *s = strrchr(E.dlg_buf, '/'); if (s) s[1] = 0; }
    } else {
        const char *home = getenv("HOME");
        snprintf(E.dlg_buf, sizeof E.dlg_buf, "%s/Documents/%s", home ? home : "", kind == D_SAVEAS ? "Untitled.txt" : "");
    }
}
static void do_save(void) { if (E.path[0]) save_file(); else open_dialog(D_SAVEAS); }

/* ---------- keyboard ---------- */
static void ensure_visible(int w, int h, double tx) {
    double y = E.cl * LINE_H, vh = h - TOP - BOTTOM;
    if (y < E.sy) E.sy = y;
    if (y + LINE_H > E.sy + vh) E.sy = y + LINE_H - vh;
    double x = col_of(E.cl, E.cc) * E.cw, vw = w - tx - 16;
    if (x < E.sx) E.sx = x - 40 < 0 ? 0 : x - 40;
    if (x > E.sx + vw) E.sx = x - vw + 40;
}
static void move_to(int l, int c, bool shift) {
    if (shift && !E.sel) { E.sel = true; E.al = E.cl; E.ac = E.cc; }
    if (!shift) E.sel = false;
    E.cl = l; E.cc = c;
}
static void find_next(bool from_start) {
    if (!E.find[0]) return;
    size_t fl = strlen(E.find);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = pass ? 0 : E.cl; i < E.nl; i++) {
            int start = (!pass && i == E.cl && !from_start) ? E.cc : 0;
            for (int c = start; c + (int)fl <= E.l[i].n; c++)
                if (!strncasecmp(E.l[i].s + c, E.find, fl)) {
                    E.sel = true; E.al = i; E.ac = c; E.cl = i; E.cc = c + fl;
                    E.status[0] = 0;
                    return;
                }
        }
    }
    snprintf(E.status, sizeof E.status, "\"%s\" not found", E.find);
}

static void handle_keys(vui *u, int w, int h, double tx) {
    vui_keypress k;
    bool moved = false;
    while (vui_pop_key(u, &k)) {
        xkb_keysym_t s = k.sym;
        line *ln = &E.l[E.cl];
        if (k.ctrl) {
            xkb_keysym_t lo = (s >= 'A' && s <= 'Z') ? s + 32 : s;
            if (lo == 'a') { E.sel = true; E.al = 0; E.ac = 0; E.cl = E.nl - 1; E.cc = E.l[E.cl].n; }
            else if (lo == 'c' || lo == 'x') {
                if (has_sel()) {
                    int l1, c1, l2, c2; sel_bounds(&l1, &c1, &l2, &c2);
                    char *t = get_range(l1, c1, l2, c2);
                    vui_copy(u, t);
                    free(t);
                    if (lo == 'x') { before_edit(0); delete_sel(); }
                }
            } else if (lo == 'v') {
                char *t = vui_paste(u);
                if (t && *t) { before_edit(0); delete_sel(); insert_text(t); }
                free(t);
            } else if (lo == 'z' && !k.shift) restore(E.undo, E.ucur, &E.nundo, E.redo, E.rcur, &E.nredo);
            else if (lo == 'y' || (lo == 'z' && k.shift)) restore(E.redo, E.rcur, &E.nredo, E.undo, E.ucur, &E.nundo);
            else if (lo == 's') { if (k.shift) open_dialog(D_SAVEAS); else do_save(); }
            else if (lo == 'o') { if (E.modified) E.dlg = D_ASK_OPEN; else open_dialog(D_OPEN); }
            else if (lo == 'n') { if (E.modified) E.dlg = D_ASK_NEW; else { E.path[0] = 0; set_text(""); load_file(""); E.path[0] = 0; } }
            else if (lo == 'f') { E.find_open = true; E.find_focus = true; vui_focus(u, 50); }
            else if (s == XKB_KEY_Home) move_to(0, 0, k.shift);
            else if (s == XKB_KEY_End) move_to(E.nl - 1, E.l[E.nl - 1].n, k.shift);
            else if (s == XKB_KEY_Left || s == XKB_KEY_Right) {
                int l = E.cl, c = E.cc;
                if (s == XKB_KEY_Left) {
                    if (c == 0 && l > 0) { l--; c = E.l[l].n; }
                    else { while (c > 0 && !word_ch(E.l[l].s[c - 1])) c--; while (c > 0 && word_ch(E.l[l].s[c - 1])) c--; }
                } else {
                    if (c == E.l[l].n && l < E.nl - 1) { l++; c = 0; }
                    else { int n = E.l[l].n; while (c < n && !word_ch(E.l[l].s[c])) c++; while (c < n && word_ch(E.l[l].s[c])) c++; }
                }
                move_to(l, c, k.shift);
            } else continue;
            moved = true;
            continue;
        }
        switch (s) {
        case XKB_KEY_Left:
            if (has_sel() && !k.shift) { int l1, c1, l2, c2; sel_bounds(&l1, &c1, &l2, &c2); move_to(l1, c1, false); }
            else if (E.cc > 0) move_to(E.cl, prev_char(ln->s, E.cc), k.shift);
            else if (E.cl > 0) move_to(E.cl - 1, E.l[E.cl - 1].n, k.shift);
            break;
        case XKB_KEY_Right:
            if (has_sel() && !k.shift) { int l1, c1, l2, c2; sel_bounds(&l1, &c1, &l2, &c2); move_to(l2, c2, false); }
            else if (E.cc < ln->n) move_to(E.cl, next_char(ln->s, ln->n, E.cc), k.shift);
            else if (E.cl < E.nl - 1) move_to(E.cl + 1, 0, k.shift);
            break;
        case XKB_KEY_Up: case XKB_KEY_Down: case XKB_KEY_Page_Up: case XKB_KEY_Page_Down: {
            int page = (int)((h - TOP - BOTTOM) / LINE_H) - 1;
            int d = s == XKB_KEY_Up ? -1 : s == XKB_KEY_Down ? 1 : s == XKB_KEY_Page_Up ? -page : page;
            int l = E.cl + d;
            if (l < 0) { move_to(0, 0, k.shift); break; }
            if (l >= E.nl) { move_to(E.nl - 1, E.l[E.nl - 1].n, k.shift); break; }
            int keep = E.want_col;
            move_to(l, off_of(l, keep), k.shift);
            E.want_col = keep;
            moved = true;
            continue;
        }
        case XKB_KEY_Home: {
            int ind = 0;
            while (ind < ln->n && (ln->s[ind] == ' ' || ln->s[ind] == '\t')) ind++;
            move_to(E.cl, E.cc == ind ? 0 : ind, k.shift);
            break;
        }
        case XKB_KEY_End: move_to(E.cl, ln->n, k.shift); break;
        case XKB_KEY_BackSpace:
            before_edit(2);
            if (!delete_sel()) {
                if (E.cc > 0) delete_range(E.cl, prev_char(ln->s, E.cc), E.cl, E.cc);
                else if (E.cl > 0) delete_range(E.cl - 1, E.l[E.cl - 1].n, E.cl, 0);
            }
            break;
        case XKB_KEY_Delete: case XKB_KEY_KP_Delete:
            before_edit(2);
            if (!delete_sel()) {
                if (E.cc < ln->n) delete_range(E.cl, E.cc, E.cl, next_char(ln->s, ln->n, E.cc));
                else if (E.cl < E.nl - 1) delete_range(E.cl, E.cc, E.cl + 1, 0);
            }
            break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: {
            before_edit(0);
            delete_sel();
            ln = &E.l[E.cl];
            char ind[256]; int n = 0;                       /* keep the indentation */
            while (n < ln->n && n < 255 && n < E.cc && (ln->s[n] == ' ' || ln->s[n] == '\t')) { ind[n] = ln->s[n]; n++; }
            ind[n] = 0;
            insert_text("\n");
            insert_text(ind);
            break;
        }
        case XKB_KEY_Tab:
            before_edit(1);
            delete_sel();
            insert_text("    ");
            break;
        case XKB_KEY_Escape:
            if (E.find_open) { E.find_open = false; vui_focus(u, 0); }
            else E.sel = false;
            break;
        case XKB_KEY_F3: find_next(false); break;
        default:
            if (!k.utf8[0]) continue;
            before_edit(1);
            delete_sel();
            insert_text(k.utf8);
        }
        moved = true;
        E.want_col = col_of(E.cl, E.cc);
    }
    if (moved) ensure_visible(w, h, tx);
}

/* ---------- drawing ---------- */
static bool tool_button(vui *u, cairo_t *cr, double x, double w, const char *label, int style) {
    return vui_button(u, cr, x, 12, w, 34, label, style);
}
static void dialog(vui *u, cairo_t *cr, int w, int h) {
    cairo_set_source_rgba(cr, NIGHT, 0.6);
    cairo_paint(cr);
    bool ask = E.dlg == D_ASK_CLOSE || E.dlg == D_ASK_NEW || E.dlg == D_ASK_OPEN;
    double dw = ask ? 520 : 560, dh = 190, dx = (w - dw) / 2, dy = (h - dh) / 2;
    vui_panel(cr, dx, dy, dw, dh, 18);
    cairo_set_source_rgba(cr, NIGHT, 0.92);
    cairo_rectangle(cr, dx + 2, dy + 2, dw - 4, dh - 4);
    cairo_fill(cr);
    vui_panel(cr, dx, dy, dw, dh, 18);
    const char *t = E.dlg == D_OPEN ? "Open file" : E.dlg == D_SAVEAS ? "Save as" : ask ? "Save changes?" : "Notepad";
    text(cr, t, "DejaVu Sans Bold Oblique 17px", dx + 24, dy + 32, 0, 0.93, 0.93, 1, 1, 0);
    bool cancel = vui_key(u, XKB_KEY_Escape), ok = false;
    double by = dy + dh - 56;
    if (ask) {
        const char *base = E.path[0] ? (strrchr(E.path, '/') ? strrchr(E.path, '/') + 1 : E.path) : "Untitled";
        char m[512];
        snprintf(m, sizeof m, "\"%s\" has changes that are not saved. If you don't save, they are lost.", base);
        vui_wrap(cr, m, dx + 24, dy + 56, dw - 48, 3, 0.9);
        int choice = 0;
        if (vui_button(u, cr, dx + 24, by, 140, 36, "Don't save", VUI_DANGER)) choice = 2;
        if (vui_button(u, cr, dx + dw - 254, by, 110, 36, "Cancel", VUI_NORMAL)) cancel = true;
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, "Save", VUI_PRIMARY) || vui_key(u, XKB_KEY_Return)) choice = 1;
        if (choice == 1) {
            if (!E.path[0]) { E.closing = E.dlg == D_ASK_CLOSE; open_dialog(D_SAVEAS); return; }
            if (!save_file()) choice = 0, cancel = true;
        }
        if (choice) {
            int what = E.dlg;
            E.dlg = D_NONE;
            if (what == D_ASK_CLOSE) vui_quit(u);
            else if (what == D_ASK_NEW) { load_file(""); E.path[0] = 0; }
            else open_dialog(D_OPEN);
            title(u);
            return;
        }
    } else if (E.dlg == D_INFO) {
        vui_wrap(cr, E.dlg_msg, dx + 24, dy + 56, dw - 48, 3, 0.9);
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, "OK", VUI_PRIMARY) || vui_key(u, XKB_KEY_Return)) cancel = true;
    } else {
        text(cr, E.dlg == D_OPEN ? "Path of the file to open:" : "Save the file as:", "DejaVu Sans 13px",
             dx + 24, dy + 62, 0, 1, 1, 1, 0.75, 0);
        vui_focus(u, 900);
        ok = vui_entry(u, cr, 900, dx + 24, dy + 78, dw - 48, 40, E.dlg_buf, sizeof E.dlg_buf, "/home/…", false);
        if (vui_button(u, cr, dx + dw - 254, by, 110, 36, "Cancel", VUI_NORMAL)) cancel = true;
        if (vui_button(u, cr, dx + dw - 134, by, 110, 36, E.dlg == D_OPEN ? "Open" : "Save", VUI_PRIMARY)) ok = true;
    }
    if (ok && E.dlg_buf[0]) {
        char p[PATH_MAX];
        if (E.dlg_buf[0] == '~') snprintf(p, sizeof p, "%s%s", getenv("HOME") ? getenv("HOME") : "", E.dlg_buf + 1);
        else snprintf(p, sizeof p, "%s", E.dlg_buf);
        struct stat st;
        if (!stat(p, &st) && S_ISDIR(st.st_mode)) {
            snprintf(E.dlg_msg, sizeof E.dlg_msg, "\"%s\" is a folder. Add a file name.", p);
            E.dlg = D_INFO;
        } else if (E.dlg == D_OPEN) {
            if (load_file(p)) E.dlg = D_NONE;
            else { snprintf(E.dlg_msg, sizeof E.dlg_msg, "%s", E.status); E.status[0] = 0; E.dlg = D_INFO; }
        } else {
            char old[PATH_MAX];
            snprintf(old, sizeof old, "%s", E.path);
            snprintf(E.path, sizeof E.path, "%s", p);
            if (save_file()) {
                E.dlg = D_NONE;
                if (E.closing) vui_quit(u);
            } else {
                snprintf(E.dlg_msg, sizeof E.dlg_msg, "%s", E.status);
                snprintf(E.path, sizeof E.path, "%s", old);
                E.dlg = D_INFO;
            }
        }
        vui_focus(u, 0);
        title(u);
        return;
    }
    if (cancel) { E.dlg = D_NONE; E.closing = false; vui_focus(u, 0); }
}


/* ---------- syntax colours (per line: keywords, strings, comments, numbers, tags) ---------- */
enum lang { L_NONE, L_C, L_PY, L_SH, L_JSON, L_HTML, L_MD, L_INI };
static enum lang lang_of(const char *path) {
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    const char *x = strrchr(b, '.');
    x = x ? x + 1 : "";
    static const struct { const char *ext; enum lang l; } map[] = {
        { "c", L_C }, { "h", L_C }, { "cpp", L_C }, { "hpp", L_C }, { "cc", L_C }, { "js", L_C }, { "ts", L_C },
        { "rs", L_C }, { "go", L_C }, { "java", L_C }, { "css", L_C }, { "cs", L_C },
        { "py", L_PY }, { "rb", L_PY }, { "pl", L_PY }, { "lua", L_PY },
        { "sh", L_SH }, { "bash", L_SH }, { "yml", L_SH }, { "yaml", L_SH }, { "toml", L_INI }, { "conf", L_SH },
        { "cfg", L_INI }, { "ini", L_INI }, { "desktop", L_INI }, { "service", L_INI }, { "list", L_SH },
        { "json", L_JSON }, { "html", L_HTML }, { "htm", L_HTML }, { "xml", L_HTML }, { "svg", L_HTML },
        { "md", L_MD }, { "build", L_PY },
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) if (!strcasecmp(x, map[i].ext)) return map[i].l;
    if (!strcmp(b, "recipe") || !strcmp(b, "Makefile") || !strcmp(b, "meson.build")) return L_SH;
    return L_NONE;
}
static bool is_kw(enum lang l, const char *w, int n) {
    static const char *c[] = { "if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue",
        "return", "goto", "struct", "union", "enum", "typedef", "static", "const", "extern", "inline", "sizeof",
        "void", "int", "char", "long", "short", "unsigned", "signed", "float", "double", "bool", "true", "false",
        "NULL", "nullptr", "class", "public", "private", "new", "delete", "function", "var", "let", "fn", "pub",
        "impl", "use", "mut", "match", "import", "export", "package", "func", "this", "self", "auto", "size_t",
        "#include", "#define", "#if", "#ifdef", "#ifndef", "#endif", "#else", "#pragma", NULL };
    static const char *py[] = { "def", "class", "if", "elif", "else", "for", "while", "return", "import", "from",
        "as", "with", "try", "except", "finally", "raise", "lambda", "yield", "in", "not", "and", "or", "is",
        "None", "True", "False", "pass", "break", "continue", "global", "async", "await", "end", "local",
        "then", "do", "function", "sub", "my", "elsif", "unless", "foreach", "project", "executable", NULL };
    static const char *sh[] = { "if", "then", "else", "elif", "fi", "for", "in", "do", "done", "while", "until",
        "case", "esac", "function", "return", "local", "export", "set", "exit", "echo", "cd", "true", "false",
        "source", "shift", "read", "test", NULL };
    const char **k = l == L_C ? c : l == L_PY ? py : l == L_SH ? sh : NULL;
    for (; k && *k; k++) if ((int)strlen(*k) == n && !strncmp(*k, w, n)) return true;
    return false;
}
static void colour(PangoAttrList *al, int a, int b, double r, double g, double bl, bool italic) {
    PangoAttribute *at = pango_attr_foreground_new(r * 65535, g * 65535, bl * 65535);
    at->start_index = a; at->end_index = b;
    pango_attr_list_insert(al, at);
    if (italic) {
        PangoAttribute *it = pango_attr_style_new(PANGO_STYLE_ITALIC);
        it->start_index = a; it->end_index = b;
        pango_attr_list_insert(al, it);
    }
}
#define C_KW   PINK
#define C_STR  1.0, 0.86, 0.45
#define C_COM  0.62, 0.55, 0.82
#define C_NUM  CYAN
#define C_TAG  VIOLET
static void highlight(PangoAttrList *al, const char *s, int n, enum lang l) {
    int i = 0;
    if (l == L_MD) {                                       /* headings, lists, code */
        int k = 0;
        while (k < n && s[k] == ' ') k++;
        if (k < n && s[k] == '#') colour(al, 0, n, C_KW, false);
        else if (k + 1 < n && (s[k] == '-' || s[k] == '*') && s[k + 1] == ' ') colour(al, k, k + 1, C_NUM, false);
        for (int j = 0; j < n; j++) if (s[j] == '`') { int e = j + 1; while (e < n && s[e] != '`') e++; colour(al, j, e < n ? e + 1 : n, C_STR, false); j = e; }
        return;
    }
    while (i < n) {
        char ch = s[i];
        /* comments */
        if ((l == L_C && ch == '/' && i + 1 < n && s[i + 1] == '/') ||
            ((l == L_PY || l == L_SH) && ch == '#') || (l == L_INI && (ch == '#' || ch == ';') && i == 0)) {
            colour(al, i, n, C_COM, true);
            return;
        }
        if (l == L_C && ch == '/' && i + 1 < n && s[i + 1] == '*') {
            int e = i + 2;
            while (e + 1 < n && !(s[e] == '*' && s[e + 1] == '/')) e++;
            e = e + 1 < n ? e + 2 : n;
            colour(al, i, e, C_COM, true);
            i = e;
            continue;
        }
        if (l == L_C && i == 0) {                          /* comment continuation lines: " * text" */
            int k = 0;
            while (k < n && s[k] == ' ') k++;
            if (k < n && s[k] == '*' && (k + 1 == n || s[k + 1] == ' ' || s[k + 1] == '/')) { colour(al, 0, n, C_COM, true); return; }
        }
        if (l == L_HTML && ch == '<') {
            if (i + 3 < n && !strncmp(s + i, "<!--", 4)) {
                const char *e = strstr(s + i, "-->");
                int end = e && e - s < n ? (int)(e - s) + 3 : n;
                colour(al, i, end, C_COM, true);
                i = end;
                continue;
            }
            int e = i + 1;
            while (e < n && s[e] != ' ' && s[e] != '>') e++;
            colour(al, i, e, C_KW, false);
            i = e;
            continue;
        }
        if (l == L_INI && i == 0 && ch == '[') { colour(al, 0, n, C_KW, false); return; }
        if (l == L_INI && ch == '=') { colour(al, 0, i, C_NUM, false); colour(al, i + 1, n, C_STR, false); return; }
        if (ch == '"' || ch == '\'' || (ch == '`' && l == L_C)) {
            if (l == L_HTML && ch == '\'') { i++; continue; }
            int e = i + 1;
            while (e < n && s[e] != ch) { if (s[e] == '\\') e++; e++; }
            e = e < n ? e + 1 : n;
            bool key = l == L_JSON && ({ int k = e; while (k < n && s[k] == ' ') k++; k < n && s[k] == ':'; });
            if (key) colour(al, i, e, C_NUM, false);
            else colour(al, i, e, C_STR, false);
            i = e;
            continue;
        }
        if ((ch >= '0' && ch <= '9') && (i == 0 || !(isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_'))) {
            int e = i;
            while (e < n && (isalnum((unsigned char)s[e]) || s[e] == '.' || s[e] == 'x')) e++;
            if (l != L_HTML) colour(al, i, e, C_NUM, false);
            i = e;
            continue;
        }
        if (l == L_SH && ch == '$') {
            int e = i + 1;
            if (e < n && s[e] == '{') { while (e < n && s[e] != '}') e++; if (e < n) e++; }
            else while (e < n && (isalnum((unsigned char)s[e]) || s[e] == '_')) e++;
            colour(al, i, e, C_NUM, false);
            i = e;
            continue;
        }
        if (isalpha((unsigned char)ch) || ch == '_' || (ch == '#' && l == L_C)) {
            int e = i + 1;
            while (e < n && (isalnum((unsigned char)s[e]) || s[e] == '_')) e++;
            if (is_kw(l, s + i, e - i)) colour(al, i, e, C_KW, false);
            else if (l == L_JSON && ((e - i == 4 && !strncmp(s + i, "true", 4)) || (e - i == 4 && !strncmp(s + i, "null", 4)) ||
                                     (e - i == 5 && !strncmp(s + i, "false", 5)))) colour(al, i, e, C_KW, false);
            else if (e < n && s[e] == '(' && (l == L_C || l == L_PY)) colour(al, i, e, C_TAG, false);   /* calls */
            i = e;
            continue;
        }
        i++;
    }
}

static void draw(vui *u, cairo_t *cr, int w, int h, void *data) {
    if (!E.cw) {
        PangoLayout *l = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string(FONT);
        pango_layout_set_font_description(l, fd);
        pango_layout_set_text(l, "0000000000", -1);
        int tw, th;
        pango_layout_get_pixel_size(l, &tw, &th);
        E.cw = tw / 10.0;
        pango_font_description_free(fd);
        g_object_unref(l);
    }
    cairo_set_source_rgb(cr, 0.035, 0.012, 0.10);
    cairo_paint(cr);

    /* line-number gutter */
    char nb[16];
    snprintf(nb, sizeof nb, "%d", E.nl);
    double gutter = 28 + strlen(nb) * E.cw, tx = gutter + 14;
    double top = TOP + (E.find_open ? 46 : 0), vh = h - top - BOTTOM;
    bool dialog_open = E.dlg != D_NONE;

    if (E.find_open && vui_clicked(u, 64, TOP + 6, 320, 34)) E.find_focus = true;
    if (!dialog_open && !(E.find_open && E.find_focus)) handle_keys(u, w, h, tx);
    title(u);

    /* mouse in the text */
    double maxsy = E.nl * LINE_H - vh + LINE_H * 3;
    E.sy -= vui_wheel(u, 0, top, w, vh) * 1.0;
    if (E.sy > maxsy) E.sy = maxsy;
    if (E.sy < 0) E.sy = 0;
    double mx = vui_mouse_x(u), my = vui_mouse_y(u);
    bool in_text = !dialog_open && mx >= 0 && my >= top && my < top + vh;
    int ml = (int)((my - top + E.sy) / LINE_H);
    if (ml < 0) ml = 0;
    if (ml >= E.nl) ml = E.nl - 1;
    int mcol = (int)((mx - tx + E.sx) / E.cw + 0.5);
    if (mcol < 0) mcol = 0;
    if (in_text && vui_dclicked(u, 0, top, w, vh)) {
        line *ln = &E.l[ml];
        int c = off_of(ml, mcol), a = c, b = c;
        while (a > 0 && word_ch(ln->s[a - 1])) a--;
        while (b < ln->n && word_ch(ln->s[b])) b++;
        E.sel = true; E.al = ml; E.ac = a; E.cl = ml; E.cc = b;
        E.dragging = false;
    } else if (in_text && vui_mouse_down(u) && !E.dragging && vui_hover(u, 0, top, w, vh)) {
        E.dragging = true;
        E.cl = ml; E.cc = off_of(ml, mcol);
        E.al = E.cl; E.ac = E.cc; E.sel = true;
        E.want_col = col_of(E.cl, E.cc);
        if (E.find_open) { vui_focus(u, 0); E.find_focus = false; }
    } else if (E.dragging) {
        if (vui_mouse_down(u)) {
            if (my < top) ml = E.cl > 0 ? E.cl - 1 : 0;
            E.cl = ml; E.cc = off_of(ml, mcol);
            E.want_col = col_of(E.cl, E.cc);
            ensure_visible(w, h, tx);
            vui_redraw(u);
        } else E.dragging = false;
    }

    /* text */
    cairo_save(cr);
    cairo_rectangle(cr, 0, top, w, vh);
    cairo_clip(cr);
    cairo_set_source_rgba(cr, 0.07, 0.03, 0.18, 1);
    cairo_rectangle(cr, 0, top, gutter, vh);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, VIOLET, 0.5);
    cairo_rectangle(cr, gutter, top, 1, vh);
    cairo_fill(cr);
    int first = (int)(E.sy / LINE_H), last = (int)((E.sy + vh) / LINE_H) + 1;
    if (last > E.nl) last = E.nl;
    int l1 = 0, c1 = 0, l2 = 0, c2 = 0;
    bool sel = has_sel();
    if (sel) sel_bounds(&l1, &c1, &l2, &c2);
    PangoLayout *pl = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(FONT);
    pango_layout_set_font_description(pl, fd);
    enum lang lang = lang_of(E.path);
    char *exp = malloc(16);
    size_t expcap = 16;
    for (int i = first; i < last; i++) {
        double y = top + i * LINE_H - E.sy;
        if (i == E.cl && !sel) {
            cairo_set_source_rgba(cr, VIOLET, 0.13);
            cairo_rectangle(cr, gutter + 1, y, w - gutter, LINE_H);
            cairo_fill(cr);
        }
        if (sel && i >= l1 && i <= l2) {
            double a = i == l1 ? col_of(i, c1) * E.cw : 0;
            double b = i == l2 ? col_of(i, c2) * E.cw : col_of(i, E.l[i].n) * E.cw + E.cw;
            cairo_set_source_rgba(cr, PINK, 0.32);
            cairo_rectangle(cr, tx + a - E.sx, y, b - a, LINE_H);
            cairo_fill(cr);
        }
        snprintf(nb, sizeof nb, "%d", i + 1);
        text(cr, nb, FONT, 0, y + LINE_H / 2, gutter - 10, i == E.cl ? 0.25 : 1, i == E.cl ? 0.84 : 1,
             1, i == E.cl ? 1 : 0.35, 2);
        line *ln = &E.l[i];
        if (expcap < (size_t)ln->n * TAB + 1) { expcap = ln->n * TAB + 1; exp = realloc(exp, expcap); }
        size_t o = 0; int col = 0;
        for (int c = 0; c < ln->n; c++) {
            unsigned char ch = ln->s[c];
            if (ch == '\t') { int nx = (col / TAB + 1) * TAB; while (col < nx) { exp[o++] = ' '; col++; } }
            else { exp[o++] = ch; if ((ch & 0xC0) != 0x80) col++; }
        }
        exp[o] = 0;
        if (o) {
            cairo_save(cr);
            cairo_rectangle(cr, gutter + 4, y, w - gutter, LINE_H);
            cairo_clip(cr);
            pango_layout_set_text(pl, exp, o);
            PangoAttrList *al = pango_attr_list_new();
            if (lang != L_NONE && o < 4000) highlight(al, exp, (int)o, lang);
            pango_layout_set_attributes(pl, al);
            pango_attr_list_unref(al);
            int tw, th;
            pango_layout_get_pixel_size(pl, &tw, &th);
            cairo_set_source_rgba(cr, 0.93, 0.92, 1, 1);
            cairo_move_to(cr, tx - E.sx, y + (LINE_H - th) / 2);
            pango_cairo_show_layout(cr, pl);
            cairo_restore(cr);
        }
        if (i == E.cl && !dialog_open) {
            double cx = tx + col_of(i, E.cc) * E.cw - E.sx;
            if (cx >= gutter) {
                cairo_set_source_rgb(cr, PINK);
                cairo_rectangle(cr, cx - 1, y + 2, 2, LINE_H - 4);
                cairo_fill(cr);
            }
        }
    }
    free(exp);
    pango_font_description_free(fd);
    g_object_unref(pl);
    cairo_restore(cr);

    /* vertical scrollbar */
    double total = E.nl * LINE_H + LINE_H * 3;
    if (total > vh) {
        double bh = vh * vh / total, by = top + E.sy / total * vh;
        if (bh < 30) bh = 30;
        cairo_set_source_rgba(cr, CYAN, 0.35);
        cairo_rectangle(cr, w - 6, by, 4, bh);
        cairo_fill(cr);
    }

    /* toolbar */
    cairo_set_source_rgba(cr, 0.07, 0.03, 0.18, 1);
    cairo_rectangle(cr, 0, 0, w, TOP);
    cairo_fill(cr);
    cairo_pattern_t *g = neon_h(0, w, 0.9);
    cairo_set_source(cr, g);
    cairo_rectangle(cr, 0, TOP - 2, w, 2);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    double x = 14;
    if (tool_button(u, cr, x, 74, "New", VUI_NORMAL)) {
        if (E.modified) E.dlg = D_ASK_NEW; else { load_file(""); E.path[0] = 0; }
    }
    x += 80;
    if (tool_button(u, cr, x, 74, "Open", VUI_NORMAL)) { if (E.modified) E.dlg = D_ASK_OPEN; else open_dialog(D_OPEN); }
    x += 80;
    if (tool_button(u, cr, x, 74, "Save", VUI_PRIMARY)) do_save();
    x += 80;
    if (tool_button(u, cr, x, 96, "Save as", VUI_NORMAL)) open_dialog(D_SAVEAS);
    x += 112;
    if (tool_button(u, cr, x, 74, "Undo", VUI_NORMAL)) restore(E.undo, E.ucur, &E.nundo, E.redo, E.rcur, &E.nredo);
    x += 80;
    if (tool_button(u, cr, x, 74, "Redo", VUI_NORMAL)) restore(E.redo, E.rcur, &E.nredo, E.undo, E.ucur, &E.nundo);
    x += 80;
    if (tool_button(u, cr, x, 74, "Find", E.find_open ? VUI_PRIMARY : VUI_NORMAL)) {
        E.find_open = !E.find_open;
        E.find_focus = E.find_open;
        vui_focus(u, E.find_open ? 50 : 0);
    }
    if (w > 760) {
        const char *base = E.path[0] ? E.path : "Untitled";
        text(cr, base, "DejaVu Sans Oblique 13px", x + 96, TOP / 2, w - x - 110, 1, 1, 1, 0.6, 2);
    }

    /* find bar */
    if (E.find_open) {
        cairo_set_source_rgba(cr, 0.06, 0.02, 0.15, 1);
        cairo_rectangle(cr, 0, TOP, w, 46);
        cairo_fill(cr);
        text(cr, "Find", "DejaVu Sans Bold 13px", 18, TOP + 23, 0, CYAN, 1, 0);
        if (!dialog_open && vui_entry(u, cr, 50, 64, TOP + 6, 320, 34, E.find, sizeof E.find, "Search text", false)) find_next(false);
        if (vui_button(u, cr, 396, TOP + 6, 80, 34, "Next", VUI_NORMAL)) find_next(false);
        if (vui_button(u, cr, 484, TOP + 6, 80, 34, "Close", VUI_NORMAL)) { E.find_open = false; vui_focus(u, 0); }
        if (!dialog_open && E.find_focus) {          /* keys the field doesn't use */
            if (vui_key(u, XKB_KEY_Escape)) { E.find_open = false; vui_focus(u, 0); }
            if (vui_key(u, XKB_KEY_F3)) find_next(false);
            vui_keypress k;
            while (vui_pop_key(u, &k)) {
                xkb_keysym_t lo = (k.sym >= 'A' && k.sym <= 'Z') ? k.sym + 32 : k.sym;
                if (k.ctrl && lo == 's') do_save();
                if (k.ctrl && lo == 'f') vui_focus(u, 50);
            }
        }
    }

    /* status bar */
    double sy = h - BOTTOM;
    cairo_set_source_rgba(cr, 0.07, 0.03, 0.18, 1);
    cairo_rectangle(cr, 0, sy, w, BOTTOM);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, VIOLET, 0.6);
    cairo_rectangle(cr, 0, sy, w, 1);
    cairo_fill(cr);
    char st[200];
    snprintf(st, sizeof st, "Ln %d, Col %d   ·   %d lines   ·   UTF-8%s", E.cl + 1, col_of(E.cl, E.cc) + 1, E.nl,
             E.modified ? "   ·   not saved" : "");
    text(cr, st, "DejaVu Sans 12px", 16, sy + BOTTOM / 2, 0, 1, 1, 1, 0.7, 0);
    if (E.status[0]) text(cr, E.status, "DejaVu Sans Bold 12px", w / 2.0, sy + BOTTOM / 2, w / 2.0 - 16, PINK, 1, 2);

    if (in_text && !E.dragging) { /* nothing: the desktop keeps the normal pointer */ }
    if (dialog_open) dialog(u, cr, w, h);
}

static bool on_close(vui *u, void *data) {
    if (!E.modified) return true;
    E.dlg = D_ASK_CLOSE;
    return false;
}

int main(int argc, char **argv) {
    set_text("");
    if (argc > 1) {
        char p[PATH_MAX];
        if (argv[1][0] != '/' && getcwd(p, sizeof p)) {
            size_t n = strlen(p);
            snprintf(p + n, sizeof p - n, "/%s", argv[1]);
        } else snprintf(p, sizeof p, "%s", argv[1]);
        load_file(p);
    }
    if (getenv("NOTEPAD_DEMO_SELECT")) { E.sel = true; E.al = 2; E.ac = 4; E.cl = 4; E.cc = 9; }
    vui *u = vui_create("vana-notepad", "Notepad", 900, 620);
    vui_on_close(u, on_close);
    title(u);
    vui_run(u, draw, NULL);
    return 0;
}
