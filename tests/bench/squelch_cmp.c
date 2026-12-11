/* Noise squelch candidates on a set of bench captures (see README.md for the names): sensitivity near threshold, wobble with no
 * signal, and voice spill. Readings are noise levels in dB; quieting = ref - level.
 *
 * Envelope methods: band-pass (4th order Chebyshev, as in fm_dsp), rectifier, 20 ms RC,
 * a reading each 1 ms.
 * MMDVM: Goertzel at 4500 Hz over 60 samples (2.5 ms), cleared each block; it opens after
 * 10 quiet blocks in a row, so its effective reading is the noisiest of the last 10. */
#include "fm_dsp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; double lo, hi; bool mmdvm; } method_t;

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static short *load(const char *fn, long *n)
{
    FILE *fp = fopen(fn, "rb");
    if (!fp) { *n = 0; return NULL; }
    fseek(fp, 0, SEEK_END);
    *n = (ftell(fp) - 44) / 2;
    fseek(fp, 44, SEEK_SET);
    short *s = malloc(*n * 2);
    *n = fread(s, 2, *n, fp);
    fclose(fp);
    return s;
}

/* Noise readings (dB) for a capture. Returns the count. */
static const char *dir = ".";

static int readings(const method_t *m, const char *name, double *out)
{
    char fn[512];
    snprintf(fn, sizeof(fn), "%s/%s", dir, name);
    long n;
    short *s = load(fn, &n);
    if (!s) return 0;
    int k = 0;
    if (!m->mmdvm) {
        fm_filter_t h, l;
        fm_cheby_highpass(&h, 4, m->lo);
        fm_cheby_lowpass(&l, 4, m->hi);
        double a = 1 - exp(-1.0 / (FM_RATE * 0.020)), e = 0;
        for (long i = 0; i < n; i++) {
            double y = fm_filter_run(&l, fm_filter_run(&h, s[i] / 32768.0));
            e += a * (fabs(y) - e);
            if (i % 24 == 23 && i > 4800)
                out[k++] = 20 * log10(e * sqrt(M_PI / 2) + 1e-20);
        }
    } else {
        double w = 2 * M_PI * 4500.0 / FM_RATE, c = 2 * cos(w);
        double q0 = 0, q1 = 0, blk[10];
        int nb = 0;
        for (long i = 0; i < n; i++) {
            double q2 = q1;
            q1 = q0;
            q0 = c * q1 - q2 + s[i] / 32768.0;
            if (i % 60 == 59) {
                double p = q0 * q0 + q1 * q1 - c * q0 * q1;
                q0 = q1 = 0;
                blk[nb % 10] = 10 * log10(p + 1e-20);
                nb++;
                if (nb >= 10 && i > 4800) {
                    double mx = -1e9;
                    for (int j = 0; j < 10; j++)
                        if (blk[j] > mx) mx = blk[j];
                    out[k++] = mx;
                }
            }
        }
    }
    free(s);
    return k;
}

static double pct(double *v, int n, double p)
{
    qsort(v, n, sizeof(double), cmpd);
    return v[(int)(p * (n - 1))];
}

static double mean_pow_db(double *v, int n)
{
    double s = 0;
    for (int i = 0; i < n; i++) s += pow(10, v[i] / 10);
    return 10 * log10(s / n);
}

int main(int argc, char **argv)
{
    if (argc > 1)
        dir = argv[1];
    static const method_t M[] = {
        {"env 3.0-4.0 kHz", 3000, 4000, false},
        {"env 4.0-5.0 kHz", 4000, 5000, false},
        {"env 4.5-6.0 kHz", 4500, 6000, false},
        {"env 5.0-9.0 kHz", 5000, 9000, false},
        {"MMDVM 4.5 kHz bin", 0, 0, true},
    };
    static const char *LV[] = {"0.2uv.wav", "0.3uv.wav", "0.4uv.wav"};
    static double v[400000];

    printf("%-18s %9s | %-23s | %-28s | %s\n", "method", "no-sig", "quieting .2/.3/.4 uV",
           "voice spill vs ref (p50/p99)", "voice at .2/.3/.4 uV (p1)");
    for (size_t mi = 0; mi < sizeof(M) / sizeof(M[0]); mi++) {
        const method_t *m = &M[mi];
        int n = readings(m, "no_signal.wav", v);
        double ref = 0;
        for (int i = 0; i < n; i++) ref += v[i];
        ref /= n;
        double nsmax = pct(v, n, 1.0) - ref;   /* noisiest-looking quiet reading */
        double nsq = ref - pct(v, n, 0.0);     /* most quieting with no signal */

        double lvq[3], lvp[3];
        for (int L = 0; L < 3; L++) {
            n = readings(m, LV[L], v);
            lvq[L] = ref - pct(v, n, 0.5);
            lvp[L] = mean_pow_db(v, n);
        }

        printf("%-18s +%4.1f dB  |", m->name, nsq);
        (void)nsmax;
        for (int L = 0; L < 3; L++) printf(" %5.1f", lvq[L]);
        printf("       |");

        n = readings(m, "strong_voice.wav", v);
        if (!n) { printf(" (no voice capture yet)\n"); continue; }
        double sp50 = pct(v, n, 0.5) - ref, sp99 = pct(v, n, 0.99) - ref;
        printf(" %6.1f / %6.1f dB         |", sp50, sp99);
        /* voice on a weak signal: spill power (p99 reading) adds to that level's noise */
        for (int L = 0; L < 3; L++) {
            double p = pow(10, lvp[L] / 10) + pow(10, (ref + sp99) / 10);
            printf(" %5.1f", ref - 10 * log10(p));
        }
        printf("\n");
        n = readings(m, "strong_3k.wav", v);
        if (n) printf("%-18s 3 kHz tone at full deviation: %.1f dB vs ref\n", "", pct(v, n, 0.5) - ref);
    }
    return 0;
}
