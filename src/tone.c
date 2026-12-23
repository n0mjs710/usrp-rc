#include "tone.h"
#include "dtmf.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define ATTACK_S 0.005   /* 5 ms raised-cosine attack/decay, click-free keying */

int16_t *tone_render(double freq1, double freq2, int ms, double amp, size_t *out_n)
{
    *out_n = 0;
    size_t n = ms > 0 ? (size_t)AUDIO_MS(ms) : 0;
    int16_t *out = n ? malloc(n * sizeof(int16_t)) : NULL;
    if (!out)
        return NULL;

    int active = (freq1 > 0) + (freq2 > 0);
    /* Each tone a rotating phasor, its sine the imaginary part: no sin() per sample.
     * The error grows by about 1e-16 a sample, nothing over any tone's length. */
    double w1 = 2.0 * M_PI * freq1 / AUDIO_RATE, w2 = 2.0 * M_PI * freq2 / AUDIO_RATE;
    double r1c = cos(w1), r1s = sin(w1), r2c = cos(w2), r2s = sin(w2);
    double p1c = 1.0, p1s = 0.0, p2c = 1.0, p2s = 0.0;
    /* Raised-cosine (Hann) attack and decay. */
    size_t ramp_n = (size_t)(ATTACK_S * AUDIO_RATE);
    if (ramp_n > n / 2)
        ramp_n = n / 2;
    for (size_t i = 0; i < n; i++) {
        if (!active) {
            out[i] = 0;
            continue;
        }
        double s = 0.0, t;
        if (freq1 > 0) {
            s += p1s;
            t = p1c * r1c - p1s * r1s; p1s = p1c * r1s + p1s * r1c; p1c = t;
        }
        if (freq2 > 0) {
            s += p2s;
            t = p2c * r2c - p2s * r2s; p2s = p2c * r2s + p2s * r2c; p2c = t;
        }
        double v = s / (double)active;
        size_t edge = i < ramp_n ? i : n - 1 - i < ramp_n ? n - 1 - i : ramp_n;
        if (edge < ramp_n)
            v *= 0.5 * (1.0 - cos(M_PI * (double)edge / (double)ramp_n));
        out[i] = sat16(v * amp * 32767.0);
    }
    *out_n = n;
    return out;
}

static bool dtmf_freqs(char key, double *row, double *col)
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (DTMF_KEYS[r][c] == key) {
                *row = DTMF_LOW_HZ[r];
                *col = DTMF_HIGH_HZ[c];
                return true;
            }
    return false;
}

int16_t *tone_render_dtmf(const char *keys, int lead_ms, int tone_ms, int gap_ms,
                          int trail_ms, double amp, size_t *out_n)
{
    size_t per_ms = AUDIO_RATE / 1000;
    size_t nkeys = strlen(keys);
    size_t cap = per_ms * ((size_t)lead_ms + nkeys * (size_t)(tone_ms + gap_ms) + (size_t)trail_ms);
    int16_t *out = cap ? calloc(cap, sizeof(int16_t)) : NULL;
    *out_n = 0;
    if (!out)
        return NULL;

    size_t n = per_ms * (size_t)lead_ms;
    for (size_t i = 0; i < nkeys; i++) {
        double row, col;
        if (!dtmf_freqs(keys[i], &row, &col))
            continue;
        size_t len;
        int16_t *t = tone_render(row, col, tone_ms, amp, &len);
        if (t) {
            memcpy(out + n, t, len * sizeof(int16_t));
            free(t);
            n += len;
        }
        if (i + 1 < nkeys)
            n += per_ms * (size_t)gap_ms;
    }
    *out_n = n + per_ms * (size_t)trail_ms;
    return out;
}
