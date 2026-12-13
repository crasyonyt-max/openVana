/* openVana 27 — Viewer (vana-viewer): pictures, videos, music and web pages in their own window.
 * Files opens these with it. The content is shown by WebKit (videos and music through GStreamer);
 * ← and → (or the arrow buttons) go to the previous/next file of the same kind in the folder. */
#include <gtk/gtk.h>
#include <webkit/webkit.h>
#include <string.h>

enum kind { V_IMAGE, V_VIDEO, V_AUDIO, V_PAGE, V_OTHER };

static struct {
    GtkWidget *win, *title, *pos, *prev, *next;
    WebKitWebView *view;
    char *dir;
    GPtrArray *files;           /* names in the folder of the same kind, sorted */
    int cur;
    enum kind kind;
} V;

static const char *CSS =
    "window.vana { background: #0B0420; color: #EDEBFF; font-family: 'DejaVu Sans'; }"
    ".titlebar-vana { background: linear-gradient(90deg, #1a0b3d, #140833); border-bottom: 2px solid #FF2BD6;"
    "  padding: 6px 8px; min-height: 40px; }"
    ".vtitle { font-weight: bold; color: #EDEBFF; }"
    ".vpos { color: #3FD7FF; margin: 0 10px; }"
    "button.vb { background: #2a1060; color: #EDEBFF; border: 1px solid #8A3BFF; border-radius: 0;"
    "  padding: 4px 12px; min-height: 26px; font-weight: bold; box-shadow: none; text-shadow: none; }"
    "button.vb:hover { background: #3d1785; border-color: #3FD7FF; }"
    "button.vb:disabled { color: rgba(237,235,255,0.3); border-color: rgba(138,59,255,0.3); }"
    "button.win { background: transparent; border: none; color: #EDEBFF; min-width: 34px; padding: 4px; border-radius: 0; box-shadow: none; }"
    "button.win:hover { background: #3d1785; }"
    "button.winclose:hover { background: #FF2BD6; }";

static bool ext_in(const char *name, const char *list) {
    const char *d = strrchr(name, '.');
    if (!d || d == name) return false;
    char **l = g_strsplit(list, " ", -1);
    bool hit = false;
    for (char **t = l; *t && !hit; t++) hit = !g_ascii_strcasecmp(d + 1, *t);
    g_strfreev(l);
    return hit;
}
static enum kind kind_of(const char *name) {
    if (ext_in(name, "png jpg jpeg gif bmp webp svg ico avif")) return V_IMAGE;
    if (ext_in(name, "mp4 mkv webm avi mov m4v ogv")) return V_VIDEO;
    if (ext_in(name, "mp3 wav ogg oga flac opus m4a aac")) return V_AUDIO;
    if (ext_in(name, "html htm xhtml")) return V_PAGE;
    return V_OTHER;
}

static char *html_escape(const char *s) { return g_markup_escape_text(s, -1); }

static void show(void) {
    const char *name = g_ptr_array_index(V.files, V.cur);
    char *path = g_build_filename(V.dir, name, NULL);
    char *uri = g_filename_to_uri(path, NULL, NULL);
    V.kind = kind_of(name);
    char *ename = html_escape(name), *euri = html_escape(uri);
    const char *head =
        "<!doctype html><html><head><meta charset=utf-8><style>"
        "html,body{margin:0;height:100%;background:#0B0420;color:#EDEBFF;font-family:'DejaVu Sans',sans-serif;overflow:hidden}"
        ".c{height:100%;display:flex;flex-direction:column;align-items:center;justify-content:center}"
        "img{max-width:100%;max-height:100%;object-fit:contain;cursor:zoom-in}"
        "img.full{max-width:none;max-height:none;cursor:zoom-out}"
        "body.scroll{overflow:auto}body.scroll .c{height:auto;min-height:100%}"
        "video{max-width:100%;max-height:100%;background:#000}"
        ".note{font-size:120px;line-height:1;color:#FF2BD6;text-shadow:0 0 30px #FF2BD6}"
        ".name{margin:24px 0 18px;font-size:20px;font-weight:bold}"
        "audio{width:min(520px,80vw)}"
        "</style></head><body>";
    char *html = NULL;
    switch (V.kind) {
    case V_IMAGE:   /* a click switches between "fit to window" and actual size */
        html = g_strdup_printf("%s<div class=c><img src=\"%s\" alt=\"%s\" onclick=\""
                               "this.classList.toggle('full');document.body.classList.toggle('scroll')\"></div></body></html>",
                               head, euri, ename);
        break;
    case V_VIDEO:
        html = g_strdup_printf("%s<div class=c><video src=\"%s\" controls autoplay></video></div></body></html>", head, euri);
        break;
    case V_AUDIO:
        html = g_strdup_printf("%s<div class=c><div class=note>&#9835;</div><div class=name>%s</div>"
                               "<audio src=\"%s\" controls autoplay></audio></div></body></html>", head, ename, euri);
        break;
    default:
        break;
    }
    if (html) webkit_web_view_load_html(V.view, html, uri);
    else webkit_web_view_load_uri(V.view, uri);

    char *t = g_strdup_printf("%s — Viewer", name);
    gtk_window_set_title(GTK_WINDOW(V.win), t);
    gtk_label_set_text(GTK_LABEL(V.title), name);
    char *p = g_strdup_printf("%d / %u", V.cur + 1, V.files->len);
    gtk_label_set_text(GTK_LABEL(V.pos), p);
    bool many = V.files->len > 1 && V.kind != V_PAGE;
    gtk_widget_set_visible(V.pos, many);
    gtk_widget_set_visible(V.prev, many);
    gtk_widget_set_visible(V.next, many);
    g_free(t); g_free(p); g_free(html); g_free(ename); g_free(euri); g_free(uri); g_free(path);
}
static void step(int d) {
    if (V.files->len < 2 || V.kind == V_PAGE) return;
    V.cur = (V.cur + d + (int)V.files->len) % (int)V.files->len;
    show();
}
static void on_prev(GtkButton *b, gpointer x) { step(-1); }
static void on_next(GtkButton *b, gpointer x) { step(1); }
static void on_min(GtkButton *b, gpointer x) { gtk_window_minimize(GTK_WINDOW(V.win)); }
static void on_max(GtkButton *b, gpointer x) {
    if (gtk_window_is_maximized(GTK_WINDOW(V.win))) gtk_window_unmaximize(GTK_WINDOW(V.win));
    else gtk_window_maximize(GTK_WINDOW(V.win));
}
static void on_close(GtkButton *b, gpointer x) { gtk_window_close(GTK_WINDOW(V.win)); }

static gboolean on_key(GtkEventControllerKey *c, guint key, guint code, GdkModifierType mods, gpointer x) {
    if (key == GDK_KEY_Escape) {
        if (gtk_window_is_fullscreen(GTK_WINDOW(V.win))) gtk_window_unfullscreen(GTK_WINDOW(V.win));
        else gtk_window_close(GTK_WINDOW(V.win));
        return TRUE;
    }
    if (key == GDK_KEY_F11) {
        if (gtk_window_is_fullscreen(GTK_WINDOW(V.win))) gtk_window_unfullscreen(GTK_WINDOW(V.win));
        else gtk_window_fullscreen(GTK_WINDOW(V.win));
        return TRUE;
    }
    /* arrows switch files for pictures; videos and music keep them for seeking */
    if (V.kind == V_IMAGE && (key == GDK_KEY_Left || key == GDK_KEY_Right)) { step(key == GDK_KEY_Left ? -1 : 1); return TRUE; }
    if (key == GDK_KEY_Page_Up || key == GDK_KEY_Page_Down) { step(key == GDK_KEY_Page_Up ? -1 : 1); return TRUE; }
    return FALSE;
}

static gint name_cmp(gconstpointer a, gconstpointer b) {
    return g_utf8_collate(*(const char *const *)a, *(const char *const *)b);
}
/* the other files of the same kind in the folder, to step through */
static void collect(const char *path) {
    V.dir = g_path_get_dirname(path);
    char *base = g_path_get_basename(path);
    enum kind k = kind_of(base);
    V.files = g_ptr_array_new_with_free_func(g_free);
    GDir *d = (k == V_IMAGE || k == V_VIDEO || k == V_AUDIO) ? g_dir_open(V.dir, 0, NULL) : NULL;
    if (d) {
        const char *n;
        while ((n = g_dir_read_name(d)))
            if (n[0] != '.' && kind_of(n) == k) g_ptr_array_add(V.files, g_strdup(n));
        g_dir_close(d);
        g_ptr_array_sort(V.files, name_cmp);
    }
    V.cur = -1;
    for (guint i = 0; i < V.files->len; i++)
        if (!strcmp(g_ptr_array_index(V.files, i), base)) V.cur = i;
    if (V.cur < 0) { g_ptr_array_add(V.files, g_strdup(base)); V.cur = V.files->len - 1; }
    g_free(base);
}

static GtkWidget *wbtn(const char *label, const char *cls, GCallback cb) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, cls);
    gtk_widget_set_focusable(b, FALSE);
    g_signal_connect(b, "clicked", cb, NULL);
    return b;
}

static void activate(GtkApplication *app, gpointer x) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    V.win = gtk_application_window_new(app);
    gtk_widget_add_css_class(V.win, "vana");
    gtk_window_set_default_size(GTK_WINDOW(V.win), 1000, 700);

    GtkWidget *hb = gtk_header_bar_new();
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(hb), FALSE);
    gtk_widget_add_css_class(hb, "titlebar-vana");
    V.prev = wbtn("←", "vb", G_CALLBACK(on_prev));
    V.next = wbtn("→", "vb", G_CALLBACK(on_next));
    gtk_widget_set_tooltip_text(V.prev, "Previous (←)");
    gtk_widget_set_tooltip_text(V.next, "Next (→)");
    V.pos = gtk_label_new("");
    gtk_widget_add_css_class(V.pos, "vpos");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), V.prev);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), V.pos);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), V.next);
    V.title = gtk_label_new("");
    gtk_widget_add_css_class(V.title, "vtitle");
    gtk_label_set_ellipsize(GTK_LABEL(V.title), PANGO_ELLIPSIZE_MIDDLE);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(hb), V.title);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), wbtn("✕", "win", G_CALLBACK(on_close)));
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), wbtn("☐", "win", G_CALLBACK(on_max)));
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), wbtn("—", "win", G_CALLBACK(on_min)));
    gtk_window_set_titlebar(GTK_WINDOW(V.win), hb);

    V.view = WEBKIT_WEB_VIEW(webkit_web_view_new());
    WebKitSettings *s = webkit_web_view_get_settings(V.view);
    webkit_settings_set_allow_file_access_from_file_urls(s, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(s, FALSE);
    webkit_settings_set_default_font_family(s, "DejaVu Sans");
    GdkRGBA bg = { 0.043, 0.016, 0.125, 1 };
    webkit_web_view_set_background_color(V.view, &bg);
    gtk_window_set_child(GTK_WINDOW(V.win), GTK_WIDGET(V.view));

    GtkEventController *k = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(k, GTK_PHASE_CAPTURE);
    g_signal_connect(k, "key-pressed", G_CALLBACK(on_key), NULL);
    gtk_widget_add_controller(V.win, k);

    show();
    gtk_window_present(GTK_WINDOW(V.win));
}

int main(int argc, char **argv) {
    if (argc < 2) { g_printerr("usage: vana-viewer FILE\n"); return 2; }
    char *path = g_canonicalize_filename(argv[1], NULL);
    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) { g_printerr("vana-viewer: %s: not a file\n", argv[1]); return 1; }
    collect(path);
    g_free(path);
    /* same as the browser: GPU compositing leaves pages blank where Mesa has no driver */
    if (g_strcmp0(g_getenv("VANA_BROWSER_GPU"), "1") != 0) g_setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", FALSE);
    GtkApplication *app = gtk_application_new("org.openvana.Viewer", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    char *args[] = { argv[0], NULL };
    int r = g_application_run(G_APPLICATION(app), 1, args);
    g_object_unref(app);
    return r;
}
