#include <gtk/gtk.h>
#include <string>
#include <cstdlib>

// Calculator state
static GtkWidget *entry = nullptr;
static double stored_value = 0;
static char pending_op = 0; // '+' or '-'
static bool has_stored = false;
static bool new_input = true;

static void update_display(const std::string &s) {
    gtk_entry_set_text(GTK_ENTRY(entry), s.c_str());
}

static std::string get_display() {
    const char *t = gtk_entry_get_text(GTK_ENTRY(entry));
    return t ? std::string(t) : std::string("0");
}

// Helpers for GTK2/3 compatibility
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

static void on_digit(GtkWidget *widget, gpointer data) {
    (void)widget;
    const char *digit = (const char*)data;
    std::string cur = get_display();
    if (new_input || cur == "0") {
        update_display(digit);
        new_input = false;
    } else {
        // limit length to avoid overflow on e-ink
        if (cur.size() < 12) {
            cur += digit;
            update_display(cur);
        }
    }
}

static void on_clear(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    update_display("0");
    stored_value = 0;
    pending_op = 0;
    has_stored = false;
    new_input = true;
}

static void on_operator(GtkWidget *w, gpointer d) {
    (void)w;
    char op = *(char*)d; // '+' or '-'
    std::string cur = get_display();
    double val = atof(cur.c_str());
    if (!has_stored) {
        stored_value = val;
        has_stored = true;
    } else if (!new_input) {
        // chain calculation: apply pending op
        if (pending_op == '+') stored_value += val;
        else if (pending_op == '-') stored_value -= val;
        // show intermediate
        char buf[64];
        // trim trailing .0 for integer display
        if (stored_value == (long long)stored_value)
            snprintf(buf, sizeof(buf), "%lld", (long long)stored_value);
        else
            snprintf(buf, sizeof(buf), "%.6g", stored_value);
        update_display(buf);
    }
    pending_op = op;
    new_input = true;
}

static void on_equals(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    if (!has_stored || !pending_op) return;
    std::string cur = get_display();
    double val = atof(cur.c_str());
    double result = stored_value;
    if (pending_op == '+') result = stored_value + val;
    else if (pending_op == '-') result = stored_value - val;
    char buf[64];
    if (result == (long long)result)
        snprintf(buf, sizeof(buf), "%lld", (long long)result);
    else
        snprintf(buf, sizeof(buf), "%.8g", result);
    update_display(buf);
    stored_value = result;
    // After equals, allow chaining but reset new_input
    new_input = true;
    // keep has_stored true and pending_op as is for repeated equals? Reset for simplicity
    // has_stored = false; pending_op = 0;
}

static GtkWidget* make_button(const char *label, GCallback cb, gpointer data) {
    GtkWidget *btn = gtk_button_new_with_label(label);
    // Touch-friendly size for Paperwhite 1236x1648, also ok on host
    gtk_widget_set_size_request(btn, 80, 60);
#if GTK_MAJOR_VERSION >= 3
    // larger font for e-ink
    PangoFontDescription *fd = pango_font_description_from_string("Sans 18");
    gtk_widget_override_font(btn, fd);
    pango_font_description_free(fd);
#endif
    if (cb) g_signal_connect(btn, "clicked", cb, data);
    return btn;
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "L:A_N:application_ID:org.kindlemodding.calculator_PC:T");
    gtk_window_set_default_size(GTK_WINDOW(win), 320, 400);
    gtk_container_set_border_width(GTK_CONTAINER(win), 10);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *vbox = make_vbox(8);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    // Display
    entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), "0");
    gtk_entry_set_alignment(GTK_ENTRY(entry), 1.0); // right
    gtk_editable_set_editable(GTK_EDITABLE(entry), FALSE);
    gtk_widget_set_size_request(entry, -1, 50);
#if GTK_MAJOR_VERSION >= 3
    PangoFontDescription *fd = pango_font_description_from_string("Sans 24");
    gtk_widget_override_font(entry, fd);
    pango_font_description_free(fd);
#endif
    gtk_box_pack_start(GTK_BOX(vbox), entry, FALSE, FALSE, 0);

    // Static operator chars for callbacks (must outlive)
    static char op_plus = '+';
    static char op_minus = '-';

    // Row 1: 7 8 9 +
    {
        GtkWidget *hbox = make_hbox(6);
        gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("7", G_CALLBACK(on_digit), (gpointer)"7"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("8", G_CALLBACK(on_digit), (gpointer)"8"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("9", G_CALLBACK(on_digit), (gpointer)"9"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("+", G_CALLBACK(on_operator), &op_plus), TRUE, TRUE, 0);
    }
    // Row 2: 4 5 6 -
    {
        GtkWidget *hbox = make_hbox(6);
        gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("4", G_CALLBACK(on_digit), (gpointer)"4"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("5", G_CALLBACK(on_digit), (gpointer)"5"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("6", G_CALLBACK(on_digit), (gpointer)"6"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("-", G_CALLBACK(on_operator), &op_minus), TRUE, TRUE, 0);
    }
    // Row 3: 1 2 3 C
    {
        GtkWidget *hbox = make_hbox(6);
        gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("1", G_CALLBACK(on_digit), (gpointer)"1"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("2", G_CALLBACK(on_digit), (gpointer)"2"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("3", G_CALLBACK(on_digit), (gpointer)"3"), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("C", G_CALLBACK(on_clear), nullptr), TRUE, TRUE, 0);
    }
    // Row 4: 0 = (0 spans 2, = spans 2 for simplicity 0, =, empty)
    {
        GtkWidget *hbox = make_hbox(6);
        gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), make_button("0", G_CALLBACK(on_digit), (gpointer)"0"), TRUE, TRUE, 0);
        // Equals spans
        GtkWidget *eq = make_button("=", G_CALLBACK(on_equals), nullptr);
        gtk_widget_set_size_request(eq, 80, 60);
        gtk_box_pack_start(GTK_BOX(hbox), eq, TRUE, TRUE, 0);
        // Fill remaining space with empty labels for symmetry (two more slots)
        GtkWidget *sp1 = gtk_label_new("");
        GtkWidget *sp2 = gtk_label_new("");
        gtk_box_pack_start(GTK_BOX(hbox), sp1, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(hbox), sp2, TRUE, TRUE, 0);
    }

    gtk_widget_show_all(win);
    gtk_main();
    return 0;
}
