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

/*
 * flrig client.
 *
 * flrig has no push interface, so a thread polls its XML-RPC server. The thread has
 * its own xmlrpc_client: the global one belongs to the FLDIGI client.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <xmlrpc-c/base.h>
#include <xmlrpc-c/client.h>

#include "flrig_client.h"

#define FLRIG_POLL_MS 1000
#define FLRIG_RETRY_MS 5000           /*Poll period while flrig is not there*/
#define FLRIG_TIMEOUT_MS 2000
#define FLRIG_VALUE_LEN 128

#define FLRIG_METHOD_GET_XCVR "rig.get_xcvr"
#define FLRIG_METHOD_GET_VFO "rig.get_vfo"
#define FLRIG_METHOD_GET_MODE "rig.get_mode"
#define FLRIG_METHOD_GET_SIDEBAND "rig.get_sideband"
#define FLRIG_METHOD_GET_POWER "rig.get_power"

/*Shared by the poll thread, the pending main loop callbacks and the owner, whichever
 * lives longest frees it. This way shutting down never waits for the network.*/
typedef struct {
  gint ref_count;
  GMutex mutex;
  GCond cond;
  bool stop;                          /*Protected by mutex*/
  flrig_status_cb_t status_cb;
  xmlrpc_client *client;
  xmlrpc_server_info *server;
} flrig_ctx_t;

typedef struct {
  flrig_ctx_t *ctx;
  flrig_status_t status;
} flrig_event_t;

static flrig_ctx_t *current_ctx = NULL;


static void flrig_ctx_unref(flrig_ctx_t *ctx) {
  if (!g_atomic_int_dec_and_test(&ctx->ref_count)) {
    return;
  }
  if (ctx->server != NULL) {
    xmlrpc_server_info_free(ctx->server);
  }
  if (ctx->client != NULL) {
    xmlrpc_client_destroy(ctx->client);
  }
  g_mutex_clear(&ctx->mutex);
  g_cond_clear(&ctx->cond);
  g_free(ctx);
}


static bool flrig_is_stopped(flrig_ctx_t *ctx) {
  g_mutex_lock(&ctx->mutex);
  bool stop = ctx->stop;
  g_mutex_unlock(&ctx->mutex);
  return stop;
}


/*Calls a method without parameters. String and integer results are both returned as text.*/
static bool flrig_get(flrig_ctx_t *ctx, const char *method, char *value, size_t len) {
  xmlrpc_env env;
  xmlrpc_value *result = NULL;

  value[0] = '\0';

  xmlrpc_env_init(&env);
  xmlrpc_value *params = xmlrpc_array_new(&env);
  if (!env.fault_occurred) {
    xmlrpc_client_call2(&env, ctx->client, ctx->server, method, params, &result);
  }

  if (!env.fault_occurred) {
    if (xmlrpc_value_type(result) == XMLRPC_TYPE_INT) {
      int i = 0;
      xmlrpc_read_int(&env, result, &i);
      snprintf(value, len, "%d", i);
    } else {
      const char *s = NULL;
      xmlrpc_read_string(&env, result, &s);   /*Faults if it is not a string*/
      if (!env.fault_occurred) {
        g_strlcpy(value, s, len);
        free((void *)s);
      }
    }
  }

  bool ok = !env.fault_occurred;
  if (result != NULL) {
    xmlrpc_DECREF(result);
  }
  if (params != NULL) {
    xmlrpc_DECREF(params);
  }
  xmlrpc_env_clean(&env);
  return ok;
}


/*Data modes: DATA-U, DIGU, PKT-L, PSK, D-USB, USB-D, "USB D1 "...*/
static bool flrig_is_data_mode(const char *name) {
  size_t len = strlen(name);

  if (strstr(name, "DATA") != NULL || strstr(name, "DIG") != NULL ||
      strstr(name, "PKT") != NULL || strstr(name, "PSK") != NULL ||
      g_str_has_prefix(name, "D-") || strcmp(name, "DFM") == 0) {
    return true;
  }
  if (len > 0 && g_ascii_isdigit(name[len - 1])) {
    len--;
  }
  return len >= 2 && name[len - 1] == 'D' && (name[len - 2] == '-' || name[len - 2] == ' ');
}


/*Every rig has its own mode names in flrig. Returns the mode to log, or an empty string
 * if it can't be told from the rig: in a data mode, the program on the computer knows it.*/
static const char *flrig_log_mode(flrig_ctx_t *ctx, const char *rig_mode) {
  char name[FLRIG_VALUE_LEN];
  char sideband[FLRIG_VALUE_LEN];

  g_strlcpy(name, rig_mode, sizeof(name));
  g_strstrip(name);
  for (char *c = name; *c != '\0'; c++) {
    *c = g_ascii_toupper(*c);
  }

  if (g_str_has_prefix(name, "C4FM")) {
    return "C4FM";
  }
  if (flrig_is_data_mode(name)) {
    return "";
  }
  if (strstr(name, "CW") != NULL) {   /*Before the sidebands: CW-USB*/
    return "CW";
  }
  if (g_str_has_prefix(name, "RTTY") || g_str_has_prefix(name, "FSK")) {
    return "RTTY";
  }
  if (g_str_has_prefix(name, "USB")) {
    return "USB";
  }
  if (g_str_has_prefix(name, "LSB")) {
    return "LSB";
  }
  if (g_str_has_prefix(name, "SSB")) {
    if (!flrig_get(ctx, FLRIG_METHOD_GET_SIDEBAND, sideband, sizeof(sideband))) {
      return "";
    }
    return sideband[0] == 'L' ? "LSB" : "USB";
  }
  if (g_str_has_prefix(name, "AM") || g_str_has_prefix(name, "SAM")) {
    return "AM";
  }
  if (strstr(name, "FM") != NULL) {
    return "FM";
  }
  return "";
}


static void flrig_poll(flrig_ctx_t *ctx, flrig_status_t *status) {
  char value[FLRIG_VALUE_LEN];

  memset(status, 0, sizeof(*status));

  /*The name is empty while the rig is off line. The other methods return made up values then.*/
  if (!flrig_get(ctx, FLRIG_METHOD_GET_XCVR, value, sizeof(value)) || value[0] == '\0') {
    return;
  }

  if (!flrig_get(ctx, FLRIG_METHOD_GET_VFO, value, sizeof(value))) {
    return;
  }
  status->qrg = g_ascii_strtod(value, NULL) / 1e6;
  status->connected = true;

  if (flrig_get(ctx, FLRIG_METHOD_GET_MODE, value, sizeof(value))) {
    g_strlcpy(status->mode, flrig_log_mode(ctx, value), sizeof(status->mode));
  }

  /*Not in old flrig versions*/
  if (flrig_get(ctx, FLRIG_METHOD_GET_POWER, value, sizeof(value))) {
    status->power = atoi(value);
  }
}


/*On the main loop*/
static gboolean flrig_deliver_cb(gpointer user_data) {
  flrig_event_t *event = user_data;

  /*The client may have been stopped since the poll*/
  if (!flrig_is_stopped(event->ctx)) {
    event->ctx->status_cb(&event->status);
  }

  flrig_ctx_unref(event->ctx);
  g_free(event);
  return G_SOURCE_REMOVE;
}


static gpointer flrig_thread_func(gpointer user_data) {
  flrig_ctx_t *ctx = user_data;
  bool was_connected = false;

  while (!flrig_is_stopped(ctx)) {
    flrig_event_t *event = g_new0(flrig_event_t, 1);
    flrig_poll(ctx, &event->status);

    bool connected = event->status.connected;
    if (connected != was_connected) {
      printf("FLRIG: %s\n", connected ? "connected" : "connection lost");
      was_connected = connected;
    }

    event->ctx = ctx;
    g_atomic_int_inc(&ctx->ref_count);
    g_idle_add(flrig_deliver_cb, event);

    gint64 until = g_get_monotonic_time() + (connected ? FLRIG_POLL_MS : FLRIG_RETRY_MS) * G_TIME_SPAN_MILLISECOND;
    g_mutex_lock(&ctx->mutex);
    while (!ctx->stop && g_cond_wait_until(&ctx->cond, &ctx->mutex, until)) {
    }
    g_mutex_unlock(&ctx->mutex);
  }

  flrig_ctx_unref(ctx);
  return NULL;
}


int flrig_client_init(const char *host, uint64_t port, flrig_status_cb_t status_cb) {
  static bool global_ready = false;
  xmlrpc_env env;

  flrig_client_shutdown();

  flrig_ctx_t *ctx = g_new0(flrig_ctx_t, 1);
  ctx->ref_count = 1;
  ctx->status_cb = status_cb;
  g_mutex_init(&ctx->mutex);
  g_cond_init(&ctx->cond);

  xmlrpc_env_init(&env);

  /*Never torn down, the poll thread may outlive flrig_client_shutdown()*/
  if (!global_ready) {
    xmlrpc_client_setup_global_const(&env);
    global_ready = !env.fault_occurred;
  }

  if (!env.fault_occurred) {
    struct xmlrpc_curl_xportparms curl_parms = { .timeout = FLRIG_TIMEOUT_MS };
    struct xmlrpc_clientparms client_parms = {
      .transport = "curl",
      .transportparmsP = &curl_parms,
      .transportparm_size = XMLRPC_CXPSIZE(timeout)
    };
    xmlrpc_client_create(&env, XMLRPC_CLIENT_NO_FLAGS, PROGRAM_NAME, VERSION,
                         &client_parms, XMLRPC_CPSIZE(transportparm_size), &ctx->client);
  }

  if (!env.fault_occurred) {
    gchar *url = g_strdup_printf("http://%s:%" G_GUINT64_FORMAT "/RPC2", host, (guint64)port);
    ctx->server = xmlrpc_server_info_new(&env, url);
    printf("FLRIG: polling %s\n", url);
    g_free(url);
  }

  if (env.fault_occurred) {
    printf("FLRIG: can't set up the client: %s\n", env.fault_string);
    xmlrpc_env_clean(&env);
    flrig_ctx_unref(ctx);
    return flrig_client_stat_err;
  }
  xmlrpc_env_clean(&env);

  current_ctx = ctx;
  g_atomic_int_inc(&ctx->ref_count);
  g_thread_unref(g_thread_new("flrig", flrig_thread_func, ctx));

  return flrig_client_stat_ok;
}


void flrig_client_shutdown(void) {
  flrig_ctx_t *ctx = current_ctx;

  if (ctx == NULL) {
    return;
  }
  current_ctx = NULL;

  g_mutex_lock(&ctx->mutex);
  ctx->stop = true;
  g_cond_signal(&ctx->cond);
  g_mutex_unlock(&ctx->mutex);
  flrig_ctx_unref(ctx);
}
