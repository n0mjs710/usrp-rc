#pragma once

#include <stdbool.h>

/* Repeater usage since the last reset: key-ups and time spent repeating traffic, by
 * source. Survives restarts through a small text file, written now and then rather than
 * on every key-up to go easy on the SD card, so a power failure loses at most the time
 * since the last save. */

typedef struct stats stats_t;

/* path NULL or empty = keep usage in memory only. A missing file is a fresh start. */
int  stats_create(stats_t **out, const char *path);
void stats_destroy(stats_t *s);

/* One transmission finished. */
void stats_record(stats_t *s, bool link, double seconds);

/* Back to zero, and saved at once (stats_save_async): a power failure must not bring the old figures back. */
void stats_reset(stats_t *s);

/* One source; callers add the two for a total. */
long   stats_keyups(const stats_t *s, bool link);
double stats_seconds(const stats_t *s, bool link);

/* Write the file if anything changed, and wait for it. Returns 0 on success or nothing
 * to do. For a stop and the tests. */
int stats_save(stats_t *s);
/* The same, written on a thread of its own: the caller does not wait for the SD card.
 * A failure is logged and tried again at the next save. */
void stats_save_async(stats_t *s);
