/* CTCSS decoder experiments on synthetic signals: all 51 tones, voice harmonics above
 * 300 Hz, noise, adjacent tones, off-frequency tones, reverse bursts. Builds against
 * src/fm_dsp.c for the filters. Usage: ctcss_cmp [variant] (no argument: all variants).
 * The shipped decoder is variant "g 2p40 g.8 l3 s8 c2 h1.5". */
#include "fm_dsp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <complex.h>

static const double T[] = {
    67.0, 69.3, 71.9, 74.4, 77.0, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100.0,
    103.5, 107.2, 110.9, 114.8, 118.8, 123.0, 127.3, 131.8, 136.5, 141.3, 146.2, 150.0,
    151.4, 156.7, 159.8, 162.2, 165.5, 167.9, 171.3, 173.8, 177.3, 179.9, 183.5, 186.2,
    189.9, 192.8, 196.6, 199.5, 203.5, 206.5, 210.7, 218.1, 225.7, 229.1, 233.6, 241.8,
    250.3, 254.1,
};
#define NT ((int)(sizeof(T) / sizeof(T[0])))

/* ── decoder variants ── */
typedef struct {
    const char *name;
    int    poles;      /* cascaded one-pole low-pass stages on I and Q */
    double tau;        /* each stage, s */
    double ptau;       /* total power smoothing, s */
    double open, close;
    double gate;       /* frequency gate as a fraction of the half spacing to the nearest tone; 0 = off */
    int    lag;        /* blocks for the phase-rate measurement */
    int    sub_order;  /* sub-audible low-pass order */
    int    consec;     /* gate passes in a row needed to open */
    double hold;       /* gate widening while on */
} variant_t;

typedef struct {
    variant_t v;
    fm_filter_t sub;
    double w, a, pa; double complex rot, osc; int pass;
    double complex z[8];
    double pow;
    double complex hist[64];
    int nb;
    double gate_hz;
    int on;
    double frac, off_hz;
} dec_t;

static double half_spacing(double hz)
{
    double m = 1e9;
    for (int i = 0; i < NT; i++)
        if (fabs(T[i] - hz) > 0.05 && fabs(T[i] - hz) < m)
            m = fabs(T[i] - hz);
    return m / 2.0;
}

static void dec_init(dec_t *d, const variant_t *v, double hz)
{
    memset(d, 0, sizeof(*d));
    d->v = *v;
    fm_cheby_lowpass(&d->sub, v->sub_order, 300.0);
    d->w = 2 * M_PI * hz / FM_RATE; d->rot = cexp(-I * d->w); d->osc = 1.0;
    d->a = 1.0 - exp(-1.0 / (FM_RATE * v->tau));
    d->pa = 1.0 - exp(-1.0 / (FM_RATE * v->ptau));
    d->gate_hz = v->gate * half_spacing(hz);
}

static void dec_block(dec_t *d, const double *x)
{
    for (int i = 0; i < FM_BLOCK; i++) {
        double s = fm_filter_run(&d->sub, x[i]);
        double complex m = s * d->osc;
        d->osc *= d->rot;
        for (int k = 0; k < d->v.poles; k++) {
            d->z[k] += d->a * (m - d->z[k]);
            m = d->z[k];
        }
        d->pow += d->pa * (s * s - d->pow);
    }
    d->osc /= cabs(d->osc);
    double complex z = d->z[d->v.poles - 1];
    d->frac = d->pow > 1e-12 ? 2.0 * creal(z * conj(z)) / d->pow : 0.0;
    d->hist[d->nb % 64] = z;
    d->nb++;
    d->off_hz = 0;
    bool fok = true;
    if (d->v.gate > 0) {
        if (d->nb > d->v.lag) {
            double complex p = z * conj(d->hist[(d->nb - 1 - d->v.lag) % 64]);
            d->off_hz = carg(p) / (2 * M_PI * d->v.lag * 0.02);
            fok = fabs(d->off_hz) < d->gate_hz * (d->on ? (d->v.hold > 0 ? d->v.hold : 2.0) : 1.0);
        } else
            fok = false;
    }
    d->pass = fok ? d->pass + 1 : 0;
    int need = d->v.consec > 0 ? d->v.consec : 1;
    if (d->on)
        d->on = d->frac >= d->v.close && fok;
    else
        d->on = d->frac >= d->v.open && d->pass >= need;
}

/* ── signal ── */
static uint32_t rng = 1;
static double urand(void) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0; }
static double noise(void) { return 2.0 * urand() - 1.0; }

typedef struct {
    double tone_hz, tone_amp, noise_amp;
    double tph, vph, f0ph, f0;
    long n;
    double ton_ms, toff_ms;   /* tone present in [ton, toff) */
    double jump_ms, jump_deg; int jumped;
} sig_t;

static void sig_init(sig_t *s, double hz, double amp, double nz)
{
    memset(s, 0, sizeof(*s));
    s->tone_hz = hz; s->tone_amp = amp; s->noise_amp = nz;
    s->tph = 2 * M_PI * urand();
    s->vph = 2 * M_PI * urand();
    s->toff_ms = 1e12;
}

/* Voice: 1 kHz at 0.3, and harmonics of a wandering pitch, only those at 300 Hz and up
 * (the transmitter's voice high-pass), 0.08 each. */
static void sig_block(sig_t *s, double *x)
{
    for (int i = 0; i < FM_BLOCK; i++, s->n++) {
        double t = s->n / (double)FM_RATE;
        double f0 = 140.0 + 30.0 * sin(2 * M_PI * 0.7 * t);
        s->f0ph += 2 * M_PI * f0 / FM_RATE;
        double v = 0.3 * sin(s->vph);
        s->vph += 2 * M_PI * 1000.0 / FM_RATE;
        for (int h = 2; h <= 6; h++)
            if (h * f0 >= 300.0)
                v += 0.08 * sin(h * s->f0ph);
        double ms = t * 1000.0;
        if (s->jump_ms > 0 && !s->jumped && ms >= s->jump_ms) { s->tph += s->jump_deg * M_PI / 180.0; s->jumped = 1; }
        if (ms >= s->ton_ms && ms < s->toff_ms)
            v += s->tone_amp * sin(s->tph);
        s->tph += 2 * M_PI * s->tone_hz / FM_RATE;
        v += s->noise_amp * noise();
        x[i] = v;
    }
}

/* ── tests ── */
static int detect_ms(const variant_t *v, double hz, double amp, double nz)
{
    dec_t d; sig_t s; double x[FM_BLOCK];
    dec_init(&d, v, hz); sig_init(&s, hz, amp, nz);
    for (int b = 0; b < 150; b++) {
        sig_block(&s, x); dec_block(&d, x);
        if (d.on) return (b + 1) * 20;
    }
    return -1;
}

static int close_ms(const variant_t *v, double hz, double amp, double nz)
{
    dec_t d; sig_t s; double x[FM_BLOCK];
    dec_init(&d, v, hz); sig_init(&s, hz, amp, nz);
    s.toff_ms = 1500;
    for (int b = 0; b < 200; b++) {
        sig_block(&s, x); dec_block(&d, x);
        if (b >= 75 && !d.on) return (b - 75 + 1) * 20;
    }
    return -1;
}

/* Decoder on `hz`, the signal on `other` for 3 s: blocks with the decoder on. */
static int false_blocks(const variant_t *v, double hz, double other, double amp, double nz, double *maxf)
{
    dec_t d; sig_t s; double x[FM_BLOCK];
    dec_init(&d, v, hz); sig_init(&s, other, amp, nz);
    int n = 0;
    for (int b = 0; b < 150; b++) {
        sig_block(&s, x); dec_block(&d, x);
        if (b > 10 && d.frac > *maxf) *maxf = d.frac;
        n += d.on;
    }
    return n;
}

static int offfreq_ms(const variant_t *v, double hz, double pct)
{
    dec_t d; sig_t s; double x[FM_BLOCK];
    dec_init(&d, v, hz); sig_init(&s, hz * (1 + pct / 100.0), 0.05, 0.02);
    int found = -1, drops = 0;
    for (int b = 0; b < 150; b++) {
        sig_block(&s, x); dec_block(&d, x);
        if (d.on && found < 0) found = (b + 1) * 20;
        if (found > 0 && !d.on) drops++;
    }
    return drops ? -2 : found;
}

/* Tone 1.5 s, then a phase step: ms until the decoder drops, -1 if it holds through 180 ms. */
static int burst_ms(const variant_t *v, double hz, double deg)
{
    dec_t d; sig_t s; double x[FM_BLOCK];
    dec_init(&d, v, hz); sig_init(&s, hz, 0.05, 0.02);
    s.jump_ms = 1500; s.jump_deg = deg;
    for (int b = 0; b < 84; b++) {
        sig_block(&s, x); dec_block(&d, x);
        if (b >= 75 && !d.on) return (b - 75 + 1) * 20;
    }
    return -1;
}

static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void evaluate(const variant_t *v)
{
    int det[NT * 4], nd = 0, miss = 0;
    for (int i = 0; i < NT; i++)
        for (int r = 0; r < 4; r++) {
            int t = detect_ms(v, T[i], 0.05, 0.02);
            if (t < 0) miss++; else det[nd++] = t;
        }
    qsort(det, nd, sizeof(int), cmp);

    int wdet[NT], nw = 0, wmiss = 0;
    for (int i = 0; i < NT; i++) {
        int t = detect_ms(v, T[i], 0.05, 0.5);
        if (t < 0) wmiss++; else wdet[nw++] = t;
    }
    qsort(wdet, nw, sizeof(int), cmp);

    int lo_det[NT], nl = 0, lmiss = 0;
    for (int i = 0; i < NT; i++) {
        int t = detect_ms(v, T[i], 0.015, 0.02);
        if (t < 0) lmiss++; else lo_det[nl++] = t;
    }
    qsort(lo_det, nl, sizeof(int), cmp);

    /* adjacent tones, both sides, two levels */
    int adj_pairs = 0, adj_false = 0;
    double adj_max = 0;
    char worst[64] = "";
    for (int i = 0; i < NT; i++)
        for (int side = -1; side <= 1; side += 2) {
            int j = i + side;
            if (j < 0 || j >= NT) continue;
            for (int lvl = 0; lvl < 2; lvl++) {
                double mf = 0;
                int fb = false_blocks(v, T[i], T[j], lvl ? 0.1 : 0.05, 0.02, &mf);
                adj_pairs++;
                if (fb) {
                    adj_false++;
                    if (!worst[0]) snprintf(worst, sizeof(worst), "%.1f<-%.1f", T[i], T[j]);
                }
                if (mf > adj_max) adj_max = mf;
            }
        }

    /* no tone: voice and heavy noise, 6 tones x 10 s */
    int nf = 0;
    for (int k = 0; k < 6; k++) {
        double mf = 0;
        for (int rep = 0; rep < 3; rep++)
            nf += false_blocks(v, T[k * 9], 1.0, 0.0, 0.5, &mf) > 0;
    }

    int cl[NT], nc = 0;
    for (int i = 0; i < NT; i++) { int t = close_ms(v, T[i], 0.05, 0.02); if (t > 0) cl[nc++] = t; }
    qsort(cl, nc, sizeof(int), cmp);

    int off2 = 0, off5 = 0, off5n = 0;
    for (int i = 0; i < NT; i++) {
        for (int sg = -1; sg <= 1; sg += 2) {
            off2 += offfreq_ms(v, T[i], 0.2 * sg) < 0;
            int t = offfreq_ms(v, T[i], 0.5 * sg);
            off5 += t < 0;
            off5n += t == -2;
        }
    }
    int rb[NT], nr = 0, rbmiss = 0;
    for (int i = 0; i < NT; i++) { int t = burst_ms(v, T[i], -120); if (t < 0) rbmiss++; else rb[nr++] = t; }
    qsort(rb, nr, sizeof(int), cmp);
    printf("%-26s off-freq fail .2%%: %d/100 .5%%: %d/100 (%d drops)  rev-burst drop %d ms (held %d)\n",
           v->name, off2, off5, off5n, nr ? rb[nr / 2] : -1, rbmiss);
    printf("%-26s det %3d/%3d ms (miss %d)  weak-snr %3d/%3d (miss %2d)  low-lvl %3d/%3d (miss %2d)  "
           "close %3d  adj false %2d/%d max %.2f %s  notone %d\n",
           v->name, nd ? det[nd / 2] : -1, nd ? det[nd - 1] : -1, miss,
           nw ? wdet[nw / 2] : -1, nw ? wdet[nw - 1] : -1, wmiss,
           nl ? lo_det[nl / 2] : -1, nl ? lo_det[nl - 1] : -1, lmiss,
           nc ? cl[nc / 2] : -1, adj_false, adj_pairs, adj_max, worst, nf);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    variant_t V[] = {
        {"base 2p100 s4",            2, 0.100, 0.100, 0.30, 0.15, 0, 0, 4, 0, 0},
        {"base 2p100 s8",            2, 0.100, 0.100, 0.30, 0.15, 0, 0, 8, 0, 0},
        {"g 2p60 g1 l2 s8",          2, 0.060, 0.060, 0.30, 0.15, 1.0, 2, 8, 1, 0},
        {"g 2p40 g.8 l3 s8 c2",      2, 0.040, 0.040, 0.30, 0.15, 0.8, 3, 8, 2, 0},
        {"g 2p40 g.8 l3 s8 c2 h1.5", 2, 0.040, 0.040, 0.30, 0.15, 0.8, 3, 8, 2, 1.5},
        {"g 2p40 g.7 l3 s8 c2 h1.5", 2, 0.040, 0.040, 0.30, 0.15, 0.7, 3, 8, 2, 1.5},
        {"g 2p40 g.8 l3 s8 c2 o.2",  2, 0.040, 0.040, 0.20, 0.10, 0.8, 3, 8, 2, 0},
        {"g 2p45 g.8 l3 s8 c2",      2, 0.045, 0.045, 0.30, 0.15, 0.8, 3, 8, 2, 0},
        {"g 2p40 g.8 l4 s8 c2",      2, 0.040, 0.040, 0.30, 0.15, 0.8, 4, 8, 2, 0},
    };
    int n = sizeof(V) / sizeof(V[0]);
    if (argc > 2) {   /* long falsing: variant, seconds per tone, noise */
        const variant_t *v = &V[atoi(argv[1])];
        int secs = atoi(argv[2]); double nz = atof(argv[3]);
        int opens = 0, blocks = 0, total = 0;
        for (int i = 0; i < NT; i += 5) {
            dec_t d; sig_t sg; double x[FM_BLOCK];
            dec_init(&d, v, T[i]); sig_init(&sg, 1.0, 0.0, nz);
            int was = 0;
            for (int b = 0; b < secs * 50; b++) {
                sig_block(&sg, x); dec_block(&d, x);
                if (d.on && !was) opens++;
                blocks += d.on; was = d.on; total++;
            }
        }
        printf("%-26s noise %.2f: %d false opens, %d blocks on, in %d s\n", v->name, nz, opens, blocks, total / 50);
        int fails = 0;
        for (int i = 0; i < NT; i++) for (int sgn = -1; sgn <= 1; sgn += 2) {
            int t = offfreq_ms(v, T[i], 0.5 * sgn);
            if (t < 0) { printf("   0.5%% fail: %.1f %+d (%d)\n", T[i], sgn, t); fails++; }
        }
        return 0;
    }
    if (argc > 1) { int i = atoi(argv[1]); if (i < n) evaluate(&V[i]); return 0; }
    for (int i = 0; i < n; i++)
        evaluate(&V[i]);
    return 0;
}
