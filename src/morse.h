#pragma once

#include "playlist.h"

/* Adds the Morse code for `text` to a list (PARIS timing), at `level`, or `ducked` while
 * the list is ducked. A character with no code is logged and skipped. */
void morse_render(playlist_t *l, const char *text, int wpm, double pitch_hz, double level,
                  double ducked);

/* True if morse_render can send ch (spaces count: they're word gaps). */
int morse_has_code(char ch);
