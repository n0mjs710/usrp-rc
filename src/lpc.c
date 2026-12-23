/* TMS5220 speech, made as it plays: the chip, the analog low-pass that followed it on a
 * controller board, and the conversion to 8 kHz.
 *
 * The chip is the integer C reference of TI LPC Speech Tools (github.com/n0mjs710/lpc,
 * docs/tms5220_ref.c), sample for sample. Its tables and behavior are from MAME,
 * src/devices/sound/tms5220.cpp and tms5110r.hxx (BSD-3-Clause). */

#include "lpc.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ── the chip ─────────────────────────────────────────────────────────── */

static const uint8_t ENERGY[16] = {
    0, 1, 2, 3, 4, 6, 8, 11, 16, 23, 33, 47, 63, 85, 114, 0
};

static const uint8_t PERIOD[64] = {
      0,  15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,
     30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,  41,  42,  44,  46,  48,
     50,  52,  53,  56,  58,  60,  62,  65,  68,  70,  72,  76,  78,  80,  84,  86,
     91,  94,  98, 101, 105, 109, 114, 118, 122, 127, 132, 137, 142, 148, 153, 159
};

static const int16_t K1[32] = {
    -501, -498, -497, -495, -493, -491, -488, -482, -478, -474, -469, -464,
    -459, -452, -445, -437, -412, -380, -339, -288, -227, -158,  -81,   -1,
      80,  157,  226,  287,  337,  379,  411,  436
};
static const int16_t K2[32] = {
    -328, -303, -274, -244, -211, -175, -138,  -99,  -59,  -18,   24,   64,
     105,  143,  180,  215,  248,  278,  306,  331,  354,  374,  392,  408,
     422,  435,  445,  455,  463,  470,  476,  506
};
static const int16_t K3[16] = {
    -441, -387, -333, -279, -225, -171, -117,  -63,   -9,   45,   98,  152,  206,  260,  314,  368
};
static const int16_t K4[16] = {
    -328, -273, -217, -161, -106,  -50,    5,   61,  116,  172,  228,  283,  339,  394,  450,  506
};
static const int16_t K5[16] = {
    -328, -282, -235, -189, -142,  -96,  -50,   -3,   43,   90,  136,  182,  229,  275,  322,  368
};
static const int16_t K6[16] = {
    -256, -212, -168, -123,  -79,  -35,   10,   54,   98,  143,  187,  232,  276,  320,  365,  409
};
static const int16_t K7[16] = {
    -308, -260, -212, -164, -117,  -69,  -21,   27,   75,  122,  170,  218,  266,  314,  361,  409
};
static const int16_t K8[8]  = { -256, -161,  -66,   29,  124,  219,  314,  409 };
static const int16_t K9[8]  = { -256, -176,  -96,  -15,   65,  146,  226,  307 };
static const int16_t K10[8] = { -205, -132,  -59,   14,   87,  160,  234,  307 };

static const int16_t *const K[10] = { K1, K2, K3, K4, K5, K6, K7, K8, K9, K10 };

static const uint8_t K_BITS[10] = { 5, 5, 4, 4, 4, 4, 4, 3, 3, 3 };

/* Entries 21-51 are zero; the chirp address stops at 51. */
static const uint8_t CHIRP[21] = {
    0x00, 0x03, 0x0F, 0x28, 0x4C, 0x6C, 0x71, 0x50,
    0x25, 0x26, 0x4C, 0x44, 0x1A, 0x32, 0x3B, 0x13,
    0x37, 0x1A, 0x25, 0x1F, 0x1D
};

static const uint8_t INTERP_SHIFT[8] = { 0, 3, 3, 3, 2, 2, 1, 1 };

static int16_t wrap14(int16_t v)
{
    return (int16_t)(((uint16_t)v + 0x4000u) & 0x7FFFu) - 0x4000;
}

static int16_t mul(int16_t k, int16_t v)
{
    return (int16_t)(((int32_t)k * wrap14(v)) >> 9);
}

static uint8_t read_bits(lpc_chip_t *s, uint8_t n)
{
    uint8_t v = 0;
    while (n--) {
        v <<= 1;
        if (s->byte_pos < s->len) {
            v |= (s->data[s->byte_pos] >> s->bit_pos) & 1;
            if (++s->bit_pos == 8) {
                s->bit_pos = 0;
                s->byte_pos++;
            }
        }
    }
    return v;
}

/* Reads one frame's parameters. False at the stop frame, and at the end of the data. */
static bool read_frame(lpc_chip_t *s)
{
    s->zpar = s->uv_zpar = 0;
    s->e_idx = (s->byte_pos >= s->len) ? 15 : read_bits(s, 4);
    if (s->e_idx == 15)
        return false;
    if (s->e_idx != 0) {
        uint8_t repeat = read_bits(s, 1);
        s->p_idx = read_bits(s, 6);
        s->uv_zpar = (s->p_idx == 0);
        if (!repeat) {
            for (int i = 0; i < 4; i++)
                s->k_idx[i] = read_bits(s, K_BITS[i]);
            if (s->p_idx != 0)
                for (int i = 4; i < 10; i++)
                    s->k_idx[i] = read_bits(s, K_BITS[i]);
        }
    }
    return true;
}

static void chip_start(lpc_chip_t *s, const uint8_t *data, uint16_t len)
{
    static const uint8_t k_idle[10] = { 0, 0, 0, 0, 0xF, 0xF, 0xF, 0x7, 0x7, 0x7 };

    memset(s, 0, sizeof *s);
    s->data = data;
    s->len = len;
    memcpy(s->k_idx, k_idle, sizeof k_idle);
    s->zpar = s->uv_zpar = s->old_e = s->old_p = s->inhibit = s->talk = 1;
    s->subcycle = 1;
    s->rng = 0x1FFF;
}

/* Writes one 8-bit DAC sample (-128..127). Returns 0 when speech has ended. */
static uint8_t chip_sample(lpc_chip_t *s, int8_t *dac)
{
    int8_t i;
    int8_t exc;
    int16_t y, out;

    if (s->done)
        return 0;

    if (s->ip == 0 && s->pc == 12 && s->subcycle == 1) {
        uint8_t new_unvoiced, new_silence;

        if (!read_frame(s))
            s->talk = 0;

        new_unvoiced = (s->p_idx == 0);
        new_silence = (s->e_idx == 0);
        s->inhibit = (!s->old_p && new_unvoiced) || (s->old_p && !new_unvoiced)
                  || (s->old_e && !new_silence) || (s->old_p && new_silence);
    } else if (s->subcycle == 2) {
        uint8_t shift = INTERP_SHIFT[s->ip];
        uint8_t hold = s->inhibit && s->ip != 0;

        if (s->pc == 0) {
            if (s->ip == 0)
                s->pitch_zero = 0;
            s->energy = s->zpar ? 0
                : s->energy + (hold ? 0 : (int16_t)(ENERGY[s->e_idx] - s->energy) >> shift);
        } else if (s->pc == 1) {
            s->pitch = s->zpar ? 0
                : s->pitch + (hold ? 0 : (int16_t)(PERIOD[s->p_idx] - s->pitch) >> shift);
        } else {
            uint8_t n = s->pc - 2;
            uint8_t zero = (n < 4) ? s->zpar : s->uv_zpar;
            s->k[n] = zero ? 0
                : s->k[n] + (hold ? 0 : (int16_t)(K[n][s->k_idx[n]] - s->k[n]) >> shift);
        }
    }

    if (s->old_p)
        exc = (s->rng & 1) ? -64 : 64;
    else
        exc = (s->pitch_count < 21) ? (int8_t)CHIRP[s->pitch_count] : 0;

    for (i = 0; i < 20; i++) {
        uint16_t bit = ((s->rng >> 12) ^ (s->rng >> 3) ^ (s->rng >> 2) ^ s->rng) & 1;
        s->rng = ((s->rng << 1) | bit) & 0x1FFF;
    }

    y = (int16_t)(s->prev_energy * exc) >> 3;
    for (i = 9; i >= 0; i--) {
        y = (int16_t)((uint16_t)y - (uint16_t)mul(s->k[i], s->x[i]));
        s->u[i] = y;
    }
    for (i = 9; i > 0; i--)
        s->x[i] = (int16_t)((uint16_t)s->x[i - 1] + (uint16_t)mul(s->k[i - 1], s->u[i - 1]));
    s->x[0] = s->u[0];
    s->prev_energy = s->energy;

    out = wrap14(s->u[0]);
    if (out > 2047)
        out = 2047;
    else if (out < -2048)
        out = -2048;
    *dac = (int8_t)(out >> 4);

    s->subcycle++;
    if (s->subcycle == 2 && s->pc == 12) {
        if (s->ip == 7) {
            if (s->inhibit)
                s->pitch_zero = 1;
            s->old_e = (s->e_idx == 0);
            s->old_p = (s->p_idx == 0);
            if (!s->talk) {
                s->done = 1;
                return 1;
            }
        }
        s->subcycle = 1;
        s->pc = 0;
        s->ip = (s->ip + 1) & 7;
    } else if (s->subcycle == 3) {
        s->subcycle = 1;
        s->pc++;
    }

    s->pitch_count++;
    if (s->pitch_count >= (uint16_t)s->pitch || s->pitch_zero)
        s->pitch_count = 0;
    s->pitch_count &= 0x1FF;

    return 1;
}

/* ── after the chip ───────────────────────────────────────────────────── */

/* The DAC held each sample, and a controller board put a DC blocker and a low-pass after
 * it. The response of all that to one chip sample is worked out once, at HOLD points a
 * sample, together with the filter that ends at 8 kHz. Speech is then one FIR filter over
 * the chip's samples. At 8000 Hz each output falls on a chip sample. At another clock it
 * falls between two, and the response is interpolated, for twice the work. */
#define HOLD    6                  /* steps the DAC's hold is modeled in */
#define PHASES  (10 * HOLD)        /* points of the response from one chip sample to the next */
#define AHEAD   11                 /* chip samples the response starts ahead */
#define DC_HZ   250.0              /* 1 pole: keeps speech out of the CTCSS band */
#define LPF_HZ  4000.0             /* 4 poles, Butterworth */
#define IMPULSE (HOLD * (LPC_TAPS - AHEAD + 10))

_Static_assert((LPC_TAPS & (LPC_TAPS - 1)) == 0, "the ring's index wraps with a mask");
_Static_assert(LPC_CLOCK_MAX < AUDIO_RATE * AHEAD / 10, "AHEAD covers the final filter");

static struct {
    int   clock;                          /* what it was worked out for; 0 = not yet */
    float h[PHASES + 1][LPC_TAPS];
} s_fir;

static double bessel_i0(double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; term > sum * 1e-12; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum  += term;
    }
    return sum;
}

/* A few ms on a Pi: at the start, and at the first word after a change of clock. */
void lpc_set_clock(int clock)
{
    if (s_fir.clock == clock)
        return;
    /* One held sample through the analog filters. */
    static double a[IMPULSE];
    double rate = (double)clock * HOLD;
    double k = tan(M_PI * DC_HZ / rate), x1 = 0.0, y1 = 0.0;
    for (int i = 0; i < IMPULSE; i++) {
        double x = i < HOLD ? 1.0 : 0.0;
        a[i] = y1 = (x - x1 - (k - 1.0) * y1) / (k + 1.0);
        x1 = x;
    }
    k = tan(M_PI * LPF_HZ / rate);
    for (int s = 0; s < 2; s++) {
        double damp = 2.0 * cos(M_PI * (2 * s + 1) / 8.0), n = 1.0 / (1.0 + damp * k + k * k);
        double z1 = 0.0, z2 = 0.0;
        for (int i = 0; i < IMPULSE; i++) {
            double in = a[i] * k * k * n, out = in + z1;
            z1   = 2.0 * in - 2.0 * (k * k - 1.0) * n * out + z2;
            z2   = in - (1.0 - damp * k + k * k) * n * out;
            a[i] = out;
        }
    }

    /* The final filter: a windowed sinc that cuts at half of 8 kHz, 10 output samples to
     * each side, at PHASES points a chip sample. */
    static double sinc[AHEAD * PHASES + 1];
    double half = 10.0 * clock / AUDIO_RATE * PHASES, sum = 0.0;
    for (int i = 0; i <= AHEAD * PHASES; i++) {
        double x = M_PI * i * AUDIO_RATE / ((double)clock * PHASES), r = i / half;
        sinc[i] = r > 1.0 ? 0.0 : (i ? sin(x) / x : 1.0) * bessel_i0(8.6 * sqrt(1.0 - r * r));
        if (i % (PHASES / HOLD) == 0)
            sum += i ? 2.0 * sinc[i] : sinc[i];
    }

    for (int p = 0; p <= PHASES; p++)
        for (int t = 0; t < LPC_TAPS; t++) {
            int at = (t - AHEAD) * PHASES + p;          /* time since the chip sample */
            double y = 0.0;
            for (int i = 0; i < IMPULSE; i++) {
                int d = at - i * (PHASES / HOLD);
                if (d < -AHEAD * PHASES)
                    break;
                if (d <= AHEAD * PHASES)
                    y += a[i] * sinc[abs(d)];
            }
            s_fir.h[p][t] = (float)(y / sum);
        }
    s_fir.clock = clock;
}

/* The chip speaks FRAME samples for each frame it reads, the stop frame included. */
#define FRAME 200

size_t lpc_chip_length(const uint8_t *data, size_t len)
{
    lpc_chip_t s;
    chip_start(&s, data, (uint16_t)len);
    size_t n = FRAME;
    while (read_frame(&s))
        n += FRAME;
    return n;
}

size_t lpc_chip_run(const uint8_t *data, size_t len)
{
    lpc_chip_t s;
    chip_start(&s, data, (uint16_t)len);
    size_t n = 0;
    int8_t dac;
    while (chip_sample(&s, &dac))
        n++;
    return n;
}

size_t lpc_length(size_t chip_length, int clock)
{
    return (chip_length * AUDIO_RATE + (size_t)clock / 2) / (size_t)clock;
}

void lpc_start(lpc_voice_t *v, const uint8_t *data, size_t len, int clock)
{
    lpc_set_clock(clock);
    memset(v, 0, sizeof(*v));
    v->clock = clock;
    chip_start(&v->chip, data, (uint16_t)len);
}

void lpc_next(lpc_voice_t *v, int16_t *out, size_t count, double level)
{
    for (size_t k = 0; k < count; k++) {
        while (v->in <= v->at + AHEAD) {
            int8_t dac;
            if (!chip_sample(&v->chip, &dac))
                dac = 0;
            v->ring[v->in++ % LPC_TAPS] = dac;
        }
        uint32_t new = v->at + AHEAD;
        double y;
        if (v->frac == 0) {
            const float *h = s_fir.h[0];
            float sum = 0.0f;
            for (uint32_t t = 0; t < LPC_TAPS; t++)
                sum += h[t] * v->ring[(new - t) % LPC_TAPS];
            y = sum;
        } else {
            double p = (double)v->frac * PHASES / AUDIO_RATE;
            const float *h0 = s_fir.h[(int)p], *h1 = s_fir.h[(int)p + 1];
            float s0 = 0.0f, s1 = 0.0f;
            for (uint32_t t = 0; t < LPC_TAPS; t++) {
                float d = v->ring[(new - t) % LPC_TAPS];
                s0 += h0[t] * d;
                s1 += h1[t] * d;
            }
            y = s0 + (s1 - s0) * (p - (int)p);
        }
        out[k] = sat16(y / 128.0 * level * 32767.0);

        v->frac += v->clock;
        v->at   += (uint32_t)(v->frac / AUDIO_RATE);
        v->frac %= AUDIO_RATE;
    }
}
