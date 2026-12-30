#include <gtk/gtk.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Usage: kindle-clock [settings-file]
// Kept next to the settings file: pomodoro-stats.csv (Pomodoro history), habits.csv (the list of
// habits) and habit-log.csv (what was entered for them).
//
// The Kindle has GTK 2.20 and glib 2.29, which are older than the SDK headers claim.
// Sizes are in pixels, for the Paperwhite's screen held sideways (1648x1236).

static const int kBorder = 40;
static const int kTextWidth = 1648 - 2 * kBorder;
static const int kSplitGap = 60;
static const int kHalfWidth = (kTextWidth - kSplitGap) / 2;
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
enum {
    TIME_FORMAT, SECONDS, WEEKDAY, DATE_FORMAT, WEEK_START,
    FOCUS, SHORT_BREAK, LONG_BREAK, ROUNDS,
    SPLIT_VIEW,  // changed by the button on the clock, not on the settings page
    SETTING_COUNT
};

static Setting settings[SETTING_COUNT] = {
    {"time_format", "Time", {"24-hour", "12-hour"}, 0, nullptr},
    {"seconds", "Seconds", {"Off", "On"}, 0, nullptr},
    {"weekday", "Weekday", {"Wednesday", "Wed", "Off"}, 0, nullptr},
    {"date_format", "Date",
     {"31 December 2026", "December 31, 2026", "31 Dec 2026", "31/12/2026", "12/31/2026", "2026-12-31"},
     0, nullptr},
    {"week_start", "Week starts", {"Sunday", "Monday"}, 0, nullptr},
    {"focus", "Focus", {"15 min", "20 min", "25 min", "30 min", "45 min", "50 min", "60 min"}, 2, nullptr},
    {"short_break", "Short break", {"3 min", "5 min", "10 min"}, 1, nullptr},
    {"long_break", "Long break", {"10 min", "15 min", "20 min", "30 min"}, 1, nullptr},
    {"rounds", "Rounds", {"2", "3", "4", "5", "6"}, 2, nullptr},
    {"split_view", "", {"Off", "On"}, 0, nullptr},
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

// ---------------------------------------------------------------- history files

static std::string data_path(const char *name) {
    gchar *directory = g_path_get_dirname(settings_path);
    std::string path = std::string(directory) + "/" + name;
    g_free(directory);
    return path;
}

// A CSV file that only ever gets lines added, so that a failure cannot lose earlier ones.
struct Journal {
    const char *name;
    const char *heading;
    // Lines not written yet. Writing can fail, e.g. while the Kindle is connected as a USB drive,
    // so they are kept here and tried again with the next one.
    std::string unsaved;
};

static std::string read_journal(const Journal &journal) {
    std::string lines;
    gchar *saved = nullptr;
    if (g_file_get_contents(data_path(journal.name).c_str(), &saved, nullptr, nullptr))
        lines = saved;
    g_free(saved);
    return lines + journal.unsaved;
}

static void write_journal(Journal &journal) {
    if (journal.unsaved.empty())
        return;
    std::string path = data_path(journal.name);
    bool is_new = !g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
    FILE *file = fopen(path.c_str(), "a");
    if (!file) {
        g_printerr("Could not write to %s\n", path.c_str());
        return;
    }
    if (is_new)
        fputs(journal.heading, file);
    fputs(journal.unsaved.c_str(), file);
    if (fclose(file) == 0)
        journal.unsaved.clear();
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

static void set_button_text(GtkWidget *button, const std::string &text, const char *font = "Sans", int px = 48) {
    set_markup(gtk_bin_get_child(GTK_BIN(button)), sized(text, px, font));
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

enum {
    PAGE_CLOCK, PAGE_CALENDAR, PAGE_HABITS, PAGE_POMODORO, PAGE_STOPWATCH, PAGE_SETTINGS,
    NAV_PAGES,  // the pages above have a button in the navigation bar
    PAGE_SPLIT = NAV_PAGES, PAGE_STATS, PAGE_HABIT_NUMBER, PAGE_HABIT_LIST, PAGE_HABIT_NAME, PAGE_ALERT
};

static const char *const kPageNames[] = {"Clock", "Calendar", "Habits", "Pomodoro", "Stopwatch", "Settings"};

static const int kNavTextSize = 40;

static GtkWidget *window = nullptr;
static GtkWidget *pages = nullptr;
static GtkWidget *nav = nullptr;
static GtkWidget *nav_buttons[NAV_PAGES];

static void update_clock();
static void update_timers();
static void open_calendar();
static void open_habits();

static void show_page(int page) {
    bool split = page == PAGE_CLOCK && settings[SPLIT_VIEW].value == 1;
    gtk_notebook_set_current_page(GTK_NOTEBOOK(pages), split ? PAGE_SPLIT : page);
    if (page == PAGE_ALERT) {
        gtk_widget_hide(nav);
        return;
    }
    gtk_widget_show(nav);
    int current = page == PAGE_STATS ? PAGE_POMODORO
                  : page == PAGE_HABIT_NUMBER || page == PAGE_HABIT_LIST || page == PAGE_HABIT_NAME ? PAGE_HABITS
                                                                                                    : page;
    for (int i = 0; i < NAV_PAGES; i++)
        set_button_text(nav_buttons[i], kPageNames[i], i == current ? "Sans Bold" : "Sans", kNavTextSize);
    update_clock();
    update_timers();
}

static void on_nav_clicked(GtkWidget *, gpointer page) {
    if (GPOINTER_TO_INT(page) == PAGE_CALENDAR)
        open_calendar();
    else if (GPOINTER_TO_INT(page) == PAGE_HABITS)
        open_habits();
    show_page(GPOINTER_TO_INT(page));
}

static GtkWidget *make_corner_button(const char *text, GCallback callback) {
    GtkWidget *button = make_button(text, callback, nullptr);
    set_button_text(button, text, "Sans", kNavTextSize);
    gtk_widget_set_size_request(button, 180, 100);
    return button;
}

// Puts a button over the top right corner of the content, which has to be blank there.
static GtkWidget *add_corner_button(GtkWidget *content, GtkWidget *button) {
    GtkWidget *corner = gtk_alignment_new(1, 0, 0, 0);
    gtk_container_add(GTK_CONTAINER(corner), button);
    GtkWidget *page = gtk_table_new(1, 1, FALSE);
    gtk_table_attach_defaults(GTK_TABLE(page), content, 0, 1, 0, 1);
    gtk_table_attach_defaults(GTK_TABLE(page), corner, 0, 1, 0, 1);
    return page;
}

// ---------------------------------------------------------------- clock

static GtkWidget *time_label = nullptr;
static GtkWidget *date_label = nullptr;
static GtkWidget *split_time_label = nullptr;
static GtkWidget *split_weekday_label = nullptr;
static GtkWidget *split_date_label = nullptr;

static std::string format_time(const char *format, const tm &t) {
    char buf[64];
    return std::string(buf, strftime(buf, sizeof(buf), format, &t));
}

static void show_time(GtkWidget *label, const tm &t, int width, int max_px, int ampm_px) {
    bool twelve_hour = settings[TIME_FORMAT].value == 1;
    bool seconds = settings[SECONDS].value == 1;

    std::string format = twelve_hour ? "%-I:%M" : "%H:%M";
    if (seconds)
        format += ":%S";
    // Fitted to the widest possible time, so the size does not change through the day
    int px = fit(label, seconds ? "00:00:00" : "00:00", max_px, "Sans Bold", width - (twelve_hour ? 2 * ampm_px : 0));
    std::string markup = sized(format_time(format.c_str(), t), px, "Sans Bold");
    if (twelve_hour)
        markup += sized(t.tm_hour < 12 ? " AM" : " PM", ampm_px);
    set_markup(label, markup);
}

// Only touches the view on screen; show_page() brings the other one up to date.
static void update_clock() {
    time_t now = time(nullptr);
    tm t = *localtime(&now);
    std::string weekday = format_time(kWeekdayFormats[settings[WEEKDAY].value], t);
    std::string date = format_time(kDateFormats[settings[DATE_FORMAT].value], t);

    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(pages));
    if (page == PAGE_CLOCK) {
        show_time(time_label, t, kTextWidth, 600, 120);
        std::string line = weekday.empty() ? date : weekday + ", " + date;
        set_markup(date_label, sized(line, fit(date_label, line, 130)));
    } else if (page == PAGE_SPLIT) {
        show_time(split_time_label, t, kHalfWidth, 600, 60);
        set_markup(split_weekday_label, sized(weekday, fit(split_weekday_label, weekday, 110, "Sans", kHalfWidth)));
        set_markup(split_date_label, sized(date, fit(split_date_label, date, 110, "Sans", kHalfWidth)));
    }
}

static void on_split_clicked(GtkWidget *, gpointer) {
    settings[SPLIT_VIEW].value = !settings[SPLIT_VIEW].value;
    save_settings();
    show_page(PAGE_CLOCK);
}

static GtkWidget *make_clock_page() {
    time_label = gtk_label_new(nullptr);
    date_label = gtk_label_new(nullptr);
    GtkWidget *face = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), time_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(face), date_label, FALSE, FALSE, 0);
    GtkWidget *centred = gtk_alignment_new(0.5f, 0.5f, 0, 0);
    gtk_container_add(GTK_CONTAINER(centred), face);
    return add_corner_button(centred, make_corner_button("Split", G_CALLBACK(on_split_clicked)));
}

// ---------------------------------------------------------------- calendar

// Months are counted as year * 12 + month, with January as 0.
static const int kFirstYear = 1900;
static const int kLastYear = 2099;
static const int kYearsPerPage = 20;

enum { VIEW_DAYS, VIEW_MONTHS, VIEW_YEARS };

struct MonthGrid {
    int text_size;
    GtkWidget *weekday_names[7];
    GtkWidget *day_labels[42];
};

static MonthGrid calendar_grid = {68, {}, {}};
static MonthGrid split_grid = {56, {}, {}};
static int shown_month = 0;
static int current_month = 0;
static int first_listed_year = 0;
static GtkWidget *calendar_views = nullptr;
static GtkWidget *month_button = nullptr;
static GtkWidget *year_button = nullptr;
static GtkWidget *previous_button = nullptr;
static GtkWidget *next_button = nullptr;
static GtkWidget *split_month_label = nullptr;
static GtkWidget *month_choices[12];
static GtkWidget *year_choices[kYearsPerPage];

static std::string month_name(int month) {
    tm t = {};
    t.tm_mday = 1;
    t.tm_mon = month;
    return format_time("%B", t);
}

static void fill_month(const MonthGrid &grid, int month, const tm &today) {
    int week_start = settings[WEEK_START].value;  // 0 is Sunday, 1 is Monday
    for (int i = 0; i < 7; i++) {
        tm t = {};
        t.tm_wday = (i + week_start) % 7;
        set_markup(grid.weekday_names[i], sized(format_time("%a", t), grid.text_size * 7 / 10));
    }

    GDate date;
    g_date_clear(&date, 1);
    g_date_set_dmy(&date, 1, (GDateMonth)(month % 12 + 1), month / 12);
    // Start on the week containing the 1st; g_date has Monday as 1, Sunday as 7
    g_date_subtract_days(&date, (g_date_get_weekday(&date) - week_start) % 7);
    for (GtkWidget *label : grid.day_labels) {
        int day = g_date_get_day(&date);
        bool in_month = g_date_get_month(&date) == month % 12 + 1;
        std::string markup = sized(std::to_string(day), grid.text_size);
        if (!in_month)
            markup = "<span foreground=\"#999999\">" + markup + "</span>";
        else if (month == current_month && day == today.tm_mday)
            markup = "<span background=\"black\" foreground=\"white\">" +
                     sized(" " + std::to_string(day) + " ", grid.text_size, "Sans Bold") + "</span>";
        set_markup(label, markup);
        g_date_add_days(&date, 1);
    }
}

static void update_calendar() {
    time_t now = time(nullptr);
    tm today = *localtime(&now);
    int new_month = (today.tm_year + 1900) * 12 + today.tm_mon;
    if (new_month != current_month) {
        // Left open on the current month: move on with it
        if (shown_month == current_month)
            shown_month = new_month;
        current_month = new_month;
    }

    int year = shown_month / 12, month = shown_month % 12;
    set_button_text(month_button, month_name(month) + " \u25BE");
    set_button_text(year_button, std::to_string(year) + " \u25BE");

    fill_month(calendar_grid, shown_month, today);
    fill_month(split_grid, current_month, today);
    set_markup(split_month_label, sized(month_name(current_month % 12) + " " + std::to_string(current_month / 12), 60));

    for (int i = 0; i < 12; i++)
        set_button_text(month_choices[i], month_name(i), i == month ? "Sans Bold" : "Sans");
    for (int i = 0; i < kYearsPerPage; i++)
        set_button_text(year_choices[i], std::to_string(first_listed_year + i),
                        first_listed_year + i == year ? "Sans Bold" : "Sans");

    // The arrows change the month, or the page of years; the list of months has nothing to page
    int view = gtk_notebook_get_current_page(GTK_NOTEBOOK(calendar_views));
    bool years = view == VIEW_YEARS;
    gtk_widget_set_sensitive(previous_button, view != VIEW_MONTHS && (years ? first_listed_year > kFirstYear
                                                                            : shown_month > kFirstYear * 12));
    gtk_widget_set_sensitive(next_button, view != VIEW_MONTHS && (years ? first_listed_year + kYearsPerPage <= kLastYear
                                                                        : shown_month < kLastYear * 12 + 11));
}

static void show_calendar_view(int view) {
    first_listed_year = kFirstYear + (shown_month / 12 - kFirstYear) / kYearsPerPage * kYearsPerPage;
    gtk_notebook_set_current_page(GTK_NOTEBOOK(calendar_views), view);
    update_calendar();
}

static void open_calendar() {
    shown_month = current_month;
    show_calendar_view(VIEW_DAYS);
}

// Opens the list, or closes it if it is already open
static void on_list_clicked(GtkWidget *, gpointer view) {
    bool open = gtk_notebook_get_current_page(GTK_NOTEBOOK(calendar_views)) == GPOINTER_TO_INT(view);
    show_calendar_view(open ? VIEW_DAYS : GPOINTER_TO_INT(view));
}

static void on_month_chosen(GtkWidget *, gpointer month) {
    shown_month = shown_month / 12 * 12 + GPOINTER_TO_INT(month);
    show_calendar_view(VIEW_DAYS);
}

static void on_year_chosen(GtkWidget *, gpointer index) {
    shown_month = (first_listed_year + GPOINTER_TO_INT(index)) * 12 + shown_month % 12;
    show_calendar_view(VIEW_DAYS);
}

static void on_arrow_clicked(GtkWidget *, gpointer direction) {
    if (gtk_notebook_get_current_page(GTK_NOTEBOOK(calendar_views)) == VIEW_YEARS)
        first_listed_year += GPOINTER_TO_INT(direction) * kYearsPerPage;
    else
        shown_month += GPOINTER_TO_INT(direction);
    update_calendar();
}

static GtkWidget *make_arrow(const char *text, int direction) {
    GtkWidget *button = make_button(text, G_CALLBACK(on_arrow_clicked), GINT_TO_POINTER(direction));
    set_button_text(button, text, "Sans", 120);
    gtk_widget_set_size_request(button, 130, -1);
    return button;
}

static GtkWidget *make_choices(GtkWidget **buttons, int count, int columns, GCallback callback) {
    GtkWidget *table = gtk_table_new(count / columns, columns, TRUE);
    gtk_table_set_row_spacings(GTK_TABLE(table), 20);
    gtk_table_set_col_spacings(GTK_TABLE(table), 20);
    for (int i = 0; i < count; i++) {
        buttons[i] = make_button("", callback, GINT_TO_POINTER(i));
        gtk_table_attach_defaults(GTK_TABLE(table), buttons[i], i % columns, i % columns + 1,
                                  i / columns, i / columns + 1);
    }
    return table;
}

static GtkWidget *make_month_grid(MonthGrid &grid) {
    GtkWidget *days = gtk_table_new(7, 7, TRUE);
    for (int i = 0; i < 7; i++) {
        grid.weekday_names[i] = gtk_label_new(nullptr);
        gtk_table_attach_defaults(GTK_TABLE(days), grid.weekday_names[i], i, i + 1, 0, 1);
    }
    for (int i = 0; i < 42; i++) {
        grid.day_labels[i] = gtk_label_new(nullptr);
        gtk_table_attach_defaults(GTK_TABLE(days), grid.day_labels[i], i % 7, i % 7 + 1, i / 7 + 1, i / 7 + 2);
    }
    return days;
}

static GtkWidget *make_calendar_page() {
    calendar_views = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(calendar_views), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(calendar_views), FALSE);
    // Same order as the VIEW_ values
    for (GtkWidget *view : {make_month_grid(calendar_grid), make_choices(month_choices, 12, 3, G_CALLBACK(on_month_chosen)),
                            make_choices(year_choices, kYearsPerPage, 5, G_CALLBACK(on_year_chosen))})
        gtk_notebook_append_page(GTK_NOTEBOOK(calendar_views), view, nullptr);

    month_button = make_button("", G_CALLBACK(on_list_clicked), GINT_TO_POINTER(VIEW_MONTHS));
    year_button = make_button("", G_CALLBACK(on_list_clicked), GINT_TO_POINTER(VIEW_YEARS));
    GtkWidget *lists = gtk_hbox_new(TRUE, 20);
    add_button(lists, month_button);
    add_button(lists, year_button);

    GtkWidget *middle = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(middle), lists, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(middle), calendar_views, TRUE, TRUE, 0);

    previous_button = make_arrow("\u2039", -1);
    next_button = make_arrow("\u203A", 1);
    GtkWidget *page = gtk_hbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(page), previous_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), middle, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), next_button, FALSE, FALSE, 0);
    return page;
}

// Time and date on the left half, this month on the right half
static GtkWidget *make_split_page() {
    split_time_label = gtk_label_new(nullptr);
    split_weekday_label = gtk_label_new(nullptr);
    split_date_label = gtk_label_new(nullptr);
    GtkWidget *face = gtk_vbox_new(FALSE, 0);
    for (GtkWidget *label : {split_time_label, split_weekday_label, split_date_label})
        gtk_box_pack_start(GTK_BOX(face), label, FALSE, FALSE, 0);
    GtkWidget *left = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), face, TRUE, FALSE, 0);  // centred vertically

    split_month_label = gtk_label_new(nullptr);
    GtkWidget *heading = gtk_hbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(heading), split_month_label, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(heading), make_corner_button("Full", G_CALLBACK(on_split_clicked)), FALSE, FALSE, 0);
    GtkWidget *right = gtk_vbox_new(FALSE, 10);
    gtk_box_pack_start(GTK_BOX(right), heading, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), make_month_grid(split_grid), TRUE, TRUE, 0);

    GtkWidget *page = gtk_hbox_new(TRUE, kSplitGap);
    gtk_box_pack_start(GTK_BOX(page), left, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), right, TRUE, TRUE, 0);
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
static void record_session(const char *result);
static void update_stats();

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
        record_session("completed");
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
    record_session("skipped");
    next_phase();
    update_timers();
}

static void on_reset_clicked(GtkWidget *, gpointer page) {
    if (page == &pomodoro) {
        record_session("stopped");
        round_number = 1;
        set_phase(FOCUS);
    } else {
        stopwatch.timer.reset();
    }
    update_timers();
}

static void on_stats_clicked(GtkWidget *, gpointer) {
    update_stats();
    show_page(PAGE_STATS);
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
    if (&page == &pomodoro)
        return add_corner_button(box, make_corner_button("Stats", G_CALLBACK(on_stats_clicked)));
    return box;
}

// ---------------------------------------------------------------- statistics

// One column per period, covering the days from newest to oldest, counted back from today
struct Period {
    const char *name;
    int newest;
    int oldest;
};

static const Period kPeriods[] = {
    {"Today", 0, 0}, {"Yesterday", 1, 1}, {"7 days", 0, 6}, {"30 days", 0, 29}, {"All time", G_MININT, G_MAXINT},
};
enum { PERIOD_COUNT = G_N_ELEMENTS(kPeriods) };

static const char *const kStatNames[] = {"Completed", "Skipped", "Focus time", "Break time"};
enum { STAT_COMPLETED, STAT_SKIPPED, STAT_FOCUS_TIME, STAT_BREAK_TIME, STAT_COUNT };

static GtkWidget *stat_labels[STAT_COUNT][PERIOD_COUNT];

static Journal stats_journal = {"pomodoro-stats.csv", "ended,phase,result,seconds\n", ""};

struct Session {
    int day;  // day it ended, as a g_date julian day
    bool focus;
    std::string result;
    int seconds;
};

// Call before the Pomodoro timer is reset. Records nothing if the phase was never started.
static void record_session(const char *result) {
    int seconds = std::min((int)pomodoro.timer.elapsed(), phase_seconds);
    if (seconds > 0) {
        time_t now = time(nullptr);
        stats_journal.unsaved += format_time("%Y-%m-%d %H:%M", *localtime(&now)) + "," + settings[phase].key + "," +
                                 result + "," + std::to_string(seconds) + "\n";
    }
    write_journal(stats_journal);
}

static std::vector<Session> read_sessions() {
    std::vector<Session> sessions;
    gchar **lines = g_strsplit(read_journal(stats_journal).c_str(), "\n", -1);
    for (gchar **line = lines; *line; line++) {
        int year, month, day, seconds;
        char phase_name[16], result[16];
        if (sscanf(*line, "%d-%d-%d %*d:%*d,%15[^,],%15[^,],%d", &year, &month, &day, phase_name, result,
                   &seconds) != 6 ||
            !g_date_valid_dmy(day, (GDateMonth)month, year))
            continue;  // the heading, or a damaged line
        GDate date;
        g_date_clear(&date, 1);
        g_date_set_dmy(&date, day, (GDateMonth)month, year);
        sessions.push_back({(int)g_date_get_julian(&date), std::string(phase_name) == settings[FOCUS].key, result, seconds});
    }
    g_strfreev(lines);
    return sessions;
}

static std::string format_duration(int seconds) {
    char text[32];
    int minutes = seconds / 60;
    if (minutes >= 100 * 60)  // leave out the minutes to fit the column
        g_snprintf(text, sizeof(text), "%dh", minutes / 60);
    else if (minutes >= 60)
        g_snprintf(text, sizeof(text), "%dh %02dm", minutes / 60, minutes % 60);
    else
        g_snprintf(text, sizeof(text), "%dm", minutes);
    return text;
}

static void update_stats() {
    int totals[STAT_COUNT][PERIOD_COUNT] = {};
    GDate today;
    g_date_clear(&today, 1);
    g_date_set_time_t(&today, time(nullptr));
    for (const Session &s : read_sessions()) {
        int days_ago = (int)g_date_get_julian(&today) - s.day;
        for (int i = 0; i < PERIOD_COUNT; i++) {
            if (days_ago < kPeriods[i].newest || days_ago > kPeriods[i].oldest)
                continue;
            totals[s.focus ? STAT_FOCUS_TIME : STAT_BREAK_TIME][i] += s.seconds;
            if (s.focus && s.result == "completed")
                totals[STAT_COMPLETED][i]++;
            if (s.focus && s.result == "skipped")
                totals[STAT_SKIPPED][i]++;
        }
    }

    for (int stat = 0; stat < STAT_COUNT; stat++) {
        for (int i = 0; i < PERIOD_COUNT; i++) {
            int total = totals[stat][i];
            bool is_time = stat == STAT_FOCUS_TIME || stat == STAT_BREAK_TIME;
            set_markup(stat_labels[stat][i],
                       sized(is_time ? format_duration(total) : std::to_string(total), 56, "Sans Bold"));
        }
    }
}

static void on_stats_back_clicked(GtkWidget *, gpointer) {
    show_page(PAGE_POMODORO);
}

static GtkWidget *make_stats_page() {
    GtkWidget *table = gtk_table_new(STAT_COUNT + 1, PERIOD_COUNT + 1, TRUE);
    for (int i = 0; i < PERIOD_COUNT; i++)
        gtk_table_attach_defaults(GTK_TABLE(table), make_label(kPeriods[i].name, 48), i + 1, i + 2, 0, 1);
    for (int stat = 0; stat < STAT_COUNT; stat++) {
        GtkWidget *name = make_label(kStatNames[stat], 48);
        gtk_misc_set_alignment(GTK_MISC(name), 0.0f, 0.5f);
        gtk_table_attach_defaults(GTK_TABLE(table), name, 0, 1, stat + 1, stat + 2);
        for (int i = 0; i < PERIOD_COUNT; i++) {
            stat_labels[stat][i] = gtk_label_new(nullptr);
            gtk_table_attach_defaults(GTK_TABLE(table), stat_labels[stat][i], i + 1, i + 2, stat + 1, stat + 2);
        }
    }
    GtkWidget *content = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(content), make_label("Pomodoro stats", 64), FALSE, FALSE, 10);
    gtk_box_pack_start(GTK_BOX(content), table, TRUE, TRUE, 0);
    return add_corner_button(content, make_corner_button("Back", G_CALLBACK(on_stats_back_clicked)));
}

// ---------------------------------------------------------------- habits

enum { HABIT_TICK, HABIT_NUMBER, HABIT_POMODORO, HABIT_TYPES };
enum { HABIT_SECTIONS = 3 };

static const char *const kHabitTypes[] = {"Tick", "Number", "Pomodoro"};
static const char *const kHabitSections[] = {"Top", "Middle", "Bottom"};
static const int kMaxShownHabits = 10;
static const int kMaxHabitName = 24;
static const int kGridDays = 16;
static const int kDayWidth = 75;
static const int kHabitNameWidth = kTextWidth - kGridDays * kDayWidth;

struct Habit {
    int id;  // stays the same when the habit is renamed
    int type;
    int section;
    bool hidden;
    std::string name;
};

static std::vector<Habit> habits;  // hidden ones last, otherwise in the order they are shown
static std::map<std::pair<int, int>, std::string> habit_entries;  // (habit id, day) to value

// Every change is added as a line, and the last line for a habit and day counts.
static Journal habit_journal = {"habit-log.csv", "date,id,habit,value\n", ""};

static int day_number(const GDate &date) {
    return g_date_get_julian(&date);
}

static int today_number() {
    GDate today;
    g_date_clear(&today, 1);
    g_date_set_time_t(&today, time(nullptr));
    return day_number(today);
}

static int find_name(const char *const *names, int count, const char *name) {
    for (int i = 0; i < count; i++)
        if (g_ascii_strcasecmp(names[i], name) == 0)
            return i;
    return 0;
}

static void sort_habits() {
    std::stable_sort(habits.begin(), habits.end(), [](const Habit &a, const Habit &b) {
        return a.hidden != b.hidden ? b.hidden : a.section < b.section;
    });
}

static int shown_habit_count() {
    return std::count_if(habits.begin(), habits.end(), [](const Habit &h) { return !h.hidden; });
}

// Lines of habits.csv are: id,type,section,shown or hidden,name
static void load_habits() {
    gchar *saved = nullptr;
    if (g_file_get_contents(data_path("habits.csv").c_str(), &saved, nullptr, nullptr)) {
        gchar **lines = g_strsplit(saved, "\n", -1);
        for (gchar **line = lines; *line; line++) {
            gchar **fields = g_strsplit(g_strchomp(*line), ",", 5);
            if (g_strv_length(fields) == 5 && atoi(fields[0]) > 0 && fields[4][0] &&
                g_utf8_validate(fields[4], -1, nullptr))
                habits.push_back({atoi(fields[0]), find_name(kHabitTypes, HABIT_TYPES, fields[1]),
                                  find_name(kHabitSections, HABIT_SECTIONS, fields[2]),
                                  shown_habit_count() >= kMaxShownHabits || strcmp(fields[3], "hidden") == 0,
                                  fields[4]});
            g_strfreev(fields);
        }
        g_strfreev(lines);
    }
    g_free(saved);
    sort_habits();

    gchar **lines = g_strsplit(read_journal(habit_journal).c_str(), "\n", -1);
    for (gchar **line = lines; *line; line++) {
        int year, month, day, id, name_start = 0;
        const char *value = strrchr(g_strchomp(*line), ',');
        if (sscanf(*line, "%d-%d-%d,%d,%n", &year, &month, &day, &id, &name_start) != 4 || name_start == 0 ||
            value < *line + name_start || !g_date_valid_dmy(day, (GDateMonth)month, year) ||
            !g_utf8_validate(value, -1, nullptr))
            continue;  // the heading, or a damaged line
        GDate date;
        g_date_clear(&date, 1);
        g_date_set_dmy(&date, day, (GDateMonth)month, year);
        habit_entries[{id, day_number(date)}] = value + 1;
    }
    g_strfreev(lines);
}

static void save_habits() {
    std::string text = "id,type,section,shown,name\n";
    for (const Habit &h : habits)
        text += std::to_string(h.id) + "," + kHabitTypes[h.type] + "," + kHabitSections[h.section] + "," +
                (h.hidden ? "hidden" : "shown") + "," + h.name + "\n";
    GError *error = nullptr;
    if (!g_file_set_contents(data_path("habits.csv").c_str(), text.c_str(), -1, &error)) {
        g_printerr("Could not save habits: %s\n", error->message);
        g_error_free(error);
    }
}

static std::string get_entry(const Habit &habit, int day) {
    auto entry = habit_entries.find({habit.id, day});
    return entry == habit_entries.end() ? "" : entry->second;
}

static void set_entry(const Habit &habit, int day, const std::string &value) {
    if (value == get_entry(habit, day))
        return;
    habit_entries[{habit.id, day}] = value;
    GDate date;
    g_date_clear(&date, 1);
    g_date_set_julian(&date, day);
    char text[16];
    g_date_strftime(text, sizeof(text), "%Y-%m-%d", &date);
    habit_journal.unsaved += std::string(text) + "," + std::to_string(habit.id) + "," + habit.name + "," + value + "\n";
    write_journal(habit_journal);
}

// Focus minutes per day, from the Pomodoro history
static std::map<int, int> focus_minutes() {
    std::map<int, int> minutes;
    for (const Session &s : read_sessions())
        if (s.focus)
            minutes[s.day] += s.seconds;
    for (auto &day : minutes)
        day.second /= 60;
    return minutes;
}

// What a Pomodoro habit shows on a day without an entry
static std::string default_minutes(const std::map<int, int> &minutes, int day) {
    auto found = minutes.find(day);
    return found == minutes.end() || found->second == 0 ? "" : std::to_string(found->second);
}

// ---------------------------------------------------------------- habit grid

struct HabitRow {
    size_t habit;  // index into habits
    GtkWidget *cells[kGridDays];
};

// Half months are counted as month * 2, plus 1 for the 16th onwards; months as in the calendar.
static int shown_half = 0;
static int current_half = 0;
static int habits_day = 0;  // the day the grid was last drawn for
static std::vector<HabitRow> habit_rows;
static GtkWidget *habit_title = nullptr;
static GtkWidget *habit_next_button = nullptr;
static GtkWidget *habit_grid = nullptr;  // event box holding the table, which is rebuilt after editing
static GtkWidget *habit_day_labels[kGridDays];

static int first_shown_day() {
    GDate date;
    g_date_clear(&date, 1);
    g_date_set_dmy(&date, shown_half % 2 ? 16 : 1, (GDateMonth)(shown_half / 2 % 12 + 1), shown_half / 24);
    return day_number(date);
}

static int shown_day_count() {
    if (shown_half % 2 == 0)
        return 15;
    return g_date_get_days_in_month((GDateMonth)(shown_half / 2 % 12 + 1), shown_half / 24) - 15;
}

static void update_habit_grid() {
    habits_day = today_number();
    int first = first_shown_day(), count = shown_day_count(), first_date = shown_half % 2 ? 16 : 1;
    set_markup(habit_title, sized(month_name(shown_half / 2 % 12) + " " + std::to_string(shown_half / 24) + ", " +
                                      std::to_string(first_date) + "\u2013" + std::to_string(first_date + count - 1),
                                  56));
    gtk_widget_set_sensitive(habit_next_button, shown_half < current_half);

    if (habit_rows.empty())
        return;
    for (int i = 0; i < kGridDays; i++) {
        std::string markup;
        if (i < count) {
            tm t = {};
            t.tm_wday = (first + i) % 7;  // day 7 was a Sunday
            std::string weekday = format_time("%a", t);
            weekday.resize(g_utf8_next_char(weekday.c_str()) - weekday.c_str());
            std::string date = std::to_string(first_date + i);
            markup = sized(weekday, 30) + "\n";
            if (first + i == habits_day)
                markup += "<span background=\"black\" foreground=\"white\">" + sized(" " + date + " ", 36, "Sans Bold") +
                          "</span>";
            else
                markup += sized(date, 36);
        }
        set_markup(habit_day_labels[i], markup);
    }

    std::map<int, int> minutes = focus_minutes();
    for (const HabitRow &row : habit_rows) {
        const Habit &habit = habits[row.habit];
        for (int i = 0; i < kGridDays; i++) {
            int day = first + i;
            std::string markup;
            if (i < count && day <= habits_day) {
                std::string value = get_entry(habit, day);
                bool typed = !value.empty();
                if (!typed && habit.type == HABIT_POMODORO)
                    value = default_minutes(minutes, day);
                if (value.empty())
                    markup = "<span foreground=\"#666666\">" + sized("\u00B7", 44, "Sans Bold") + "</span>";
                else if (habit.type == HABIT_TICK)
                    markup = sized("X", 44, "Sans Bold");
                else
                    markup = sized(value, value.size() > 3 ? 26 : 34, typed ? "Sans Bold" : "Sans");
            }
            set_markup(row.cells[i], markup);
        }
    }
}

static GtkWidget *make_coloured_box(const char *name) {
    GtkWidget *box = gtk_event_box_new();
    GdkColor colour;
    gdk_color_parse(name, &colour);
    gtk_widget_modify_bg(box, GTK_STATE_NORMAL, &colour);
    return box;
}

// Call after habits were added, removed, renamed or moved.
static void rebuild_habit_grid() {
    if (GtkWidget *old = gtk_bin_get_child(GTK_BIN(habit_grid)))
        gtk_widget_destroy(old);
    habit_rows.clear();

    if (shown_habit_count() == 0) {
        gtk_container_add(GTK_CONTAINER(habit_grid), make_label("No habits yet. Tap Edit to add some.", 56));
    } else {
        GtkWidget *table = gtk_table_new(1, kGridDays + 1, FALSE);
        for (int i = 0; i < kGridDays; i++) {
            habit_day_labels[i] = gtk_label_new(nullptr);
            gtk_label_set_justify(GTK_LABEL(habit_day_labels[i]), GTK_JUSTIFY_CENTER);
            gtk_widget_set_size_request(habit_day_labels[i], kDayWidth, -1);
            gtk_table_attach(GTK_TABLE(table), habit_day_labels[i], i + 1, i + 2, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
        }
        int y = 1;
        for (size_t h = 0; h < habits.size() && !habits[h].hidden; h++, y++) {
            if (h > 0 && habits[h].section != habits[h - 1].section) {
                GtkWidget *line = make_coloured_box("black");
                gtk_widget_set_size_request(line, -1, 3);
                gtk_table_attach(GTK_TABLE(table), line, 0, kGridDays + 1, y, y + 1, GTK_FILL, GTK_FILL, 0, 4);
                y++;
            }
            GtkWidget *name = gtk_label_new(nullptr);
            set_markup(name, sized(habits[h].name, fit(name, habits[h].name, 42, "Sans", kHabitNameWidth - 15)));
            gtk_misc_set_alignment(GTK_MISC(name), 0.0f, 0.5f);
            gtk_widget_set_size_request(name, kHabitNameWidth, -1);
            GtkAttachOptions grow = (GtkAttachOptions)(GTK_EXPAND | GTK_FILL);
            gtk_table_attach(GTK_TABLE(table), name, 0, 1, y, y + 1, GTK_FILL, grow, 0, 0);
            HabitRow row;
            row.habit = h;
            for (int i = 0; i < kGridDays; i++) {
                row.cells[i] = gtk_label_new(nullptr);
                gtk_table_attach(GTK_TABLE(table), row.cells[i], i + 1, i + 2, y, y + 1, GTK_FILL, grow, 0, 0);
            }
            habit_rows.push_back(row);
        }
        gtk_container_add(GTK_CONTAINER(habit_grid), table);
    }
    gtk_widget_show_all(habit_grid);
}

// Redraws the grid when the day changes, and moves on with it if it shows the current half month.
static void update_habits_day() {
    if (today_number() == habits_day)
        return;
    time_t now = time(nullptr);
    tm t = *localtime(&now);
    int new_half = ((t.tm_year + 1900) * 12 + t.tm_mon) * 2 + (t.tm_mday > 15);
    if (shown_half == current_half)
        shown_half = new_half;
    current_half = new_half;
    update_habit_grid();
}

static void open_habits() {
    shown_half = current_half;
    update_habit_grid();
}

static void on_half_clicked(GtkWidget *, gpointer direction) {
    shown_half = std::max(shown_half + GPOINTER_TO_INT(direction), kFirstYear * 24);
    update_habit_grid();
}

static void open_number_page(size_t habit, int day);

static gboolean on_habit_grid_tapped(GtkWidget *, GdkEventButton *event, gpointer) {
    if (event->type != GDK_BUTTON_PRESS)  // a double tap also arrives as two single ones
        return TRUE;
    for (const HabitRow &row : habit_rows) {
        for (int i = 0; i < shown_day_count(); i++) {
            GtkAllocation cell;
            gtk_widget_get_allocation(row.cells[i], &cell);
            if (event->x < cell.x || event->x >= cell.x + cell.width || event->y < cell.y ||
                event->y >= cell.y + cell.height)
                continue;
            int day = first_shown_day() + i;
            if (day > habits_day)
                return TRUE;
            const Habit &habit = habits[row.habit];
            if (habit.type == HABIT_TICK) {
                set_entry(habit, day, get_entry(habit, day).empty() ? "1" : "");
                update_habit_grid();
            } else {
                open_number_page(row.habit, day);
            }
            return TRUE;
        }
    }
    return TRUE;
}

static void open_habit_list();

static void on_edit_habits_clicked(GtkWidget *, gpointer) {
    open_habit_list();
}

static GtkWidget *make_habits_page() {
    habit_title = gtk_label_new(nullptr);
    GtkWidget *previous = make_button("", G_CALLBACK(on_half_clicked), GINT_TO_POINTER(-1));
    habit_next_button = make_button("", G_CALLBACK(on_half_clicked), GINT_TO_POINTER(1));
    set_button_text(previous, "\u2039", "Sans", 72);
    set_button_text(habit_next_button, "\u203A", "Sans", 72);
    GtkWidget *heading = gtk_hbox_new(FALSE, 20);
    for (GtkWidget *button : {previous, habit_next_button})
        gtk_widget_set_size_request(button, 180, 100);
    gtk_box_pack_start(GTK_BOX(heading), previous, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(heading), habit_title, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(heading), habit_next_button, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(heading), make_corner_button("Edit", G_CALLBACK(on_edit_habits_clicked)), FALSE, FALSE, 0);

    habit_grid = make_coloured_box("white");
    g_signal_connect(habit_grid, "button-press-event", G_CALLBACK(on_habit_grid_tapped), nullptr);
    rebuild_habit_grid();

    GtkWidget *page = gtk_vbox_new(FALSE, 10);
    gtk_box_pack_start(GTK_BOX(page), heading, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), habit_grid, TRUE, TRUE, 0);
    return page;
}

// ---------------------------------------------------------------- number entry for a habit

static GtkWidget *number_title = nullptr;
static GtkWidget *number_label = nullptr;
static size_t number_habit = 0;
static int number_day = 0;
static std::string number_text;
static bool number_changed = false;  // until then the first digit replaces what is shown

static void close_habit_page(GtkWidget *, gpointer) {
    update_habit_grid();
    show_page(PAGE_HABITS);
}

static void show_number() {
    set_markup(number_label, sized(number_text.empty() ? "\u2013" : number_text, 150, "Sans Bold"));
}

static void open_number_page(size_t habit, int day) {
    number_habit = habit;
    number_day = day;
    number_changed = false;
    number_text = get_entry(habits[habit], day);
    if (number_text.empty() && habits[habit].type == HABIT_POMODORO)
        number_text = default_minutes(focus_minutes(), day);

    GDate date;
    g_date_clear(&date, 1);
    g_date_set_julian(&date, day);
    std::string title = habits[habit].name + ", " + std::to_string(g_date_get_day(&date)) + " " +
                        month_name(g_date_get_month(&date) - 1);
    set_markup(number_title, sized(title, fit(number_title, title, 60, "Sans", kTextWidth - 400)));
    show_number();
    show_page(PAGE_HABIT_NUMBER);
}

static void on_digit_clicked(GtkWidget *, gpointer digit) {
    if (!number_changed || number_text == "0")
        number_text.clear();
    number_changed = true;
    if (number_text.size() < 4)
        number_text += std::to_string(GPOINTER_TO_INT(digit));
    show_number();
}

static void on_number_clear_clicked(GtkWidget *, gpointer) {
    number_text.clear();
    number_changed = true;
    show_number();
}

static void on_number_save_clicked(GtkWidget *, gpointer) {
    if (number_changed)
        set_entry(habits[number_habit], number_day, number_text);
    close_habit_page(nullptr, nullptr);
}

static GtkWidget *make_number_page() {
    number_title = gtk_label_new(nullptr);
    number_label = gtk_label_new(nullptr);
    GtkWidget *keys = gtk_table_new(4, 3, TRUE);
    gtk_table_set_row_spacings(GTK_TABLE(keys), 15);
    gtk_table_set_col_spacings(GTK_TABLE(keys), 15);
    for (int i = 0; i < 12; i++) {
        GtkWidget *key;
        if (i == 9)
            key = make_button("Clear", G_CALLBACK(on_number_clear_clicked), nullptr);
        else if (i == 11)
            key = make_button("Save", G_CALLBACK(on_number_save_clicked), nullptr);
        else {
            int digit = i == 10 ? 0 : 7 - i / 3 * 3 + i % 3;
            key = make_button(std::to_string(digit).c_str(), G_CALLBACK(on_digit_clicked), GINT_TO_POINTER(digit));
        }
        gtk_widget_set_size_request(key, 260, 115);
        gtk_table_attach_defaults(GTK_TABLE(keys), key, i % 3, i % 3 + 1, i / 3, i / 3 + 1);
    }
    GtkWidget *centred = gtk_alignment_new(0.5f, 0.5f, 0, 0);
    gtk_container_add(GTK_CONTAINER(centred), keys);

    GtkWidget *content = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(content), number_title, FALSE, FALSE, 15);
    gtk_box_pack_start(GTK_BOX(content), number_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(content), centred, TRUE, TRUE, 0);
    return add_corner_button(content, make_corner_button("Cancel", G_CALLBACK(close_habit_page)));
}

// ---------------------------------------------------------------- editing the list of habits

static const int kListRows = 6;

struct HabitListRow {
    GtkWidget *box;
    GtkWidget *name;
    GtkWidget *type;
    GtkWidget *section;
    GtkWidget *up;
    GtkWidget *down;
};

static HabitListRow list_rows[kListRows];
static int list_page = 0;
static GtkWidget *list_pager = nullptr;
static GtkWidget *list_page_label = nullptr;
static GtkWidget *add_habit_button = nullptr;

static bool can_swap(int a, int b) {
    return a >= 0 && b < (int)habits.size() && !habits[a].hidden && !habits[b].hidden &&
           habits[a].section == habits[b].section;
}

static void update_habit_list() {
    int page_count = std::max(1, ((int)habits.size() + kListRows - 1) / kListRows);
    list_page = std::min(std::max(list_page, 0), page_count - 1);
    for (int i = 0; i < kListRows; i++) {
        const HabitListRow &row = list_rows[i];
        int index = list_page * kListRows + i;
        if (index >= (int)habits.size()) {
            gtk_widget_hide(row.box);
            continue;
        }
        const Habit &habit = habits[index];
        std::string name = habit.name + (habit.hidden ? " (hidden)" : "");
        std::string markup = sized(name, fit(row.name, name, 44, "Sans", 540));
        set_markup(row.name, habit.hidden ? "<span foreground=\"#777777\">" + markup + "</span>" : markup);
        set_button_text(row.type, kHabitTypes[habit.type], "Sans", kNavTextSize);
        set_button_text(row.section, kHabitSections[habit.section], "Sans", kNavTextSize);
        gtk_widget_set_sensitive(row.up, can_swap(index - 1, index));
        gtk_widget_set_sensitive(row.down, can_swap(index, index + 1));
        gtk_widget_show(row.box);
    }
    set_markup(list_page_label,
               sized(std::to_string(list_page + 1) + " of " + std::to_string(page_count), kNavTextSize));
    if (page_count > 1)
        gtk_widget_show(list_pager);
    else
        gtk_widget_hide(list_pager);
    gtk_widget_set_sensitive(add_habit_button, shown_habit_count() < kMaxShownHabits);
}

static void habits_changed() {
    sort_habits();
    save_habits();
    rebuild_habit_grid();
    update_habit_list();
}

static void open_habit_list() {
    update_habit_list();
    show_page(PAGE_HABIT_LIST);
}

static int clicked_habit(gpointer row) {
    return list_page * kListRows + GPOINTER_TO_INT(row);
}

static void on_habit_type_clicked(GtkWidget *, gpointer row) {
    Habit &habit = habits[clicked_habit(row)];
    habit.type = (habit.type + 1) % HABIT_TYPES;
    habits_changed();
}

static void on_habit_section_clicked(GtkWidget *, gpointer row) {
    Habit &habit = habits[clicked_habit(row)];
    habit.section = (habit.section + 1) % HABIT_SECTIONS;
    habits_changed();
}

static void on_habit_up_clicked(GtkWidget *, gpointer row) {
    int index = clicked_habit(row);
    std::swap(habits[index - 1], habits[index]);
    habits_changed();
}

static void on_habit_down_clicked(GtkWidget *, gpointer row) {
    int index = clicked_habit(row);
    std::swap(habits[index], habits[index + 1]);
    habits_changed();
}

static void on_list_page_clicked(GtkWidget *, gpointer direction) {
    list_page += GPOINTER_TO_INT(direction);
    update_habit_list();
}

static void open_name_page(int habit);

static void on_rename_clicked(GtkWidget *, gpointer row) {
    open_name_page(clicked_habit(row));
}

static void on_add_habit_clicked(GtkWidget *, gpointer) {
    open_name_page(-1);
}

static GtkWidget *add_list_button(GtkWidget *row, const char *text, int width, GCallback callback, int index) {
    GtkWidget *button = make_button(text, callback, GINT_TO_POINTER(index));
    set_button_text(button, text, "Sans", kNavTextSize);
    gtk_widget_set_size_request(button, width, 100);
    gtk_box_pack_start(GTK_BOX(row), button, FALSE, FALSE, 0);
    return button;
}

static GtkWidget *make_habit_list_page() {
    GtkWidget *heading = gtk_hbox_new(FALSE, 20);
    GtkWidget *title = make_label("Edit habits", 60);
    gtk_misc_set_alignment(GTK_MISC(title), 0.0f, 0.5f);
    gtk_box_pack_start(GTK_BOX(heading), title, TRUE, TRUE, 0);
    list_pager = gtk_hbox_new(FALSE, 20);
    list_page_label = gtk_label_new(nullptr);
    set_button_text(add_list_button(list_pager, "", 120, G_CALLBACK(on_list_page_clicked), -1), "\u2039", "Sans", 72);
    gtk_box_pack_start(GTK_BOX(list_pager), list_page_label, FALSE, FALSE, 0);
    set_button_text(add_list_button(list_pager, "", 120, G_CALLBACK(on_list_page_clicked), 1), "\u203A", "Sans", 72);
    gtk_box_pack_start(GTK_BOX(heading), list_pager, FALSE, FALSE, 40);
    add_habit_button = add_list_button(heading, "Add", 180, G_CALLBACK(on_add_habit_clicked), 0);
    add_list_button(heading, "Done", 180, G_CALLBACK(close_habit_page), 0);

    GtkWidget *page = gtk_vbox_new(FALSE, 15);
    gtk_box_pack_start(GTK_BOX(page), heading, FALSE, FALSE, 0);
    for (int i = 0; i < kListRows; i++) {
        HabitListRow &row = list_rows[i];
        row.box = gtk_hbox_new(FALSE, 15);
        row.name = gtk_label_new(nullptr);
        gtk_misc_set_alignment(GTK_MISC(row.name), 0.0f, 0.5f);
        gtk_box_pack_start(GTK_BOX(row.box), row.name, TRUE, TRUE, 0);
        row.type = add_list_button(row.box, "", 230, G_CALLBACK(on_habit_type_clicked), i);
        row.section = add_list_button(row.box, "", 180, G_CALLBACK(on_habit_section_clicked), i);
        row.up = add_list_button(row.box, "\u25B2", 120, G_CALLBACK(on_habit_up_clicked), i);
        row.down = add_list_button(row.box, "\u25BC", 120, G_CALLBACK(on_habit_down_clicked), i);
        add_list_button(row.box, "Rename", 210, G_CALLBACK(on_rename_clicked), i);
        gtk_box_pack_start(GTK_BOX(page), row.box, FALSE, FALSE, 0);
    }
    return page;
}

// ---------------------------------------------------------------- naming a habit

static const char *const kKeyRows[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm/-"};

static GtkWidget *name_label = nullptr;
static GtkWidget *hide_button = nullptr;
static std::vector<std::pair<GtkWidget *, char>> letter_keys;
static int named_habit = -1;  // index into habits, or -1 for a new one
static std::string name_text;
static bool shift = true;

static bool habit_has_entries(int id) {
    for (const auto &entry : habit_entries)
        if (entry.first.first == id && !entry.second.empty())
            return true;
    return false;
}

static void show_name() {
    set_markup(name_label, sized(name_text + "_", fit(name_label, name_text + "_", 72, "Sans", kTextWidth - 420)));
    for (const auto &key : letter_keys)
        set_button_text(key.first, std::string(1, shift ? g_ascii_toupper(key.second) : key.second));
}

static void open_name_page(int habit) {
    named_habit = habit;
    name_text = habit < 0 ? "" : habits[habit].name;
    shift = name_text.empty();
    show_name();
    if (habit < 0) {
        gtk_widget_hide(hide_button);
    } else {
        bool hidden = habits[habit].hidden;
        set_button_text(hide_button, hidden                                 ? "Show this habit"
                                     : habit_has_entries(habits[habit].id) ? "Hide this habit"
                                                                            : "Delete this habit",
                        "Sans", kNavTextSize);
        gtk_widget_set_sensitive(hide_button, !hidden || shown_habit_count() < kMaxShownHabits);
        gtk_widget_show(hide_button);
    }
    show_page(PAGE_HABIT_NAME);
}

static void on_key_clicked(GtkWidget *, gpointer key) {
    char c = GPOINTER_TO_INT(key);
    if (g_utf8_strlen(name_text.c_str(), -1) >= kMaxHabitName || (c == ' ' && name_text.empty()))
        return;
    name_text += shift ? g_ascii_toupper(c) : c;
    shift = c == ' ';  // each word starts with a capital
    show_name();
}

static void on_shift_clicked(GtkWidget *, gpointer) {
    shift = !shift;
    show_name();
}

static void on_delete_clicked(GtkWidget *, gpointer) {
    if (!name_text.empty())
        name_text.resize(g_utf8_find_prev_char(name_text.c_str(), name_text.c_str() + name_text.size()) -
                         name_text.c_str());
    shift = name_text.empty() || name_text.back() == ' ';
    show_name();
}

static void on_name_cancel_clicked(GtkWidget *, gpointer) {
    open_habit_list();
}

static void on_name_save_clicked(GtkWidget *, gpointer) {
    while (!name_text.empty() && name_text.back() == ' ')
        name_text.pop_back();
    if (name_text.empty())
        return;
    if (named_habit >= 0) {
        habits[named_habit].name = name_text;
    } else {
        // Ids are never reused, so a new habit cannot pick up old entries
        int id = 0;
        for (const Habit &h : habits)
            id = std::max(id, h.id);
        for (const auto &entry : habit_entries)
            id = std::max(id, entry.first.first);
        habits.push_back({id + 1, HABIT_TICK, 0, false, name_text});
    }
    habits_changed();
    open_habit_list();
}

static void on_hide_clicked(GtkWidget *, gpointer) {
    Habit &habit = habits[named_habit];
    if (habit.hidden || habit_has_entries(habit.id))
        habit.hidden = !habit.hidden;
    else
        habits.erase(habits.begin() + named_habit);
    habits_changed();
    open_habit_list();
}

static GtkWidget *make_name_page() {
    name_label = gtk_label_new(nullptr);
    gtk_misc_set_alignment(GTK_MISC(name_label), 0.0f, 0.5f);
    GtkWidget *heading = gtk_hbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(heading), name_label, TRUE, TRUE, 0);
    add_list_button(heading, "Cancel", 180, G_CALLBACK(on_name_cancel_clicked), 0);
    add_list_button(heading, "Save", 180, G_CALLBACK(on_name_save_clicked), 0);

    GtkWidget *page = gtk_vbox_new(FALSE, 15);
    gtk_box_pack_start(GTK_BOX(page), heading, FALSE, FALSE, 0);
    for (const char *keys : kKeyRows) {
        GtkWidget *row = gtk_hbox_new(TRUE, 12);
        for (const char *key = keys; *key; key++) {
            GtkWidget *button = make_button(std::string(1, *key).c_str(), G_CALLBACK(on_key_clicked), GINT_TO_POINTER(*key));
            gtk_widget_set_size_request(button, 140, 110);
            add_button(row, button);
            if (g_ascii_isalpha(*key))
                letter_keys.push_back({button, *key});
        }
        GtkWidget *centred = gtk_alignment_new(0.5f, 0.5f, 0, 0);
        gtk_container_add(GTK_CONTAINER(centred), row);
        gtk_box_pack_start(GTK_BOX(page), centred, FALSE, FALSE, 0);
    }
    GtkWidget *bottom = gtk_hbox_new(FALSE, 12);
    add_list_button(bottom, "Shift", 220, G_CALLBACK(on_shift_clicked), 0);
    GtkWidget *space = make_button("Space", G_CALLBACK(on_key_clicked), GINT_TO_POINTER((int)' '));
    set_button_text(space, "Space", "Sans", kNavTextSize);
    add_button(bottom, space);
    add_list_button(bottom, "Delete", 220, G_CALLBACK(on_delete_clicked), 0);
    gtk_box_pack_start(GTK_BOX(page), bottom, FALSE, FALSE, 0);

    hide_button = make_button("", G_CALLBACK(on_hide_clicked), nullptr);
    gtk_widget_set_size_request(hide_button, 420, 100);
    GtkWidget *corner = gtk_alignment_new(1, 0.5f, 0, 0);
    gtk_container_add(GTK_CONTAINER(corner), hide_button);
    gtk_box_pack_end(GTK_BOX(page), corner, FALSE, FALSE, 0);
    return page;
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
    update_calendar();
}

static GtkWidget *make_settings_column(const char *heading, int first, int last) {
    GtkWidget *column = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(column), make_label(heading, 64), FALSE, FALSE, 5);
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
    gtk_box_pack_start(GTK_BOX(page), make_settings_column("Clock", TIME_FORMAT, WEEK_START), TRUE, TRUE, 0);
    GtkWidget *right = make_settings_column("Pomodoro", FOCUS, ROUNDS);
    GtkWidget *exit_button = make_button("Exit", G_CALLBACK(gtk_main_quit), nullptr);
    gtk_widget_set_size_request(exit_button, 480, 120);
    GtkWidget *exit_row = gtk_hbox_new(FALSE, 0);
    gtk_box_pack_end(GTK_BOX(exit_row), exit_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right), exit_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), right, TRUE, TRUE, 0);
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
        update_calendar();
        update_habits_day();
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
    load_habits();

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
    for (GtkWidget *page : {make_clock_page(), make_calendar_page(), make_habits_page(),
                            make_timer_page(pomodoro), make_timer_page(stopwatch), make_settings_page(),
                            make_split_page(), make_stats_page(), make_number_page(), make_habit_list_page(),
                            make_name_page(), make_alert_page()})
        gtk_notebook_append_page(GTK_NOTEBOOK(pages), page, nullptr);

    nav = gtk_hbox_new(TRUE, 10);
    for (int i = 0; i < NAV_PAGES; i++) {
        nav_buttons[i] = make_button(kPageNames[i], G_CALLBACK(on_nav_clicked), GINT_TO_POINTER(i));
        add_button(nav, nav_buttons[i]);
    }

    GtkWidget *box = gtk_vbox_new(FALSE, 20);
    gtk_box_pack_start(GTK_BOX(box), pages, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), nav, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(window), box);

    update_clock();
    update_calendar();
    update_habits_day();
    gtk_widget_show_all(window);
    show_page(PAGE_CLOCK);
    g_timeout_add(200, on_tick, nullptr);
    gtk_main();
    record_session("stopped");
    write_journal(habit_journal);
    restore_light();
    return 0;
}
