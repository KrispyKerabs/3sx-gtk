#include "port/gtk_launcher.h"
#include "port/resources.h"
#include "port/paths.h"
#include <gtk/gtk.h>
#include <cdio/iso9660.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_SECTORS 16
#define BUFFER_SIZE (ISO_BLOCKSIZE * CHUNK_SECTORS)

typedef struct {
    GtkWidget* main_window;
    GtkWidget* status_label;
    GtkWidget* progress_bar;
    GtkWidget* select_button;
    GtkWidget* play_button;
    char* selected_iso_path;
    bool resources_copied;
    GMainLoop* main_loop;
} LauncherContext;

static LauncherContext launcher_ctx = { 0 };

static void create_resources_directory() {
    char* path = Resources_GetPath(NULL);
    SDL_CreateDirectory(path);
    SDL_free(path);
}

static bool validate_iso(const char* iso_path) {
    iso9660_t* iso = iso9660_open(iso_path);
    if (iso == NULL) {
        return false;
    }

    iso9660_stat_t* stat = iso9660_ifs_stat(iso, "/THIRD/SF33RD.AFS;1");
    if (stat == NULL) {
        stat = iso9660_ifs_stat(iso, "/SF33RD.AFS;1");
        if (stat == NULL) {
            iso9660_close(iso);
            return false;
        }
    }

    iso9660_stat_free(stat);
    iso9660_close(iso);
    return true;
}

static void copy_iso_to_resources(const char* iso_path) {
    iso9660_t* iso = iso9660_open(iso_path);
    if (iso == NULL) {
        launcher_ctx.resources_copied = false;
        return;
    }

    iso9660_stat_t* stat = iso9660_ifs_stat(iso, "/THIRD/SF33RD.AFS;1");
    if (stat == NULL) {
        stat = iso9660_ifs_stat(iso, "/SF33RD.AFS;1");
        if (stat == NULL) {
            iso9660_close(iso);
            launcher_ctx.resources_copied = false;
            return;
        }
    }

    create_resources_directory();
    char* dst_path = Resources_GetPath("SF33RD.AFS");
    SDL_IOStream* dst_io = SDL_IOFromFile(dst_path, "w");
    SDL_free(dst_path);

    uint8_t buffer[BUFFER_SIZE];
    uint64_t bytes_remaining = stat->total_size;
    uint64_t bytes_total = stat->total_size;
    lsn_t current_lsn = stat->lsn;

    while (bytes_remaining > 0) {
        const uint64_t bytes_to_read = SDL_min(sizeof(buffer), bytes_remaining);
        const uint64_t sectors_to_read = (bytes_to_read + ISO_BLOCKSIZE - 1) / ISO_BLOCKSIZE;

        const long bytes_read = iso9660_iso_seek_read(iso, buffer, current_lsn, sectors_to_read);
        SDL_WriteIO(dst_io, buffer, bytes_read);

        bytes_remaining -= bytes_read;
        current_lsn += sectors_to_read;

        // Update progress bar
        double progress = (double)(bytes_total - bytes_remaining) / bytes_total;
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), progress);
        
        // Allow UI updates using GLib main loop iteration
        while (g_main_context_pending(NULL)) {
            g_main_context_iteration(NULL, FALSE);
        }
    }

    iso9660_stat_free(stat);
    iso9660_close(iso);
    SDL_CloseIO(dst_io);
    launcher_ctx.resources_copied = true;
}

static void on_iso_selected(GObject* source_object, GAsyncResult* res, gpointer user_data) {
    GtkFileDialog* dialog = GTK_FILE_DIALOG(source_object);
    GError* error = NULL;
    
    GFile* file = gtk_file_dialog_open_finish(dialog, res, &error);
    
    if (file == NULL) {
        if (error != NULL) {
            // User dismissed the dialog, which is fine
            g_error_free(error);
        }
        return;
    }

    char* file_path = g_file_get_path(file);

    gtk_label_set_text(GTK_LABEL(launcher_ctx.status_label), "Validating ISO...");
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), 0.0);

    if (validate_iso(file_path)) {
        gtk_label_set_text(GTK_LABEL(launcher_ctx.status_label), "Copying game data...");
        gtk_widget_set_sensitive(launcher_ctx.select_button, false);
        
        if (launcher_ctx.selected_iso_path) {
            g_free(launcher_ctx.selected_iso_path);
        }
        launcher_ctx.selected_iso_path = g_strdup(file_path);

        copy_iso_to_resources(file_path);

        if (launcher_ctx.resources_copied) {
            gtk_label_set_text(GTK_LABEL(launcher_ctx.status_label), 
                              "Game data ready! Click Play to start.");
            gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), 1.0);
            gtk_widget_set_sensitive(launcher_ctx.play_button, true);
            gtk_widget_set_sensitive(launcher_ctx.select_button, true);
        } else {
            gtk_label_set_text(GTK_LABEL(launcher_ctx.status_label), 
                              "Error copying game data. Try another ISO.");
            gtk_widget_set_sensitive(launcher_ctx.select_button, true);
            gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), 0.0);
        }
    } else {
        gtk_label_set_text(GTK_LABEL(launcher_ctx.status_label), 
                          "Invalid ISO. Make sure it's a Street Fighter III: 3rd Strike disc image.");
        gtk_widget_set_sensitive(launcher_ctx.select_button, true);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), 0.0);
    }

    g_object_unref(file);
    g_free(file_path);
}

static void on_select_iso_clicked(GtkButton* button, gpointer user_data) {
    GtkFileDialog* dialog = gtk_file_dialog_new();
    
    // Create filter for ISO files
    GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "ISO Images");
    gtk_file_filter_add_pattern(filter, "*.iso");
    gtk_file_filter_add_pattern(filter, "*.ISO");
    g_list_store_append(filters, filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    g_object_unref(filter);
    g_object_unref(filters);
    
    gtk_file_dialog_open(dialog, GTK_WINDOW(launcher_ctx.main_window), NULL, 
                         on_iso_selected, NULL);
}

static void on_play_clicked(GtkButton* button, gpointer user_data) {
    if (launcher_ctx.resources_copied) {
        gtk_window_close(GTK_WINDOW(launcher_ctx.main_window));
    }
}

static void on_launcher_window_closed(GtkWindow* window, gpointer user_data) {
    if (launcher_ctx.main_loop != NULL) {
        g_main_loop_quit(launcher_ctx.main_loop);
    }
}

bool GTKLauncher_Run() {
    GtkWidget* box;
    GtkWidget* button_box;

    // Initialize GTK
    if (!gtk_init_check()) {
        fprintf(stderr, "Failed to initialize GTK\n");
        return false;
    }

    launcher_ctx.main_window = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(launcher_ctx.main_window), "Street Fighter III: 3rd Strike Launcher");
    gtk_window_set_default_size(GTK_WINDOW(launcher_ctx.main_window), 500, 250);
    gtk_window_set_resizable(GTK_WINDOW(launcher_ctx.main_window), false);

    g_signal_connect(launcher_ctx.main_window, "close-request", 
                     G_CALLBACK(on_launcher_window_closed), NULL);

    // Main vertical box
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 20);
    gtk_widget_set_margin_bottom(box, 20);
    gtk_widget_set_margin_start(box, 20);
    gtk_widget_set_margin_end(box, 20);
    gtk_window_set_child(GTK_WINDOW(launcher_ctx.main_window), box);

    // Title label
    GtkWidget* title_label = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title_label), 
                        "<span size='large' weight='bold'>Game Setup Required</span>");
    gtk_box_append(GTK_BOX(box), title_label);

    // Instructions label
    GtkWidget* instructions_label = gtk_label_new(
        "Please select your Street Fighter III: 3rd Strike game disc image (ISO) to continue.");
    gtk_label_set_wrap(GTK_LABEL(instructions_label), true);
    gtk_box_append(GTK_BOX(box), instructions_label);

    // Status label
    launcher_ctx.status_label = gtk_label_new("Ready to select ISO");
    gtk_label_set_wrap(GTK_LABEL(launcher_ctx.status_label), true);
    gtk_box_append(GTK_BOX(box), launcher_ctx.status_label);

    // Progress bar
    launcher_ctx.progress_bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), true);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(launcher_ctx.progress_bar), "0%");
    gtk_box_append(GTK_BOX(box), launcher_ctx.progress_bar);

    // Button box
    button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(button_box, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(box), button_box);

    // Select button
    launcher_ctx.select_button = gtk_button_new_with_label("Select ISO...");
    g_signal_connect(launcher_ctx.select_button, "clicked", 
                     G_CALLBACK(on_select_iso_clicked), NULL);
    gtk_box_append(GTK_BOX(button_box), launcher_ctx.select_button);

    // Play button
    launcher_ctx.play_button = gtk_button_new_with_label("Play");
    gtk_widget_set_sensitive(launcher_ctx.play_button, false);
    g_signal_connect(launcher_ctx.play_button, "clicked", 
                     G_CALLBACK(on_play_clicked), NULL);
    gtk_box_append(GTK_BOX(button_box), launcher_ctx.play_button);

    gtk_window_present(GTK_WINDOW(launcher_ctx.main_window));
    
    launcher_ctx.main_loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(launcher_ctx.main_loop);
    g_main_loop_unref(launcher_ctx.main_loop);
    launcher_ctx.main_loop = NULL;

    if (launcher_ctx.selected_iso_path) {
        g_free(launcher_ctx.selected_iso_path);
    }

    return launcher_ctx.resources_copied;
}
