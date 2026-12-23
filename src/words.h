#pragma once

#include <stdint.h>

/* The stock voice: TMS5220 LPC data. words.inc holds one WORD() line a word, sorted by
 * name; tools/words.py adds to it. */
typedef struct {
    const char    *name;
    const uint8_t *data;
    uint16_t       len;
    uint16_t       peak;   /* the peak of the word's wave, in 1/10000 of the DAC's full scale */
} word_t;

extern const word_t WORDS[];
extern const int    WORDS_N;
