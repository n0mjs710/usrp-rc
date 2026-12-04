#pragma once

/* FM radio audio processing at the codec rate, 24000 Hz, for the codec radio interface.
 *
 * Receive: 480 codec samples (20 ms) in, one 160-sample 8 kHz frame out, with noise
 * squelch and CTCSS decode on the way. Transmit: one 8 kHz frame (or silence) in, 480
 * codec samples out, with the voice filter, pre-emphasis, limiter and generated CTCSS.
 * No allocation and no I/O: radio_codec.c owns the codec, these own the arithmetic. */

#include <stdbool.h>
#include <stdint.h>

#define FM_RATE       24000
#define FM_BLOCK      480     /* codec samples in 20 ms */
#define FM_FRAME      160     /* 8 kHz samples in 20 ms */
#define FM_SQ_STEP    24      /* noise squelch decisions each 1 ms */

typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } fm_biquad_t;

#define FM_MAX_SECTIONS 6
typedef struct { fm_biquad_t s[FM_MAX_SECTIONS]; int n; } fm_filter_t;

/* Chebyshev type I, `order` even, 0.5 dB ripple, edge fc Hz at FM_RATE; 0 dB at 1 kHz
 * when 1 kHz is in the passband. */
void   fm_cheby_lowpass(fm_filter_t *f, int order, double fc);
void   fm_cheby_highpass(fm_filter_t *f, int order, double fc);
double fm_filter_run(fm_filter_t *f, double x);
double fm_filter_gain(const fm_filter_t *f, double hz);   /* magnitude, linear */
void   fm_filter_reset(fm_filter_t *f);

/* ── receive ─────────────────────────────────────────────────────────────── */

typedef enum { FM_SQ_CLOSED, FM_SQ_OPEN, FM_SQ_TAIL } fm_sq_state_t;

typedef struct {
    bool   discriminator;   /* false: processed audio, no squelch or decode possible */
    bool   noise_squelch;
    double noise_ref_db;    /* noise level with no signal, dBFS */
    double open_db;         /* quieting that opens the squelch */
    double close_db;        /* quieting below which it closes (or starts the tail) */
    double strong_db;       /* quieting of a strong signal: it closes with no tail */
    int    weak_tail_ms;    /* tail after a weak signal */
    double tone_hz;         /* CTCSS decode; 0 = off */
    double tone_open;       /* fraction of sub-audible power in the tone, to detect it */
    double tone_close;
    double gain;            /* linear, on the 8 kHz output */
} fm_rx_config_t;

typedef struct {
    fm_rx_config_t c;
    fm_filter_t hpf;        /* CTCSS out of the voice, 300 Hz */
    fm_filter_t aa;         /* anti-alias for 24 kHz -> 8 kHz */
    fm_filter_t nbp_hi, nbp_lo;   /* noise band, 5-9 kHz */
    fm_filter_t sub;        /* sub-audible band for CTCSS decode */
    double de_b0, de_b1, de_a1, de_x1, de_y1;   /* de-emphasis, 750 us */
    int    phase;           /* decimation phase, 0..2 */
    /* noise squelch */
    double npow;            /* smoothed noise power */
    int    step_n;
    fm_sq_state_t sq;
    int    open_count;      /* ms above open_db, while closed */
    int    tail_left_ms;
    double hist[100];       /* quieting each ms, for the strong test */
    int    hist_pos;
    /* CTCSS decode */
    double tone_w, tone_ph, ti, tq, ti2, tq2, tpow;
    bool   tone;
    /* last values, for the log and the control terminal */
    double quieting_db;
    double tone_frac;
} fm_rx_t;

typedef struct {
    bool carrier;     /* noise squelch open or in its tail; true without noise squelch */
    bool tone;        /* CTCSS decoded; true without decode */
    int  close_at;    /* carrier closed in this block: first 8 kHz sample to mute; else -1 */
} fm_rx_status_t;

void fm_rx_init(fm_rx_t *r, const fm_rx_config_t *c);
void fm_rx_process(fm_rx_t *r, const int16_t in[FM_BLOCK], int16_t out[FM_FRAME],
                   fm_rx_status_t *st);

/* ── transmit ────────────────────────────────────────────────────────────── */

typedef enum { FM_TONE_ON, FM_TONE_OFF, FM_TONE_REVERSE } fm_tone_mode_t;

typedef struct {
    bool   flat;          /* false: processed, the radio does all of it */
    bool   preemphasis;   /* flat only */
    bool   limiter;       /* flat only */
    double limit;         /* peak, fraction of full scale */
    double tone_hz;       /* generated CTCSS; 0 = off */
    double tone_level;    /* fraction of full scale */
    double reverse_deg;   /* phase shift of a reverse burst */
    double gain;          /* linear, on the voice before the limiter */
} fm_tx_config_t;

typedef struct {
    fm_tx_config_t c;
    fm_filter_t interp;   /* 8 kHz -> 24 kHz */
    fm_filter_t hpf;      /* voice out of the CTCSS band, 300 Hz */
    fm_filter_t splatter; /* after the limiter, 3 kHz */
    double pe_b0, pe_b1, pe_a1, pe_x1, pe_y1;   /* pre-emphasis, 750 us */
    double tone_ph, tone_dph;
    fm_tone_mode_t mode;  /* of the last block */
} fm_tx_t;

void fm_tx_init(fm_tx_t *t, const fm_tx_config_t *c);
/* frame NULL: silence. The tone, if any, follows `mode`. */
void fm_tx_process(fm_tx_t *t, const int16_t *frame, fm_tone_mode_t mode,
                   int16_t out[FM_BLOCK]);
