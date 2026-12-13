/* openVana 27 — Vana Browser: a web browser on WebKitGTK (GTK 4).
 * Tabs, address bar that also searches, back/forward/reload, start page, downloads to
 * ~/Downloads, find in page, zoom, full screen. The window draws its own synthwave title bar. */
#include <gtk/gtk.h>
#include <webkit/webkit.h>
#include <string.h>

#define START_URI "vana://start"
#define SEARCH "https://duckduckgo.com/?q="

typedef struct {
    GtkWidget *win, *stack, *tabbar, *entry, *progress, *back, *fwd, *reload;
    GtkWidget *findbar, *findentry;
    WebKitNetworkSession *session;
    GPtrArray *tabs;              /* Tab* */
} Browser;

typedef struct {
    Browser *b;
    WebKitWebView *view;
    GtkWidget *button, *label, *close;
} Tab;

static Browser B;

static const char *CSS =
    "window.vana { background: #0B0420; color: #EDEBFF; font-family: 'DejaVu Sans'; }"
    ".titlebar-vana { background: linear-gradient(90deg, #1a0b3d, #140833); border-bottom: 2px solid #FF2BD6;"
    "  padding: 6px 8px; min-height: 40px; }"
    ".navbar { background: #12062e; padding: 6px 8px; border-bottom: 1px solid rgba(138,59,255,0.6); }"
    "button.vb { background: #2a1060; color: #EDEBFF; border: 1px solid #8A3BFF; border-radius: 0;"
    "  padding: 4px 12px; min-height: 26px; font-weight: bold; box-shadow: none; text-shadow: none; }"
    "button.vb:hover { background: #3d1785; border-color: #3FD7FF; }"
    "button.vb:disabled { color: rgba(237,235,255,0.3); border-color: rgba(138,59,255,0.3); }"
    "button.win { background: transparent; border: none; color: #EDEBFF; min-width: 34px; padding: 4px; border-radius: 0; box-shadow: none; }"
    "button.win:hover { background: #3d1785; }"
    "button.winclose:hover { background: #FF2BD6; }"
    "button.tab { background: #1c0a45; color: rgba(237,235,255,0.75); border: 1px solid rgba(138,59,255,0.5);"
    "  border-radius: 0; padding: 3px 4px 3px 12px; min-width: 120px; box-shadow: none; }"
    "button.tab:hover { background: #2a1060; }"
    "button.tab.active { background: linear-gradient(90deg, #FF2BD6, #8A3BFF); color: white; border-color: #3FD7FF; }"
    "button.tabclose { background: transparent; border: none; padding: 0 6px; min-height: 18px; min-width: 18px; color: inherit; box-shadow: none; }"
    "button.tabclose:hover { background: rgba(11,4,32,0.5); }"
    "entry.url { background: #0B0420; color: #EDEBFF; border: 1px solid #8A3BFF; border-radius: 0;"
    "  min-height: 30px; padding: 0 10px; caret-color: #FF2BD6; box-shadow: none; outline: none; }"
    "entry.url:focus-within { border-color: #3FD7FF; }"
    "entry.url selection { background: rgba(255,43,214,0.45); }"
    "progressbar.load trough { background: transparent; min-height: 2px; border: none; }"
    "progressbar.load progress { background: linear-gradient(90deg, #FF2BD6, #8A3BFF, #3FD7FF); min-height: 2px; border: none; }"
    ".brand { font-weight: bold; font-style: italic; color: #EDEBFF; margin: 0 10px 0 4px; }"
    ".brand27 { font-weight: 900; font-style: italic; color: #FF2BD6; }"
    ".findbar { background: #12062e; padding: 4px 8px; border-top: 1px solid #8A3BFF; }";

/* the start page */
static const char *START_HTML =
    "<!doctype html><html><head><meta charset=utf-8><title>New tab</title><style>"
    "html,body{margin:0;height:100%;background:#0B0420;color:#EDEBFF;font-family:'DejaVu Sans',sans-serif;overflow:hidden}"
    ".sky{position:absolute;inset:0;background:linear-gradient(#0B0420 0%,#2a0b52 55%,#FF2BD6 62%,#0B0420 62.3%)}"
    ".grid{position:absolute;left:0;right:0;bottom:0;height:38%;"
    "background-image:linear-gradient(#3FD7FF 1px,transparent 1px),linear-gradient(90deg,#FF2BD6 1px,transparent 1px);background-size:60px 30px;opacity:.35}"
    ".sun{position:absolute;left:50%;bottom:38%;width:220px;height:110px;margin-left:-110px;border-radius:110px 110px 0 0;"
    "background:linear-gradient(#FFD23F,#FF2BD6 70%);-webkit-mask:repeating-linear-gradient(#000 0 14px,transparent 14px 20px);opacity:.85}"
    ".c{position:relative;z-index:2;display:flex;flex-direction:column;align-items:center;padding-top:7vh}"
    "h1{font-size:64px;font-style:italic;margin:0;letter-spacing:2px;text-shadow:0 0 18px #FF2BD6}"
    "h1 b{background:repeating-linear-gradient(#FF2BD6 0 6px,#8A3BFF 6px 9px,#3FD7FF 9px 12px);-webkit-background-clip:text;color:transparent}"
    "form{margin-top:28px;display:flex}"
    "input{width:min(560px,70vw);font-size:18px;padding:12px 16px;background:rgba(11,4,32,.85);color:#EDEBFF;border:2px solid #8A3BFF;outline:none;"
    "clip-path:polygon(12px 0,100% 0,calc(100% - 12px) 100%,0 100%)}"
    "input:focus{border-color:#3FD7FF}"
    "button{margin-left:-4px;font-size:16px;font-weight:bold;color:#fff;border:0;padding:0 26px;background:linear-gradient(90deg,#FF2BD6,#8A3BFF);"
    "clip-path:polygon(12px 0,100% 0,calc(100% - 12px) 100%,0 100%);cursor:pointer}"
    ".tiles{display:flex;gap:14px;margin-top:34px;flex-wrap:wrap;justify-content:center}"
    ".tiles a{display:block;width:120px;padding:14px 0;text-align:center;color:#EDEBFF;text-decoration:none;font-weight:bold;"
    "background:#1a0b3d;border:1px solid #8A3BFF;transform:skewX(-12deg)}"
    ".tiles a:hover{border-color:#3FD7FF;background:rgba(61,23,133,.9)}"
    ".tiles span{display:inline-block;transform:skewX(12deg)}"
    "</style></head><body><div class=sky></div><div class=sun></div><div class=grid></div><div class=c>"
    "<h1>openVana <b>27</b></h1>"
    "<form action='https://duckduckgo.com/'><input name=q placeholder='Search the web or type an address' autofocus><button>Go</button></form>"
    "<div class=tiles>"
    "<a href='https://en.wikipedia.org/'><span>Wikipedia</span></a>"
    "<a href='https://github.com/'><span>GitHub</span></a>"
    "<a href='https://www.youtube.com/'><span>YouTube</span></a>"
    "<a href='https://news.ycombinator.com/'><span>News</span></a>"
    "<a href='https://www.openstreetmap.org/'><span>Maps</span></a>"
    "</div></div></body></html>";

static Tab *current(void) {
    GtkWidget *w = gtk_stack_get_visible_child(GTK_STACK(B.stack));
    for (guint i = 0; i < B.tabs->len; i++) {
        Tab *t = g_ptr_array_index(B.tabs, i);
        if (GTK_WIDGET(t->view) == w) return t;
    }
    return NULL;
}

static void update_nav(void) {
    Tab *t = current();
    if (!t) return;
    gtk_widget_set_sensitive(B.back, webkit_web_view_can_go_back(t->view));
    gtk_widget_set_sensitive(B.fwd, webkit_web_view_can_go_forward(t->view));
    const char *uri = webkit_web_view_get_uri(t->view);
    if (!gtk_widget_has_focus(B.entry) && !gtk_widget_is_focus(gtk_widget_get_first_child(B.entry)))
        gtk_editable_set_text(GTK_EDITABLE(B.entry), uri && strcmp(uri, START_URI) && !g_str_has_prefix(uri, "vana:") ? uri : "");
    double p = webkit_web_view_get_estimated_load_progress(t->view);
    bool loading = webkit_web_view_is_loading(t->view);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(B.progress), loading ? p : 0);
    gtk_button_set_label(GTK_BUTTON(B.reload), loading ? "✕" : "↻");
    const char *title = webkit_web_view_get_title(t->view);
    char *wt = g_strdup_printf("%s — Vana Browser", title && *title ? title : "New tab");
    gtk_window_set_title(GTK_WINDOW(B.win), wt);
    g_free(wt);
    for (guint i = 0; i < B.tabs->len; i++) {
        Tab *x = g_ptr_array_index(B.tabs, i);
        if (x == t) gtk_widget_add_css_class(x->button, "active");
        else gtk_widget_remove_css_class(x->button, "active");
    }
}

static void tab_title(Tab *t) {
    const char *title = webkit_web_view_get_title(t->view);
    gtk_label_set_text(GTK_LABEL(t->label), title && *title ? title : "New tab");
    if (t == current()) update_nav();
}

static void load_input(WebKitWebView *v, const char *in) {
    while (*in == ' ') in++;
    if (!*in) { webkit_web_view_load_uri(v, START_URI); return; }
    char *uri;
    if (strstr(in, "://") || g_str_has_prefix(in, "about:") || g_str_has_prefix(in, "vana:")) uri = g_strdup(in);
    else if (!strchr(in, ' ') && (strchr(in, '.') || g_str_has_prefix(in, "localhost"))) uri = g_strdup_printf("https://%s", in);
    else { char *q = g_uri_escape_string(in, NULL, TRUE); uri = g_strconcat(SEARCH, q, NULL); g_free(q); }
    webkit_web_view_load_uri(v, uri);
    g_free(uri);
}

static void select_tab(Tab *t) {
    gtk_stack_set_visible_child(GTK_STACK(B.stack), GTK_WIDGET(t->view));
    update_nav();
    gtk_widget_grab_focus(GTK_WIDGET(t->view));
}

static Tab *new_tab(WebKitWebView *related, const char *uri, bool show);

static void close_tab(Tab *t) {
    guint idx;
    if (!g_ptr_array_find(B.tabs, t, &idx)) return;
    bool was_current = t == current();
    gtk_box_remove(GTK_BOX(B.tabbar), t->button);
    gtk_stack_remove(GTK_STACK(B.stack), GTK_WIDGET(t->view));
    g_ptr_array_remove_index(B.tabs, idx);
    g_free(t);
    if (B.tabs->len == 0) { gtk_window_destroy(GTK_WINDOW(B.win)); return; }
    if (was_current) select_tab(g_ptr_array_index(B.tabs, idx < B.tabs->len ? idx : B.tabs->len - 1));
}

/* ---- web view signals ---- */
static void on_notify(WebKitWebView *v, GParamSpec *p, Tab *t) {
    if (!strcmp(p->name, "title")) tab_title(t);
    else if (t == current()) update_nav();
}
static GtkWidget *on_create(WebKitWebView *v, WebKitNavigationAction *a, Tab *t) {
    Tab *n = new_tab(v, NULL, true);
    return GTK_WIDGET(n->view);
}
static void on_close_request(WebKitWebView *v, Tab *t) { close_tab(t); }
static gboolean on_decide_policy(WebKitWebView *v, WebKitPolicyDecision *d, WebKitPolicyDecisionType type, Tab *t) {
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE &&
        !webkit_response_policy_decision_is_mime_type_supported(WEBKIT_RESPONSE_POLICY_DECISION(d))) {
        webkit_policy_decision_download(d);      /* things the browser can't show are downloaded */
        return TRUE;
    }
    return FALSE;
}
static void on_fullscreen(WebKitWebView *v, gpointer full) {
    if (GPOINTER_TO_INT(full)) gtk_window_fullscreen(GTK_WINDOW(B.win));
    else gtk_window_unfullscreen(GTK_WINDOW(B.win));
}

/* ---- tab bar ---- */
static void tab_clicked(GtkButton *b, Tab *t) { select_tab(t); }
static void tab_close_clicked(GtkButton *b, Tab *t) { close_tab(t); }

static Tab *new_tab(WebKitWebView *related, const char *uri, bool show) {
    Tab *t = g_new0(Tab, 1);
    t->b = &B;
    if (related) t->view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "related-view", related, NULL));
    else t->view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "network-session", B.session, NULL));
    WebKitSettings *s = webkit_web_view_get_settings(t->view);
    webkit_settings_set_enable_developer_extras(s, TRUE);
    webkit_settings_set_enable_back_forward_navigation_gestures(s, TRUE);
    webkit_settings_set_default_font_family(s, "DejaVu Sans");
    webkit_settings_set_monospace_font_family(s, "DejaVu Sans Mono");
    webkit_settings_set_serif_font_family(s, "DejaVu Serif");
    webkit_settings_set_sans_serif_font_family(s, "DejaVu Sans");
    GdkRGBA bg = { 1, 1, 1, 1 };                        /* pages without their own background expect white */
    webkit_web_view_set_background_color(t->view, &bg);
    gtk_widget_set_vexpand(GTK_WIDGET(t->view), TRUE);
    gtk_widget_set_hexpand(GTK_WIDGET(t->view), TRUE);

    t->button = gtk_button_new();
    gtk_widget_add_css_class(t->button, "tab");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    t->label = gtk_label_new("New tab");
    gtk_label_set_ellipsize(GTK_LABEL(t->label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(t->label), 18);
    gtk_label_set_width_chars(GTK_LABEL(t->label), 12);
    gtk_label_set_xalign(GTK_LABEL(t->label), 0);
    gtk_widget_set_hexpand(t->label, TRUE);
    t->close = gtk_button_new_with_label("×");
    gtk_widget_add_css_class(t->close, "tabclose");
    gtk_widget_set_tooltip_text(t->close, "Close tab (Ctrl+W)");
    gtk_box_append(GTK_BOX(box), t->label);
    gtk_box_append(GTK_BOX(box), t->close);
    gtk_button_set_child(GTK_BUTTON(t->button), box);
    g_signal_connect(t->button, "clicked", G_CALLBACK(tab_clicked), t);
    g_signal_connect(t->close, "clicked", G_CALLBACK(tab_close_clicked), t);
    gtk_box_append(GTK_BOX(B.tabbar), t->button);

    g_signal_connect(t->view, "notify::title", G_CALLBACK(on_notify), t);
    g_signal_connect(t->view, "notify::uri", G_CALLBACK(on_notify), t);
    g_signal_connect(t->view, "notify::estimated-load-progress", G_CALLBACK(on_notify), t);
    g_signal_connect(t->view, "notify::is-loading", G_CALLBACK(on_notify), t);
    g_signal_connect(t->view, "create", G_CALLBACK(on_create), t);
    g_signal_connect(t->view, "close", G_CALLBACK(on_close_request), t);
    g_signal_connect(t->view, "decide-policy", G_CALLBACK(on_decide_policy), t);
    g_signal_connect(t->view, "enter-fullscreen", G_CALLBACK(on_fullscreen), GINT_TO_POINTER(1));
    g_signal_connect(t->view, "leave-fullscreen", G_CALLBACK(on_fullscreen), GINT_TO_POINTER(0));
    g_signal_connect_swapped(t->view, "ready-to-show", G_CALLBACK(select_tab), t);

    gtk_stack_add_child(GTK_STACK(B.stack), GTK_WIDGET(t->view));
    g_ptr_array_add(B.tabs, t);
    if (uri) load_input(t->view, uri);
    else if (!related) webkit_web_view_load_uri(t->view, START_URI);
    if (show) select_tab(t);
    if (!uri && !related) { gtk_widget_grab_focus(B.entry); }
    return t;
}

/* ---- the vana:// scheme (start page) ---- */
static void vana_scheme(WebKitURISchemeRequest *r, gpointer data) {
    GInputStream *s = g_memory_input_stream_new_from_data(START_HTML, -1, NULL);
    webkit_uri_scheme_request_finish(r, s, strlen(START_HTML), "text/html");
    g_object_unref(s);
}

/* ---- downloads ---- */
static gboolean dl_destination(WebKitDownload *d, const char *name, gpointer data) {
    const char *dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    char *base = g_build_filename(dir ? dir : g_get_home_dir(), dir ? "" : "Downloads", NULL);
    g_mkdir_with_parents(base, 0755);
    char *safe = g_path_get_basename(name && *name ? name : "download");
    char *path = g_build_filename(base, safe, NULL);
    const char *dot = strrchr(safe, '.');                  /* "file.pdf" -> "file (2).pdf" */
    if (!dot || dot == safe) dot = safe + strlen(safe);
    for (int i = 2; g_file_test(path, G_FILE_TEST_EXISTS) && i < 1000; i++) {
        g_free(path);
        char *alt = g_strdup_printf("%.*s (%d)%s", (int)(dot - safe), safe, i, dot);
        path = g_build_filename(base, alt, NULL);
        g_free(alt);
    }
    webkit_download_set_destination(d, path);
    g_free(path); g_free(safe); g_free(base);
    return TRUE;
}
static void notify(const char *summary, const char *body) {
    const char *argv[] = { "vana-notify", "-a", "Vana Browser", "-i", "web-browser", summary, body, NULL };
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}
static void dl_finished(WebKitDownload *d, gpointer data) {
    const char *dest = webkit_download_get_destination(d);
    char *name = dest ? g_path_get_basename(dest) : g_strdup("file");
    notify("Download finished", name);
    g_free(name);
}
static void dl_failed(WebKitDownload *d, GError *e, gpointer data) {
    if (!g_error_matches(e, WEBKIT_DOWNLOAD_ERROR, WEBKIT_DOWNLOAD_ERROR_CANCELLED_BY_USER)) notify("Download failed", e->message);
}
static void dl_started(WebKitNetworkSession *s, WebKitDownload *d, gpointer data) {
    g_signal_connect(d, "decide-destination", G_CALLBACK(dl_destination), NULL);
    g_signal_connect(d, "finished", G_CALLBACK(dl_finished), NULL);
    g_signal_connect(d, "failed", G_CALLBACK(dl_failed), NULL);
    notify("Downloading…", "The file goes to your Downloads folder.");
}

/* ---- toolbar actions ---- */
static void act_back(void) { Tab *t = current(); if (t) webkit_web_view_go_back(t->view); }
static void act_fwd(void) { Tab *t = current(); if (t) webkit_web_view_go_forward(t->view); }
static void act_reload(void) {
    Tab *t = current();
    if (!t) return;
    if (webkit_web_view_is_loading(t->view)) webkit_web_view_stop_loading(t->view);
    else webkit_web_view_reload(t->view);
}
static void act_home(void) { Tab *t = current(); if (t) webkit_web_view_load_uri(t->view, START_URI); }
static void act_newtab(void) { new_tab(NULL, NULL, true); }
static void act_go(GtkEntry *e) {
    Tab *t = current();
    if (!t) return;
    load_input(t->view, gtk_editable_get_text(GTK_EDITABLE(e)));
    gtk_widget_grab_focus(GTK_WIDGET(t->view));
}
static void act_find(void) {
    Tab *t = current();
    if (!t) return;
    WebKitFindController *fc = webkit_web_view_get_find_controller(t->view);
    const char *q = gtk_editable_get_text(GTK_EDITABLE(B.findentry));
    if (*q) webkit_find_controller_search(fc, q, WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND, 1000);
    else webkit_find_controller_search_finish(fc);
}
static void act_find_close(void) {
    Tab *t = current();
    if (t) webkit_find_controller_search_finish(webkit_web_view_get_find_controller(t->view));
    gtk_widget_set_visible(B.findbar, FALSE);
}
static void act_min(void) { gtk_window_minimize(GTK_WINDOW(B.win)); }
static void act_max(void) {
    if (gtk_window_is_maximized(GTK_WINDOW(B.win))) gtk_window_unmaximize(GTK_WINDOW(B.win));
    else gtk_window_maximize(GTK_WINDOW(B.win));
}
static void act_quit(void) { gtk_window_close(GTK_WINDOW(B.win)); }

static gboolean on_key(GtkEventControllerKey *c, guint key, guint code, GdkModifierType mods, gpointer data) {
    Tab *t = current();
    bool ctrl = mods & GDK_CONTROL_MASK, shift = mods & GDK_SHIFT_MASK, alt = mods & GDK_ALT_MASK;
    if (ctrl && (key == GDK_KEY_t || key == GDK_KEY_T)) { act_newtab(); return TRUE; }
    if (ctrl && (key == GDK_KEY_w || key == GDK_KEY_W)) { if (t) close_tab(t); return TRUE; }
    if ((ctrl && (key == GDK_KEY_l || key == GDK_KEY_L)) || key == GDK_KEY_F6) {
        gtk_widget_grab_focus(B.entry);
        gtk_editable_select_region(GTK_EDITABLE(B.entry), 0, -1);
        return TRUE;
    }
    if (ctrl && (key == GDK_KEY_f || key == GDK_KEY_F)) {
        gtk_widget_set_visible(B.findbar, TRUE);
        gtk_widget_grab_focus(B.findentry);
        return TRUE;
    }
    if (key == GDK_KEY_Escape && gtk_widget_get_visible(B.findbar)) { act_find_close(); return TRUE; }
    if (key == GDK_KEY_F5 || (ctrl && (key == GDK_KEY_r || key == GDK_KEY_R))) {
        if (t) { if (shift) webkit_web_view_reload_bypass_cache(t->view); else webkit_web_view_reload(t->view); }
        return TRUE;
    }
    if (alt && key == GDK_KEY_Left) { act_back(); return TRUE; }
    if (alt && key == GDK_KEY_Right) { act_fwd(); return TRUE; }
    if (alt && key == GDK_KEY_Home) { act_home(); return TRUE; }
    if (key == GDK_KEY_F11) {
        if (gtk_window_is_fullscreen(GTK_WINDOW(B.win))) gtk_window_unfullscreen(GTK_WINDOW(B.win));
        else gtk_window_fullscreen(GTK_WINDOW(B.win));
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_Tab && B.tabs->len > 1 && t) {
        guint i; g_ptr_array_find(B.tabs, t, &i);
        i = shift ? (i + B.tabs->len - 1) % B.tabs->len : (i + 1) % B.tabs->len;
        select_tab(g_ptr_array_index(B.tabs, i));
        return TRUE;
    }
    if (ctrl && t && (key == GDK_KEY_plus || key == GDK_KEY_equal || key == GDK_KEY_KP_Add)) {
        webkit_web_view_set_zoom_level(t->view, webkit_web_view_get_zoom_level(t->view) * 1.1); return TRUE; }
    if (ctrl && t && (key == GDK_KEY_minus || key == GDK_KEY_KP_Subtract)) {
        webkit_web_view_set_zoom_level(t->view, webkit_web_view_get_zoom_level(t->view) / 1.1); return TRUE; }
    if (ctrl && t && key == GDK_KEY_0) { webkit_web_view_set_zoom_level(t->view, 1.0); return TRUE; }
    if (ctrl && shift && t && (key == GDK_KEY_i || key == GDK_KEY_I)) {
        webkit_web_inspector_show(webkit_web_view_get_inspector(t->view)); return TRUE; }
    return FALSE;
}

static GtkWidget *button(const char *label, const char *tip, const char *cls, GCallback cb) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, cls);
    if (tip) gtk_widget_set_tooltip_text(b, tip);
    gtk_widget_set_focusable(b, FALSE);
    g_signal_connect_swapped(b, "clicked", cb, NULL);
    return b;
}

static void activate(GtkApplication *app, gpointer data) {
    char **uris = data;
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, NULL);

    char *data_dir = g_build_filename(g_get_user_data_dir(), "vana-browser", NULL);
    char *cache_dir = g_build_filename(g_get_user_cache_dir(), "vana-browser", NULL);
    B.session = webkit_network_session_new(data_dir, cache_dir);
    g_free(data_dir); g_free(cache_dir);
    webkit_cookie_manager_set_persistent_storage(webkit_network_session_get_cookie_manager(B.session),
        g_build_filename(g_get_user_data_dir(), "vana-browser", "cookies.sqlite", NULL), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    webkit_cookie_manager_set_accept_policy(webkit_network_session_get_cookie_manager(B.session),
                                            WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    g_signal_connect(B.session, "download-started", G_CALLBACK(dl_started), NULL);
    WebKitWebContext *ctx = webkit_web_context_get_default();
    webkit_web_context_register_uri_scheme(ctx, "vana", vana_scheme, NULL, NULL);
    webkit_security_manager_register_uri_scheme_as_secure(webkit_web_context_get_security_manager(ctx), "vana");
    B.tabs = g_ptr_array_new();

    B.win = gtk_application_window_new(app);
    gtk_widget_add_css_class(B.win, "vana");
    gtk_window_set_title(GTK_WINDOW(B.win), "Vana Browser");
    gtk_window_set_default_size(GTK_WINDOW(B.win), 1100, 720);
    gtk_window_set_icon_name(GTK_WINDOW(B.win), "web-browser");

    /* title bar: brand, tabs, new tab, window buttons */
    GtkWidget *hb = gtk_header_bar_new();
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(hb), FALSE);
    gtk_widget_add_css_class(hb, "titlebar-vana");
    GtkWidget *brand = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(brand), "<span size='large'>Vana <span foreground='#FF2BD6'>Browser</span></span>");
    gtk_widget_add_css_class(brand, "brand");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(hb), brand);
    B.tabbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *tabscroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tabscroll), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tabscroll), B.tabbar);
    gtk_widget_set_hexpand(tabscroll, TRUE);
    GtkWidget *tabs_and_plus = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(tabs_and_plus), tabscroll);
    gtk_box_append(GTK_BOX(tabs_and_plus), button("+", "New tab (Ctrl+T)", "vb", G_CALLBACK(act_newtab)));
    gtk_widget_set_hexpand(tabs_and_plus, TRUE);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(hb), tabs_and_plus);
    GtkWidget *wb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_append(GTK_BOX(wb), button("—", "Minimize", "win", G_CALLBACK(act_min)));
    gtk_box_append(GTK_BOX(wb), button("☐", "Maximize", "win", G_CALLBACK(act_max)));
    GtkWidget *cb = button("✕", "Close", "win", G_CALLBACK(act_quit));
    gtk_widget_add_css_class(cb, "winclose");
    gtk_box_append(GTK_BOX(wb), cb);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), wb);
    gtk_window_set_titlebar(GTK_WINDOW(B.win), hb);

    /* navigation bar */
    GtkWidget *nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(nav, "navbar");
    B.back = button("←", "Back (Alt+Left)", "vb", G_CALLBACK(act_back));
    B.fwd = button("→", "Forward (Alt+Right)", "vb", G_CALLBACK(act_fwd));
    B.reload = button("↻", "Reload (F5)", "vb", G_CALLBACK(act_reload));
    gtk_box_append(GTK_BOX(nav), B.back);
    gtk_box_append(GTK_BOX(nav), B.fwd);
    gtk_box_append(GTK_BOX(nav), B.reload);
    gtk_box_append(GTK_BOX(nav), button("⌂", "Start page (Alt+Home)", "vb", G_CALLBACK(act_home)));
    B.entry = gtk_entry_new();
    gtk_widget_add_css_class(B.entry, "url");
    gtk_entry_set_placeholder_text(GTK_ENTRY(B.entry), "Search the web or type an address");
    gtk_entry_set_input_purpose(GTK_ENTRY(B.entry), GTK_INPUT_PURPOSE_URL);
    gtk_widget_set_hexpand(B.entry, TRUE);
    g_signal_connect(B.entry, "activate", G_CALLBACK(act_go), NULL);
    gtk_box_append(GTK_BOX(nav), B.entry);

    B.progress = gtk_progress_bar_new();
    gtk_widget_add_css_class(B.progress, "load");

    B.stack = gtk_stack_new();
    gtk_widget_set_vexpand(B.stack, TRUE);
    g_signal_connect_swapped(B.stack, "notify::visible-child", G_CALLBACK(update_nav), NULL);

    B.findbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(B.findbar, "findbar");
    B.findentry = gtk_search_entry_new();
    gtk_widget_add_css_class(B.findentry, "url");
    gtk_widget_set_size_request(B.findentry, 300, -1);
    g_signal_connect(B.findentry, "search-changed", G_CALLBACK(act_find), NULL);
    g_signal_connect_swapped(B.findentry, "activate", G_CALLBACK(act_find), NULL);
    gtk_box_append(GTK_BOX(B.findbar), gtk_label_new("Find in page"));
    gtk_box_append(GTK_BOX(B.findbar), B.findentry);
    gtk_box_append(GTK_BOX(B.findbar), button("Close", NULL, "vb", G_CALLBACK(act_find_close)));
    gtk_widget_set_visible(B.findbar, FALSE);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(vbox), nav);
    gtk_box_append(GTK_BOX(vbox), B.progress);
    gtk_box_append(GTK_BOX(vbox), B.stack);
    gtk_box_append(GTK_BOX(vbox), B.findbar);
    gtk_window_set_child(GTK_WINDOW(B.win), vbox);

    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key), NULL);
    gtk_widget_add_controller(B.win, keys);

    if (uris && uris[0]) for (int i = 0; uris[i]; i++) new_tab(NULL, uris[i], i == 0);
    else new_tab(NULL, NULL, true);
    gtk_window_present(GTK_WINDOW(B.win));
}

int main(int argc, char **argv) {
    /* GPU compositing leaves pages blank where Mesa has no driver (VMs, many cards):
       off unless VANA_BROWSER_GPU=1 */
    if (g_strcmp0(g_getenv("VANA_BROWSER_GPU"), "1") != 0) g_setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", FALSE);
    GtkApplication *app = gtk_application_new("org.openvana.Browser", G_APPLICATION_NON_UNIQUE);
    char **uris = argc > 1 ? argv + 1 : NULL;
    g_signal_connect(app, "activate", G_CALLBACK(activate), uris);
    int r = g_application_run(G_APPLICATION(app), 1, argv);   /* our arguments are web addresses */
    g_object_unref(app);
    return r;
}
