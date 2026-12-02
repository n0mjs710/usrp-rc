#pragma once

#include "config.h"

#include <stdbool.h>
#include <time.h>

/* Pure functions of the config and a time; what is open and what is on is the caller's. */

/* Is this window open at this time? An overnight window belongs to the day it starts on:
 * "fri 22:00-02:00" is still open at 01:00 on Saturday. field_on says whether its producer
 * field has current words. Never true of a one-shot. */
bool schedule_window_open(const config_schedule_t *entry, const struct tm *when, bool field_on);

/* Is this one-shot due in this minute? Never true of a window. */
bool schedule_once_due(const config_schedule_t *entry, const struct tm *when);

/* The settings in force: base, with the settings of each macro that is on applied in file
 * order, so a later macro wins. out shares base's messages, so only base is freed. */
void macros_apply(const config_t *base, const bool on[CFG_MAX_MACROS], config_t *out);
