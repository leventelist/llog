/*	This is llog, a minimalist HAM logging software.
 *	Copyright (C) 2013-2025  Levente Kovacs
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

#include <gtk/gtk.h>
#include "llog.h"
#include "position.h"
#include "main_window.h"
#include "xml_client.h"

#define PORT_LEN 16


/*Forward declarations for the callbacks*/
static void on_button_ok_clicked(GtkWidget *widget, gpointer data);
static void on_button_cancel_clicked(GtkWidget *widget, gpointer data);
static void on_preferences_window_destroy(GtkWidget *widget, gpointer data);

typedef struct {
  GtkWidget *window;
  GtkWidget *box;
  GtkWidget *notebook;
  GtkWidget *gpsd_host_entry;
  GtkWidget *gpsd_port_entry;
  GtkWidget *xml_rpc_host_entry;
  GtkWidget *xml_rpc_port_entry;
  GtkWidget *button_box;
  GtkWidget *button_ok;
  GtkWidget *button_cancel;
  GtkWidget *band_nr_check;
  GtkWidget *wsjtx_enabled_check;
  GtkWidget *wsjtx_addr_entry;
  GtkWidget *wsjtx_port_entry;
  GtkWidget *wsjtx_auto_log_check;
  GtkWidget *flrig_enabled_check;
  GtkWidget *flrig_host_entry;
  GtkWidget *flrig_port_entry;
  llog_t *llog;
} app_widgets_t;

static app_widgets_t *preferences_widgets = NULL;

/*Appends a tab to the notebook, and returns the grid to put the settings in*/
static GtkWidget *preferences_add_tab(GtkWidget *notebook, const char *title) {
  GtkWidget *grid = gtk_grid_new();

  gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
  gtk_widget_set_margin_start(grid, 10);
  gtk_widget_set_margin_end(grid, 10);
  gtk_widget_set_margin_top(grid, 10);
  gtk_widget_set_margin_bottom(grid, 10);

  gtk_notebook_append_page(GTK_NOTEBOOK(notebook), grid, gtk_label_new(title));
  return grid;
}


static void preferences_add_row(GtkWidget *grid, int row, const char *text, GtkWidget *widget) {
  GtkWidget *label = gtk_label_new(text);

  gtk_label_set_xalign(GTK_LABEL(label), 0);
  gtk_grid_attach(GTK_GRID(grid), label, 0, row, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), widget, 1, row, 1, 1);
}


static GtkWidget *preferences_add_entry(GtkWidget *grid, int row, const char *text, const char *value) {
  GtkWidget *entry = gtk_entry_new();

  gtk_editable_set_text(GTK_EDITABLE(entry), value);
  gtk_widget_set_hexpand(entry, TRUE);
  preferences_add_row(grid, row, text, entry);
  return entry;
}


static GtkWidget *preferences_add_port(GtkWidget *grid, int row, const char *text, uint64_t value) {
  char port[PORT_LEN];

  snprintf(port, PORT_LEN, "%lu", value);
  return preferences_add_entry(grid, row, text, port);
}


static GtkWidget *preferences_add_check(GtkWidget *grid, int row, const char *text, bool value) {
  GtkWidget *check = gtk_check_button_new();

  gtk_check_button_set_active(GTK_CHECK_BUTTON(check), value);
  preferences_add_row(grid, row, text, check);
  return check;
}


void on_preferences_window_activate(GtkWidget *widget, gpointer data) {
  (void)widget;

  if (preferences_widgets != NULL) {
    gtk_window_present(GTK_WINDOW(preferences_widgets->window));
    return;
  }

  preferences_widgets = g_malloc(sizeof(app_widgets_t));

  preferences_widgets->llog = (llog_t *)data;


  preferences_widgets->window = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(preferences_widgets->window), "Preferences");
  gtk_window_set_default_size(GTK_WINDOW(preferences_widgets->window), 400, 300);
  g_signal_connect(preferences_widgets->window, "destroy", G_CALLBACK(on_preferences_window_destroy), preferences_widgets);


  preferences_widgets->box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 15);
  gtk_window_set_child(GTK_WINDOW(preferences_widgets->window), preferences_widgets->box);

  const llog_t *llog = preferences_widgets->llog;
  GtkWidget *grid;

  preferences_widgets->notebook = gtk_notebook_new();
  gtk_widget_set_vexpand(preferences_widgets->notebook, TRUE);
  gtk_box_append(GTK_BOX(preferences_widgets->box), preferences_widgets->notebook);

  grid = preferences_add_tab(preferences_widgets->notebook, "General");
  preferences_widgets->band_nr_check = preferences_add_check(grid, 0, "Band serial number:", llog->band_nr);

  grid = preferences_add_tab(preferences_widgets->notebook, "GPSD");
  preferences_widgets->gpsd_host_entry = preferences_add_entry(grid, 0, "GPSD Host:", llog->gpsd_host);
  preferences_widgets->gpsd_port_entry = preferences_add_port(grid, 1, "GPSD Port:", llog->gpsd_port);

  grid = preferences_add_tab(preferences_widgets->notebook, "FLDIGI/FLRIG");
  preferences_widgets->xml_rpc_host_entry = preferences_add_entry(grid, 0, "FLDIGI XML-RPC Host:", llog->xmlrpc_host);
  preferences_widgets->xml_rpc_port_entry = preferences_add_port(grid, 1, "FLDIGI XML-RPC Port:", llog->xmlrpc_port);
  preferences_widgets->flrig_enabled_check = preferences_add_check(grid, 2, "FLRIG connection:", llog->flrig_enabled);
  preferences_widgets->flrig_host_entry = preferences_add_entry(grid, 3, "FLRIG Host:", llog->flrig_host);
  preferences_widgets->flrig_port_entry = preferences_add_port(grid, 4, "FLRIG Port:", llog->flrig_port);

  grid = preferences_add_tab(preferences_widgets->notebook, "WSJT-X");
  preferences_widgets->wsjtx_enabled_check = preferences_add_check(grid, 0, "WSJT-X listener:", llog->wsjtx_enabled);
  preferences_widgets->wsjtx_addr_entry = preferences_add_entry(grid, 1, "WSJT-X UDP Address:", llog->wsjtx_addr);
  preferences_widgets->wsjtx_port_entry = preferences_add_port(grid, 2, "WSJT-X UDP Port:", llog->wsjtx_port);
  preferences_widgets->wsjtx_auto_log_check = preferences_add_check(grid, 3, "WSJT-X auto log:", llog->wsjtx_auto_log);

  preferences_widgets->button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_box_append(GTK_BOX(preferences_widgets->box), preferences_widgets->button_box);

  preferences_widgets->button_ok = gtk_button_new_with_label("OK");
  gtk_box_append(GTK_BOX(preferences_widgets->button_box), preferences_widgets->button_ok);

  preferences_widgets->button_cancel = gtk_button_new_with_label("Cancel");
  gtk_box_append(GTK_BOX(preferences_widgets->button_box), preferences_widgets->button_cancel);
  g_signal_connect(preferences_widgets->button_ok, "clicked", G_CALLBACK(on_button_ok_clicked), preferences_widgets);
  g_signal_connect(preferences_widgets->button_cancel, "clicked", G_CALLBACK(on_button_cancel_clicked), preferences_widgets);
  gtk_window_present(GTK_WINDOW(preferences_widgets->window));
}

static void on_button_ok_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;

  app_widgets_t *widgets = (app_widgets_t *)data;
  char *endptr;
  unsigned long val;

  const gchar *host = gtk_editable_get_text(GTK_EDITABLE(widgets->gpsd_host_entry));
  const gchar *port = gtk_editable_get_text(GTK_EDITABLE(widgets->gpsd_port_entry));

  g_strlcpy(widgets->llog->gpsd_host, host, sizeof(widgets->llog->gpsd_host));
  val = strtoul(gtk_editable_get_text(GTK_EDITABLE(widgets->gpsd_port_entry)), &endptr, 10);
  if (endptr != port && *endptr == '\0' && val <= 65535) {
    widgets->llog->gpsd_port = val;
  }

  host = gtk_editable_get_text(GTK_EDITABLE(widgets->xml_rpc_host_entry));
  port = gtk_editable_get_text(GTK_EDITABLE(widgets->xml_rpc_port_entry));

  g_strlcpy(widgets->llog->xmlrpc_host, host, sizeof(widgets->llog->xmlrpc_host));
  val = strtoul(gtk_editable_get_text(GTK_EDITABLE(widgets->xml_rpc_port_entry)), &endptr, 10);
  if (endptr != port && *endptr == '\0' && val <= 65535) {
    widgets->llog->xmlrpc_port = val;
  }

  widgets->llog->band_nr = gtk_check_button_get_active(GTK_CHECK_BUTTON(widgets->band_nr_check));

  host = gtk_editable_get_text(GTK_EDITABLE(widgets->wsjtx_addr_entry));
  port = gtk_editable_get_text(GTK_EDITABLE(widgets->wsjtx_port_entry));

  g_strlcpy(widgets->llog->wsjtx_addr, host, sizeof(widgets->llog->wsjtx_addr));
  val = strtoul(port, &endptr, 10);
  if (endptr != port && *endptr == '\0' && val <= 65535) {
    widgets->llog->wsjtx_port = val;
  }
  widgets->llog->wsjtx_enabled = gtk_check_button_get_active(GTK_CHECK_BUTTON(widgets->wsjtx_enabled_check));
  widgets->llog->wsjtx_auto_log = gtk_check_button_get_active(GTK_CHECK_BUTTON(widgets->wsjtx_auto_log_check));

  host = gtk_editable_get_text(GTK_EDITABLE(widgets->flrig_host_entry));
  port = gtk_editable_get_text(GTK_EDITABLE(widgets->flrig_port_entry));

  g_strlcpy(widgets->llog->flrig_host, host, sizeof(widgets->llog->flrig_host));
  val = strtoul(port, &endptr, 10);
  if (endptr != port && *endptr == '\0' && val <= 65535) {
    widgets->llog->flrig_port = val;
  }
  widgets->llog->flrig_enabled = gtk_check_button_get_active(GTK_CHECK_BUTTON(widgets->flrig_enabled_check));

  llog_save_config_file();
  main_window_update_txnr();

  position_init(widgets->llog->gpsd_host, widgets->llog->gpsd_port, main_window_update_position_labels);
  main_window_clear_position_labels();

  xml_client_shutdown();
  xml_client_init(widgets->llog->xmlrpc_host, widgets->llog->xmlrpc_port);

  llog_wsjtx_init();
  llog_flrig_init();

  on_button_cancel_clicked(widget, data); // Close the window
}


static void on_button_cancel_clicked(GtkWidget *widget, gpointer data) {
  (void)widget;

  gtk_window_close(GTK_WINDOW(((app_widgets_t *)data)->window));
}

static void on_preferences_window_destroy(GtkWidget *widget, gpointer data) {
  (void)widget;

  g_free(data);
  preferences_widgets = NULL;  // clear the guard
}
