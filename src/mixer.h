#pragma once

/* ALSA mixer controls through the kernel control interface (no libasound). */

typedef struct {
    const char *name;   /* the control's full name, e.g. "Mic1 Capture Switch" */
    long        value;  /* switch 0/1, volume step, or enumerated item; all channels */
} mixer_setting_t;

/* Sets each control on card `card`. Returns 0, or -1 after logging each control that
 * could not be set. */
int mixer_apply(int card, const mixer_setting_t *settings, int n);

/* The number of the card with this name (as in /proc/asound/cards), or -1, logged. */
int mixer_find_card(const char *name);
