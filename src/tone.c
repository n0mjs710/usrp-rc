#include "tone.h"
#include "dtmf.h"

#include <math.h>

#define RAMP AUDIO_MS(5)   /* raised-cosine (Hann) attack and decay, click-free keying;
                            * and a change of level */

void tone_start(tone_gen_t *g, const tone_t *t, size_t n)
{
    double w1 = 2.0 * M_PI * t->freq1 / AUDIO_RATE, w2 = 2.0 * M_PI * t->freq2 / AUDIO_RATE;
    *g = (tone_gen_t){
        .t = *t, .n = n, .ramp = n / 2 < RAMP ? n / 2 : RAMP,
        .r1c = cos(w1), .r1s = sin(w1), .r2c = cos(w2), .r2s = sin(w2), .p1c = 1.0, .p2c = 1.0,
    };
}

/* Each frequency is a rotating phasor, its sine the imaginary part: no sin() per sample.
 * The error grows by about 1e-16 a sample, nothing over any tone's length. */
void tone_next(tone_gen_t *g, tone_duck_t *d, int16_t *out, size_t count)
{
    bool on1 = g->t.freq1 > 0, on2 = g->t.freq2 > 0;
    int active = on1 + on2;
    for (size_t k = 0; k < count; k++, g->i++) {
        double s = 0.0, t;
        if (on1) {
            s += g->p1s;
            t = g->p1c * g->r1c - g->p1s * g->r1s;
            g->p1s = g->p1c * g->r1s + g->p1s * g->r1c;
            g->p1c = t;
        }
        if (on2) {
            s += g->p2s;
            t = g->p2c * g->r2c - g->p2s * g->r2s;
            g->p2s = g->p2c * g->r2s + g->p2s * g->r2c;
            g->p2c = t;
        }
        double v = active ? s / (double)active : 0.0;
        size_t left = g->n - 1 - g->i;
        size_t edge = g->i < left ? g->i : left;
        if (edge < g->ramp)
            v *= 0.5 * (1.0 - cos(M_PI * (double)edge / (double)g->ramp));
        double amp = g->t.amp;
        if (d->at > 0.0 || d->on)
            amp += (g->t.ducked - amp) * d->at;
        d->at = d->on ? fmin(1.0, d->at + 1.0 / RAMP) : fmax(0.0, d->at - 1.0 / RAMP);
        out[k] = sat16(v * amp * 32767.0);
    }
}

bool tone_dtmf_freqs(char key, double *row, double *col)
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
