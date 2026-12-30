#include <gtk/gtk.h>
#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

// Usage: kindle-clock [settings-file]
//
// The Kindle has GTK 2.20 and glib 2.29, which are older than the SDK headers claim.
// Sizes are in pixels, for the Paperwhite's 1236px wide screen.

static const int kBorder = 40;
static const int kTextWidth = 1236 - 2 * kBorder;

struct Setting {
    const char *key;
    const char *title;
    std::vector<const char *> options;
    int value;  // index into options; this is what gets saved, so only append options
    GtkWidget *button;
};

enum { TIME_FORMAT, SECONDS, WEEKDAY, DATE_FORMAT };

static Setting settings[] = {
    {"time_format", "Time format", {"24-hour", "12-hour"}, 0, nullptr},
    {"seconds", "Seconds", {"Off", "On"}, 0, nullptr},
    {"weekday", "Weekday", {"Wednesday", "Wed", "Off"}, 0, nullptr},
    {"date_format", "Date format",
     {"31 December 2026", "December 31, 2026", "31 Dec 2026", "31/12/2026", "12/31/2026", "2026-12-31"},
     0, nullptr},
};

// Same order as the options above
static const char *const kWeekdayFormats[] = {"%A", "%a", ""};
static const char *const kDateFormats[] = {"%-d %B %Y", "%B %-d, %Y", "%-d %b %Y",
                                           "%d/%m/%Y", "%m/%d/%Y", "%Y-%m-%d"};

enum { PAGE_CLOCK, PAGE_SETTINGS };

static const char *settings_path = "kindle-clock.conf";
static GtkWidget *pages = nullptr;
static GtkWidget *weekday_label = nullptr;
static GtkWidget *time_label = nullptr;
static GtkWidget *ampm_label = nullptr;
static GtkWidget *date_label = nullptr;

static void load_settings() {
    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, settings_path, G_KEY_FILE_NONE, nullptr)) {
        for (Setting &s : settings) {
            int value = g_key_file_get_integer(file, "clock", s.key, nullptr);
            if (value >= 0 && value < (int)s.options.size())
                s.value = value;
        }
    }
    g_key_file_free(file);
}

static void save_settings() {
    GKeyFile *file = g_key_file_new();
    for (const Setting &s : settings)
        g_key_file_set_integer(file, "clock", s.key, s.value);
    gchar *data = g_key_file_to_data(file, nullptr, nullptr);
    GError *error = nullptr;
    if (!g_file_set_contents(settings_path, data, -1, &error)) {
        g_printerr("Could not save settings: %s\n", error->message);
        g_error_free(error);
    }
    g_free(data);
    g_key_file_free(file);
}

static std::string format_time(const char *format, const tm &t) {
    char buf[64];
    return std::string(buf, strftime(buf, sizeof(buf), format, &t));
}

static std::string sized(const std::string &text, int px, const char *font = "Sans") {
    gchar *markup = g_markup_printf_escaped("<span font_desc=\"%s %dpx\">%s</span>", font, px, text.c_str());
    std::string result = markup;
    g_free(markup);
    return result;
}

// Leaves the label alone when nothing changed, so the e-ink screen is not redrawn.
static void set_markup(GtkWidget *label, const std::string &markup) {
    if (markup != gtk_label_get_label(GTK_LABEL(label)))
        gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
}

// Largest font size, up to max_px, at which the text fits across the screen.
static int fit(const std::string &text, int max_px, const char *font = "Sans") {
    PangoLayout *layout = gtk_widget_create_pango_layout(time_label, nullptr);
    pango_layout_set_markup(layout, sized(text, 100, font).c_str(), -1);
    int width_at_100px;
    pango_layout_get_pixel_size(layout, &width_at_100px, nullptr);
    g_object_unref(layout);
    return std::min(max_px, 100 * kTextWidth / std::max(width_at_100px, 1));
}

static void update_clock() {
    time_t now = time(nullptr);
    tm t = *localtime(&now);
    bool twelve_hour = settings[TIME_FORMAT].value == 1;
    bool seconds = settings[SECONDS].value == 1;

    std::string format = twelve_hour ? "%-I:%M" : "%H:%M";
    if (seconds)
        format += ":%S";
    // Fitted to the widest possible time, so the size does not change through the day
    int time_px = fit(seconds ? "00:00:00" : "00:00", 600, "Sans Bold");
    std::string weekday = format_time(kWeekdayFormats[settings[WEEKDAY].value], t);
    std::string date = format_time(kDateFormats[settings[DATE_FORMAT].value], t);

    set_markup(weekday_label, sized(weekday, fit(weekday, 160)));
    set_markup(time_label, sized(format_time(format.c_str(), t), time_px, "Sans Bold"));
    set_markup(ampm_label, sized(!twelve_hour ? "" : t.tm_hour < 12 ? "AM" : "PM", 120));
    set_markup(date_label, sized(date, fit(date, 160)));
}

// Runs just after each second starts. Checking every second even when seconds are hidden
// means the time is right almost immediately after the Kindle wakes from sleep.
static gboolean on_tick(gpointer) {
    update_clock();
    GTimeVal now;
    g_get_current_time(&now);
    g_timeout_add(1000 - now.tv_usec / 1000, on_tick, nullptr);
    return FALSE;
}

static void show_page(GtkWidget *, gpointer page) {
    gtk_notebook_set_current_page(GTK_NOTEBOOK(pages), GPOINTER_TO_INT(page));
}

static GtkWidget *make_label(const char *text, int px) {
    GtkWidget *label = gtk_label_new(nullptr);
    set_markup(label, sized(text, px));
    return label;
}

static GtkWidget *make_button(const char *text, GCallback callback, gpointer data) {
    GtkWidget *button = gtk_button_new();
    gtk_container_add(GTK_CONTAINER(button), make_label(text, 48));
    gtk_widget_set_size_request(button, -1, 130);
    g_signal_connect(button, "clicked", callback, data);
    return button;
}

static void on_setting_clicked(GtkWidget *, gpointer data) {
    Setting *s = (Setting *)data;
    s->value = (s->value + 1) % s->options.size();
    set_markup(gtk_bin_get_child(GTK_BIN(s->button)), sized(s->options[s->value], 48));
    save_settings();
    update_clock();
}

static GtkWidget *make_clock_page() {
    GtkWidget *page = gtk_vbox_new(FALSE, 0);

    weekday_label = gtk_label_new(nullptr);
    time_label = gtk_label_new(nullptr);
    ampm_label = gtk_label_new(nullptr);
    date_label = gtk_label_new(nullptr);
    GtkWidget *face = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(face), weekday_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), time_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), ampm_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), date_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), face, TRUE, FALSE, 0);  // centred vertically

    GtkWidget *buttons = gtk_hbox_new(TRUE, 30);
    gtk_box_pack_start(GTK_BOX(buttons),
                       make_button("Settings", G_CALLBACK(show_page), GINT_TO_POINTER(PAGE_SETTINGS)),
                       TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(buttons), make_button("Exit", G_CALLBACK(gtk_main_quit), nullptr),
                       TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    return page;
}

static GtkWidget *make_settings_page() {
    GtkWidget *page = gtk_vbox_new(FALSE, 30);
    gtk_box_pack_start(GTK_BOX(page), make_label("Settings", 72), FALSE, FALSE, 30);

    for (Setting &s : settings) {
        GtkWidget *title = make_label(s.title, 48);
        gtk_misc_set_alignment(GTK_MISC(title), 0.0f, 0.5f);
        s.button = make_button(s.options[s.value], G_CALLBACK(on_setting_clicked), &s);
        GtkWidget *row = gtk_hbox_new(TRUE, 30);
        gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(row), s.button, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(page), row, FALSE, FALSE, 0);
    }

    gtk_box_pack_end(GTK_BOX(page),
                     make_button("Done", G_CALLBACK(show_page), GINT_TO_POINTER(PAGE_CLOCK)),
                     FALSE, FALSE, 0);
    return page;
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    if (argc > 1)
        settings_path = argv[1];
    load_settings();

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    // Read by the Kindle's window manager, see docs/awesome-window-manager.html
    gtk_window_set_title(GTK_WINDOW(win), "L:A_N:application_ID:org.kindlemodding.clock_PC:T");
    gtk_container_set_border_width(GTK_CONTAINER(win), kBorder);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

    pages = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(pages), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(pages), FALSE);
    gtk_notebook_append_page(GTK_NOTEBOOK(pages), make_clock_page(), nullptr);
    gtk_notebook_append_page(GTK_NOTEBOOK(pages), make_settings_page(), nullptr);
    gtk_container_add(GTK_CONTAINER(win), pages);

    on_tick(nullptr);
    gtk_widget_show_all(win);
    gtk_main();
    return 0;
}
