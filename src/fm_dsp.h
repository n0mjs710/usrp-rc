#pragma once

/* FM radio audio processing at the codec rate, 24000 Hz, for the rb-nano interface.
 *
 * Receive: 480 codec samples (20 ms) in, one 160-sample 8 kHz frame out, with noise
 * squelch and CTCSS decode on the way. Transmit: one 8 kHz frame (or silence) in, 480
 * stereo codec frames out, MAIN left and AUX right: the voice and the tone each on either.
 * No allocation and no I/O: radio_rbnano.c owns the codec, these own the arithmetic. */

#include <stdbool.h>
#include <stdint.h>

#include "audio.h"

#define FM_RATE       24000
#define FM_BLOCK      480     /* codec samples in 20 ms */
#define FM_SQ_STEP    24      /* noise squelch decisions each 1 ms */
#define FM_SQ_HIST    100     /* ms of quieting kept for the strong test */

typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } fm_biquad_t;

#define FM_MAX_SECTIONS 6
typedef struct { fm_biquad_t s[FM_MAX_SECTIONS]; int n; } fm_filter_t;

/* Chebyshev type I, `order` even, 0.5 dB ripple, edge fc Hz at FM_RATE, passband peaks
 * at 0 dB. */
void   fm_cheby_lowpass(fm_filter_t *f, int order, double fc);
void   fm_cheby_highpass(fm_filter_t *f, int order, double fc);
double fm_filter_run(fm_filter_t *f, double x);
void   fm_filter_reset(fm_filter_t *f);                   /* clears the state, keeps the design */
double fm_filter_gain(const fm_filter_t *f, double hz);   /* magnitude, linear */

/* ── receive ─────────────────────────────────────────────────────────────── */

/* The CTCSS tones: the 50 EIA tones and 150.0 Hz. */
#define FM_CTCSS_N 51
extern const double fm_ctcss_hz[FM_CTCSS_N];
int fm_ctcss_index(double hz);   /* index in fm_ctcss_hz, or -1 */

#define FM_TONE_LAG 3            /* blocks between the phase readings of the frequency gate */

typedef enum { FM_SQ_CLOSED, FM_SQ_OPEN, FM_SQ_TAIL } fm_sq_state_t;

typedef struct {
    bool   discriminator;   /* false: processed audio, no squelch or decode possible */
    bool   noise_squelch;
    double noise_ref_db;    /* noise level with no signal, dBFS */
    double open_db;         /* quieting that opens the squelch */
    double close_db;        /* quieting below which a weak signal starts the tail */
    double strong_db;       /* quieting of a strong signal: it closes below open_db, no tail */
    int    weak_tail_ms;    /* tail after a weak signal */
    double tone_hz;         /* CTCSS decode; 0 = off */
    int    tone_tail_ms;    /* the decode holds this long after a loss; not after a reverse burst */
    double gain;            /* linear, on the 8 kHz output */
} fm_rx_config_t;

typedef struct {
    fm_rx_config_t c;
    fm_filter_t hpf;        /* CTCSS out of the voice, 300 Hz */
    fm_filter_t aa;         /* anti-alias for 24 kHz -> 8 kHz */
    fm_filter_t nbp_hi, nbp_lo;   /* noise band, 4-5 kHz */
    fm_filter_t sub;        /* sub-audible band for CTCSS decode */
    double de_b0, de_b1, de_a1, de_x1, de_y1;   /* de-emphasis, 750 us */
    int    phase;           /* decimation phase, 0..2 */
    /* noise squelch */
    double nenv;            /* noise envelope: rectified, then smoothed */
    double noise_a, tone_a; /* the smoothing coefficients of the envelope and the decode */
    int    step_n;
    fm_sq_state_t sq;
    int    tail_left_ms;
    double hist[FM_SQ_HIST];   /* quieting each ms, for the strong test */
    int    hist_pos;
    /* CTCSS decode: the sub-audible band mixed down by the tone, two low-pass stages */
    double osc_re, osc_im, rot_re, rot_im;  /* the mixing oscillator, a rotating phasor */
    double z1_re, z1_im, z_re, z_im;        /* the tone at baseband, after each stage */
    double tpow;                            /* sub-audible power */
    double zh_re[FM_TONE_LAG], zh_im[FM_TONE_LAG];   /* z at the end of recent blocks */
    int    zh_pos;                          /* next slot in zh, 0..LAG-1 */
    int    zh_n;                            /* slots filled, to LAG */
    int    gate_pass;                       /* blocks in a row inside the frequency gate */
    double gate_lo, gate_hi;                /* Hz below and above the tone */
    int    since_loss;                      /* blocks since the tone was lost, to LAG + 1 */
    bool   in_tail;                         /* the tone is lost, the decode holds */
    int    tail_left;                       /* blocks of the tail left */
    int    reverse_hold;                    /* blocks left with no decode after a phase step */
    bool   tone;
    bool   keep_open;       /* set by the caller before a block: no squelch muting in it */
    /* last values: quieting for the log, the tone fraction for the tests */
    double quieting_db;
    double tone_frac;
    double tone_off_hz;     /* frequency error, for the bench tools */
} fm_rx_t;

typedef struct {
    bool carrier;     /* noise squelch open or in its tail; true without noise squelch */
    bool tone;        /* CTCSS decoded; true without decode */
} fm_rx_status_t;

void fm_rx_init(fm_rx_t *r, const fm_rx_config_t *c);
void fm_rx_process(fm_rx_t *r, const int16_t in[FM_BLOCK], int16_t out[AUDIO_FRAME],
                   fm_rx_status_t *st);

/* ── transmit ────────────────────────────────────────────────────────────── */

typedef enum { FM_TONE_ON, FM_TONE_OFF, FM_TONE_REVERSE } fm_tone_mode_t;

typedef struct {
    bool   preemphasis;
    double limit;         /* clip level, fraction of full scale; 0 = no limiter */
    double tone_hz;       /* generated CTCSS; 0 = none. Also turns on the 300 Hz high-pass. */
    double tone_level;    /* fraction of full scale */
    bool   voice_aux;     /* the voice on the right channel, not the left */
    bool   tone_aux;      /* the tone on the right channel, not the left */
    double reverse_deg;   /* phase shift of a reverse burst */
} fm_tx_config_t;

typedef struct {
    fm_tx_config_t c;
    fm_filter_t interp;   /* 8 kHz -> 24 kHz */
    fm_filter_t hpf;      /* voice out of the CTCSS band, 300 Hz */
    fm_filter_t splatter; /* after the limiter, 3 kHz */
    double pe_b0, pe_b1, pe_a1, pe_x1, pe_y1;   /* pre-emphasis, 750 us */
    double osc_re, osc_im, rot_re, rot_im;      /* the tone, a rotating phasor */
    fm_tone_mode_t mode;  /* of the last block */
    bool   idle;          /* silence in and out: the chain is skipped until audio or tone */
    unsigned clipped;     /* samples clipped at the DAC's full scale, counted up; the caller resets */
} fm_tx_t;

void fm_tx_init(fm_tx_t *t, const fm_tx_config_t *c);
/* frame NULL: silence. The tone, if any, follows `mode`. out: interleaved left, right. */
void fm_tx_process(fm_tx_t *t, const int16_t *frame, fm_tone_mode_t mode,
                   int16_t out[2 * FM_BLOCK]);
