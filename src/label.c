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

/* QSL labels: which QSO data goes on a label, and drawing it as a black and white image. */

#include <gtk/gtk.h>
#include <inttypes.h>
#include <string.h>

#include "label.h"
#include "db_sqlite.h"
#include "band.h"

#define LABEL_MARGIN_PX 12
#define LABEL_MIN_FONT_PX 14    /*Smaller text is not readable at 203 dpi*/
#define LABEL_LONG_VALUE 24     /*Longer values may be broken into lines*/

enum {
  label_call = 0,
  label_date,
  label_utc,
  label_qrg,
  label_band,
  label_mode,
  label_txrst,
  label_rxrst,
  label_power,
  label_txnr,
  label_rxnr,
  label_txextra,
  label_rxextra,
  label_name,
  label_qth,
  label_qra,
  label_sota,
  label_s2s,
  label_pota,
  label_p2p,
  label_wwff,
  label_w2w,
  label_comment,
  label_my_call,
  label_my_operator,
  label_my_qth,
  label_my_qra,
  label_my_asl,
  label_my_rig,
  label_my_ant,
  LABEL_FIELDS
};

/*In the order they are printed. The keys joined with commas must fit in LABEL_STR_LEN.*/
const label_field_t label_fields[] = {
  [label_call]        = { "call",    "Call",            "To" },
  [label_date]        = { "date",    "Date",            "Date" },
  [label_utc]         = { "utc",     "UTC",             "UTC" },
  [label_qrg]         = { "qrg",     "QRG",             "MHz" },
  [label_band]        = { "band",    "Band",            "Band" },
  [label_mode]        = { "mode",    "Mode",            "Mode" },
  [label_txrst]       = { "txrst",   "TX RST",          "RST" },
  [label_rxrst]       = { "rxrst",   "RX RST",          "RST rcvd" },
  [label_power]       = { "power",   "Power",           "Pwr" },
  [label_txnr]        = { "txnr",    "TX NR",           "NR" },
  [label_rxnr]        = { "rxnr",    "RX NR",           "NR rcvd" },
  [label_txextra]     = { "txextra", "TX Extra",        "Exch" },
  [label_rxextra]     = { "rxextra", "RX Extra",        "Exch rcvd" },
  [label_name]        = { "name",    "Name",            "Name" },
  [label_qth]         = { "qth",     "QTH",             "QTH" },
  [label_qra]         = { "qra",     "QRA",             "QRA" },
  [label_sota]        = { "sota",    "Summit ref",      "SOTA" },
  [label_s2s]         = { "s2s",     "S2S ref",         "S2S" },
  [label_pota]        = { "pota",    "Park ref",        "POTA" },
  [label_p2p]         = { "p2p",     "P2P ref",         "P2P" },
  [label_wwff]        = { "wwff",    "WWFF ref",        "WWFF" },
  [label_w2w]         = { "w2w",     "W2W ref",         "W2W" },
  [label_comment]     = { "comment", "Comment",         "Note" },
  [label_my_call]     = { "mycall",  "My call",         "From" },
  [label_my_operator] = { "myop",    "My operator",     "Op" },
  [label_my_qth]      = { "myqth",   "My QTH",          "My QTH" },
  [label_my_qra]      = { "myqra",   "My QRA",          "My QRA" },
  [label_my_asl]      = { "myasl",   "My ASL",          "ASL" },
  [label_my_rig]      = { "myrig",   "My rig",          "Rig" },
  [label_my_ant]      = { "myant",   "My antenna",      "Ant" }
};

G_STATIC_ASSERT(G_N_ELEMENTS(label_fields) == LABEL_FIELDS);

const unsigned label_field_count = LABEL_FIELDS;


/*enabled is a comma separated list of field keys*/
bool label_field_enabled(const char *enabled, const char *key) {
  char **keys = g_strsplit(enabled, ",", -1);
  bool found = false;

  for (char **k = keys; *k != NULL && !found; k++) {
    found = strcmp(g_strstrip(*k), key) == 0;
  }
  g_strfreev(keys);
  return found;
}


/*Read a QSO and its station. The station is left empty if it no longer exists.*/
int label_load_qso(llog_t *llog, uint64_t log_id, log_entry_t *entry, station_entry_t *station) {
  int ret;

  memset(entry, 0, sizeof(*entry));
  memset(station, 0, sizeof(*station));

  entry->id = log_id;
  ret = db_get_log_entry_by_id(llog, entry);
  if (ret != llog_stat_ok || entry->station_id == 0) {
    return ret;
  }

  /*The second call finds no more rows, and finalizes the statement*/
  station->id = entry->station_id;
  station->data_stat = db_data_init;
  do {
    ret = db_get_station_entry(llog, station);
  } while (ret == llog_stat_ok && station->data_stat == db_data_valid);

  return ret;
}


/*The value of a field, empty if the QSO has none. Free with g_free().*/
static char *label_field_value(unsigned field, const log_entry_t *e, const station_entry_t *s) {
  const char *text = "";

  switch (field) {
  case label_qrg: {
    char buff[G_ASCII_DTOSTR_BUF_SIZE];

    return g_strdup(e->qrg > 0 ? g_ascii_formatd(buff, sizeof(buff), "%.3f", e->qrg) : "");
  }
  case label_txnr:        return e->txnr > 0 ? g_strdup_printf("%04" PRIu64, e->txnr) : g_strdup("");
  case label_rxnr:        return e->rxnr > 0 ? g_strdup_printf("%04" PRIu64, e->rxnr) : g_strdup("");
  case label_band:
    text = band_find(e->qrg);
    text = strcmp(text, "Unknown") == 0 ? "" : text;
    break;
  case label_call:        text = e->call; break;
  case label_date:        text = e->date; break;
  case label_utc:         text = e->utc; break;
  case label_mode:        text = e->mode.name; break;
  case label_txrst:       text = e->txrst; break;
  case label_rxrst:       text = e->rxrst; break;
  case label_power:       text = e->power; break;
  case label_txextra:     text = e->txextra; break;
  case label_rxextra:     text = e->rxextra; break;
  case label_name:        text = e->name; break;
  case label_qth:         text = e->qth; break;
  case label_qra:         text = e->qra; break;
  case label_sota:        text = e->sota_ref; break;
  case label_s2s:         text = e->s2s_ref; break;
  case label_pota:        text = e->pota_ref; break;
  case label_p2p:         text = e->p2p_ref; break;
  case label_wwff:        text = e->wwff_ref; break;
  case label_w2w:         text = e->w2w_ref; break;
  case label_comment:     text = e->comment; break;
  case label_my_call:     text = s->call; break;
  case label_my_operator: text = s->operator_name[0] != '\0' ? s->operator_name : s->operator_call; break;
  case label_my_qth:      text = s->QTH; break;
  case label_my_qra:      text = s->QRA; break;
  case label_my_asl:      text = s->ASL; break;
  case label_my_rig:      text = s->rig; break;
  case label_my_ant:      text = s->ant; break;
  default: break;
  }

  /*Pango rejects the whole label if any text is not valid UTF-8*/
  return g_strstrip(g_utf8_make_valid(text, -1));
}


/*The label's text: the call in large letters, then the other fields one after another*/
static char *label_markup(const llog_t *llog, const log_entry_t *entry, const station_entry_t *station) {
  GString *markup = g_string_new(NULL);
  bool need_space = false;

  for (unsigned i = 0; i < LABEL_FIELDS; i++) {
    if (!label_field_enabled(llog->label_fields, label_fields[i].key)) {
      continue;
    }

    char *value = label_field_value(i, entry, station);
    if (value[0] != '\0') {
      char *caption = g_markup_escape_text(label_fields[i].caption, -1);
      char *text = g_markup_escape_text(value, -1);

      if (i == label_call) {
        g_string_append_printf(markup, "<span allow_breaks=\"false\">%s <span size=\"160%%\"><b>%s</b></span></span>\n",
                               caption, text);
      } else {
        /*The caption and a short value stay together on a line*/
        g_string_append_printf(markup, "%s<span allow_breaks=\"%s\">%s <b>%s</b></span>",
                               need_space ? "   " : "",
                               g_utf8_strlen(value, -1) > LABEL_LONG_VALUE ? "true" : "false",
                               caption, text);
        need_space = true;
      }
      g_free(caption);
      g_free(text);
    }
    g_free(value);
  }

  if (llog->label_text[0] != '\0') {
    char *valid = g_utf8_make_valid(llog->label_text, -1);
    char *text = g_markup_escape_text(valid, -1);

    g_string_append_printf(markup, "%s%s", need_space ? "\n" : "", text);
    g_free(text);
    g_free(valid);
  }

  /*The call may be the only field*/
  if (markup->len > 0 && markup->str[markup->len - 1] == '\n') {
    g_string_truncate(markup, markup->len - 1);
  }
  return g_string_free(markup, FALSE);
}


/*Lay out the text in the given font size. Returns true if it fits in the area.*/
static bool label_layout(PangoLayout *layout, int font_px, int width, int height) {
  PangoFontDescription *font = pango_font_description_from_string("Sans");
  int text_width, text_height;

  pango_font_description_set_absolute_size(font, font_px * PANGO_SCALE);
  pango_layout_set_font_description(layout, font);
  pango_font_description_free(font);

  pango_layout_get_pixel_size(layout, &text_width, &text_height);
  return text_width <= width && text_height <= height;
}


/* Draw the label of a QSO, in the largest font that fits. *fits is false if the text does not
 * fit even in the smallest one, and is cut off. Free the surface with cairo_surface_destroy().
 */
cairo_surface_t *label_render(const llog_t *llog, const log_entry_t *entry,
                              const station_entry_t *station, bool *fits) {
  int width = (int)CLAMP(llog->label_width_mm, LABEL_MIN_MM, LABEL_MAX_MM) * LABEL_PX_PER_MM;
  int height = (int)CLAMP(llog->label_height_mm, LABEL_MIN_MM, LABEL_MAX_MM) * LABEL_PX_PER_MM;
  int area_width = width - 2 * LABEL_MARGIN_PX;
  int area_height = height - 2 * LABEL_MARGIN_PX;
  int text_height;

  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
  cairo_t *cr = cairo_create(surface);

  cairo_set_source_rgb(cr, 1, 1, 1);
  cairo_paint(cr);
  cairo_set_source_rgb(cr, 0, 0, 0);

  PangoLayout *layout = pango_cairo_create_layout(cr);
  char *markup = label_markup(llog, entry, station);

  pango_layout_set_width(layout, area_width * PANGO_SCALE);
  pango_layout_set_wrap(layout, PANGO_WRAP_WORD);
  pango_layout_set_markup(layout, markup, -1);
  g_free(markup);

  *fits = false;
  for (int font_px = MAX(area_height / 4, LABEL_MIN_FONT_PX); font_px >= LABEL_MIN_FONT_PX && !*fits; font_px--) {
    *fits = label_layout(layout, font_px, area_width, area_height);
  }
  if (!*fits) {
    /*Break words too: a single long word may be the only problem*/
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    *fits = label_layout(layout, LABEL_MIN_FONT_PX, area_width, area_height);
  }

  pango_layout_get_pixel_size(layout, NULL, &text_height);
  cairo_move_to(cr, LABEL_MARGIN_PX, LABEL_MARGIN_PX + MAX(area_height - text_height, 0) / 2);
  pango_cairo_show_layout(cr, layout);
  g_object_unref(layout);
  cairo_destroy(cr);

  /*The printer has no grey. Left to niimprint, grey pixels would be dithered.*/
  cairo_surface_flush(surface);
  unsigned char *data = cairo_image_surface_get_data(surface);
  int stride = cairo_image_surface_get_stride(surface);
  for (int y = 0; y < height; y++) {
    uint32_t *row = (uint32_t *)(void *)(data + y * stride);
    for (int x = 0; x < width; x++) {
      row[x] = ((row[x] >> 8) & 0xff) < 128 ? 0xff000000 : 0xffffffff;
    }
  }
  cairo_surface_mark_dirty(surface);

  return surface;
}
