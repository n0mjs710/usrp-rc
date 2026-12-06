/* CTCSS decode on bench captures: the shipped decoder (fm_dsp) against the MMDVM
 * firmware method, on the same raw codec audio (24000 Hz, mono, 16-bit WAV).
 *
 *   ctcss_replay HZ FILE...
 *
 * Shipped: each change of the decode, with its time, the tone fraction and the measured
 * frequency error; then the share of the file decoded.
 * MMDVM (FMCTCSSRX.cpp): a Goertzel at HZ over 6000 samples (250 ms, 4 Hz wide), cleared
 * each block, one decision each block against an absolute level. Shown as the tone
 * amplitude of each block in dBFS: the threshold is a setting in MMDVM, so the levels
 * show where one would have to go. */
#include "fm_dsp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define MMDVM_N 6000

static short *load(const char *fn, long *n)
{
    FILE *fp = fopen(fn, "rb");
    if (!fp) { *n = 0; return NULL; }
    fseek(fp, 0, SEEK_END);
    *n = (ftell(fp) - 44) / 2;
    fseek(fp, 44, SEEK_SET);
    short *s = malloc(*n * 2);
    *n = (long)fread(s, 2, *n, fp);
    fclose(fp);
    return s;
}

static void shipped(const short *s, long n, double hz)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = hz, .tone_open = 0.3,
                        .tone_close = 0.15, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t out[FM_FRAME];
    fm_rx_status_t st;
    bool was = false;
    long on_blocks = 0, blocks = n / FM_BLOCK;
    double fsum = 0;
    for (long b = 0; b < blocks; b++) {
        fm_rx_process(&r, s + b * FM_BLOCK, out, &st);
        fsum += r.tone_frac;
        if (st.tone != was)
            printf("    %7.2f s  %-7s  fraction %.2f  offset %+.2f Hz\n",
                   (b + 1) * 0.020, st.tone ? "DECODED" : "LOST", r.tone_frac, r.tone_off_hz);
        was = st.tone;
        on_blocks += st.tone;
    }
    printf("    decoded %.0f%% of the file, mean fraction %.2f\n",
           100.0 * on_blocks / (blocks ? blocks : 1), fsum / (blocks ? blocks : 1));
}

static void mmdvm(const short *s, long n, double hz)
{
    double coeff = 2.0 * cos(2.0 * M_PI * hz / FM_RATE);
    printf("    MMDVM tone each 250 ms (dBFS):");
    for (long b = 0; b + MMDVM_N <= n; b += MMDVM_N) {
        double q0 = 0, q1 = 0, q2;
        for (int i = 0; i < MMDVM_N; i++) {
            q2 = q1; q1 = q0;
            q0 = coeff * q1 - q2 + s[b + i] / 32768.0;
        }
        double p = q0 * q0 + q1 * q1 - coeff * q0 * q1;
        double amp = 2.0 * sqrt(p > 0 ? p : 0) / MMDVM_N;
        if ((b / MMDVM_N) % 20 == 0)
            printf("\n     ");
        printf(" %4.0f", 20.0 * log10(amp + 1e-9));
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s HZ FILE...\n", argv[0]);
        return 1;
    }
    double hz = atof(argv[1]);
    for (int i = 2; i < argc; i++) {
        long n;
        short *s = load(argv[i], &n);
        if (!s) { printf("%s: cannot read\n", argv[i]); continue; }
        printf("%s (decoding %.1f Hz, %.1f s)\n", argv[i], hz, n / (double)FM_RATE);
        shipped(s, n, hz);
        mmdvm(s, n, hz);
        free(s);
    }
    return 0;
}
