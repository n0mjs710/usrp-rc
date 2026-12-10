/* FM radio audio processing at 24000 Hz. See fm_dsp.h.
 *
 * Filters are Chebyshev type I with 0.5 dB ripple, designed here at startup from the
 * analog prototype and the bilinear transform, the same family as MMDVM-Host's voice
 * filter, with their passband peaks at 0 dB. Emphasis is first order at 750 us (6 dB per
 * octave above 212 Hz).
 *
 * Receive never gains: de-emphasis is 0 dB at 300 Hz, the bottom of the voice band, so
 * the output cannot exceed the input. Transmit pre-emphasis is 0 dB at 1 kHz; the
 * limiter after it holds the peaks. */

#include "fm_dsp.h"
#include <math.h>
#include <string.h>

#define RIPPLE_DB    0.5
#define EMPH_TAU     750e-6
#define EMPH_TOP_HZ  8000.0   /* pre-emphasis stops rising here */
#define NOISE_TAU    0.020    /* noise envelope: the RC after the rectifier */
#define STRONG_FROM  30       /* the strong test averages the quieting from this many ms */
#define STRONG_TO    FM_SQ_HIST   /* ... to this many ms before now: clear of the drop */
#define TONE_TAU     0.04     /* CTCSS decode smoothing, each of two stages */
#define TONE_GATE    0.8      /* frequency gate: this part of half the way to the next tone */
#define TONE_HOLD    1.5      /* the gate widens this much while the tone is decoded */
#define TONE_OPEN    0.3      /* fraction of the sub-audible power in the tone, to detect it */
#define TONE_CLOSE   0.15     /* ... below which it is lost */
#define TONE_PASSES  3        /* blocks in a row inside the gate, with the tone at TONE_OPEN,
                                 before a decode: at a key-up the filters' transient reads
                                 near 0 Hz for a block or two, also for the next tone */
#define TONE_REVERSE_BLOCKS 13   /* 260 ms with no decode after a phase step: longer than a
                                    reverse burst, which goes on at the new phase */

/* ── filters ─────────────────────────────────────────────────────────────── */

/* Analog section (B0 s^2 + B1 s + B2) / (s^2 + A1 s + A2) to digital, s = K (1-z)/(1+z). */
static void bilinear(fm_biquad_t *q, double B0, double B1, double B2, double A1, double A2)
{
    double K = 2.0 * FM_RATE, K2 = K * K;
    double a0 = K2 + A1 * K + A2;
    memset(q, 0, sizeof(*q));
    q->b0 = (B0 * K2 + B1 * K + B2) / a0;
    q->b1 = 2.0 * (B2 - B0 * K2) / a0;
    q->b2 = (B0 * K2 - B1 * K + B2) / a0;
    q->a1 = 2.0 * (A2 - K2) / a0;
    q->a2 = (K2 - A1 * K + A2) / a0;
}

static void cheby(fm_filter_t *f, int order, double fc, bool high)
{
    double eps = sqrt(pow(10.0, RIPPLE_DB / 10.0) - 1.0);
    double v0  = asinh(1.0 / eps) / order;
    double wc  = 2.0 * FM_RATE * tan(M_PI * fc / FM_RATE);   /* prewarped edge */
    f->n = order / 2;
    for (int k = 0; k < f->n; k++) {
        double th = M_PI * (2 * k + 1) / (2.0 * order);
        double re = -sinh(v0) * sin(th), im = cosh(v0) * cos(th);
        double m2 = re * re + im * im;   /* |p|^2 of the normalized prototype pole */
        if (high)
            bilinear(&f->s[k], 1, 0, 0, -2.0 * re * wc / m2, wc * wc / m2);
        else
            bilinear(&f->s[k], 0, 0, wc * wc * m2, -2.0 * re * wc, wc * wc * m2);
    }
    /* Even order: the passband peaks are 0 dB, and DC (or Nyquist) is at -ripple. */
    double g = 1.0 / sqrt(1.0 + eps * eps);
    f->s[0].b0 *= g; f->s[0].b1 *= g; f->s[0].b2 *= g;
}

double fm_filter_gain(const fm_filter_t *f, double hz)
{
    double w = 2.0 * M_PI * hz / FM_RATE, g = 1.0;
    for (int i = 0; i < f->n; i++) {
        const fm_biquad_t *q = &f->s[i];
        double nr = q->b0 + q->b1 * cos(w) + q->b2 * cos(2 * w);
        double ni = -q->b1 * sin(w) - q->b2 * sin(2 * w);
        double dr = 1.0 + q->a1 * cos(w) + q->a2 * cos(2 * w);
        double di = -q->a1 * sin(w) - q->a2 * sin(2 * w);
        g *= sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
    }
    return g;
}

void fm_cheby_lowpass(fm_filter_t *f, int order, double fc)  { cheby(f, order, fc, false); }
void fm_cheby_highpass(fm_filter_t *f, int order, double fc) { cheby(f, order, fc, true); }

double fm_filter_run(fm_filter_t *f, double x)
{
    for (int i = 0; i < f->n; i++) {
        fm_biquad_t *q = &f->s[i];
        double y = q->b0 * x + q->b1 * q->x1 + q->b2 * q->x2 - q->a1 * q->y1 - q->a2 * q->y2;
        q->x2 = q->x1; q->x1 = x;
        q->y2 = q->y1; q->y1 = y;
        x = y;
    }
    return x;
}

void fm_filter_reset(fm_filter_t *f)
{
    for (int i = 0; i < f->n; i++)
        f->s[i].x1 = f->s[i].x2 = f->s[i].y1 = f->s[i].y2 = 0.0;
}

/* First order (b0 + b1 z^-1) / (1 + a1 z^-1), magnitude at hz. */
static double first_order_gain(double b0, double b1, double a1, double hz)
{
    double w = 2.0 * M_PI * hz / FM_RATE;
    double nr = b0 + b1 * cos(w), ni = -b1 * sin(w);
    double dr = 1.0 + a1 * cos(w), di = -a1 * sin(w);
    return sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
}

static int16_t sat16(double x)
{
    if (x > 32767.0)  return 32767;
    if (x < -32768.0) return -32768;
    return (int16_t)lrint(x);
}

/* ── receive ─────────────────────────────────────────────────────────────── */

const double fm_ctcss_hz[FM_CTCSS_N] = {
    67.0, 69.3, 71.9, 74.4, 77.0, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100.0,
    103.5, 107.2, 110.9, 114.8, 118.8, 123.0, 127.3, 131.8, 136.5, 141.3, 146.2, 150.0,
    151.4, 156.7, 159.8, 162.2, 165.5, 167.9, 171.3, 173.8, 177.3, 179.9, 183.5, 186.2,
    189.9, 192.8, 196.6, 199.5, 203.5, 206.5, 210.7, 218.1, 225.7, 229.1, 233.6, 241.8,
    250.3, 254.1,
};

int fm_ctcss_index(double hz)
{
    for (int i = 0; i < FM_CTCSS_N; i++)
        if (fabs(hz - fm_ctcss_hz[i]) < 0.05)
            return i;
    return -1;
}

void fm_rx_init(fm_rx_t *r, const fm_rx_config_t *c)
{
    memset(r, 0, sizeof(*r));
    r->c = *c;
    fm_cheby_highpass(&r->hpf, 10, 300.0);
    fm_cheby_lowpass(&r->aa, 8, 3000.0);
    /* 4-5 kHz: near threshold, the noise quiets from the bottom up, so a low band sees a
     * weak carrier first; above 4 kHz, the transmitter's 3 kHz audio filter keeps voice
     * out. Bench captures: SA818 2026-12-05, MTR2000 2026-12-06. */
    fm_cheby_highpass(&r->nbp_hi, 4, 4000.0);
    fm_cheby_lowpass(&r->nbp_lo, 4, 5000.0);
    fm_cheby_lowpass(&r->sub, 8, 300.0);

    double K = 2.0 * FM_RATE * EMPH_TAU;
    r->de_b0 = r->de_b1 = 1.0 / (1.0 + K);
    r->de_a1 = (1.0 - K) / (1.0 + K);
    double g = first_order_gain(r->de_b0, r->de_b1, r->de_a1, 300.0);
    r->de_b0 /= g; r->de_b1 /= g;

    r->sq = FM_SQ_CLOSED;
    /* The envelope starts at the no-signal noise, closed, as a charged capacitor would. */
    r->nenv = pow(10.0, c->noise_ref_db / 20.0) / sqrt(M_PI / 2.0);
    for (int i = 0; i < FM_SQ_HIST; i++)
        r->hist[i] = -100.0;

    /* The frequency gate on each side: a part of half the way to the next tone. The
     * table ends use the other side. */
    double w = 2.0 * M_PI * c->tone_hz / FM_RATE;
    r->rot_re = cos(w); r->rot_im = -sin(w);
    r->osc_re = 1.0;
    int k = fm_ctcss_index(c->tone_hz);
    double lo = k > 0 ? c->tone_hz - fm_ctcss_hz[k - 1] : 0.0;
    double hi = k >= 0 && k < FM_CTCSS_N - 1 ? fm_ctcss_hz[k + 1] - c->tone_hz : 0.0;
    if (lo == 0.0) lo = hi;
    if (hi == 0.0) hi = lo;
    if (lo == 0.0) lo = hi = 2.0;   /* not a table tone: the tests only */
    r->since_loss = FM_TONE_LAG + 1;
    r->gate_lo = TONE_GATE * lo / 2.0;
    r->gate_hi = TONE_GATE * hi / 2.0;
}

/* One 1 ms squelch decision. Returns the state after it. */
static fm_sq_state_t squelch_step(fm_rx_t *r)
{
    /* For noise, the mean of |x| is sqrt(2/pi) of its RMS: scaled back, the level reads
     * as power, the same as the measured rx_noise_ref. */
    double level = 20.0 * log10(r->nenv * sqrt(M_PI / 2.0) + 1e-20);
    double q = r->c.noise_ref_db - level;
    r->quieting_db = q;
    r->hist[r->hist_pos] = q;
    r->hist_pos = (r->hist_pos + 1) % FM_SQ_HIST;

    switch (r->sq) {
    case FM_SQ_CLOSED:
        if (q >= r->c.open_db)
            r->sq = FM_SQ_OPEN;
        break;
    case FM_SQ_OPEN:
        if (q < r->c.open_db) {
            /* Strong: the average quieting from STRONG_TO to STRONG_FROM ms before now
             * is at strong_db or more. It closes at once, below open_db: a carrier drop
             * needs no wait for close_db. The envelope takes about 17 ms to fall to
             * 5 dB, so the window stays clear of the drop. */
            double sum = 0.0;
            for (int i = STRONG_FROM; i < STRONG_TO; i++)
                sum += r->hist[(r->hist_pos + FM_SQ_HIST - 1 - i) % FM_SQ_HIST];
            if (sum / (STRONG_TO - STRONG_FROM) >= r->c.strong_db) {
                r->sq = FM_SQ_CLOSED;
            } else if (q < r->c.close_db) {
                r->sq = FM_SQ_TAIL;
                r->tail_left_ms = r->c.weak_tail_ms;
            }
        }
        break;
    case FM_SQ_TAIL:
        if (q >= r->c.open_db)
            r->sq = FM_SQ_OPEN;
        else if (--r->tail_left_ms <= 0)
            r->sq = FM_SQ_CLOSED;
        break;
    }
    return r->sq;
}

/* One CTCSS decision each block. The tone power as a fraction of the sub-audible power
 * shows that a tone is there. The frequency gate shows that it is this tone: the phase of
 * the baseband tone turns at the frequency error, and an adjacent tone turns it at the
 * tone spacing. A frequency reads in much less time than two tones take to separate. */
static void tone_block(fm_rx_t *r)
{
    /* Keep the oscillator on the unit circle. */
    double m = sqrt(r->osc_re * r->osc_re + r->osc_im * r->osc_im);
    r->osc_re /= m; r->osc_im /= m;

    double tp = 2.0 * (r->z_re * r->z_re + r->z_im * r->z_im);
    r->tone_frac = r->tpow > 1e-12 ? tp / r->tpow : 0.0;

    int h = r->zh_pos;
    bool in_gate = false;
    if (r->zh_n == FM_TONE_LAG) {
        double pr = r->z_re * r->zh_re[h] + r->z_im * r->zh_im[h];
        double pi = r->z_im * r->zh_re[h] - r->z_re * r->zh_im[h];
        double off_hz = atan2(pi, pr) / (2.0 * M_PI * FM_TONE_LAG * FM_BLOCK / FM_RATE);
        double w = r->tone ? TONE_HOLD : 1.0;
        in_gate = off_hz > -r->gate_lo * w && off_hz < r->gate_hi * w;
        r->tone_off_hz = off_hz;
    }
    r->zh_re[h] = r->z_re; r->zh_im[h] = r->z_im;
    r->zh_pos = (h + 1) % FM_TONE_LAG;
    if (r->zh_n < FM_TONE_LAG)
        r->zh_n++;
    /* Counted to TONE_PASSES only: a tone held for months must not overflow it. */
    if (!(in_gate && r->tone_frac >= TONE_OPEN))
        r->gate_pass = 0;
    else if (r->gate_pass < TONE_PASSES)
        r->gate_pass++;

    /* A loss starts the tail: the decode holds for tone_tail_ms, and the tone back in
     * that time continues it, as a noise squelch tail bridges a fade. */
    bool held = r->tone_frac >= TONE_CLOSE && in_gate;
    if (r->tone && !r->in_tail && !held) {
        r->in_tail = true;
        r->tail_left = r->c.tone_tail_ms / 20;
        r->since_loss = 0;
    } else if (r->in_tail && held) {
        r->in_tail = false;
    } else if ((!r->tone || r->in_tail) && r->since_loss <= FM_TONE_LAG) {
        r->since_loss++;
    }
    /* A reverse burst: soon after a loss, the tone is there but its phase has jumped (at
     * 180 degrees the fraction dips first). It ends the decode at once, with no tail, and
     * the burst goes on at the new phase, so no decode until it has ended. After a fade
     * or a carrier drop, the tone comes back at its old phase, or not at all. */
    if ((!r->tone || r->in_tail) && r->since_loss <= FM_TONE_LAG
        && r->tone_frac >= TONE_CLOSE && !in_gate) {
        r->tone = r->in_tail = false;
        r->reverse_hold = TONE_REVERSE_BLOCKS;
    }
    if (r->in_tail && r->tail_left-- <= 0)
        r->tone = r->in_tail = false;
    if (r->reverse_hold > 0)
        r->reverse_hold--;
    else if (!r->tone)
        r->tone = r->tone_frac >= TONE_OPEN && r->gate_pass >= TONE_PASSES;
}

void fm_rx_process(fm_rx_t *r, const int16_t in[FM_BLOCK], int16_t out[FM_FRAME],
                   fm_rx_status_t *st)
{
    const double na = 1.0 - exp(-1.0 / (FM_RATE * NOISE_TAU));
    const double ta = 1.0 - exp(-1.0 / (FM_RATE * TONE_TAU));
    bool squelch = r->c.discriminator && r->c.noise_squelch;
    bool decode  = r->c.discriminator && r->c.tone_hz > 0;
    bool open[FM_BLOCK / FM_SQ_STEP];
    int  o = 0;

    for (int i = 0; i < FM_BLOCK; i++) {
        double x = in[i];

        if (squelch) {
            double n = fm_filter_run(&r->nbp_lo, fm_filter_run(&r->nbp_hi, x / 32768.0));
            r->nenv += na * (fabs(n) - r->nenv);
            if (++r->step_n == FM_SQ_STEP) {
                r->step_n = 0;
                open[i / FM_SQ_STEP] = squelch_step(r) != FM_SQ_CLOSED;
            }
        }

        if (decode) {
            double s = fm_filter_run(&r->sub, x / 32768.0);
            double mr = s * r->osc_re, mi = s * r->osc_im;
            r->z1_re += ta * (mr - r->z1_re);
            r->z1_im += ta * (mi - r->z1_im);
            r->z_re  += ta * (r->z1_re - r->z_re);
            r->z_im  += ta * (r->z1_im - r->z_im);
            r->tpow  += ta * (s * s - r->tpow);
            double t = r->osc_re * r->rot_re - r->osc_im * r->rot_im;
            r->osc_im = r->osc_re * r->rot_im + r->osc_im * r->rot_re;
            r->osc_re = t;
        }

        double v = x;
        if (r->c.discriminator) {
            v = fm_filter_run(&r->hpf, v);
            double y = r->de_b0 * v + r->de_b1 * r->de_x1 - r->de_a1 * r->de_y1;
            r->de_x1 = v; r->de_y1 = y;
            v = y;
        }
        v = fm_filter_run(&r->aa, v);
        if (++r->phase == 3) {
            r->phase = 0;
            out[o++] = sat16(v * r->c.gain);
        }
    }

    st->carrier = true;
    if (squelch) {
        /* Mute each 1 ms step with the squelch closed: the open part of the block goes
         * on, so a fast close cuts the noise inside the frame. */
        for (int j = 0; j < FM_FRAME && !r->keep_open; j++)
            if (!open[j / 8])
                out[j] = 0;
        st->carrier = r->sq != FM_SQ_CLOSED;
    }

    st->tone = true;
    if (decode) {
        tone_block(r);
        st->tone = r->tone;
    }
}

/* ── transmit ────────────────────────────────────────────────────────────── */

void fm_tx_init(fm_tx_t *t, const fm_tx_config_t *c)
{
    memset(t, 0, sizeof(*t));
    t->c = *c;
    fm_cheby_lowpass(&t->interp, 8, 3000.0);
    fm_cheby_highpass(&t->hpf, 8, 300.0);
    fm_cheby_lowpass(&t->splatter, 6, 3000.0);

    double K = 2.0 * FM_RATE, tz = EMPH_TAU, tp = 1.0 / (2.0 * M_PI * EMPH_TOP_HZ);
    t->pe_b0 = (1.0 + K * tz) / (1.0 + K * tp);
    t->pe_b1 = (1.0 - K * tz) / (1.0 + K * tp);
    t->pe_a1 = (1.0 - K * tp) / (1.0 + K * tp);
    double g = first_order_gain(t->pe_b0, t->pe_b1, t->pe_a1, 1000.0);
    t->pe_b0 /= g; t->pe_b1 /= g;

    double w = 2.0 * M_PI * c->tone_hz / FM_RATE;
    t->rot_re = cos(w); t->rot_im = sin(w);
    t->osc_re = 1.0;
}

void fm_tx_process(fm_tx_t *t, const int16_t *frame, fm_tone_mode_t mode,
                   int16_t out[2 * FM_BLOCK])
{
    bool tone = t->c.tone_hz > 0;
    bool tone_out = tone && mode != FM_TONE_OFF;
    /* A reverse burst is one phase step at its start. A return to normal keeps the
     * phase as it is: a second step would look like another burst. */
    if (mode == FM_TONE_REVERSE && t->mode != FM_TONE_REVERSE) {
        double a = t->c.reverse_deg * M_PI / 180.0, c = cos(a), s = sin(a);
        double re = t->osc_re * c - t->osc_im * s;
        t->osc_im = t->osc_re * s + t->osc_im * c;
        t->osc_re = re;
    }
    t->mode = mode;

    /* Nothing in and nothing left in the filters: the output is silence. */
    if (t->idle && !frame && !tone_out) {
        memset(out, 0, 2 * FM_BLOCK * sizeof(out[0]));
        return;
    }
    t->idle = false;

    /* Keep the oscillator on the unit circle. */
    double m = sqrt(t->osc_re * t->osc_re + t->osc_im * t->osc_im);
    t->osc_re /= m; t->osc_im /= m;
    double limit = t->c.limit * 32767.0;
    double tone_amp = t->c.tone_level * 32767.0;
    bool silent = true;

    for (int i = 0; i < FM_BLOCK; i++) {
        /* Zero-stuffed, so the interpolator needs a gain of 3. */
        double v = (i % 3 == 0 && frame) ? 3.0 * frame[i / 3] : 0.0;
        v = fm_filter_run(&t->interp, v);

        /* Voice stays out of the CTCSS band whenever a tone is sent. */
        if (tone)
            v = fm_filter_run(&t->hpf, v);
        if (t->c.preemphasis) {
            double y = t->pe_b0 * v + t->pe_b1 * t->pe_x1 - t->pe_a1 * t->pe_y1;
            t->pe_x1 = v; t->pe_y1 = y;
            v = y;
        }
        if (t->c.limit > 0) {
            if (v > limit)  v = limit;
            if (v < -limit) v = -limit;
            v = fm_filter_run(&t->splatter, v);
        }

        double ct = 0.0;
        if (tone_out) {
            ct = tone_amp * t->osc_im;
            double re = t->osc_re * t->rot_re - t->osc_im * t->rot_im;
            t->osc_im = t->osc_re * t->rot_im + t->osc_im * t->rot_re;
            t->osc_re = re;
        }
        double lv = t->c.tone_aux ? v : v + ct, rv = t->c.tone_aux ? ct : 0.0;
        if (fabs(lv) > 32767.0 || fabs(rv) > 32767.0)
            t->clipped++;
        int16_t l = sat16(lv);
        int16_t r = sat16(rv);
        out[2 * i] = l;
        out[2 * i + 1] = r;
        silent = silent && l == 0 && r == 0;
    }

    /* A whole block of silence from no input: the filters have rung down. Clear what
     * is left in them, below the last bit, and skip the chain until there is more. */
    if (silent && !frame && !tone_out) {
        t->idle = true;
        fm_filter_reset(&t->interp);
        fm_filter_reset(&t->hpf);
        fm_filter_reset(&t->splatter);
        t->pe_x1 = t->pe_y1 = 0.0;
    }
}
