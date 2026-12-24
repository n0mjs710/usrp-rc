#pragma once

#include "vocab.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The configuration editor: menus over the text of a configuration file. It has no screen,
 * no files and no clock of its own. Lines go in, lines come out, and the text is read and
 * saved through ce_io_t, so it works the same over a serial port with the text in flash.
 *
 * The working copy is a text plus a list of edits, each to one item (section, key). Every
 * edit changes one line, so the rest of the file stays as it is. */

typedef enum { CE_PLAIN, CE_HEAD, CE_DIM, CE_NOTE, CE_ERROR, CE_SET } ce_style_t;

/* Around a word in a line that must stand out. A terminal shows it in reverse. */
#define CE_TAG_ON  "\x01"
#define CE_TAG_OFF "\x02"

typedef struct {
    long long time;         /* saved, as time_t */
    char      comment[128];
} ce_version_t;

typedef enum { CE_USE, CE_RESTART, CE_TRY, CE_REVERT } ce_apply_t;

typedef struct {
    void *arg;
    void (*out)(void *arg, ce_style_t style, const char *line);

    /* The stored text, malloc'd, or NULL with why. */
    char *(*read)(void *arg, char *why, size_t n);
    /* Replaces it in one step, and keeps the one before as version 1. */
    bool (*save)(void *arg, const char *text, char *why, size_t n);
    /* Earlier versions, 1 = the last before this one. */
    bool (*version)(void *arg, int i, ce_version_t *out);
    char *(*version_text)(void *arg, int i);

    /* Tells the controller. False if it isn't there. Its answer comes by ce_applied(). */
    bool (*apply)(void *arg, ce_apply_t what, int seconds, const char *text);
} ce_io_t;

typedef struct confedit confedit_t;

/* read_only: why the text can't be saved, or NULL. superuser: only for the prompt. */
int  ce_create(confedit_t **out, const ce_io_t *io, vocab_cache_t *vocab, const char *read_only,
               bool superuser);
void ce_destroy(confedit_t *e);

/* A line was entered. What the user wants next: to stay, to go to the control terminal, or
 * to stop. */
typedef enum { CE_STAY, CE_CRX, CE_EXIT } ce_next_t;
ce_next_t ce_enter(confedit_t *e, const char *line);
void ce_cancel(confedit_t *e);               /* Esc */

/* Goes ahead of the line, and what the line starts with: a value to edit. */
void ce_prompt(const confedit_t *e, uint64_t now_ms, char *out, size_t n);
const char *ce_fill(const confedit_t *e);

/* Tab: completes the word before *pos in line, or shows what it can be. */
void ce_complete(confedit_t *e, char *line, size_t cap, size_t *pos);

/* From the controller: what was wrong, a line at a time, then the result, with the
 * settings that wait for a restart. Every session hears each result: ce_applied() is false
 * if this one did not ask, and then what the user types stays. */
void ce_problem(confedit_t *e, const char *text);
bool ce_applied(confedit_t *e, bool ok, const char *waits);
/* A configuration is on trial until then, or 0. text: not NULL if another session
 * started it. */
void ce_trial(confedit_t *e, uint64_t until_ms, const char *text);
/* The controller went away: don't wait for an answer. */
void ce_gone(confedit_t *e);

bool ce_changed(const confedit_t *e);
bool ce_defaults(const confedit_t *e);       /* the menus show the settings at their defaults */

/* text with one item set, or deleted with value NULL. Only its line changes. A new item is
 * the last of its section, and a new section the last of the text. malloc'd. */
char *ce_set_item(const char *text, const char *section, const char *key, const char *value);
