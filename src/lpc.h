#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio.h"

/* The TMS5220 speech synthesizer, from a word's LPC data to 8 kHz samples, made as they
 * are taken. */

#define LPC_CLOCK_MIN 8000
#define LPC_CLOCK_MAX 8500
#define LPC_TAPS      64     /* chip samples each output is made from */

typedef struct {
    const uint8_t *data;
    uint16_t len;
    uint16_t byte_pos;
    uint8_t bit_pos;

    uint8_t e_idx, p_idx, k_idx[10];
    int16_t energy, prev_energy, pitch, k[10];
    uint8_t zpar, uv_zpar, old_e, old_p, inhibit, pitch_zero, talk, done;

    uint8_t ip, pc, subcycle;
    uint16_t pitch_count;
    uint16_t rng;

    int16_t u[10], x[10];
} lpc_chip_t;

typedef struct {
    lpc_chip_t chip;
    int      clock;            /* Hz */
    int8_t   ring[LPC_TAPS];   /* the chip's last samples */
    uint32_t in;               /* chip samples taken */
    uint32_t at;               /* the next output's time, in chip samples */
    int      frac;             /* and AUDIO_RATEths of one */
} lpc_voice_t;

/* The length of a word in chip samples, and that in output samples at a chip clock. */
size_t lpc_chip_length(const uint8_t *data, size_t len);
size_t lpc_length(size_t chip_length, int clock);

/* Gets ready for a chip clock, which lpc_start() does if it has to. */
void lpc_set_clock(int clock);
void lpc_start(lpc_voice_t *v, const uint8_t *data, size_t len, int clock);
/* The next `count` samples. `level` 1.0 gives the DAC's full scale at full scale. */
void lpc_next(lpc_voice_t *v, int16_t *out, size_t count, double level);
/* The length the slow way, by running the chip: for the test. */
size_t lpc_chip_run(const uint8_t *data, size_t len);
