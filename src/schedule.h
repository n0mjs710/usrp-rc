#pragma once

#include "config.h"

#include <stdbool.h>
#include <time.h>

/* Pure functions of the config and a time; which windows are open is the caller's. */

/* Is this window open at this time? An overnight window belongs to the day it starts on:
 * "fri 22:00-02:00" is still open at 01:00 on Saturday. field_on says whether its producer
 * field has current words. Never true of a one-shot. */
bool schedule_window_open(const config_schedule_t *entry, const struct tm *when, bool field_on);

/* Is this one-shot due in this minute? Never true of a window. */
bool schedule_once_due(const config_schedule_t *entry, const struct tm *when);
