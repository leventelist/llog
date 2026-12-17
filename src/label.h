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

#ifndef LABEL_H
#define LABEL_H

#include <cairo.h>
#include <stdbool.h>
#include <stdint.h>
#include "llog.h"

#define LABEL_PX_PER_MM 8     /*203 dpi*/
#define LABEL_MIN_MM 10
#define LABEL_MAX_MM 200

typedef struct {
  const char *key;            /*Name in the label_fields config option*/
  const char *title;          /*Shown in the label window*/
  const char *caption;        /*Printed in front of the value*/
} label_field_t;

extern const label_field_t label_fields[];
extern const unsigned label_field_count;

bool label_field_enabled(const char *enabled, const char *key);
int label_load_qso(llog_t *llog, uint64_t log_id, log_entry_t *entry, station_entry_t *station);
cairo_surface_t *label_render(const llog_t *llog, const log_entry_t *entry,
                              const station_entry_t *station, bool *fits);

#endif
