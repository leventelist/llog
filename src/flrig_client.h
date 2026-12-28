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

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "llog.h"

/*The XML-RPC server of flrig*/
#define FLRIG_DEFAULT_HOST "localhost"
#define FLRIG_DEFAULT_PORT 12345

typedef enum {
  flrig_client_stat_ok = 0,
  flrig_client_stat_err
} flrig_client_error_t;

/*What the rig is doing right now*/
typedef struct {
  bool connected;             /*flrig answers, and its rig is on line. The rest is only valid if so*/
  double qrg;                 /*Active VFO in MHz*/
  char mode[MODE_LEN];        /*Mode name as llog knows it, empty if the rig mode doesn't tell (DATA-U)*/
  int power;                  /*Power setting in W, 0 if not known*/
} flrig_status_t;

typedef void (*flrig_status_cb_t)(const flrig_status_t *status);

/*Polls flrig from a thread. status_cb is called on the main loop after every poll.*/
int flrig_client_init(const char *host, uint64_t port, flrig_status_cb_t status_cb);
void flrig_client_shutdown(void);
