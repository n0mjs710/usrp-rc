/* Capture analysis (usage: spectrum FILE.wav ...): levels, clipping, band powers, spectrum, and the 1 ms quieting
 * series as the squelch sees it. */
#include "fm_dsp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double band_db(const double *x, long n, double lo, double hi)
{
    fm_filter_t h, l;
    fm_cheby_highpass(&h, 8, lo);
    fm_cheby_lowpass(&l, 8, hi);
    double p = 0;
    for (long i = 0; i < n; i++) {
        double y = fm_filter_run(&l, fm_filter_run(&h, x[i]));
        if (i > 2400) p += y * y;
    }
    return 10 * log10(p / (n - 2400) + 1e-20);
}

/* Goertzel power of a tone, dBFS (sine at full scale = 0 dB) */
static double tone_db(const double *x, long n, double hz)
{
    double w = 2 * M_PI * hz / FM_RATE, c = 2 * cos(w), s1 = 0, s2 = 0;
    for (long i = 0; i < n; i++) {
        double s = x[i] + c * s1 - s2;
        s2 = s1; s1 = s;
    }
    double p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 10 * log10(p / (n * n / 4.0) + 1e-20);
}

static void quieting(const double *x, long n, double tau, double ref)
{
    fm_filter_t h, l;
    fm_cheby_highpass(&h, 4, 5000.0);
    fm_cheby_lowpass(&l, 4, 9000.0);
    double a = 1.0 - exp(-1.0 / (FM_RATE * tau)), p = 0;
    int m = (int)(n / 24);
    double *q = malloc(sizeof(double) * m);
    int k = 0;
    for (long i = 0; i < n; i++) {
        double y = fm_filter_run(&l, fm_filter_run(&h, x[i]));
        p += a * (y * y - p);
        if (i % 24 == 23 && i > 4800)
            q[k++] = ref - 10 * log10(p + 1e-20);
    }
    qsort(q, k, sizeof(double), cmpd);
    printf("    tau %4.0f ms: quieting min %6.1f  p1 %6.1f  p10 %6.1f  median %6.1f  p90 %6.1f  max %6.1f dB\n",
           tau * 1000, q[0], q[k / 100], q[k / 10], q[k / 2], q[k * 9 / 10], q[k - 1]);
    free(q);
}

int main(int argc, char **argv)
{
    for (int f = 1; f < argc; f++) {
        FILE *fp = fopen(argv[f], "rb");
        fseek(fp, 0, SEEK_END);
        long n = (ftell(fp) - 44) / 2;
        fseek(fp, 44, SEEK_SET);
        short *s = malloc(n * 2);
        n = fread(s, 2, n, fp);
        fclose(fp);
        double *x = malloc(n * sizeof(double));
        double sum = 0, pk = 0;
        long clip = 0;
        for (long i = 0; i < n; i++) {
            x[i] = s[i] / 32768.0;
            sum += x[i] * x[i];
            if (fabs(x[i]) > pk) pk = fabs(x[i]);
            if (abs(s[i]) >= 32700) clip++;
        }
        printf("%s: rms %.1f dBFS  peak %.3f  clipped %ld samples\n", argv[f],
               10 * log10(sum / n), pk, clip);
        printf("    bands dBFS: 0-300 %.1f  300-3k %.1f  3-5k %.1f  5-9k %.1f  9-11.5k %.1f\n",
               band_db(x, n, 20, 300), band_db(x, n, 300, 3000), band_db(x, n, 3000, 5000),
               band_db(x, n, 5000, 9000), band_db(x, n, 9000, 11500));
        printf("    tones dBFS:");
        double T[] = {1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 50, 60, 100, 127.3};
        for (int t = 0; t < 13; t++)
            printf(" %g:%.0f", T[t], tone_db(x, n, T[t]));
        printf("\n");
        /* coarse spectrum, 500 Hz bands */
        printf("    spectrum (500 Hz bands, dBFS):");
        for (double lo = 500; lo < 11500; lo += 500)
            printf(" %.0f", band_db(x, n, lo, lo + 500));
        printf("\n");
        quieting(x, n, 0.003, -20.0);
        quieting(x, n, 0.010, -20.0);
        quieting(x, n, 0.020, -20.0);
        /* time series of 5-9k power, 50 ms steps, first 2 s */
        fm_filter_t h, l;
        fm_cheby_highpass(&h, 4, 5000.0);
        fm_cheby_lowpass(&l, 4, 9000.0);
        printf("    5-9k each 100 ms (dBFS):");
        double p = 0; int c = 0;
        for (long i = 0; i < n; i++) {
            double y = fm_filter_run(&l, fm_filter_run(&h, x[i]));
            p += y * y;
            if (++c == 2400) { printf(" %.0f", 10 * log10(p / c + 1e-20)); p = 0; c = 0; }
        }
        printf("\n");
        free(x); free(s);
    }
    return 0;
}
