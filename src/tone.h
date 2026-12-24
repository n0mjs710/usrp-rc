#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio.h"

/* A tone of one or two frequencies with a click-free start and end, made as it plays. */
typedef struct {
    double freq1, freq2;   /* Hz; 0 = not used */
    double amp;            /* the peak, a fraction of full scale */
    double ducked;         /* the same under repeated audio; amp if it does not duck */
} tone_t;

/* Between amp (0) and ducked (1). A change ramps in a few ms, so it does not click. */
typedef struct {
    bool   on;
    double at;
} tone_duck_t;

typedef struct {
    tone_t t;
    size_t n, i;           /* samples in all, and made so far */
    size_t ramp;
    double r1c, r1s, r2c, r2s;   /* each frequency's step */
    double p1c, p1s, p2c, p2s;   /* and where it is */
} tone_gen_t;

void tone_start(tone_gen_t *g, const tone_t *t, size_t n);
/* The next `count` samples; no more than the tone has left. */
void tone_next(tone_gen_t *g, tone_duck_t *d, int16_t *out, size_t count);

/* The two frequencies of a DTMF key (0-9, A-D, *, #). False if it isn't one. */
bool tone_dtmf_freqs(char key, double *row, double *col);
