/* Measures src/fm_dsp.c: filter responses with sine waves, the noise squelch with
 * synthetic discriminator noise, CTCSS decode and generation, and the reverse burst. */

#include "test.h"
#include "../src/fm_dsp.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>



static uint32_t rng = 12345;
static double noise(void)   /* uniform, -1..1 */
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (double)rng / 2147483648.0 - 1.0;
}

static const fm_rx_config_t RX_FLAT_DISC = {
    .discriminator = true, .gain = 1.0,
};

/* Sine at hz, amplitude amp (fraction of full scale), through rx; output RMS in dB
 * relative to the input RMS, after 0.5 s to settle. */
static double rx_response(const fm_rx_config_t *c, double hz, double amp)
{
    fm_rx_t r;
    fm_rx_init(&r, c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double ph = 0, sum = 0;
    int n = 0;
    for (int b = 0; b < 100; b++) {
        for (int i = 0; i < FM_BLOCK; i++) {
            in[i] = (int16_t)lrint(amp * 32767.0 * sin(ph));
            ph += 2 * M_PI * hz / FM_RATE;
        }
        fm_rx_process(&r, in, out, &st);
        if (b >= 25)
            for (int j = 0; j < AUDIO_FRAME; j++, n++)
                sum += (double)out[j] * out[j];
    }
    double rms_in = amp * 32767.0 / sqrt(2.0);
    return 20.0 * log10(sqrt(sum / n) / rms_in + 1e-12);
}

static double tx_response(const fm_tx_config_t *c, double hz, double amp, double *peak)
{
    fm_tx_t t;
    fm_tx_init(&t, c);
    int16_t in[AUDIO_FRAME], out[2 * FM_BLOCK];
    double ph = 0, sum = 0, pk = 0;
    int n = 0;
    for (int b = 0; b < 100; b++) {
        for (int j = 0; j < AUDIO_FRAME; j++) {
            in[j] = (int16_t)lrint(amp * 32767.0 * sin(ph));
            ph += 2 * M_PI * hz / 8000.0;
        }
        fm_tx_process(&t, in, FM_TONE_ON, out);
        if (b >= 25)
            for (int i = 0; i < FM_BLOCK; i++, n++) {
                int16_t v = out[2 * i];   /* main, left */
                sum += (double)v * v;
                if (abs(v) > pk)
                    pk = abs(v);
            }
    }
    if (peak)
        *peak = pk / 32767.0;
    return 20.0 * log10(sqrt(sum / n) / (amp * 32767.0 / sqrt(2.0)) + 1e-12);
}

static void test_filter_design(void)
{
    printf("filter design\n");
    fm_filter_t f;
    fm_cheby_highpass(&f, 4, 5000.0);
    double hp = 20 * log10(fm_filter_gain(&f, 7000.0)), hs = 20 * log10(fm_filter_gain(&f, 2500.0));
    fm_cheby_lowpass(&f, 4, 300.0);
    double lp = 20 * log10(fm_filter_gain(&f, 150.0)), ls = 20 * log10(fm_filter_gain(&f, 1000.0));
    printf("    high-pass 5 kHz: 7 kHz %.1f, 2.5 kHz %.1f dB; low-pass 300 Hz: 150 Hz %.1f, 1 kHz %.1f dB\n",
           hp, hs, lp, ls);
    check(fabs(hp) < 0.6 && hs < -30, "a high-pass above 1 kHz has 0 dB in its passband");
    check(fabs(lp) < 0.6 && ls < -30, "a low-pass below 1 kHz has 0 dB in its passband");
}

static void test_rx_filters(void)
{
    printf("receive filters, discriminator audio\n");
    double r1k = rx_response(&RX_FLAT_DISC, 1000, 0.3);
    double r500 = rx_response(&RX_FLAT_DISC, 500, 0.3);
    double r2k = rx_response(&RX_FLAT_DISC, 2000, 0.3);
    double r250 = rx_response(&RX_FLAT_DISC, 250, 0.3);
    double r150 = rx_response(&RX_FLAT_DISC, 150, 0.3);
    double r4k2 = rx_response(&RX_FLAT_DISC, 4200, 0.3);
    double r5k = rx_response(&RX_FLAT_DISC, 5000, 0.3);
    printf("    1k %.1f  500 %.1f  2k %.1f  250 %.1f  150 %.1f  4k2 %.1f  5k %.1f dB\n",
           r1k, r500, r2k, r250, r150, r4k2, r5k);
    check(fabs(r1k + 8.9) < 1.0, "1 kHz at about -9 dB: de-emphasis is 0 dB at 300 Hz");
    check(fabs(r500 - r1k - 6.0) < 1.5, "de-emphasis: 500 Hz is about +6 dB");
    check(fabs(r2k - r1k + 6.0) < 1.5, "de-emphasis: 2 kHz is about -6 dB");
    check(r250 < -25.0, "CTCSS high-pass: 250 Hz is below -25 dB");
    check(r150 < -60.0, "CTCSS high-pass: 150 Hz is below -60 dB");
    check(r4k2 < -40.0, "anti-alias: 4.2 kHz is below -40 dB");
    check(r5k < -45.0, "anti-alias: 5 kHz is below -45 dB");

    double worst = -100, worst_hz = 0;
    for (double hz = 100; hz <= 6000; hz += 25) {
        double g = rx_response(&RX_FLAT_DISC, hz, 0.3);
        if (g > worst) { worst = g; worst_hz = hz; }
    }
    printf("    highest gain %.2f dB at %.0f Hz\n", worst, worst_hz);
    check(worst < 0.1, "receive never gains: no clipping of our own making");

    printf("receive filters, processed audio\n");
    fm_rx_config_t p = {.discriminator = false, .gain = 1.0};
    double p1k = rx_response(&p, 1000, 0.3), p2k = rx_response(&p, 2000, 0.3);
    double p300 = rx_response(&p, 300, 0.3), p4k2 = rx_response(&p, 4200, 0.3);
    printf("    1k %.1f  2k %.1f  300 %.1f  4k2 %.1f dB\n", p1k, p2k, p300, p4k2);
    check(fabs(p1k) < 0.6 && fabs(p2k) < 0.6 && fabs(p300) < 0.6, "flat 300-2000 Hz");
    check(p1k < 0.05 && p2k < 0.05 && p300 < 0.05, "no gain above 0 dB");
    check(p4k2 < -40.0, "anti-alias: 4.2 kHz is below -40 dB");
}

static void test_tx_filters(void)
{
    printf("transmit, pre-emphasis, with a tone (level 0: the high-pass only)\n");
    fm_tx_config_t c = {.preemphasis = true, .tone_hz = 100.0, .tone_level = 0.0};
    double t1k = tx_response(&c, 1000, 0.2, NULL), t2k = tx_response(&c, 2000, 0.2, NULL);
    double t500 = tx_response(&c, 500, 0.2, NULL), t150 = tx_response(&c, 150, 0.2, NULL);
    printf("    1k %.1f  500 %.1f  2k %.1f  150 %.1f dB\n", t1k, t500, t2k, t150);
    check(t1k > -1.0 && t1k < 0.1, "1 kHz within the filter ripple of 0 dB");
    check(fabs(t2k - t1k - 6.0) < 1.5, "pre-emphasis: 2 kHz is about +6 dB");
    check(fabs(t500 - t1k + 6.0) < 1.5, "pre-emphasis: 500 Hz is about -6 dB");
    check(t150 < -50.0, "voice high-pass: 150 Hz is below -50 dB");

    fm_tx_config_t u = {0};
    double u2k = tx_response(&u, 2000, 0.2, NULL), u150 = tx_response(&u, 150, 0.2, NULL);
    printf("    unprocessed: 2k %.1f  150 %.1f dB\n", u2k, u150);
    check(fabs(u2k) < 0.6, "unprocessed: 2 kHz at 0 dB");
    check(fabs(u150) < 0.6, "unprocessed, no tone: no high-pass, 150 Hz at 0 dB");

    c.limit = 0.3;
    double pk;
    tx_response(&c, 2500, 0.5, &pk);
    printf("    limiter at 0.30, 2.5 kHz at 0.5 in: peak %.3f\n", pk);
    /* Clipped hard, a tone becomes a square wave; the splatter filter leaves its
     * fundamental, 4/pi of the clip level. */
    check(pk < 0.3 * 4.0 / M_PI * 1.05, "limiter: peak within 4/pi of the limit");
}

/* Complex correlation of one channel of stereo output with the tone: amplitude and phase.
 * ch 0 = left (main), 1 = right (aux). */
static void tone_measure(const int16_t *x, int ch, double hz, long start, double *amp, double *ph)
{
    double re = 0, im = 0;
    int n = FM_BLOCK;
    for (int i = 0; i < n; i++) {
        double w = 2 * M_PI * hz * (double)(start + i) / FM_RATE;
        re += x[2 * i + ch] * cos(w);
        im -= x[2 * i + ch] * sin(w);
    }
    *amp = 2.0 * sqrt(re * re + im * im) / n / 32767.0;
    *ph = atan2(im, re) * 180.0 / M_PI;
}

static void test_tx_tone(void)
{
    printf("transmit CTCSS\n");
    fm_tx_config_t c = {.preemphasis = true, .tone_hz = 100.0, .tone_level = 0.1,
                        .reverse_deg = -120.0};
    fm_tx_t t;
    fm_tx_init(&t, &c);
    int16_t out[2 * FM_BLOCK];
    double a, p1, p2;
    long s = 0;
    for (int b = 0; b < 10; b++, s += FM_BLOCK)
        fm_tx_process(&t, NULL, FM_TONE_ON, out);
    tone_measure(out, 0, 100.0, s - FM_BLOCK, &a, &p1);
    printf("    100 Hz level %.3f\n", a);
    check(fabs(a - 0.1) < 0.01, "tone level 0.1");

    fm_tx_process(&t, NULL, FM_TONE_REVERSE, out);
    tone_measure(out, 0, 100.0, s, &a, &p2);
    double d = fmod(p2 - p1 + 540.0, 360.0) - 180.0;
    printf("    reverse burst: phase step %.1f deg\n", d);
    check(fabs(d + 120.0) < 3.0, "reverse burst shifts the phase -120 deg");
    s += FM_BLOCK;

    fm_tx_process(&t, NULL, FM_TONE_REVERSE, out);
    tone_measure(out, 0, 100.0, s, &a, &p1);
    d = fmod(p1 - p2 + 540.0, 360.0) - 180.0;
    check(fabs(d) < 3.0, "the burst is one step, then the tone continues");
    s += FM_BLOCK;

    fm_tx_process(&t, NULL, FM_TONE_OFF, out);
    tone_measure(out, 0, 100.0, s, &a, &p1);
    check(a < 0.001, "chicken burst: no tone");

    double r;
    tone_measure(out, 1, 100.0, s, &r, &p1);
    fm_tx_process(&t, NULL, FM_TONE_ON, out);
    tone_measure(out, 1, 100.0, s + FM_BLOCK, &r, &p1);
    check(r < 0.001, "tone on main: the right channel is silent");

    c.tone_aux = true;
    fm_tx_init(&t, &c);
    for (int b = 0; b < 10; b++)
        fm_tx_process(&t, NULL, FM_TONE_ON, out);
    tone_measure(out, 1, 100.0, 9 * FM_BLOCK, &r, &p1);
    tone_measure(out, 0, 100.0, 9 * FM_BLOCK, &a, &p1);
    printf("    tone on aux: right %.3f, left %.4f\n", r, a);
    check(fabs(r - 0.1) < 0.01 && a < 0.001, "tone on aux: right channel only");

    /* Each place for the voice and the tone, against what is on each channel. */
    for (int k = 0; k < 4; k++) {
        c = (fm_tx_config_t){.tone_hz = 100.0, .tone_level = 0.1, .voice_aux = k & 1, .tone_aux = k & 2};
        fm_tx_init(&t, &c);
        int16_t frame[AUDIO_FRAME];
        for (int i = 0; i < AUDIO_FRAME; i++)
            frame[i] = (int16_t)lrint(0.3 * 32767.0 * sin(2 * M_PI * 1000.0 * i / AUDIO_RATE));
        for (int b = 0; b < 10; b++)
            fm_tx_process(&t, frame, FM_TONE_ON, out);
        double v[2], ct[2];
        for (int ch = 0; ch < 2; ch++) {
            tone_measure(out, ch, 1000.0, 0, &v[ch], &p1);
            tone_measure(out, ch, 100.0, 9 * FM_BLOCK, &ct[ch], &p1);
        }
        int vc = c.voice_aux, tc = c.tone_aux;
        char what[80];
        snprintf(what, sizeof(what), "voice on %s, tone on %s, and nothing else", vc ? "aux" : "main", tc ? "aux" : "main");
        check(fabs(v[vc] - 0.3) < 0.03 && v[!vc] < 0.001 && fabs(ct[tc] - 0.1) < 0.01 && ct[!tc] < 0.001, what);
    }
}

/* ── noise squelch ───────────────────────────────────────────────────────── */

#define NOISE_AMP 0.5

/* One block of synthetic discriminator audio: a 1 kHz tone at 0.3 and noise reduced by
 * `quieting` dB (0 = no signal: noise only). */
static void disc_block(int16_t *in, double quieting, bool carrier, double *ph)
{
    double na = NOISE_AMP * pow(10.0, -quieting / 20.0);
    for (int i = 0; i < FM_BLOCK; i++) {
        double v = na * noise();
        if (carrier)
            v += 0.3 * sin(*ph);
        *ph += 2 * M_PI * 1000.0 / FM_RATE;
        in[i] = (int16_t)lrint(v * 32767.0);
    }
}

static double noise_ref_db(void)
{
    fm_rx_config_t c = {.discriminator = true, .noise_squelch = true, .open_db = 99,
                        .close_db = 99, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double ph = 0, sum = 0;
    for (int b = 0; b < 50; b++) {
        disc_block(in, 0, false, &ph);
        fm_rx_process(&r, in, out, &st);
        if (b >= 10)
            sum += -r.quieting_db;
    }
    return sum / 40.0;
}

typedef struct { int open_ms, close_ms; bool chopped; } sq_result_t;

/* Carrier at `quieting` from 200 ms to 1200 ms, noise only after it. With `flutter`,
 * the carrier fades out for 30 ms each 150 ms. Times in ms from the start, -1 = never. */
static sq_result_t run_squelch(fm_rx_config_t *c, double quieting, bool flutter)
{
    fm_rx_t r;
    fm_rx_init(&r, c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double ph = 0;
    sq_result_t res = {-1, -1, false};
    bool was = false;
    for (int b = 0; b < 100; b++) {
        int ms = b * 20;
        bool on = ms >= 200 && ms < 1200;
        bool fade = flutter && on && ms > 300 && (ms % 150) < 30;
        disc_block(in, on && !fade ? quieting : 0, on && !fade, &ph);
        fm_rx_process(&r, in, out, &st);
        if (st.carrier && !was && res.open_ms < 0)
            res.open_ms = ms;
        if (!st.carrier && was) {
            if (ms < 1200)
                res.chopped = true;
            int k = AUDIO_FRAME;
            while (k > 0 && out[k - 1] == 0)
                k--;
            res.close_ms = ms + k / 8;   /* the first muted 1 ms step */
        }
        was = st.carrier;
    }
    return res;
}

static void test_noise_squelch(void)
{
    printf("noise squelch\n");
    double ref = noise_ref_db();
    printf("    no-signal noise level %.1f dBFS\n", ref);
    fm_rx_config_t c = {.discriminator = true, .noise_squelch = true, .noise_ref_db = ref,
                        .open_db = 5, .close_db = 1, .strong_db = 8, .weak_tail_ms = 200,
                        .gain = 1.0};

    sq_result_t none = run_squelch(&c, 0, false);
    check(none.open_ms < 0, "noise only: stays closed");

    sq_result_t s = run_squelch(&c, 30, false);
    printf("    strong (30 dB): open at %d ms, close at %d ms\n", s.open_ms, s.close_ms);
    check(s.open_ms >= 200 && s.open_ms <= 220, "strong: opens in the first frame");
    check(s.close_ms >= 1200 && s.close_ms <= 1220, "strong: closes in 20 ms, no tail");

    sq_result_t w = run_squelch(&c, 7, false);
    printf("    weak (7 dB): open at %d ms, close at %d ms\n", w.open_ms, w.close_ms);
    check(w.open_ms >= 200 && w.open_ms <= 220, "weak: opens in the first frame");
    check(w.close_ms >= 1430 && w.close_ms <= 1460, "weak: closes at 1 dB, then the 200 ms tail");

    sq_result_t f = run_squelch(&c, 7, true);
    printf("    weak with flutter: close at %d ms, chopped %s\n", f.close_ms,
           f.chopped ? "yes" : "no");
    check(!f.chopped, "weak with flutter: the tail bridges each fade");

    /* rx_access = or: with keep_open, a closed squelch leaves the audio on. */
    fm_rx_t kr;
    fm_rx_init(&kr, &c);
    int16_t kin[FM_BLOCK], kout[AUDIO_FRAME];
    fm_rx_status_t kst;
    double kph = 0;
    bool muted = true, heard = false;
    for (int b = 0; b < 10; b++) {
        disc_block(kin, 0, false, &kph);
        kr.keep_open = b >= 5;
        fm_rx_process(&kr, kin, kout, &kst);
        for (int j = 0; j < AUDIO_FRAME; j++) {
            if (b < 5 && kout[j] != 0)
                muted = false;
            if (b >= 5 && kout[j] != 0)
                heard = true;
        }
    }
    check(muted, "noise only: the audio is muted");
    check(!kst.carrier && heard, "keep_open: the squelch stays closed, the audio is not muted");

    sq_result_t fs = run_squelch(&c, 30, true);
    printf("    strong with flutter: chopped %s\n", fs.chopped ? "yes" : "no");
    check(fs.chopped, "strong signal fades are not bridged (Micor fast close)");
}

/* ── CTCSS decode ────────────────────────────────────────────────────────── */

/* Returns ms to detect, or -1 within 2 s. Voice at 1 kHz 0.3, tone at tone_amp. */
static int run_decode(double decode_hz, double tone_hz, double tone_amp, double *frac)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = decode_hz, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double ph = 0, tph = 0;
    int found = -1;
    for (int b = 0; b < 100; b++) {
        for (int i = 0; i < FM_BLOCK; i++) {
            double v = 0.3 * sin(ph) + tone_amp * sin(tph) + 0.02 * noise();
            ph += 2 * M_PI * 1000.0 / FM_RATE;
            tph += 2 * M_PI * tone_hz / FM_RATE;
            in[i] = (int16_t)lrint(v * 32767.0);
        }
        fm_rx_process(&r, in, out, &st);
        if (st.tone && found < 0)
            found = (b + 1) * 20;
    }
    *frac = r.tone_frac;
    return found;
}

/* The tone for 1 s, then a phase step of `deg`: ms until the decode drops, or -1 within
 * 200 ms. */
static int run_burst(double hz, double deg, int tail_ms)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = hz, .tone_tail_ms = tail_ms, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double ph = 0, tph = 0;
    for (int b = 0; b < 60; b++) {
        if (b == 50)
            tph += deg * M_PI / 180.0;
        for (int i = 0; i < FM_BLOCK; i++) {
            double v = 0.3 * sin(ph) + 0.05 * sin(tph) + 0.02 * noise();
            ph += 2 * M_PI * 1000.0 / FM_RATE;
            tph += 2 * M_PI * hz / FM_RATE;
            in[i] = (int16_t)lrint(v * 32767.0);
        }
        fm_rx_process(&r, in, out, &st);
        if (b >= 50 && !st.tone)
            return (b - 49) * 20;
    }
    return -1;
}

/* The tone for 1 s, a phase step of `deg`, then the tone on at the new phase for 200 ms,
 * as a reverse burst is sent: true if the decode comes back during it. */
static bool burst_relocks(double hz, double deg, int tail_ms)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = hz, .tone_tail_ms = tail_ms, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double tph = 0;
    bool lost = false;
    for (int b = 0; b < 60; b++) {
        if (b == 50)
            tph += deg * M_PI / 180.0;
        for (int i = 0; i < FM_BLOCK; i++) {
            in[i] = (int16_t)lrint((0.05 * sin(tph) + 0.02 * noise()) * 32767.0);
            tph += 2 * M_PI * hz / FM_RATE;
        }
        fm_rx_process(&r, in, out, &st);
        if (b >= 50 && !st.tone)
            lost = true;
        if (lost && st.tone)
            return true;
    }
    return false;
}

/* Key-ups out of receiver noise onto `tone_hz`: each is 1 s of loud noise, then 1 s of
 * the tone in quiet noise, at a new phase. Returns how many of `n` decode `hz`. */
static int keyups_decoded(double hz, double tone_hz, int n)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = hz, .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    int hits = 0;
    for (int k = 0; k < n; k++) {
        double tph = 2 * M_PI * k / n;
        bool hit = false;
        for (int b = 0; b < 100; b++) {
            bool on = b >= 50;
            for (int i = 0; i < FM_BLOCK; i++) {
                double v = on ? 0.05 * sin(tph) + 0.02 * noise() : 0.3 * noise();
                tph += 2 * M_PI * tone_hz / FM_RATE;
                in[i] = (int16_t)lrint(v * 32767.0);
            }
            fm_rx_process(&r, in, out, &st);
            hit |= on && st.tone;
        }
        hits += hit;
    }
    return hits;
}

/* The tone, then `gap_ms` of loud noise (a fade), then the tone again. Returns the ms the
 * decode was off from the start of the fade. */
static int tone_gap(int tail_ms, int gap_ms)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = 100.0, .tone_tail_ms = tail_ms,
                        .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double tph = 0;
    int off = 0;
    for (int b = 0; b < 100; b++) {
        bool fade = b >= 50 && b < 50 + gap_ms / 20;
        for (int i = 0; i < FM_BLOCK; i++) {
            double v = fade ? 0.3 * noise() : 0.05 * sin(tph) + 0.02 * noise();
            tph += 2 * M_PI * 100.0 / FM_RATE;
            in[i] = (int16_t)lrint(v * 32767.0);
        }
        fm_rx_process(&r, in, out, &st);
        if (b >= 50 && !st.tone)
            off += 20;
    }
    return off;
}

/* The tone, then loud noise only: ms from the end of the tone to the loss of the decode. */
static int tone_lost_after(int tail_ms)
{
    fm_rx_config_t c = {.discriminator = true, .tone_hz = 100.0, .tone_tail_ms = tail_ms,
                        .gain = 1.0};
    fm_rx_t r;
    fm_rx_init(&r, &c);
    int16_t in[FM_BLOCK], out[AUDIO_FRAME];
    fm_rx_status_t st;
    double tph = 0;
    for (int b = 0; b < 100; b++) {
        for (int i = 0; i < FM_BLOCK; i++) {
            double v = b >= 50 ? 0.3 * noise() : 0.05 * sin(tph) + 0.02 * noise();
            tph += 2 * M_PI * 100.0 / FM_RATE;
            in[i] = (int16_t)lrint(v * 32767.0);
        }
        fm_rx_process(&r, in, out, &st);
        if (b >= 50 && !st.tone)
            return (b - 49) * 20;
    }
    return -1;
}

static void test_decode(void)
{
    printf("CTCSS decode\n");
    double f;
    int t = run_decode(100.0, 100.0, 0.05, &f);
    printf("    100.0 Hz tone: detected at %d ms, fraction %.2f\n", t, f);
    check(t > 0 && t <= 160, "detects its tone in 160 ms");
    t = run_decode(100.0, 103.5, 0.05, &f);
    printf("    103.5 Hz tone: %d, fraction %.2f\n", t, f);
    check(t < 0, "ignores the next tone up (103.5 Hz)");
    t = run_decode(100.0, 97.4, 0.05, &f);
    check(t < 0, "ignores the next tone down (97.4 Hz)");
    t = run_decode(150.0, 151.4, 0.05, &f);
    check(t < 0, "ignores the closest pair: 151.4 Hz on 150.0 Hz");
    t = run_decode(151.4, 150.0, 0.05, &f);
    check(t < 0, "ignores the closest pair: 150.0 Hz on 151.4 Hz");
    t = run_decode(67.0, 69.3, 0.1, &f);
    check(t < 0, "ignores the next tone up from the lowest (69.3 Hz on 67.0 Hz)");
    t = run_decode(100.0, 100.5, 0.05, &f);
    printf("    100.5 Hz on 100.0 Hz (0.5%% high): detected at %d ms\n", t);
    check(t > 0 && t <= 200, "decodes a tone 0.5%% off frequency");
    t = run_decode(151.4, 151.4 * 1.005, 0.05, &f);
    check(t > 0 && t <= 200, "decodes 151.4 Hz 0.5%% high: the gate is wider on the far side");
    t = run_decode(100.0, 100.0, 0.0, &f);
    printf("    no tone: fraction %.2f\n", f);
    check(t < 0, "no tone: not detected");
    t = run_burst(100.0, -120.0, 0);
    printf("    reverse burst received: decode drops in %d ms\n", t);
    check(t > 0 && t <= 100, "a received reverse burst drops the decode in 100 ms");
    check(!burst_relocks(100.0, -120.0, 0), "no decode again during a -120 degree burst");
    check(!burst_relocks(100.0, 180.0, 0), "no decode again during a 180 degree burst");

    /* The tail: 200 ms. */
    int b1 = run_burst(100.0, -120.0, 200), b2 = run_burst(100.0, 180.0, 200);
    printf("    with a 200 ms tail, a burst drops the decode in %d ms (-120), %d ms (180)\n", b1, b2);
    check(b1 > 0 && b1 <= 100 && b2 > 0 && b2 <= 100, "a reverse burst gets no tail");
    check(!burst_relocks(100.0, -120.0, 200) && !burst_relocks(100.0, 180.0, 200),
          "... and no decode again during the burst");
    int g = tone_gap(200, 200);
    printf("    a 200 ms fade with a 200 ms tail: decode off for %d ms\n", g);
    check(g == 0, "the tail bridges a 200 ms fade");
    g = tone_gap(0, 200);
    printf("    the same fade with no tail: decode off for %d ms\n", g);
    check(g >= 200, "with no tail, the fade cuts the decode, and re-acquisition adds to it");
    g = tone_lost_after(200);
    printf("    tone gone, 200 ms tail: lost after %d ms\n", g);
    check(g >= 200 && g <= 360, "with the tone gone, the decode ends after the tail");
    int k = keyups_decoded(100.0, 100.0, 40);
    printf("    key-ups on 100.0 Hz: %d of 40 decoded\n", k);
    check(k == 40, "every key-up on its tone decodes");
    int lo = keyups_decoded(100.0, 97.4, 40), hi = keyups_decoded(100.0, 103.5, 40);
    printf("    key-ups on 97.4 / 103.5 Hz: %d / %d of 40 decoded\n", lo, hi);
    check(lo + hi <= 2, "key-ups on the next tones: at most 2 of 80 decode");
}

static void test_cpu(void)
{
    fm_rx_config_t rc = {.discriminator = true, .noise_squelch = true, .noise_ref_db = 0,
                         .open_db = 8, .close_db = 6, .strong_db = 20, .weak_tail_ms = 200,
                         .tone_hz = 100.0, .gain = 1.0};
    fm_tx_config_t tc = {.preemphasis = true, .limit = 0.5,
                         .tone_hz = 100.0, .tone_level = 0.1, .reverse_deg = -120};
    fm_rx_t r;
    fm_tx_t t;
    fm_rx_init(&r, &rc);
    fm_tx_init(&t, &tc);
    int16_t in[FM_BLOCK] = {0}, out8[AUDIO_FRAME], out[2 * FM_BLOCK];
    fm_rx_status_t st;
    double ph = 0;
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < 500; i++) {   /* 10 s of audio */
        disc_block(in, 20, true, &ph);
        fm_rx_process(&r, in, out8, &st);
        fm_tx_process(&t, out8, FM_TONE_ON, out);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    double s = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
    printf("cpu: 10 s of receive + transmit in %.3f s (%.1f%% of one core)\n", s, s * 10.0);
}

int main(void)
{
    test_filter_design();
    test_rx_filters();
    test_tx_filters();
    test_tx_tone();
    test_noise_squelch();
    test_decode();
    test_cpu();
    return test_done("fm_dsp_test");
}
