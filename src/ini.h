#pragma once

#include <stdbool.h>

/* The configuration file format of usrp-rc and usrp-reflector: [section] headers,
 * key = value lines and # comments. The whole file is read into entries first, then
 * interpreted, so the order of sections doesn't matter and references can be checked
 * against anything in the file. */

typedef struct {
    int   line;
    char  section[16];
    char *key;
    char *value;
} ini_entry_t;

typedef struct {
    ini_entry_t *v;
    int          n;
    int          cap;
} ini_t;

/* Problems are counted rather than returned so that one pass reports all of them.
 * ini_file and ini_line, when set, go ahead of the message. */
extern int         ini_errors;
extern int         ini_line;   /* line the current error refers to; 0 = none */
extern const char *ini_file;   /* the file the error is in, when it isn't the main one */

void ini_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* The same, for a name that nothing defines: ini_missing is true while it is logged. An
 * editor lets it pass until the whole is checked. */
extern bool ini_missing;
void ini_err_missing(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Reads path into ini. A section not in `sections` (NULL-terminated) is an error,
 * and its keys are skipped. -1 if the file can't be opened. */
int  ini_read(const char *path, const char *const *sections, ini_t *ini);
void ini_parse(const char *text, const char *const *sections, ini_t *ini);
/* A whole file as malloc'd text, or NULL with errno. */
char *ini_read_file(const char *path);
void ini_free(ini_t *ini);
const ini_entry_t *ini_find(const ini_t *ini, const char *section, const char *key);

/* Trims in place; returns the start of the trimmed text. */
char *ini_trim(char *s);

/* Spelling hints: is typed a better match for known than the current best (NULL =
 * none yet)? And the closest of a NULL-terminated list, or NULL. */
bool        ini_closer(const char *typed, const char *known, const char *best);
const char *ini_closest(const char *typed, const char *const *known);
