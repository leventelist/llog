/*	This is llog, a minimalist HAM logging software.
 *	Copyright (C) 2013-2024  Levente Kovacs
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

#ifndef LLOG_H
#define LLOG_H

#define VERSION "v2.6.0"
#define PROGRAM_NAME "llog"
#include <stdint.h>
#include <sys/time.h>
#include <time.h>
#include <sqlite3.h>
#include <stdbool.h>

#include "conf.h"

#define DATABASE_TIMEOUT 1000

#define FILE_LEN 1024
#define QTH_LEN 100
#define QRA_LEN 20
#define QRG_LEN 20
#define MODE_LEN 20
#define RIG_LEN 50
#define ANT_LEN 20
#define RST_LEN 20
#define CALL_LEN 40
#define NAME_LEN 100
#define COMMENT_LEN 2048
#define ASL_LEN 20
#define PWR_LEN 20
#define X_LEN 2048
#define STATION_LEN 256
#define API_KEY_LEN 256
#define LOGBOOK_ID_LEN 64
#define LABEL_STR_LEN VALUESIZE  /*The longest value the config file can hold*/



typedef enum {
  llog_stat_ok = 0,
  llog_stat_err,
  llog_stat_file_err,
  llog_cmd_line_err,
  llog_no_data,
  llog_stat_dup,
  llog_stat_mem_err
} llog_error_t;

enum llog_entry_pos {
  llog_entry_call = 0,
  llog_entry_date,
  llog_entry_utc,
  llog_entry_rxrst,
  llog_entry_txrst,
  llog_entry_qth,
  llog_entry_name,
  llog_entry_qra,
  llog_entry_qrg,
  llog_entry_mode,
  llog_entry_power,
  llog_entry_rxnr,
  llog_entry_txnr,
  llog_entry_rxextra,
  llog_entry_txextra,
  llog_entry_comment,
  llog_entry_spw_ref,
  llog_entry_spw2spw_ref,
  llog_entry_station_id
};

enum llog_programme_id {
  llog_sota = 0,
  llog_pota,
  llog_wwff
};

#define SPW_REF_LEN 256
#define SPW_NAME_LEN 256
#define MAX_ENTITY_LEN 256
#define WWFF_PROGRAM_LEN 64
#define DXCC_LEN 16
#define CONTINENT_LEN 16
#define COUNTRY_LEN 128
#define STATUS_LEN 32
#define DATE_LEN 128

typedef struct {
    double lat;
    double lon;
    double alt;
    double speed;
    double climb;
    double track;
    int fix;
} position_t;

enum db_data_state {
  db_data_init,
  db_data_valid,
  db_data_last,
  db_data_err
};

typedef struct {
  uint64_t id;
  /*Common fields*/
  char ref[SPW_REF_LEN];
  char name[SPW_REF_LEN];
  position_t position; // Not all member makes sense for a summit. Only lat/lon/alt are used.
  char valid_from[DATE_LEN]; /*In SOTA and WWFF*/
  char valid_to[DATE_LEN];
  char grid[QRA_LEN]; /*POTA and WWFF*/
  /*SOTA specific*/
  int points;
  int bonus_points;
  /*POTA specific*/
  uint8_t is_active;
  uint32_t entity_id;
  char location[MAX_ENTITY_LEN];

  /*WWFF*/
  char wwff_program[WWFF_PROGRAM_LEN];
  char dxcc[DXCC_LEN];
  char continent[CONTINENT_LEN];
  char country[COUNTRY_LEN];
  char status[STATUS_LEN];

  /*SQLite*/
  enum db_data_state data_stat;
  sqlite3_stmt *sq3_stmt;
} spw_entry_t;



/*Main data storage*/
typedef struct {
  char log_file_name[FILE_LEN];       /*SQLite database file name*/
  char aux_db_path[FILE_LEN];
  char export_file_name[FILE_LEN];
  char xmlrpc_host[FILE_LEN];
  uint64_t xmlrpc_port;
  bool wsjtx_enabled;                  /*Listen for WSJT-X UDP messages*/
  char wsjtx_addr[FILE_LEN];           /*Address to listen on, may be a multicast group*/
  uint64_t wsjtx_port;
  bool wsjtx_auto_log;                 /*Log QSOs from WSJT-X without pressing Log*/
  bool flrig_enabled;                  /*Follow the rig through flrig*/
  char flrig_host[FILE_LEN];
  uint64_t flrig_port;
  uint64_t station_id;
  sqlite3 *log_db;
  sqlite3 *aux_db;
  uint32_t stat;
  config_attribute_t *ca;
  char gpsd_host[FILE_LEN];
  uint64_t gpsd_port;
  bool band_nr;
  bool force_generate_aux_db;
  char programme_label[64];
  uint8_t programme_id;
  char wrl_api_key[API_KEY_LEN];      /*World Radio League API key*/
  char wrl_logbook_id[LOGBOOK_ID_LEN]; /*Optional WRL logbook ID, empty for the default logbook*/
  char wrl_default_logbook_id[LOGBOOK_ID_LEN]; /*Default logbook the last key check found*/
  char tqsl_path[FILE_LEN];            /*TQSL executable used for LoTW uploads*/
  char tqsl_station_location[STATION_LEN]; /*TQSL station location to sign with*/
  char eqsl_user[CALL_LEN];             /*eQSL.cc user name*/
  char eqsl_password[API_KEY_LEN];      /*eQSL.cc password*/
  char eqsl_qth_nickname[STATION_LEN];  /*Optional eQSL.cc QTH nickname*/
  char label_command[LABEL_STR_LEN];    /*Shell command that prints a QSL label, %f is the image*/
  char label_fields[LABEL_STR_LEN];     /*Fields on the QSL label, comma separated, see label.c*/
  char label_text[LABEL_STR_LEN];       /*Free text at the bottom of the QSL label*/
  uint64_t label_width_mm;
  uint64_t label_height_mm;
  bool label_mark_sent;                 /*Set QSL sent on the QSOs whose label was printed*/
} llog_t;


/*Mode data storage.*/
typedef struct {
  uint64_t id;
  char name[MODE_LEN];
  char default_rst[MODE_LEN];
  char comment[COMMENT_LEN];
  uint32_t data_stat;
  sqlite3_stmt *sq3_stmt;
} mode_entry_t;


typedef struct {
  uint64_t id;
  char call[CALL_LEN];
  char rxrst[RST_LEN];
  char txrst[RST_LEN];
  uint64_t txnr;
  uint64_t rxnr;
  char rxextra[X_LEN];
  char txextra[X_LEN];
  char qth[QTH_LEN];
  char name[NAME_LEN];
  char qra[QRA_LEN];
  double qrg;
  mode_entry_t mode;
  char power[PWR_LEN];
  char comment[COMMENT_LEN];
  uint64_t station_id;
  char date[NAME_LEN];
  char utc[NAME_LEN];
  /* Programme references — one field per column in the log table */
  char sota_ref[SPW_REF_LEN];
  char s2s_ref[SPW_REF_LEN];
  char pota_ref[SPW_REF_LEN];
  char p2p_ref[SPW_REF_LEN];
  char wwff_ref[SPW_REF_LEN];
  char w2w_ref[SPW_REF_LEN];
  /* QSL card status. Only read by db_get_log_entry_by_id(), changed by db_set_qsl() */
  bool qsl_received;
  bool qsl_sent;
  uint32_t data_stat;
  sqlite3_stmt *sq3_stmt;
} log_entry_t;


enum db_state {
  db_opened,
  db_closed
};

/*station data*/
typedef struct {
  uint64_t id;
  char name[STATION_LEN];
  char call[CALL_LEN];
  char QTH[QTH_LEN];
  char QRA[QRA_LEN];
  char ASL[ASL_LEN];
  char rig[RIG_LEN];
  char ant[ANT_LEN];
  char operator_call[CALL_LEN];
  char operator_name[NAME_LEN];
  char comment[COMMENT_LEN];
  uint32_t data_stat;
  sqlite3_stmt *sq3_stmt;
} station_entry_t;

extern const char *programme_config_labels[];

/*Function definitions*/
llog_t *llog_init(void);
llog_t *llog_set_default(void);
int llog_set_log_file(char *log_file_name, bool check);
int llog_get_log_file_path(char **path);
int llog_open_db(void);
void llog_shutdown(void);
void llog_wsjtx_init(void);
void llog_flrig_init(void);
int llog_add_log_entries(void);
int llog_add_station_entries(void);
int llog_set_last_station_id(uint64_t id);
int llog_save_config_file(void);
int llog_parse_config_file(void);
int llog_add_modes_entries(void);
int llog_log_entry(log_entry_t *entry);
void llog_reset_entry(log_entry_t *entry);
void llog_get_time(log_entry_t *entry);
void llog_print_log_data(log_entry_t *entry);
int llog_check_dup_qso(log_entry_t *entry);
int llog_get_default_rst(char *default_rst, uint64_t mode_id);
int llog_load_static_data(log_entry_t *entry);
void llog_open_qrz_url(const char *url);
int llog_ensure_aux_db(bool force);

#endif
