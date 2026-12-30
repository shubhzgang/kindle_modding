#include <gtk/gtk.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

// Usage: kindle-clock [settings-file]
//
// The Kindle has GTK 2.20 and glib 2.29, which are older than the SDK headers claim.
// Sizes are in pixels, for the Paperwhite's screen held sideways (1648x1236).

static const int kBorder = 40;
static const int kTextWidth = 1648 - 2 * kBorder;
static const int kMinute = 60;         // seconds
static const int kAlertSeconds = 60;   // how long the front light keeps pulsing
static const int kFlashSeconds = 20;   // how long the screen keeps flashing
static const int kPulseSeconds = 4;    // one fade up and down

// ---------------------------------------------------------------- settings

struct Setting {
    const char *key;
    const char *title;
    std::vector<const char *> options;
    int value;  // index into options; this is what gets saved, so only append options
    GtkWidget *button;
};

// FOCUS, SHORT_BREAK and LONG_BREAK are also used as the Pomodoro phases
enum { TIME_FORMAT, SECONDS, WEEKDAY, DATE_FORMAT, FOCUS, SHORT_BREAK, LONG_BREAK, ROUNDS, SETTING_COUNT };

static Setting settings[SETTING_COUNT] = {
    {"time_format", "Time", {"24-hour", "12-hour"}, 0, nullptr},
    {"seconds", "Seconds", {"Off", "On"}, 0, nullptr},
    {"weekday", "Weekday", {"Wednesday", "Wed", "Off"}, 0, nullptr},
    {"date_format", "Date",
     {"31 December 2026", "December 31, 2026", "31 Dec 2026", "31/12/2026", "12/31/2026", "2026-12-31"},
     0, nullptr},
    {"focus", "Focus", {"15 min", "20 min", "25 min", "30 min", "45 min", "50 min", "60 min"}, 2, nullptr},
    {"short_break", "Short break", {"3 min", "5 min", "10 min"}, 1, nullptr},
    {"long_break", "Long break", {"10 min", "15 min", "20 min", "30 min"}, 1, nullptr},
    {"rounds", "Rounds", {"2", "3", "4", "5", "6"}, 2, nullptr},
};

// Same order as the options above
static const char *const kWeekdayFormats[] = {"%A", "%a", ""};
static const char *const kDateFormats[] = {"%-d %B %Y", "%B %-d, %Y", "%-d %b %Y",
                                           "%d/%m/%Y", "%m/%d/%Y", "%Y-%m-%d"};

static const char *settings_path = "kindle-clock.conf";

// The leading number of the chosen option, e.g. 25 for "25 min"
static int setting_number(int index) {
    return atoi(settings[index].options[settings[index].value]);
}

static void load_settings() {
    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, settings_path, G_KEY_FILE_NONE, nullptr)) {
        for (Setting &s : settings) {
            GError *error = nullptr;
            int value = g_key_file_get_integer(file, "clock", s.key, &error);
            if (!error && value >= 0 && value < (int)s.options.size())
                s.value = value;
            g_clear_error(&error);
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

// ---------------------------------------------------------------- text and widgets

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

// Largest font size, up to max_px, at which the text fits in width.
static int fit(GtkWidget *label, const std::string &text, int max_px, const char *font = "Sans",
               int width = kTextWidth) {
    PangoLayout *layout = gtk_widget_create_pango_layout(label, nullptr);
    pango_layout_set_markup(layout, sized(text, 100, font).c_str(), -1);
    int width_at_100px;
    pango_layout_get_pixel_size(layout, &width_at_100px, nullptr);
    g_object_unref(layout);
    return std::min(max_px, 100 * width / std::max(width_at_100px, 1));
}

static GtkWidget *make_label(const char *text, int px) {
    GtkWidget *label = gtk_label_new(nullptr);
    set_markup(label, sized(text, px));
    return label;
}

static void set_button_text(GtkWidget *button, const char *text, const char *font = "Sans") {
    set_markup(gtk_bin_get_child(GTK_BIN(button)), sized(text, 48, font));
}

static GtkWidget *make_button(const char *text, GCallback callback, gpointer data) {
    GtkWidget *button = gtk_button_new();
    gtk_container_add(GTK_CONTAINER(button), make_label(text, 48));
    gtk_widget_set_size_request(button, -1, 120);
    g_signal_connect(button, "clicked", callback, data);
    return button;
}

static void add_button(GtkWidget *row, GtkWidget *button) {
    gtk_box_pack_start(GTK_BOX(row), button, TRUE, TRUE, 0);
}

// ---------------------------------------------------------------- pages

enum { PAGE_CLOCK, PAGE_POMODORO, PAGE_STOPWATCH, PAGE_SETTINGS, PAGE_ALERT };

static const char *const kPageNames[] = {"Clock", "Pomodoro", "Stopwatch", "Settings"};

static GtkWidget *window = nullptr;
static GtkWidget *pages = nullptr;
static GtkWidget *nav = nullptr;
static GtkWidget *nav_buttons[PAGE_ALERT];

static void update_timers();

static void show_page(int page) {
    gtk_notebook_set_current_page(GTK_NOTEBOOK(pages), page);
    if (page == PAGE_ALERT) {
        gtk_widget_hide(nav);
        return;
    }
    gtk_widget_show(nav);
    for (int i = 0; i < PAGE_ALERT; i++)
        set_button_text(nav_buttons[i], kPageNames[i], i == page ? "Sans Bold" : "Sans");
    update_timers();
}

static void on_nav_clicked(GtkWidget *, gpointer page) {
    show_page(GPOINTER_TO_INT(page));
}

// ---------------------------------------------------------------- clock

static GtkWidget *time_label = nullptr;
static GtkWidget *date_label = nullptr;

static std::string format_time(const char *format, const tm &t) {
    char buf[64];
    return std::string(buf, strftime(buf, sizeof(buf), format, &t));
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
    int px = fit(time_label, seconds ? "00:00:00" : "00:00", 600, "Sans Bold", kTextWidth - (twelve_hour ? 240 : 0));
    std::string markup = sized(format_time(format.c_str(), t), px, "Sans Bold");
    if (twelve_hour)
        markup += sized(t.tm_hour < 12 ? " AM" : " PM", 120);
    set_markup(time_label, markup);

    std::string date = format_time(kWeekdayFormats[settings[WEEKDAY].value], t);
    if (!date.empty())
        date += ", ";
    date += format_time(kDateFormats[settings[DATE_FORMAT].value], t);
    set_markup(date_label, sized(date, fit(date_label, date, 130)));
}

static GtkWidget *make_clock_page() {
    time_label = gtk_label_new(nullptr);
    date_label = gtk_label_new(nullptr);
    GtkWidget *face = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), time_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), date_label, FALSE, FALSE, 0);
    GtkWidget *page = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), face, TRUE, FALSE, 0);  // centred vertically
    return page;
}

// ---------------------------------------------------------------- timers

// Seconds that keep counting if the Kindle sleeps and ignore changes to the wall clock.
static double now_seconds() {
    timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

struct Timer {
    bool running = false;
    double started_at = 0;
    double accumulated = 0;

    double elapsed() const { return accumulated + (running ? now_seconds() - started_at : 0); }
    void toggle() {
        accumulated = elapsed();
        started_at = now_seconds();
        running = !running;
    }
    void reset() { *this = Timer(); }
};

struct TimerPage {
    Timer timer;
    GtkWidget *title;
    GtkWidget *digits;
    GtkWidget *start_button;
};

static TimerPage pomodoro;
static TimerPage stopwatch;
static int phase = FOCUS;
static int round_number = 1;
static int phase_seconds = 0;  // fixed once a phase starts, so changing settings cannot end it early

static void start_alert();

static void set_phase(int new_phase) {
    phase = new_phase;
    phase_seconds = setting_number(phase) * kMinute;
    pomodoro.timer.reset();
}

static void next_phase() {
    if (phase == FOCUS) {
        set_phase(round_number >= setting_number(ROUNDS) ? LONG_BREAK : SHORT_BREAK);
    } else {
        round_number = phase == LONG_BREAK ? 1 : round_number + 1;
        set_phase(FOCUS);
    }
}

static void show_timer(TimerPage &page, const std::string &title, int seconds) {
    char text[32];
    if (seconds >= 3600)
        g_snprintf(text, sizeof(text), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        g_snprintf(text, sizeof(text), "%02d:%02d", seconds / 60, seconds % 60);
    std::string widest = text;
    for (char &c : widest)
        if (c != ':')
            c = '0';
    set_markup(page.title, sized(title, 80));
    set_markup(page.digits, sized(text, fit(page.digits, widest, 480, "Sans Bold"), "Sans Bold"));
    set_button_text(page.start_button, page.timer.running         ? "Pause"
                                       : page.timer.accumulated > 0 ? "Resume"
                                                                    : "Start");
}

static void update_timers() {
    Timer &timer = pomodoro.timer;
    if (!timer.running && timer.accumulated == 0)
        set_phase(phase);  // not started yet, so pick up any change in settings
    double remaining = phase_seconds - timer.elapsed();
    if (timer.running && remaining <= 0) {
        next_phase();
        start_alert();
        return;
    }

    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(pages));
    if (page == PAGE_POMODORO) {
        std::string title = settings[phase].title;
        if (phase == FOCUS) {
            // Lowering the number of rounds midway can leave the current round above it
            int rounds = std::max(setting_number(ROUNDS), round_number);
            title += " " + std::to_string(round_number) + " of " + std::to_string(rounds);
        }
        show_timer(pomodoro, title, (int)std::ceil(remaining));
    } else if (page == PAGE_STOPWATCH) {
        show_timer(stopwatch, "Stopwatch", (int)stopwatch.timer.elapsed());
    }
}

static void on_toggle_clicked(GtkWidget *, gpointer page) {
    ((TimerPage *)page)->timer.toggle();
    update_timers();
}

static void on_skip_clicked(GtkWidget *, gpointer) {
    next_phase();
    update_timers();
}

static void on_reset_clicked(GtkWidget *, gpointer page) {
    if (page == &pomodoro) {
        round_number = 1;
        set_phase(FOCUS);
    } else {
        stopwatch.timer.reset();
    }
    update_timers();
}

static GtkWidget *make_timer_page(TimerPage &page) {
    page.title = gtk_label_new(nullptr);
    page.digits = gtk_label_new(nullptr);
    page.start_button = make_button("Start", G_CALLBACK(on_toggle_clicked), &page);

    GtkWidget *face = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), page.title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), page.digits, FALSE, FALSE, 0);

    GtkWidget *buttons = gtk_hbox_new(TRUE, 20);
    add_button(buttons, page.start_button);
    if (&page == &pomodoro)
        add_button(buttons, make_button("Skip", G_CALLBACK(on_skip_clicked), nullptr));
    add_button(buttons, make_button("Reset", G_CALLBACK(on_reset_clicked), &page));

    GtkWidget *box = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), face, TRUE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(box), buttons, FALSE, FALSE, 0);
    return box;
}

// ---------------------------------------------------------------- front light

// Returns -1 if the value is not available, e.g. on a PC.
static int get_light(const char *property) {
    std::string command = std::string("lipc-get-prop com.lab126.powerd ") + property;
    gchar *output = nullptr;
    int status = -1;
    int value = -1;
    if (g_spawn_command_line_sync(command.c_str(), &output, nullptr, &status, nullptr) && status == 0)
        value = atoi(output);
    g_free(output);
    return value;
}

static void set_light(const char *property, int value) {
    std::string command =
        std::string("lipc-set-prop -i com.lab126.powerd ") + property + " " + std::to_string(value);
    g_spawn_command_line_sync(command.c_str(), nullptr, nullptr, nullptr, nullptr);
}

// ---------------------------------------------------------------- alert

static GtkWidget *alert_box = nullptr;
static GtkWidget *alert_label = nullptr;
static bool alert_active = false;
static double alert_started_at = 0;
static bool light_pulsing = false;
static int light_level = 0;
static int original_light = 0;
static int original_auto = 0;
static int max_light = 0;

static void set_alert_colours(bool inverted) {
    GdkColor background;
    gdk_color_parse(inverted ? "black" : "white", &background);
    for (GtkWidget *widget : {window, alert_box})
        gtk_widget_modify_bg(widget, GTK_STATE_NORMAL, &background);

    std::string message = phase == FOCUS ? "Time to focus" : "Time for a break";
    std::string next = std::string(settings[phase].title) + ", " +
                       settings[phase].options[settings[phase].value] + ". Tap to start.";
    set_markup(alert_label, std::string("<span color=\"") + (inverted ? "white" : "black") + "\">" +
                                sized(message, fit(alert_label, message, 200, "Sans Bold"), "Sans Bold") +
                                "\n" + sized(next, 80) + "</span>");
}

static void restore_light() {
    if (!light_pulsing)
        return;
    light_pulsing = false;
    set_light("flIntensity", original_light);
    if (original_auto == 1)  // setting the brightness turns automatic brightness off
        set_light("flAuto", 1);
}

static void start_alert() {
    alert_active = true;
    alert_started_at = now_seconds();
    original_light = light_level = get_light("flIntensity");
    original_auto = get_light("flAuto");
    max_light = get_light("flMaxIntensity");
    light_pulsing = original_light >= 0 && max_light > 0;
    set_alert_colours(true);
    show_page(PAGE_ALERT);
}

static void update_alert() {
    double elapsed = now_seconds() - alert_started_at;
    double position = std::fmod(elapsed, kPulseSeconds) / kPulseSeconds;  // 0 to 1 within a pulse
    set_alert_colours(elapsed >= kFlashSeconds || position < 0.5);

    if (elapsed >= kAlertSeconds) {
        restore_light();
    } else if (light_pulsing) {
        int level = (int)std::lround(max_light * (1 - std::fabs(2 * position - 1)));
        if (level != light_level)
            set_light("flIntensity", light_level = level);
    }
}

static gboolean on_alert_tapped(GtkWidget *, GdkEventButton *, gpointer) {
    if (!alert_active)  // second tap of a double tap
        return TRUE;
    alert_active = false;
    restore_light();
    set_alert_colours(false);
    pomodoro.timer.toggle();
    show_page(PAGE_POMODORO);
    return TRUE;
}

static GtkWidget *make_alert_page() {
    alert_label = gtk_label_new(nullptr);
    gtk_label_set_justify(GTK_LABEL(alert_label), GTK_JUSTIFY_CENTER);
    alert_box = gtk_event_box_new();
    gtk_container_add(GTK_CONTAINER(alert_box), alert_label);
    g_signal_connect(alert_box, "button-press-event", G_CALLBACK(on_alert_tapped), nullptr);
    return alert_box;
}

// ---------------------------------------------------------------- settings page

static void on_setting_clicked(GtkWidget *, gpointer data) {
    Setting *s = (Setting *)data;
    s->value = (s->value + 1) % s->options.size();
    set_button_text(s->button, s->options[s->value]);
    save_settings();
    update_clock();
}

static GtkWidget *make_settings_column(const char *heading, int first, int last) {
    GtkWidget *column = gtk_vbox_new(FALSE, 25);
    gtk_box_pack_start(GTK_BOX(column), make_label(heading, 64), FALSE, FALSE, 15);
    for (int i = first; i <= last; i++) {
        Setting &s = settings[i];
        GtkWidget *title = make_label(s.title, 48);
        gtk_misc_set_alignment(GTK_MISC(title), 0.0f, 0.5f);
        s.button = make_button(s.options[s.value], G_CALLBACK(on_setting_clicked), &s);
        gtk_widget_set_size_request(s.button, 480, 120);
        GtkWidget *row = gtk_hbox_new(FALSE, 0);
        gtk_box_pack_start(GTK_BOX(row), title, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(row), s.button, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(column), row, FALSE, FALSE, 0);
    }
    return column;
}

static GtkWidget *make_settings_page() {
    GtkWidget *page = gtk_hbox_new(TRUE, 60);
    gtk_box_pack_start(GTK_BOX(page), make_settings_column("Clock", TIME_FORMAT, DATE_FORMAT), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), make_settings_column("Pomodoro", FOCUS, ROUNDS), TRUE, TRUE, 0);
    return page;
}

// ---------------------------------------------------------------- main

// Runs often so that no second is skipped, but labels are only touched when their text changes.
static gboolean on_tick(gpointer) {
    static time_t last_second = 0;
    time_t now = time(nullptr);
    if (now != last_second) {
        last_second = now;
        update_clock();
    }
    if (alert_active)
        update_alert();
    else
        update_timers();
    return TRUE;
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    if (argc > 1)
        settings_path = argv[1];
    load_settings();

    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    // Read by the Kindle's window manager, see docs/awesome-window-manager.html
    // O:R is sideways with the Kindle's right side down
    gtk_window_set_title(GTK_WINDOW(window), "L:A_N:application_ID:org.kindlemodding.clock_PC:T_O:R");
    gtk_container_set_border_width(GTK_CONTAINER(window), kBorder);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

    pages = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(pages), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(pages), FALSE);
    // Same order as the PAGE_ values
    for (GtkWidget *page : {make_clock_page(), make_timer_page(pomodoro), make_timer_page(stopwatch),
                            make_settings_page(), make_alert_page()})
        gtk_notebook_append_page(GTK_NOTEBOOK(pages), page, nullptr);

    nav = gtk_hbox_new(TRUE, 20);
    for (int i = 0; i < PAGE_ALERT; i++) {
        nav_buttons[i] = make_button(kPageNames[i], G_CALLBACK(on_nav_clicked), GINT_TO_POINTER(i));
        add_button(nav, nav_buttons[i]);
    }
    add_button(nav, make_button("Exit", G_CALLBACK(gtk_main_quit), nullptr));

    GtkWidget *box = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(box), pages, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), nav, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(window), box);

    update_clock();
    gtk_widget_show_all(window);
    show_page(PAGE_CLOCK);
    g_timeout_add(200, on_tick, nullptr);
    gtk_main();
    restore_light();
    return 0;
}
