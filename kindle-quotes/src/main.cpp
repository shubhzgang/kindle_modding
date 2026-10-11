#include <gtk/gtk.h>
#include <cstdio>
#include <string>

// zenquotes.io needs no API key (Kindle-friendly).
// Uses the `curl` binary via popen so we don't link libcurl on Kindle.
static const char *kQuoteUrl = "https://zenquotes.io/api/today";

static std::string run_cmd(const std::string &cmd) {
    std::string out;
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[4096];
    while (fgets(buf, sizeof(buf), p))
        out += buf;
    pclose(p);
    return out;
}

static std::string unescape_json_str(const std::string &s) {
    std::string r;
    r.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[i + 1];
            if (n == 'n') { r += '\n'; ++i; }
            else if (n == 'r') { ++i; }  // drop \r
            else if (n == '"') { r += '"'; ++i; }
            else if (n == '\\') { r += '\\'; ++i; }
            else if (n == '/') { r += '/'; ++i; }
            else if (n == 't') { r += ' '; ++i; }
            else if (n == 'u' && i + 5 < s.size()) { i += 5; r += '?'; }  // \uXXXX -> ?
            else { r += n; ++i; }
        } else {
            r += s[i];
        }
    }
    return r;
}

// Returns raw value of "key":"value" (handles escaped quotes).
static std::string json_field(const std::string &json, const std::string &key) {
    std::string pat = "\"" + key + "\":\"";
    size_t b = json.find(pat);
    if (b == std::string::npos) return "";
    b += pat.size();
    std::string raw;
    for (size_t i = b; i < json.size(); ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) {
            raw += json[i];
            raw += json[i + 1];
            ++i;
        } else if (json[i] == '"') {
            break;
        } else {
            raw += json[i];
        }
    }
    return unescape_json_str(raw);
}

struct Quote {
    std::string text;
    std::string author;
    std::string error;  // non-empty on failure
};

static Quote fetch_quote() {
    Quote q;
    std::string cmd = std::string("curl -sL --max-time 15 \"") + kQuoteUrl + "\"";
    std::string body = run_cmd(cmd);
    if (body.empty()) {
        q.error = "No network. Connect Wi-Fi and press Refresh.";
        return q;
    }
    q.text = json_field(body, "q");
    q.author = json_field(body, "a");
    if (q.text.empty()) {
        q.error = "Could not parse response. Press Refresh.";
        return q;
    }
    return q;
}

static GtkWidget *quote_label = nullptr;
static GtkWidget *author_label = nullptr;
static GtkWidget *status_label = nullptr;

static void show_quote(const Quote &q) {
    if (!q.error.empty()) {
        gtk_label_set_text(GTK_LABEL(quote_label), q.error.c_str());
        gtk_label_set_text(GTK_LABEL(author_label), "");
        gtk_label_set_text(GTK_LABEL(status_label), "offline");
    } else {
        std::string wrapped = "\"" + q.text + "\"";
        gtk_label_set_text(GTK_LABEL(quote_label), wrapped.c_str());
        std::string by = q.author.empty() ? "" : std::string("-- ") + q.author;
        gtk_label_set_text(GTK_LABEL(author_label), by.c_str());
        gtk_label_set_text(GTK_LABEL(status_label), "zenquotes.io / today");
    }
}

static void on_refresh(GtkWidget *, gpointer) {
    gtk_label_set_text(GTK_LABEL(quote_label), "Loading...");
    gtk_label_set_text(GTK_LABEL(status_label), "fetching...");
    while (gtk_events_pending())
        gtk_main_iteration();
    show_quote(fetch_quote());
}

static GtkWidget* make_hbox(int spacing) {
#if GTK_MAJOR_VERSION >= 3
    return gtk_box_new(GTK_ORIENTATION_HORIZONTAL, spacing);
#else
    return gtk_hbox_new(FALSE, spacing);
#endif
}

static GtkWidget* make_vbox(int spacing) {
#if GTK_MAJOR_VERSION >= 3
    return gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
#else
    return gtk_vbox_new(FALSE, spacing);
#endif
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "L:A_N:application_ID:org.kindlemodding.quotes_PC:T");
    gtk_window_set_default_size(GTK_WINDOW(win), 600, 800);
    gtk_container_set_border_width(GTK_CONTAINER(win), 12);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *vbox = make_vbox(10);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    GtkWidget *title = gtk_label_new("Daily Quote");
#if GTK_MAJOR_VERSION >= 3
    PangoFontDescription *tfd = pango_font_description_from_string("Sans Bold 20");
    gtk_widget_override_font(title, tfd);
    pango_font_description_free(tfd);
#endif
    gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 0);

    quote_label = gtk_label_new("Loading...");
    gtk_label_set_line_wrap(GTK_LABEL(quote_label), TRUE);
    gtk_label_set_justify(GTK_LABEL(quote_label), GTK_JUSTIFY_CENTER);
    gtk_misc_set_alignment(GTK_MISC(quote_label), 0.5f, 0.1f);
    gtk_widget_set_size_request(quote_label, 560, 400);
#if GTK_MAJOR_VERSION >= 3
    PangoFontDescription *qfd = pango_font_description_from_string("Sans 18");
    gtk_widget_override_font(quote_label, qfd);
    pango_font_description_free(qfd);
#endif
    gtk_box_pack_start(GTK_BOX(vbox), quote_label, TRUE, TRUE, 0);

    author_label = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(author_label), 0.9f, 0.0f);
    gtk_box_pack_start(GTK_BOX(vbox), author_label, FALSE, FALSE, 0);

    status_label = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(status_label), 0.5f, 0.0f);
    gtk_box_pack_start(GTK_BOX(vbox), status_label, FALSE, FALSE, 0);

    GtkWidget *hbox = make_hbox(10);
    gtk_box_pack_start(GTK_BOX(vbox), hbox, FALSE, FALSE, 0);

    GtkWidget *refresh = gtk_button_new_with_label("Refresh");
    GtkWidget *exit = gtk_button_new_with_label("Exit");
    gtk_widget_set_size_request(refresh, 140, 60);
    gtk_widget_set_size_request(exit, 140, 60);
    g_signal_connect(refresh, "clicked", G_CALLBACK(on_refresh), NULL);
    g_signal_connect(exit, "clicked", G_CALLBACK(gtk_main_quit), NULL);
    gtk_box_pack_start(GTK_BOX(hbox), refresh, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), exit, TRUE, TRUE, 0);

    gtk_widget_show_all(win);
    show_quote(fetch_quote());

    gtk_main();
    return 0;
}
