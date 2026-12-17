/*	This is llog, a minimalist HAM logging software.
 *	Copyright (C) 2013-2026  Levente Kovacs
 *
 *	This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * http://levente.logonex.eu
 * ha5ogl.levente@gmail.com
 */

/* QSL label window: choose what goes on the label, and print labels.
 *
 * Every label is drawn to a temporary PNG file, and handed to the print command, normally
 * niimprint. The command is run by the shell once per label, with %f replaced by the file.
 */

#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <inttypes.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#include "llog.h"
#include "db_sqlite.h"
#include "label.h"
#include "main_window.h"
#include "upload.h"
#include "label_window.h"

#define FIELD_COLUMNS 5

enum {
  print_selected = 0,
  print_unsent
};

typedef struct {
  GtkWidget *window;
  GtkWidget **field_checks;       /*One per label_fields item*/
  GtkWidget *text_entry;
  GtkWidget *width_spin;
  GtkWidget *height_spin;
  GtkWidget *command_entry;
  GtkWidget *mark_sent_check;
  GtkWidget *what_dropdown;
  GtkWidget *from_date_entry;
  GtkWidget *preview;
  GtkWidget *preview_label;
  GtkWidget *text_view;
  GtkWidget *button_print;
  GtkWidget *button_stop;
  GtkWidget *button_save;
  cairo_surface_t *surface;       /*The label in the preview, or NULL*/
  char preview_call[CALL_LEN];    /*Call on the label in the preview*/
  llog_t *llog;
} label_widgets_t;

typedef struct {
  llog_t *llog;
  char log_file_name[FILE_LEN];   /*The log the QSOs came from*/
  GArray *ids;                    /*Log rowids, uint64_t*/
  guint next;                     /*Index of the label being printed*/
  guint printed;
  bool stop;                      /*Stop after the current label*/
  char *command;
  bool mark_sent;
  char *image_path;
  char *title;                    /*Of the QSO being printed*/
  GSubprocess *process;
} label_run_t;

static label_widgets_t *widgets = NULL;
static label_run_t *running = NULL;

static void label_print_next(label_run_t *run);


/*The window may have been closed, or reopened, since the run was started*/
static void label_log(const char *text) {
  if (widgets != NULL) {
    upload_append_text(widgets->text_view, text);
  } else {
    printf("%s\n", text);
  }
}


static void label_update_buttons(label_widgets_t *w) {
  gtk_widget_set_sensitive(w->button_print, running == NULL);
  gtk_widget_set_sensitive(w->button_stop, running != NULL);
  gtk_button_set_label(GTK_BUTTON(w->button_stop), running != NULL && running->stop ? "Force stop" : "Stop");
}


/*Copy the settings of the window to llog. The config file is written by the caller.*/
static void label_read_settings(label_widgets_t *w) {
  llog_t *llog = w->llog;
  GString *fields = g_string_new(NULL);

  for (unsigned i = 0; i < label_field_count; i++) {
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(w->field_checks[i]))) {
      g_string_append_printf(fields, "%s%s", fields->len > 0 ? "," : "", label_fields[i].key);
    }
  }
  g_strlcpy(llog->label_fields, fields->str, sizeof(llog->label_fields));
  g_string_free(fields, TRUE);

  g_strlcpy(llog->label_text, gtk_editable_get_text(GTK_EDITABLE(w->text_entry)), sizeof(llog->label_text));
  g_strlcpy(llog->label_command, gtk_editable_get_text(GTK_EDITABLE(w->command_entry)), sizeof(llog->label_command));
  llog->label_width_mm = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w->width_spin));
  llog->label_height_mm = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w->height_spin));
  llog->label_mark_sent = gtk_check_button_get_active(GTK_CHECK_BUTTON(w->mark_sent_check));
}


static void label_update_preview(label_widgets_t *w) {
  log_entry_t entry;
  station_entry_t station;
  uint64_t id = main_window_get_selected_qso();
  bool fits;

  g_clear_pointer(&w->surface, cairo_surface_destroy);

  if (id == 0 || label_load_qso(w->llog, id, &entry, &station) != llog_stat_ok) {
    gtk_label_set_text(GTK_LABEL(w->preview_label), "Select a QSO in the main window to see its label.");
  } else {
    w->surface = label_render(w->llog, &entry, &station, &fits);
    g_strlcpy(w->preview_call, entry.call, sizeof(w->preview_call));
    char *text = g_strdup_printf("Selected QSO: %s, %s %s%s", entry.call, entry.date, entry.utc,
                                 fits ? "" : "\nThe text does not fit, choose fewer fields.");
    gtk_label_set_text(GTK_LABEL(w->preview_label), text);
    g_free(text);

    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(w->preview), cairo_image_surface_get_width(w->surface));
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(w->preview), cairo_image_surface_get_height(w->surface));
  }
  gtk_widget_set_sensitive(w->button_save, w->surface != NULL);
  gtk_widget_queue_draw(w->preview);
}


static void on_preview_draw(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data) {
  (void)area;
  (void)width;
  (void)height;
  label_widgets_t *w = (label_widgets_t *)data;

  if (w->surface != NULL) {
    cairo_set_source_surface(cr, w->surface, 0, 0);
    cairo_paint(cr);
  }
}


/*Connected swapped, so it fits the signals of every settings widget*/
static void on_setting_changed(label_widgets_t *w) {
  label_read_settings(w);
  label_update_preview(w);
}


/*Called by the main window when another QSO is selected, or the log is reloaded*/
void label_window_selection_changed(void) {
  if (widgets != NULL) {
    label_update_preview(widgets);
  }
}


static void on_what_changed(label_widgets_t *w) {
  gtk_widget_set_sensitive(w->from_date_entry,
                           gtk_drop_down_get_selected(GTK_DROP_DOWN(w->what_dropdown)) == print_unsent);
}


/*End of the run: report it, and free everything*/
static void label_run_finish(label_run_t *run) {
  char *text = g_strdup_printf("%u of %u labels printed.", run->printed, run->ids->len);
  label_log(text);
  g_free(text);

  running = NULL;
  if (widgets != NULL) {
    label_update_buttons(widgets);
  }

  if (run->image_path != NULL) {
    g_unlink(run->image_path);
    g_free(run->image_path);
  }
  g_array_free(run->ids, TRUE);
  g_free(run->command);
  g_free(run->title);
  g_free(run);
}


/*The shell gets its own process group, so the print command can be stopped along with it*/
static void label_child_setup(gpointer data) {
  (void)data;
  setpgid(0, 0);
}


static void on_print_command_finished(GObject *source, GAsyncResult *result, gpointer data) {
  label_run_t *run = (label_run_t *)data;
  GSubprocess *process = G_SUBPROCESS(source);
  GBytes *output = NULL;
  GError *error = NULL;
  char *text;

  if (!g_subprocess_communicate_finish(process, result, &output, NULL, &error)) {
    text = g_strdup_printf("Error reading the output of the print command: %s", error->message);
    label_log(text);
    g_free(text);
    g_clear_error(&error);
  }

  if (output != NULL && g_bytes_get_size(output) > 0) {
    text = g_utf8_make_valid(g_bytes_get_data(output, NULL), (gssize)g_bytes_get_size(output));
    label_log(g_strchomp(text));
    g_free(text);
  }
  g_clear_pointer(&output, g_bytes_unref);

  bool ok = g_subprocess_get_if_exited(process) && g_subprocess_get_exit_status(process) == 0;
  if (ok) {
    run->printed++;
    text = g_strdup_printf("PRINTED %s", run->title);
  } else if (g_subprocess_get_if_exited(process)) {
    text = g_strdup_printf("FAILED  %s: the print command returned %d", run->title,
                           g_subprocess_get_exit_status(process));
  } else {
    text = g_strdup_printf("FAILED  %s: the print command was stopped", run->title);
  }
  label_log(text);
  g_free(text);
  g_clear_object(&run->process);

  if (ok && run->mark_sent) {
    if (strcmp(run->llog->log_file_name, run->log_file_name) != 0 ||
        db_set_qsl(run->llog, g_array_index(run->ids, uint64_t, run->next), db_qsl_sent, true) != llog_stat_ok) {
      label_log("WARNING: could not mark this QSO as QSL sent.");
    }
  }

  /*The next label would most likely fail the same way*/
  if (!ok || run->stop) {
    label_run_finish(run);
    return;
  }
  run->next++;
  label_print_next(run);
}


/*Draw and print the label of run->next, or finish the run. May free run.*/
static void label_print_next(label_run_t *run) {
  log_entry_t entry;
  station_entry_t station;
  GError *error = NULL;
  bool fits;
  char *text;

  if (run->next >= run->ids->len) {
    label_run_finish(run);
    return;
  }

  if (strcmp(run->llog->log_file_name, run->log_file_name) != 0) {
    label_log("Stopped: another log file was opened.");
    label_run_finish(run);
    return;
  }

  if (label_load_qso(run->llog, g_array_index(run->ids, uint64_t, run->next), &entry, &station) != llog_stat_ok) {
    label_log("Error reading the QSO from the log.");
    label_run_finish(run);
    return;
  }

  g_free(run->title);
  run->title = g_strdup_printf("%s %s %s", entry.date, entry.utc, entry.call);

  cairo_surface_t *surface = label_render(run->llog, &entry, &station, &fits);
  cairo_status_t status = cairo_surface_write_to_png(surface, run->image_path);
  cairo_surface_destroy(surface);
  if (status != CAIRO_STATUS_SUCCESS) {
    text = g_strdup_printf("Could not write %s: %s", run->image_path, cairo_status_to_string(status));
    label_log(text);
    g_free(text);
    label_run_finish(run);
    return;
  }
  if (!fits) {
    text = g_strdup_printf("WARNING: the text does not fit on the label of %s", run->title);
    label_log(text);
    g_free(text);
  }

  char *quoted = g_shell_quote(run->image_path);
  char **parts = g_strsplit(run->command, "%f", -1);
  char *command = g_strjoinv(quoted, parts);
  g_strfreev(parts);
  g_free(quoted);

  GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                            G_SUBPROCESS_FLAGS_STDERR_MERGE);
  g_subprocess_launcher_set_child_setup(launcher, label_child_setup, NULL, NULL);
  run->process = g_subprocess_launcher_spawn(launcher, &error, "/bin/sh", "-c", command, NULL);
  g_object_unref(launcher);
  g_free(command);

  if (run->process == NULL) {
    text = g_strdup_printf("Could not run the print command: %s", error->message);
    label_log(text);
    g_free(text);
    g_clear_error(&error);
    label_run_finish(run);
    return;
  }
  g_subprocess_communicate_async(run->process, NULL, NULL, on_print_command_finished, run);
}


/*Start printing the QSOs. Takes ownership of ids.*/
static void label_start(label_widgets_t *w, GArray *ids) {
  GError *error = NULL;
  char *path = NULL;
  int fd;

  fd = g_file_open_tmp("llog-label-XXXXXX.png", &path, &error);
  if (fd < 0) {
    char *text = g_strdup_printf("Could not create a temporary file: %s", error->message);
    upload_append_text(w->text_view, text);
    g_free(text);
    g_clear_error(&error);
    g_array_free(ids, TRUE);
    return;
  }
  close(fd);

  label_run_t *run = g_new0(label_run_t, 1);
  run->llog = w->llog;
  g_strlcpy(run->log_file_name, w->llog->log_file_name, sizeof(run->log_file_name));
  run->ids = ids;
  run->command = g_strdup(w->llog->label_command);
  run->mark_sent = w->llog->label_mark_sent;
  run->image_path = path;

  running = run;
  label_update_buttons(w);
  label_print_next(run);
}


static void on_confirmed(GObject *source, GAsyncResult *result, gpointer data) {
  GArray *ids = (GArray *)data;
  int button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);

  /*The window may have been closed, or another run started, while the question was open*/
  if (button == 1 && widgets != NULL && running == NULL) {
    label_start(widgets, ids);
  } else {
    g_array_free(ids, TRUE);
  }
}


static void on_button_print_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;
  label_widgets_t *w = (label_widgets_t *)data;
  llog_t *llog = w->llog;
  char from_date[UPLOAD_DATE_LEN];

  if (running != NULL) {
    return;
  }

  label_read_settings(w);
  llog_save_config_file();

  if (strlen(gtk_editable_get_text(GTK_EDITABLE(w->command_entry))) >= sizeof(llog->label_command)) {
    upload_append_text(w->text_view, "The print command is too long. Put it in a script, and call that.");
    return;
  }
  if (strstr(llog->label_command, "%f") == NULL) {
    upload_append_text(w->text_view, "The print command must contain %f, the image file of the label.");
    return;
  }
  if (llog->label_fields[0] == '\0' && llog->label_text[0] == '\0') {
    upload_append_text(w->text_view, "Choose at least one field to print.");
    return;
  }
  if (llog->log_db == NULL) {
    upload_append_text(w->text_view, "No log file is open.");
    return;
  }

  GArray *ids = g_array_new(FALSE, FALSE, sizeof(uint64_t));

  if (gtk_drop_down_get_selected(GTK_DROP_DOWN(w->what_dropdown)) == print_selected) {
    uint64_t id = main_window_get_selected_qso();

    if (id == 0) {
      upload_append_text(w->text_view, "Select a QSO in the main window.");
      g_array_free(ids, TRUE);
      return;
    }
    g_array_append_val(ids, id);
    label_start(w, ids);
    return;
  }

  if (!upload_parse_from_date(gtk_editable_get_text(GTK_EDITABLE(w->from_date_entry)), from_date, sizeof(from_date))) {
    upload_append_text(w->text_view, "From date must be YYYY-MM-DD, or empty for all QSOs.");
    g_array_free(ids, TRUE);
    return;
  }
  if (db_get_qsl_unsent(llog, from_date, ids) != llog_stat_ok) {
    upload_append_text(w->text_view, "Error reading the log.");
    g_array_free(ids, TRUE);
    return;
  }
  if (ids->len == 0) {
    upload_append_text(w->text_view, "Nothing to print: the QSL is sent for all of these QSOs.");
    g_array_free(ids, TRUE);
    return;
  }

  const char *buttons[] = { "Cancel", "Print", NULL };
  GtkAlertDialog *alert = gtk_alert_dialog_new("Print %u labels?", ids->len);
  gtk_alert_dialog_set_detail(alert, "One label for every QSO whose QSL is not sent yet.");
  gtk_alert_dialog_set_buttons(alert, buttons);
  gtk_alert_dialog_set_cancel_button(alert, 0);
  gtk_alert_dialog_set_default_button(alert, 1);
  gtk_alert_dialog_choose(alert, GTK_WINDOW(w->window), NULL, on_confirmed, ids);
  g_object_unref(alert);
}


static void on_save_png_response(GObject *source, GAsyncResult *result, gpointer data) {
  cairo_surface_t *surface = (cairo_surface_t *)data;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);

  /*NULL if the dialog was cancelled*/
  if (file != NULL) {
    char *path = g_file_get_path(file);
    char *text;

    if (path == NULL) {
      text = g_strdup("Could not save the label: not a local file.");
    } else {
      cairo_status_t status = cairo_surface_write_to_png(surface, path);
      text = status == CAIRO_STATUS_SUCCESS
             ? g_strdup_printf("Saved %s", path)
             : g_strdup_printf("Could not save %s: %s", path, cairo_status_to_string(status));
    }
    label_log(text);
    g_free(text);
    g_free(path);
    g_object_unref(file);
  }
  cairo_surface_destroy(surface);
}


/*Save the label in the preview, the same image the print command would get*/
static void on_button_save_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;
  label_widgets_t *w = (label_widgets_t *)data;

  if (w->surface == NULL) {
    return;
  }

  /*Calls like AB1CDE/P are not valid file names*/
  char *name = g_strdup_printf("qsl-%s.png", w->preview_call);
  g_strdelimit(name, "/\\", '-');

  GtkFileDialog *dialog = gtk_file_dialog_new();
  gtk_file_dialog_set_title(dialog, "Save label");
  gtk_file_dialog_set_initial_name(dialog, name);
  g_free(name);

  /*The preview may change while the dialog is open: keep this label*/
  gtk_file_dialog_save(dialog, GTK_WINDOW(w->window), NULL, on_save_png_response,
                       cairo_surface_reference(w->surface));
  g_object_unref(dialog);
}


/*The first click lets the current label finish, the second one kills the print command*/
static void on_button_stop_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;
  label_widgets_t *w = (label_widgets_t *)data;

  if (running == NULL) {
    return;
  }

  if (!running->stop) {
    running->stop = true;
    label_update_buttons(w);
    upload_append_text(w->text_view, "Stopping after this label...");
  } else if (running->process != NULL) {
    const char *pid = g_subprocess_get_identifier(running->process);

    if (pid != NULL) {
      kill(-(pid_t)g_ascii_strtoll(pid, NULL, 10), SIGTERM);
    }
  }
}


static void on_button_close_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;

  gtk_window_close(GTK_WINDOW(((label_widgets_t *)data)->window));
}


static void on_label_window_destroy(GtkWidget *widget, gpointer data) {
  (void)widget;
  label_widgets_t *w = (label_widgets_t *)data;

  /*The label being printed is finished, and recorded in the log*/
  if (running != NULL) {
    running->stop = true;
  }

  llog_save_config_file();

  widgets = NULL;
  g_clear_pointer(&w->surface, cairo_surface_destroy);
  g_free(w->field_checks);
  g_free(w);
}


static GtkWidget *label_size_spin(uint64_t value) {
  GtkWidget *spin = gtk_spin_button_new_with_range(LABEL_MIN_MM, LABEL_MAX_MM, 1);

  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), (double)value);
  return spin;
}


void on_label_window_activate(GtkWidget *widget, gpointer data) {
  (void)widget;

  if (widgets != NULL) {
    gtk_window_present(GTK_WINDOW(widgets->window));
    return;
  }

  label_widgets_t *w = g_new0(label_widgets_t, 1);
  llog_t *llog = (llog_t *)data;
  w->llog = llog;

  w->window = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(w->window), "Print QSL labels");
  gtk_window_set_default_size(GTK_WINDOW(w->window), 860, 800);

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  gtk_widget_set_margin_start(box, 10);
  gtk_widget_set_margin_end(box, 10);
  gtk_widget_set_margin_top(box, 10);
  gtk_widget_set_margin_bottom(box, 10);
  gtk_window_set_child(GTK_WINDOW(w->window), box);

  /*Fields*/
  GtkWidget *frame = gtk_frame_new("Fields on the label");
  GtkWidget *field_grid = gtk_grid_new();
  gtk_grid_set_column_homogeneous(GTK_GRID(field_grid), TRUE);
  gtk_frame_set_child(GTK_FRAME(frame), field_grid);
  gtk_box_append(GTK_BOX(box), frame);

  w->field_checks = g_new0(GtkWidget *, label_field_count);
  int field_rows = (int)(label_field_count + FIELD_COLUMNS - 1) / FIELD_COLUMNS;
  for (int i = 0; i < (int)label_field_count; i++) {
    w->field_checks[i] = gtk_check_button_new_with_label(label_fields[i].title);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->field_checks[i]),
                                label_field_enabled(llog->label_fields, label_fields[i].key));
    gtk_grid_attach(GTK_GRID(field_grid), w->field_checks[i], i / field_rows, i % field_rows, 1, 1);
  }

  /*Settings*/
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
  gtk_box_append(GTK_BOX(box), grid);

  w->text_entry = upload_add_row(grid, 0, "Text:", gtk_entry_new());
  gtk_entry_set_placeholder_text(GTK_ENTRY(w->text_entry), "Optional last line, e.g. TNX QSO, 73!");
  gtk_editable_set_text(GTK_EDITABLE(w->text_entry), llog->label_text);

  GtkWidget *size_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  w->width_spin = label_size_spin(llog->label_width_mm);
  w->height_spin = label_size_spin(llog->label_height_mm);
  gtk_box_append(GTK_BOX(size_box), w->width_spin);
  gtk_box_append(GTK_BOX(size_box), gtk_label_new("×"));
  gtk_box_append(GTK_BOX(size_box), w->height_spin);
  gtk_box_append(GTK_BOX(size_box), gtk_label_new("mm (width × height, the B21S prints at most 48 mm wide)"));
  upload_add_row(grid, 1, "Label size:", size_box);

  w->command_entry = upload_add_row(grid, 2, "Print command:", gtk_entry_new());
  gtk_editable_set_text(GTK_EDITABLE(w->command_entry), llog->label_command);
  gtk_widget_set_tooltip_text(w->command_entry, "Run by the shell once per label. %f is the image file of the label.");

  GtkWidget *what_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  w->what_dropdown = gtk_drop_down_new_from_strings(
      (const char *[]){ "Selected QSO", "All QSOs with QSL not sent", NULL });
  w->from_date_entry = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(w->from_date_entry), "From YYYY-MM-DD, empty: all");
  gtk_widget_set_hexpand(w->from_date_entry, TRUE);
  gtk_box_append(GTK_BOX(what_box), w->what_dropdown);
  gtk_box_append(GTK_BOX(what_box), w->from_date_entry);
  upload_add_row(grid, 3, "Print:", what_box);

  w->mark_sent_check = gtk_check_button_new_with_label("Mark the QSO as QSL sent when its label is printed");
  gtk_check_button_set_active(GTK_CHECK_BUTTON(w->mark_sent_check), llog->label_mark_sent);
  gtk_grid_attach(GTK_GRID(grid), w->mark_sent_check, 1, 4, 1, 1);

  /*Preview*/
  w->preview_label = gtk_label_new(NULL);
  gtk_box_append(GTK_BOX(box), w->preview_label);

  GtkWidget *preview_scrolled = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(preview_scrolled, TRUE);
  gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(preview_scrolled), 160);
  gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(preview_scrolled), 400);
  w->preview = gtk_drawing_area_new();
  gtk_widget_set_halign(w->preview, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(w->preview, GTK_ALIGN_CENTER);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(w->preview), on_preview_draw, w, NULL);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(preview_scrolled), w->preview);

  GtkWidget *preview_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_box_append(GTK_BOX(preview_box), preview_scrolled);
  gtk_box_append(GTK_BOX(box), preview_box);

  /*Output of the print command*/
  GtkWidget *scrolled = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scrolled, TRUE);
  w->text_view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(w->text_view), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(w->text_view), TRUE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w->text_view), GTK_WRAP_WORD_CHAR);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), w->text_view);
  gtk_box_append(GTK_BOX(preview_box), scrolled);

  GtkWidget *button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_box_append(GTK_BOX(box), button_box);

  w->button_print = gtk_button_new_with_label("Print");
  w->button_stop = gtk_button_new_with_label("Stop");
  w->button_save = gtk_button_new_with_label("Save PNG");
  GtkWidget *button_close = gtk_button_new_with_label("Close");
  gtk_box_append(GTK_BOX(button_box), w->button_print);
  gtk_box_append(GTK_BOX(button_box), w->button_stop);
  gtk_box_append(GTK_BOX(button_box), w->button_save);
  gtk_box_append(GTK_BOX(button_box), button_close);

  /*Connected last, so filling in the widgets does not overwrite the settings*/
  for (unsigned i = 0; i < label_field_count; i++) {
    g_signal_connect_swapped(w->field_checks[i], "toggled", G_CALLBACK(on_setting_changed), w);
  }
  g_signal_connect_swapped(w->text_entry, "changed", G_CALLBACK(on_setting_changed), w);
  g_signal_connect_swapped(w->width_spin, "value-changed", G_CALLBACK(on_setting_changed), w);
  g_signal_connect_swapped(w->height_spin, "value-changed", G_CALLBACK(on_setting_changed), w);
  g_signal_connect_swapped(w->command_entry, "changed", G_CALLBACK(on_setting_changed), w);
  g_signal_connect_swapped(w->mark_sent_check, "toggled", G_CALLBACK(on_setting_changed), w);
  g_signal_connect_swapped(w->what_dropdown, "notify::selected", G_CALLBACK(on_what_changed), w);
  g_signal_connect(w->button_print, "clicked", G_CALLBACK(on_button_print_clicked), w);
  g_signal_connect(w->button_stop, "clicked", G_CALLBACK(on_button_stop_clicked), w);
  g_signal_connect(w->button_save, "clicked", G_CALLBACK(on_button_save_clicked), w);
  g_signal_connect(button_close, "clicked", G_CALLBACK(on_button_close_clicked), w);
  g_signal_connect(w->window, "destroy", G_CALLBACK(on_label_window_destroy), w);

  widgets = w;
  on_what_changed(w);
  label_update_buttons(w);   /*A run of a closed window may still be finishing*/
  label_update_preview(w);

  gtk_window_present(GTK_WINDOW(w->window));
}
