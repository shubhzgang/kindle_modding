#include <gtk/gtk.h>

int main(int argc, char* argv[]) {
    GtkWidget *window;

    gtk_init(&argc, &argv);

    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    // Kindle window manager hint: L:A_N:application_ID:xxx_PC:T
    gtk_window_set_title(GTK_WINDOW(window), "L:A_N:application_ID:org.kindlemodding.helloworld_PC:T");

    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    // Simple label to prove GUI works
    GtkWidget *label = gtk_label_new("Hello Kindle! 11th gen Paperwhite");
    gtk_container_add(GTK_CONTAINER(window), label);

    gtk_widget_show_all(window);
    gtk_main();

    return 0;
}
