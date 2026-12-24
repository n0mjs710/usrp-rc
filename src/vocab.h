#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "words.h"

/* Sanity limit on a clip and on a whole message: the same 3 minutes a user gets by
 * default from the time-out timer, which doesn't apply to the controller's own audio. */
#define MESSAGE_MAX_SECONDS 180

/* A clip: a site WAV file's samples, or a word of the stock voice. */
typedef struct {
    char          name[64];
    int16_t      *samples;   /* NULL = the stock word */
    size_t        n;         /* samples */
    const word_t *word;
} vocab_clip_t;

typedef struct vocab_cache vocab_cache_t;

/* Eagerly loads every *.wav in each directory (must be 8 kHz mono 16-bit
 * PCM) into memory. Directories are given in priority order — a clip name
 * already loaded from an earlier directory is not overwritten by a later
 * one. Missing directories are skipped silently. A clip over MESSAGE_MAX_SECONDS
 * is logged and skipped without being read. */
int vocab_cache_create(vocab_cache_t **out, const char *const *dirs, int ndirs);

/* Looks up a clip by name (case-insensitive): a site clip, or else a stock word. False if
 * there is neither. The samples belong to the cache. */
bool vocab_find(const vocab_cache_t *vc, const char *name, vocab_clip_t *out);

/* The names of the site clips, sorted. NULL past the last. */
const char *vocab_site_name(const vocab_cache_t *vc, int i);

/* Writes each stock word to <dir>/<NAME>.wav as it sounds at a chip clock. 0, or -1 on an
 * error, logged. */
int vocab_export(const char *dir, int clock);

void vocab_cache_destroy(vocab_cache_t *vc);
