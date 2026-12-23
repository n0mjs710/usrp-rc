#pragma once

#include "command.h"
#include "config.h"

#include <stdbool.h>

/* The control terminal (CRX, after the control receiver): a Unix socket where an
 * operator logged into the host enters DTMF keys, as from a receiver, and follows the
 * log. Each connection is a receiver of its own, with its own command session.
 *
 * One line each way. Client to daemon: the keys of one entry, and the newline is the
 * unkey. Daemon to client: log lines, "HH:MM:SS text", and lines that start with '@':
 *
 *   @live            the recent lines are done; what follows is new
 *   @status k=v ...  the repeater state, sent when it changes
 *   @done ok|fail    after each entry: a command ran, or none did
 *   @config path     the configuration file in use
 *   @trial ms path   a configuration on trial, until this time on the monotonic clock, and
 *                    its text; "@trial 0" = none
 *   @error text      why the last request below failed, a line for each problem
 *   @reload ok [settings that wait for a restart] | fail
 *   @bye reason      the daemon closes the connection
 *
 * A client's line that starts with '@' is a request about the configuration:
 *
 *   @reload          read the file and use it; it also ends a trial
 *   @restart         read the file and start again with it
 *   @try s bytes     use the text that follows, of that many bytes, for s seconds; then
 *                    go back to the file
 *   @revert          end the trial now: go back to the file
 *
 * Nothing here may stall the audio loop: a client that can't take a line at once is
 * dropped, and it reconnects. */

/* The protocol's numbers, for the daemon and usrp-crx alike. */
#define CRX_SOCKET  "/run/usrp-rc/crx.sock"   /* crx.socket's default */
#define CRX_ENTRY   127                       /* keys in one entry, spaces counted */
#define CRX_RECENT  25                        /* log lines a new connection gets */

typedef struct crx crx_t;

/* Runs a command entered at the terminal. False if it was dropped. */
typedef bool (*crx_run_fn)(void *arg, const command_t *c, const char *who);

/* A request about the configuration. text is for CRX_TRY, malloc'd, and the receiver's. */
typedef enum { CRX_RELOAD, CRX_RESTART, CRX_TRY, CRX_REVERT } crx_config_op_t;
typedef void (*crx_config_fn)(void *arg, crx_config_op_t op, int seconds, char *text, const char *who);

#define CRX_TRY_MIN  10        /* seconds */
#define CRX_TRY_MAX  3600
#define CRX_TRY_TEXT 262144    /* bytes, the most a configuration on trial can be */

/* *out is NULL when crx.socket is empty, or the socket can't be made: the repeater
 * runs on without a terminal. Only an out-of-memory fails. */
int  crx_create(crx_t **out, const config_t *cfg, const char *config_path, int epfd,
                crx_run_fn run, crx_config_fn config, void *arg);
void crx_destroy(crx_t *x);

/* An epoll event: false if `fd` isn't the terminal's. */
bool crx_handle(crx_t *x, int fd);

/* Anyone connected? Only then is a status line worth building. */
bool crx_connected(const crx_t *x);

/* An '@' line to every client. No newline. */
void crx_say(crx_t *x, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* The trial, told to every client now and to each that connects: 0 = none. */
void crx_trial(crx_t *x, unsigned long long until_ms, const char *path);

/* The repeater state, "k=v ..."; sent only if it differs from the last. */
void crx_status(crx_t *x, const char *status);
