#pragma once

#include "config.h"
#include "playlist.h"
#include "vocab.h"
#include <time.h>

/* Enough clips for any runtime variable, the longest being a number up to 99,999:
 * "ninety nine thousand nine hundred ninety nine". */
#define MESSAGE_VAR_MAX_CLIPS 8

/* The figures for the statistics and S meter variables. */
typedef struct {
    long keyups, keyups_local, keyups_link;
    long minutes, minutes_local, minutes_link;
    int  smeter;   /* 1 to SMETER_MAX; 0 = no reading, and {smeter} is silent */
} message_stats_t;

/* Where those come from when a message plays; without this they read as zero. */
typedef void (*message_stats_fn)(void *arg, message_stats_t *out);
void message_set_stats_source(message_stats_fn fn, void *arg);

/* True if the named message has a voice part: a keyup over such an ID swaps it for
 * the impolite ID. */
int message_has_voice(const config_t *cfg, const char *name);

/* A named message as audio to play. Its variables are read now, not as they play.
 * CW plays at morse_level, and at impolite_morse_level while the list is ducked; with
 * cw_low, always at impolite_morse_level. Empty if the message is missing or empty. */
playlist_t message_render(const config_t *cfg, vocab_cache_t *vocab,
                                const char *name, bool cw_low);

/* True if the producer variable var ("producer.field") has current words. It logs a
 * change of state, as when the variable plays. */
bool message_field_current(const config_t *cfg, vocab_cache_t *vocab, const char *var);

/* Render voice clips by name, for replies built at run time rather than defined
 * in the config. A clip that doesn't exist is logged and skipped. */
playlist_t message_render_clips(const config_t *cfg, vocab_cache_t *vocab,
                                const char *const *clips, int nclips);

/* The clips that speak a runtime variable. Returns how many. */
int message_var_clips(voice_var_t var, const struct tm *when, const message_stats_t *stats,
                      const char *out[MESSAGE_VAR_MAX_CLIPS]);

/* Check every message's content against what's actually available: voice
 * clips exist in the vocab cache, CW text is all sendable. Logs each problem
 * and returns how many there were. Separate from config_load because the
 * vocab cache isn't loaded until after the config. */
int message_validate(const config_t *cfg, vocab_cache_t *vocab);

/* The length limit again, for each macro that changes audio settings,
 * as its messages would sound once it executes. Returns how many are over. */
int message_check_macros(const config_t *cfg, vocab_cache_t *vocab);
