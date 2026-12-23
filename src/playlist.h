#pragma once

/* Controller audio waiting to play: a list of silences, clips, stock words and tones, made
 * into samples only as they are taken. A list of any length costs a few bytes an item, and
 * nothing is worked out ahead of its time.
 *
 * A zeroed playlist_t is an empty list. A list passed by value passes its contents: the
 * receiver frees them. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lpc.h"
#include "tone.h"
#include "words.h"

#define WORD_PEAK 0.9   /* of full scale */

typedef enum { ITEM_SILENCE, ITEM_CLIP, ITEM_WORD, ITEM_TONE } item_type_t;

typedef struct {
    item_type_t type;
    size_t      n;       /* samples */
    double      gain;    /* over the item's own level: controller_gain */
    union {
        struct {
            const int16_t *samples;
            double         level;
            int16_t       *own;    /* to free with the list; NULL = the vocabulary's */
        } clip;
        struct {
            const word_t *word;
            double        level;
            int           clock;
        } word;
        tone_t tone;
    };
} play_item_t;

typedef struct {
    play_item_t *items;
    int          nitems, cap;
    size_t       n, pos;      /* samples in the list, and taken */
    int          at;          /* the item playing, */
    size_t       at_pos;      /* and how far into it */
    tone_gen_t   tone;        /* the item playing, if it is a tone */
    tone_duck_t  duck;
    lpc_voice_t  voice;       /* the item playing, if it is a word */
} playlist_t;

void playlist_silence(playlist_t *l, size_t n);
void playlist_clip(playlist_t *l, const int16_t *samples, size_t n, double level);   /* must outlive the list */
/* A word of the stock voice at a chip clock. At level 1.0 each word peaks at WORD_PEAK. */
void playlist_word(playlist_t *l, const word_t *w, int clock, double level);
void playlist_own(playlist_t *l, int16_t *samples, size_t n);                        /* malloc'd: the list's now */
void playlist_tone(playlist_t *l, double freq1, double freq2, size_t n, double amp);
/* A tone that plays at `ducked` while the list is ducked: CW. */
void playlist_ducking_tone(playlist_t *l, double freq, size_t n, double amp, double ducked);
/* DTMF keys as tone_ms tones gap_ms apart, between lead_ms and trail_ms of silence. Both
 * frequencies at the same level, peaking at amp together. */
void playlist_dtmf(playlist_t *l, const char *keys, int lead_ms, int tone_ms, int gap_ms,
                   int trail_ms, double amp);

/* Moves everything in src to the end of dst. src is then empty. */
void playlist_append(playlist_t *dst, playlist_t *src);
/* Multiplies the gain of every item. */
void playlist_gain(playlist_t *l, double gain);

static inline size_t playlist_left(const playlist_t *l) { return l->n - l->pos; }
/* Repeated audio is under the list, or not. Set it before each take. */
void playlist_duck(playlist_t *l, bool on);
/* Takes up to n samples. Returns how many there were. */
size_t playlist_take(playlist_t *l, int16_t *out, size_t n);
void   playlist_rewind(playlist_t *l);
void   playlist_clear(playlist_t *l);

/* The whole list as malloc'd samples, and the list cleared. NULL if it is empty. */
int16_t *playlist_flatten(playlist_t *l, size_t *n);
