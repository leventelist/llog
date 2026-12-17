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
 *
 */

#ifndef DB_SQLITE_H
#define DB_SQLITE_H

#include "llog.h"
#include <stdint.h>
#include <glib.h>


typedef enum {
  db_qsl_received,
  db_qsl_sent
} db_qsl_t;

/*functions*/
int db_sqlite_init(llog_t *llog);
int db_close(llog_t *llog);
int db_set_log_entry(llog_t *log, log_entry_t *entry);
int db_merge_wal_file(llog_t *llog);
int db_check_dup_qso(llog_t *log, log_entry_t *entry);
int db_get_max_nr(llog_t *llog, log_entry_t *entry, double qrg_mhz);
int db_get_log_entry_by_id(llog_t *llog, log_entry_t *entry);
int db_update_log_entry(llog_t *llog, log_entry_t *entry);
int db_set_qsl(llog_t *llog, uint64_t log_id, db_qsl_t which, bool value);
int db_get_qsl_unsent(llog_t *llog, const char *from_date, GArray *ids);
int db_get_station_entry(llog_t *log, station_entry_t *station);
int db_set_station_entry(llog_t *llog, station_entry_t *station);
int db_get_station_use_count(llog_t *llog, uint64_t station_id, uint64_t *count);
int db_delete_station_entry(llog_t *llog, uint64_t station_id);
int db_get_mode_entry(llog_t *log, mode_entry_t *mode, uint64_t *id);
int db_get_log_entries(llog_t *log, log_entry_t *entry);
int db_get_log_entry_with_station(llog_t *llog, log_entry_t *entry, station_entry_t *station);
int db_create_from_schema(llog_t *llog, const char *schema_file);
int db_get_sota_entry(llog_t *llog, spw_entry_t *summit, position_t *pos);
int db_get_wwff_entry(llog_t *llog, spw_entry_t *area, position_t *pos);
int db_get_pota_entry(llog_t *llog, spw_entry_t *park, position_t *pos);
bool db_is_uploaded(llog_t *llog, uint64_t log_id, const char *service);
int db_get_super_mode(llog_t *llog, const char *mode, char *super_mode, size_t len);
int db_set_uploaded(llog_t *llog, uint64_t log_id, const char *service, const char *remote_id);

#endif
