#pragma once

#include "audio.h"
#include "config.h"

#include <stdint.h>
#include <stdbool.h>

/* Over-the-air DTMF control: turns decoded tones into commands and decides what
 * happens to the audio while they're being entered.
 *
 * Commands follow the ACC three-tier structure: user commands, control operator
 * commands behind a prefix, and programming commands behind an unlock. The
 * programming tier has no commands (see command.c).
 *
 * Everything is clocked by the audio frames passed in, one per 20 ms of
 * received audio, so nothing here needs a timer of its own. */

#define COMMAND_MAX_DIGITS 32

typedef struct {
    command_type_t type;
    bool           control_op;   /* entered behind dtmf.control_op_prefix */
    char           digits[COMMAND_MAX_DIGITS + 1];
} command_t;

typedef struct command_session command_session_t;

int  command_session_create(command_session_t **out, const config_t *cfg);

/* A session fed keys instead of audio: the control terminal, a receiver like any
 * other. `label` starts its log lines in place of "dtmf". */
int  command_session_create_keys(command_session_t **out, const config_t *cfg, const char *label);

/* One key. True, with `out` set, if it was D and entered a command. End the entry
 * with command_session_end_of_tx(), as at an unkey. */
bool command_session_key(command_session_t *s, char key, command_t *out);
void command_session_destroy(command_session_t *s);

/* Feed one 160-sample frame of received audio, before any delay or muting.
 * Returns true if the terminator digit (D) completed a valid command. */
bool command_session_frame(command_session_t *s, const int16_t frame[AUDIO_FRAME], command_t *out);

/* The transmission ended: evaluate what was entered and start clean for the next
 * one. Returns true if a valid command was entered. */
bool command_session_end_of_tx(command_session_t *s, command_t *out);

/* The transmission ended, but nothing entered may run: start clean, logging why. */
void command_session_end_of_tx_discard(command_session_t *s, const char *why);

/* Should repeat and link audio be replaced right now? Set by any valid tone, command
 * or not, until the mute hang expires with no further tone. */
bool command_session_muted(const command_session_t *s);

/* Two tones or more of one entry this transmission: the second tone found digits held.
 * The link unkeys at it; a single false digit does not get this far. */
bool command_session_entry(const command_session_t *s);

/* What plays on the repeater during the mute: one cycle of dtmf.cover_message, again and
 * again from the start of each mute, cut where the mute ends. The session owns the
 * samples (malloc'd); NULL is silence. Rendered once at startup, so its levels don't
 * follow a macro. */
void command_session_set_cover(command_session_t *s, int16_t *samples, size_t n);

/* Replace a frame with what plays during the mute on the repeater. */
void command_session_fill_mute(command_session_t *s, int16_t frame[AUDIO_FRAME]);

/* What control op 33 N (force ID) or 34 N (next message) plays: an ID or message list,
 * LIST_IMPOLITE, or LIST_NONE when N names nothing. */
config_list_t command_list(command_type_t type, char key);

/* The voice clip name that speaks a digit: ZERO..NINE, A, B, C, D, STAR, POUND.
 * NULL if it isn't a sequence digit. */
const char *command_digit_clip(char digit);
