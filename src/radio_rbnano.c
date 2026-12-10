/* The rb-nano radio interface: the rb-nano board on a NanoPi NEO. The H3 codec at
 * 24000 Hz carries the audio, and GPIO lines carry PTT, COS and CTCSS detect.
 *
 * Fixed by the board, not settings:
 *   PTT            PA6,  active high
 *   COS            PG11, active low
 *   CTCSS detect   PG6,  active low (the uart1 overlay must be off)
 *   Receive audio  MIC1, the codec's one input
 *   Main TX audio  line out left
 *   AUX TX audio   line out right, through the board's low-pass filter, for CTCSS
 *
 * The capture clock drives everything. Each 20 ms capture block is processed (fm_dsp),
 * delivered as one 8 kHz frame, and answered with one 20 ms playback block. Capture and
 * playback run from the same codec clock, so the playback queue stays at its prefill.
 *
 * PTT on is immediate: the transmitter is on before its first audio. PTT off and the
 * squelch tail elimination burst follow the audio: the release is counted in blocks
 * from the moment the controller releases, against the playback delay at that moment,
 * so the transmitter drops when its last audio has left the codec.
 *
 * The playback queue holds PREFILL_BLOCKS ahead of each write. After an underrun, the
 * restart's silence plus the capture backlog would hold more, for good, as both run from
 * one clock: a block that finds a whole block too many is dropped instead.
 *
 * A capture stall (no audio for STALL_MS) or a capture error drops the PTT line at once
 * and restarts both streams, again each STALL_MS until audio is back; the transmitter
 * comes back on with the audio if the controller still wants it.
 *
 * The digital transmit chain runs near full scale. The transmit level is set in the
 * codec's analog line output, which costs no resolution. */

#include "radio.h"
#include "fm_dsp.h"
#include "gpio.h"
#include "mixer.h"
#include "pcm.h"
#include "util.h"
#include "log.h"
#include <math.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <termios.h>
#include <unistd.h>

#define CARD_NAME        "H3 Audio Codec"   /* found by name: a USB card may come first */
#define PIN_PTT          "PA6"
#define PIN_COS          "PG11"
#define PIN_CTCSS        "PG6"
#define DEBOUNCE_MS      20
#define CAP_PERIODS      8    /* capture buffer, 160 ms: rides out a late loop, adds no delay */
#define PLAY_PERIODS     4    /* playback buffer, 80 ms */
#define PREFILL_BLOCKS   2    /* playback queue, 40 ms */
#define SLOW_US          10000   /* BENCH (remove before release): a block slower than this is logged */
#define CHICKEN_BLOCKS   10   /* 200 ms */
#define REVERSE_BLOCKS   9    /* 180 ms */
#define REVERSE_DEG      -120.0
#define LEVEL_BLOCKS     50   /* --rx-level: one line each 1 s */
#define STALL_MS         1000
#define LINE_OUT_MAX     31   /* 0 dB; 1.5 dB a step */
#define ADC_GAIN_0DB     3    /* ADC gain step for 0 dB; 1.5 dB a step, up to 7 (+6 dB) */
#define ADC_GAIN_MAX     7

struct radio {
    const config_rbnano_t *c;
    radio_events_t ev;
    pcm_t cap, play;
    fm_rx_t rx;
    fm_tx_t tx;
    int ptt_fd, cos_fd, ctcss_fd;
    int epfd;
    bool cap_polled;          /* the capture fd is in the epoll set */

    int16_t capbuf[FM_BLOCK];
    int     capfill;
    bool    keyed;
    bool    tone_logged;      /* BENCH (remove before release): last logged CTCSS decode */

    int16_t txframe[FM_FRAME];
    bool    have_tx;          /* a frame was sent for this block */
    bool    ptt;              /* the controller wants the transmitter on */
    bool    ptt_line;         /* the PTT line is on */
    bool    releasing;        /* released: the burst and the drop are counting */
    int     release_k;        /* blocks written since the release */
    int     release_q;        /* playback delay at the release, in blocks */
    int     burst_blocks;

    unsigned cap_xruns, play_xruns;
    unsigned dropped;         /* blocks dropped to bring the playback queue back */
    unsigned blocks;
    uint64_t stall_deadline;  /* no capture audio by then: a stall */
    bool     stalled;
    bool     play_failed;     /* a playback write failed: logged, retried each STALL_MS */
    uint64_t play_retry;
};

/* BENCH (remove before release): microseconds, for the slow block log. */
static uint64_t bench_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void set_line(radio_t *r, bool on)
{
    if (on == r->ptt_line)
        return;
    r->ptt_line = on;
    gpio_set(r->ptt_fd, on);
}

static void poll_capture(radio_t *r, bool on)
{
    if (on == r->cap_polled || r->cap.fd < 0)
        return;
    struct epoll_event e = {.events = EPOLLIN, .data.fd = r->cap.fd};
    if (epoll_ctl(r->epfd, on ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, r->cap.fd, &e) == 0)
        r->cap_polled = on;
}

/* The codec's analog path. MIC1 is the only input; nothing of the input reaches the
 * output in analog. Gains are at 0 dB, except the ADC gain (rx_boost_db, for a weak
 * receiver) and the line output (the transmit level). */
static int setup_codec(int card, const config_rbnano_t *c)
{
    long line_out = LINE_OUT_MAX + lround(c->tx_level_db / 1.5);
    long adc_gain = ADC_GAIN_0DB + lround(c->rx_boost_db / 1.5);
    const mixer_setting_t S[] = {
        {"Mic1 Capture Switch",            1},
        {"Mic2 Capture Switch",            0},
        {"Line In Capture Switch",         0},
        {"Mixer Capture Switch",           0},
        {"Mixer Reversed Capture Switch",  0},
        {"Mic1 Boost Volume",              0},
        {"ADC Gain Capture Volume",        adc_gain},
        {"Mic1 Playback Switch",           0},
        {"Mic2 Playback Switch",           0},
        {"Line In Playback Switch",        0},
        {"DAC Playback Switch",            1},
        {"DAC Reversed Playback Switch",   0},
        {"DAC Playback Volume",            63},   /* 0 dB */
        {"Line Out Source Playback Route", 0},    /* stereo */
        {"Line Out Playback Switch",       1},
        {"Line Out Playback Volume",       line_out},
    };
    return mixer_apply(card, S, (int)(sizeof(S) / sizeof(S[0])));
}

static int rbnano_create(radio_t **out, const config_t *cfg, int epfd, const radio_events_t *ev)
{
    radio_t *r = calloc(1, sizeof(*r));
    if (!r)
        return -1;
    const config_rbnano_t *c = &cfg->rbnano;
    r->c = c;
    r->ev = *ev;
    r->ptt_fd = r->cos_fd = r->ctcss_fd = -1;
    r->cap.fd = r->play.fd = -1;
    r->epfd = epfd;

    fm_rx_config_t rc = {
        .discriminator = c->rx_audio == AUDIO_FLAT,
        .noise_squelch = c->rx_carrier == RX_CARRIER_NOISE,
        .noise_ref_db  = c->rx_noise_ref,
        .open_db = c->rx_noise_open, .close_db = c->rx_noise_open + c->rx_noise_close,
        .strong_db = c->rx_noise_open + c->rx_noise_strong, .weak_tail_ms = c->rx_noise_tail_ms,
        .tone_hz = c->rx_tone == RX_TONE_DECODE ? c->rx_tone_hz : 0,
        .tone_tail_ms = c->rx_tone_tail_ms,
        .gain = c->rx_gain,
    };
    fm_tx_config_t tc = {
        .preemphasis = c->tx_audio == AUDIO_FLAT,
        .limit = c->tx_limit_off ? 0.0 : pow(10.0, c->tx_limit_db / 20.0),
        .tone_hz = c->tx_tone != TX_TONE_NONE ? c->tx_tone_hz : 0,
        .tone_level = c->tx_tone_level, .tone_aux = c->tx_tone == TX_TONE_AUX,
        .reverse_deg = REVERSE_DEG,
    };
    fm_rx_init(&r->rx, &rc);
    fm_tx_init(&r->tx, &tc);
    r->burst_blocks = c->tx_ste == TX_STE_CHICKEN ? CHICKEN_BLOCKS
                    : c->tx_ste == TX_STE_REVERSE ? REVERSE_BLOCKS : 0;

    if ((r->ptt_fd = gpio_open(PIN_PTT, true, false, 0, "ptt")) < 0)
        goto fail;
    if (c->rx_carrier == RX_CARRIER_COS
        && (r->cos_fd = gpio_open(PIN_COS, false, true, DEBOUNCE_MS, "cos")) < 0)
        goto fail;
    if (c->rx_tone == RX_TONE_INPUT
        && (r->ctcss_fd = gpio_open(PIN_CTCSS, false, true, DEBOUNCE_MS, "ctcss")) < 0)
        goto fail;

    int card = mixer_find_card(CARD_NAME);
    char device[16];
    snprintf(device, sizeof(device), "hw:%d,0", card);
    if (card < 0 || setup_codec(card, c) < 0)
        goto fail;
    if (pcm_open(&r->cap, device, true, FM_RATE, 1, FM_BLOCK, CAP_PERIODS, 0) < 0)
        goto fail;
    if (pcm_open(&r->play, device, false, FM_RATE, 2, FM_BLOCK, PLAY_PERIODS,
                 PREFILL_BLOCKS * FM_BLOCK) < 0)
        goto fail;

    poll_capture(r, true);
    if (!r->cap_polled) {
        LOGE("rb-nano: epoll: %m\n");
        goto fail;
    }
    r->stall_deadline = monotonic_ms() + STALL_MS;
    *out = r;
    return 0;

fail:
    pcm_close(&r->cap);
    pcm_close(&r->play);
    gpio_close(r->ptt_fd);
    gpio_close(r->cos_fd);
    gpio_close(r->ctcss_fd);
    free(r);
    return -1;
}

static void rbnano_send(radio_t *r, const int16_t frame[160])
{
    memcpy(r->txframe, frame, sizeof(r->txframe));
    r->have_tx = true;
}

static void rbnano_set_ptt(radio_t *r, bool on, uint64_t now)
{
    (void)now;
    if (on == r->ptt)
        return;
    r->ptt = on;
    if (on) {
        /* Also a key-up during a burst: the burst stops and the tone is normal again. */
        r->releasing = false;
        set_line(r, true);
        return;
    }
    int d = pcm_delay(&r->play);
    r->releasing = true;
    r->release_k = 0;
    r->release_q = d > 0 ? (d + FM_BLOCK - 1) / FM_BLOCK : 0;
}

static void log_xruns(radio_t *r)
{
    if (r->cap.xruns != r->cap_xruns) {
        r->cap_xruns = r->cap.xruns;
        LOGW("rb-nano: capture OVERRUN, %u in all\n", r->cap_xruns);
    }
    if (r->play.xruns != r->play_xruns) {
        r->play_xruns = r->play.xruns;
        LOGW("rb-nano: playback UNDERRUN, %u in all\n", r->play_xruns);
    }
}

static void process_block(radio_t *r, uint64_t now)
{
    const config_rbnano_t *c = r->c;
    uint64_t t0 = bench_us();   /* BENCH (remove before release) */
    /* Back from a stall with the transmitter still wanted. */
    if (r->ptt)
        set_line(r, true);
    int16_t frame[FM_FRAME];
    fm_rx_status_t st;
    /* With rx_access = or, a tone keeps the audio on with the noise squelch closed: the
     * tone as it stands before this block. */
    bool tone_in = c->rx_tone == RX_TONE_INPUT && gpio_get(r->ctcss_fd) == 1;
    r->rx.keep_open = c->rx_access == RX_ACCESS_OR && (tone_in || r->rx.tone);
    fm_rx_process(&r->rx, r->capbuf, frame, &st);
    r->blocks++;

    bool carrier = c->rx_carrier == RX_CARRIER_COS   ? gpio_get(r->cos_fd) == 1
                 : c->rx_carrier == RX_CARRIER_NOISE ? st.carrier : false;
    bool tone = c->rx_tone == RX_TONE_INPUT ? tone_in
              : c->rx_tone == RX_TONE_DECODE && st.tone;
    /* BENCH (remove before release): each change of the CTCSS decode. */
    if (c->rx_tone == RX_TONE_DECODE && st.tone != r->tone_logged) {
        r->tone_logged = st.tone;
        LOGI("rb-nano: CTCSS %s  fraction=%.2f  offset=%+.1f Hz\n",
             st.tone ? "DECODED" : r->rx.reverse_hold > 0 ? "LOST (reverse burst)" : "LOST",
             r->rx.tone_frac, r->rx.tone_off_hz);
    }
    bool active = c->rx_access == RX_ACCESS_COS   ? carrier
                : c->rx_access == RX_ACCESS_CTCSS ? tone
                : c->rx_access == RX_ACCESS_OR    ? carrier || tone
                :                                   carrier && tone;

    uint64_t t1 = bench_us();   /* BENCH (remove before release) */
    r->have_tx = false;
    bool was = r->keyed;
    if (active && !was) {
        r->keyed = true;
        if (c->rx_carrier == RX_CARRIER_NOISE)
            LOGI("rb-nano: RX started  quieting=%.0f dB\n", r->rx.quieting_db);
        else
            LOGI("rb-nano: RX started\n");
        r->ev.rx_key(r->ev.arg, true, now);
    }
    if (was || active)
        r->ev.rx_frame(r->ev.arg, frame, now);
    if (was && !active) {
        r->keyed = false;
        LOGI("rb-nano: RX ended\n");
        r->ev.rx_key(r->ev.arg, false, now);
    }

    if (r->ptt)
        r->ev.tx_tick(r->ev.arg, now);
    uint64_t t2 = bench_us();   /* BENCH (remove before release) */

    /* After a release, the burst in the audio, then nothing. A chicken burst is no tone
     * with the transmitter still on. */
    fm_tone_mode_t mode = FM_TONE_ON;
    if (!r->ptt) {
        mode = FM_TONE_OFF;
        if (r->releasing && r->release_k < r->burst_blocks && c->tx_ste == TX_STE_REVERSE)
            mode = FM_TONE_REVERSE;
    }
    int16_t out[2 * FM_BLOCK];
    fm_tx_process(&r->tx, r->have_tx ? r->txframe : NULL, mode, out);
    /* PREFILL_BLOCKS ahead in steady running; a whole block more is left over from an
     * underrun, not timing jitter. */
    int q = pcm_delay(&r->play);
    if (q >= (PREFILL_BLOCKS + 1) * FM_BLOCK) {
        r->dropped++;
        LOGW("rb-nano: playback queue %d ms: block DROPPED, %u in all\n",
             q * 1000 / FM_RATE, r->dropped);
    } else if (pcm_write(&r->play, out, FM_BLOCK) < 0) {
        /* Logged once; the stream is restarted each STALL_MS until a write goes. */
        if (!r->play_failed)
            LOGE("rb-nano: playback write: %m: RESTARTING playback\n");
        r->play_failed = true;
        if (now >= r->play_retry) {
            r->play_retry = now + STALL_MS;
            pcm_restart(&r->play);
        }
    } else if (r->play_failed) {
        r->play_failed = false;
        LOGI("rb-nano: playback BACK\n");
    }

    if (r->releasing) {
        /* The last audio leaves the codec release_q blocks after the release; the
         * transmitter drops after the burst that follows it. */
        if (r->release_k == r->release_q + r->burst_blocks) {
            set_line(r, false);
            r->releasing = false;
            LOGD("rb-nano: PTT line off, %d ms after the release\n", r->release_k * 20);
        }
        r->release_k++;
    }

    /* BENCH (remove before release): which part of a slow block took the time. */
    uint64_t t3 = bench_us();
    if (t3 - t0 > SLOW_US)
        LOGW("BENCH rb-nano: SLOW block %llu us: rx dsp %llu, rx events %llu, tx %llu\n",
             (unsigned long long)(t3 - t0), (unsigned long long)(t1 - t0),
             (unsigned long long)(t2 - t1), (unsigned long long)(t3 - t2));
}

static bool rbnano_handle(radio_t *r, int fd)
{
    if (fd != r->cap.fd)
        return false;
    for (;;) {
        int n = pcm_read(&r->cap, r->capbuf + r->capfill, FM_BLOCK - r->capfill);
        if (n < 0) {
            /* Out of the epoll set, or the error would wake the loop at once, forever;
             * the stall timer restarts it. */
            if (!r->stalled)   /* once, not at each retry */
                LOGE("rb-nano: capture read: %m: RESTARTING within %d ms\n", STALL_MS);
            poll_capture(r, false);
            break;
        }
        if (r->cap.xruns != r->cap_xruns)
            r->capfill = 0;   /* an overrun: the part block before it does not join the next */
        if (n == 0)
            break;
        r->capfill += n;
        if (r->capfill == FM_BLOCK) {
            r->capfill = 0;
            uint64_t now = monotonic_ms();
            r->stall_deadline = now + STALL_MS;
            if (r->stalled) {
                r->stalled = false;
                LOGI("rb-nano: capture audio BACK\n");
            }
            process_block(r, now);
        }
    }
    log_xruns(r);
    return true;
}

static uint64_t rbnano_next_deadline(const radio_t *r)
{
    return r->stall_deadline;
}

/* A stall: the transmitter must not stay on with nothing driving its release, so the
 * line drops now. Both streams start again; the next try is STALL_MS on. */
static void rbnano_tick(radio_t *r, uint64_t now)
{
    if (now < r->stall_deadline)
        return;
    if (!r->stalled)
        LOGE("rb-nano: no capture audio for %d ms: PTT line OFF, RESTARTING audio%s\n",
             STALL_MS, r->ptt ? " (the transmitter comes back with it)" : "");
    r->stalled = true;
    r->stall_deadline = now + STALL_MS;
    set_line(r, false);
    r->releasing = false;
    r->capfill = 0;
    poll_capture(r, false);
    if (pcm_restart(&r->cap) == 0)
        poll_capture(r, true);
    pcm_restart(&r->play);
}

static void rbnano_describe(const radio_t *r, char *buf, size_t len)
{
    static const char *const AUD[] = {"flat", "processed"};
    static const char *const ACC[] = {"cos", "ctcss", "or", "and"};
    static const char *const RXC[] = {"-", "cos", "noise"};      /* index + 1: -1 = not used */
    static const char *const RXT[] = {"-", "input", "decode"};
    static const char *const TXT[] = {"none", "main", "aux"};
    static const char *const STE[] = {"none", "chicken", "reverse"};
    const config_rbnano_t *c = r->c;
    char limit[24];
    if (c->tx_limit_off)
        snprintf(limit, sizeof(limit), "off");
    else
        snprintf(limit, sizeof(limit), "%.2f dBFS", c->tx_limit_db);
    snprintf(buf, len, "rb-nano  rx %s, access %s (COS %s, CTCSS %s)  tx %s, CTCSS %s, ste %s, "
             "limit %s, level %.1f dB, rx boost %.1f dB", AUD[c->rx_audio], ACC[c->rx_access],
             RXC[c->rx_carrier + 1], RXT[c->rx_tone + 1], AUD[c->tx_audio], TXT[c->tx_tone],
             STE[c->tx_ste], limit, c->tx_level_db,
             c->rx_boost_db);
}

static void rbnano_destroy(radio_t *r)
{
    if (!r)
        return;
    pcm_close(&r->cap);
    pcm_close(&r->play);
    gpio_close(r->ptt_fd);
    gpio_close(r->cos_fd);
    gpio_close(r->ctcss_fd);
    free(r);
}

int radio_rbnano_ptt_off(void)
{
    /* An output opens inactive, and gpio_close() sets it inactive again. */
    int fd = gpio_open(PIN_PTT, true, false, 0, "ptt");
    if (fd < 0)
        return -1;
    gpio_close(fd);
    return 0;
}

/* ── the level tools: --rx-level and --tx-level ─────────────────────── */

static volatile sig_atomic_t level_stop;
static struct termios term_saved;

static void level_signal(int sig)
{
    (void)sig;
    level_stop = 1;
}

/* Keys without Enter, Ctrl-C and SIGTERM to a clean stop. false: stdin is not a
 * terminal, no keys. */
static bool level_begin(void)
{
    level_stop = 0;
    struct sigaction sa = {.sa_handler = level_signal};
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (tcgetattr(STDIN_FILENO, &term_saved) != 0)
        return false;
    struct termios raw = term_saved;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    return true;
}

static void level_end(bool keys)
{
    if (keys)
        tcsetattr(STDIN_FILENO, TCSANOW, &term_saved);
}

int radio_rbnano_rx_level(void)
{
    /* No config: the level is set before the config is done. The codec is set as at
     * start, with rx_boost_db stepped by the + and - keys; the line output level does
     * not matter, nothing plays. No GPIO: PTT stays as it is. The noise level is
     * measured as the squelch measures it, with a reference of 0 dBFS, so it reads
     * straight as rx_noise_ref. */
    config_rbnano_t c = {.tx_level_db = -30.0, .rx_boost_db = 0};
    fm_rx_config_t rc = {.discriminator = true, .noise_squelch = true, .noise_ref_db = 0,
                         .open_db = 1000, .close_db = 1000, .strong_db = 1000, .gain = 1.0};
    fm_rx_t rx;
    pcm_t cap = {.fd = -1};
    int card = mixer_find_card(CARD_NAME);
    char device[16];
    snprintf(device, sizeof(device), "hw:%d,0", card);
    if (card < 0 || setup_codec(card, &c) < 0)
        return -1;
    if (pcm_open(&cap, device, true, FM_RATE, 1, FM_BLOCK, CAP_PERIODS, 0) < 0) {
        LOGE("rb-nano: the codec is in use: stop the service first (sudo systemctl stop usrp-rc)\n");
        return -1;
    }
    fm_rx_init(&rx, &rc);

    bool keys = level_begin();
    printf("rb-nano receive level, one line each second. %sCtrl-C to stop.\n",
           keys ? "+ and - step rx_boost_db. " : "");

    int16_t buf[FM_BLOCK], frame[FM_FRAME];
    int fill = 0, blocks = 0, peak = 0;
    int settle = LEVEL_BLOCKS;   /* the first second is not shown: the codec's start
                                  * transient and the noise envelope settling */
    unsigned clipped = 0;
    double noise_sum = 0;
    int rc_out = 0;
    while (!level_stop) {
        struct pollfd pfd[2] = {{.fd = cap.fd, .events = POLLIN},
                                {.fd = keys ? STDIN_FILENO : -1, .events = POLLIN}};
        int pr = poll(pfd, 2, STALL_MS);
        if (pr < 0 && errno == EINTR)
            continue;
        if (pr <= 0) {
            LOGE("rb-nano: no capture audio\n");
            rc_out = -1;
            break;
        }
        if (pfd[1].revents & POLLIN) {
            char k;
            while (read(STDIN_FILENO, &k, 1) == 1) {
                long step = lround(c.rx_boost_db / 1.5);
                if ((k == '+' || k == '=') && ADC_GAIN_0DB + step < ADC_GAIN_MAX)
                    step++;
                else if ((k == '-' || k == '_') && step > 0)
                    step--;
                else
                    continue;
                c.rx_boost_db = step * 1.5;
                mixer_setting_t s = {"ADC Gain Capture Volume", ADC_GAIN_0DB + step};
                mixer_apply(card, &s, 1);
                /* A new second from here, after the change settles. */
                blocks = peak = 0;
                clipped = 0;
                noise_sum = 0;
                settle = 5;
            }
        }
        if (!(pfd[0].revents & POLLIN))
            continue;
        int n = pcm_read(&cap, buf + fill, FM_BLOCK - fill);
        if (n < 0) {
            rc_out = -1;
            break;
        }
        fill += n;
        if (fill < FM_BLOCK)
            continue;
        fill = 0;
        fm_rx_status_t st;
        fm_rx_process(&rx, buf, frame, &st);
        if (settle > 0) {
            settle--;
            continue;
        }
        noise_sum += -rx.quieting_db;
        for (int i = 0; i < FM_BLOCK; i++) {
            int a = abs(buf[i]);
            if (a > peak)
                peak = a;
            if (buf[i] == INT16_MAX || buf[i] == INT16_MIN)
                clipped++;
        }
        if (++blocks < LEVEL_BLOCKS)
            continue;
        double peak_db = peak > 0 ? 20.0 * log10(peak / 32768.0) : -99.9;
        printf("rx_boost_db = %.1f   peak %5.1f dBFS  clipped %-4u  rx_noise_ref = %.1f\n",
               c.rx_boost_db, peak_db, clipped, noise_sum / blocks);
        blocks = peak = 0;
        clipped = 0;
        noise_sum = 0;
    }
    level_end(keys);
    pcm_close(&cap);
    return rc_out;
}

#define TX_LEVEL_IDLE_MS (3 * 60 * 1000)   /* --tx-level unkeys after this with no key */

int radio_rbnano_tx_level(const config_rbnano_t *cfg)
{
    /* The transmit chain as in operation, from the config, with the levels stepped by
     * keys. CTCSS mode: the CTCSS tone alone. Clean mode: a 1 kHz sine at the highest
     * voice level, past the clipper, with the CTCSS tone: together full scale. Loud
     * mode: a 1 kHz tone at full scale into the chain, which the clipper always clips,
     * with the CTCSS tone. */
    enum { MODE_CTCSS, MODE_CLEAN, MODE_LOUD } mode;
    static const char *const MODE_NAME[] = {"CTCSS only", "clean 1 kHz", "loud 1 kHz"};
    config_rbnano_t c = *cfg;
    bool tone = c.tx_tone != TX_TONE_NONE;
    int card = mixer_find_card(CARD_NAME);
    char device[16];
    snprintf(device, sizeof(device), "hw:%d,0", card);
    if (card < 0 || setup_codec(card, &c) < 0)
        return -1;
    pcm_t play = {.fd = -1};
    if (pcm_open(&play, device, false, FM_RATE, 2, FM_BLOCK, PLAY_PERIODS,
                 PREFILL_BLOCKS * FM_BLOCK) < 0) {
        LOGE("rb-nano: the codec is in use: stop the service first (sudo systemctl stop usrp-rc)\n");
        return -1;
    }
    int ptt = gpio_open(PIN_PTT, true, false, 0, "ptt");
    if (ptt < 0) {
        pcm_close(&play);
        return -1;
    }
    fm_tx_config_t tc = {
        .preemphasis = c.tx_audio == AUDIO_FLAT,
        .limit = c.tx_limit_off ? 0.0 : pow(10.0, c.tx_limit_db / 20.0),
        .tone_hz = tone ? c.tx_tone_hz : 0, .tone_level = c.tx_tone_level,
        .tone_aux = c.tx_tone == TX_TONE_AUX,
    };
    fm_tx_t tx;
    fm_tx_init(&tx, &tc);

    bool keys = level_begin();
    mode = tone ? MODE_CTCSS : MODE_CLEAN;
    printf("rb-nano transmit level. TRANSMITTING: use a dummy load or the service monitor.\n"
           "c = CTCSS only%s, s = clean 1 kHz, l = loud 1 kHz, clipped on purpose%s.\n"
           "+ and - step tx_tone_level (CTCSS only) or tx_limit (loud 1 kHz).\n"
           "< and > step tx_level_db. The transmitter stops after 3 minutes with no key.\n"
           "Ctrl-C to stop.\n",
           tone ? "" : " (none: tx_tone = none)",
           c.tx_limit_off ? " (none: tx_limit = 0)" : "");
    gpio_set(ptt, true);

    int16_t frame[FM_FRAME], out[2 * FM_BLOCK];
    long n = 0, m = 0;
    bool show = true;
    int rc_out = 0;
    uint64_t last_key = monotonic_ms();
    while (!level_stop) {
        if (show) {
            char lim[24];
            if (c.tx_limit_off)
                snprintf(lim, sizeof(lim), "0 (off)");
            else
                snprintf(lim, sizeof(lim), "%.2f", c.tx_limit_db);
            printf("%-12s tx_level_db = %.1f   tx_tone_level = %.3f   tx_limit = %s\n",
                   MODE_NAME[mode], c.tx_level_db, c.tx_tone_level, lim);
            show = false;
        }
        if (monotonic_ms() - last_key > TX_LEVEL_IDLE_MS) {
            printf("No key for 3 minutes: transmitter OFF.\n");
            break;
        }
        struct pollfd pfd[2] = {{.fd = play.fd, .events = POLLOUT},
                                {.fd = keys ? STDIN_FILENO : -1, .events = POLLIN}};
        int pr = poll(pfd, 2, STALL_MS);
        if (pr < 0 && errno == EINTR)
            continue;
        if (pr < 0) {
            rc_out = -1;
            break;
        }
        if (pfd[1].revents & POLLIN) {
            char k;
            while (read(STDIN_FILENO, &k, 1) == 1) {
                last_key = monotonic_ms();
                double max_db;
                switch (k) {
                case 'c': if (tone) mode = MODE_CTCSS; break;
                case 's': mode = MODE_CLEAN; break;
                case 'l': if (!c.tx_limit_off) mode = MODE_LOUD; break;
                case '+': case '=': case '-': case '_': {
                    double d = (k == '+' || k == '=') ? 1.0 : -1.0;
                    if (mode == MODE_CTCSS) {
                        c.tx_tone_level = fmin(0.3, fmax(0.03, c.tx_tone_level + d * 0.005));
                        tx.c.tone_level = c.tx_tone_level;
                    } else if (mode == MODE_LOUD) {
                        c.tx_limit_db += d * 0.25;
                    } else {
                        continue;
                    }
                    /* The tone's share moves the highest tx_limit. */
                    max_db = config_tx_limit_max_db(&c);
                    c.tx_limit_db = fmax(-30.0, fmin(max_db, c.tx_limit_db));
                    tx.c.limit = c.tx_limit_off ? 0.0 : pow(10.0, c.tx_limit_db / 20.0);
                    break;
                }
                case '<': case ',': case '>': case '.': {
                    double v = c.tx_level_db + ((k == '>' || k == '.') ? 1.5 : -1.5);
                    if (v <= 0.0 && v >= -30.0) {
                        c.tx_level_db = v;
                        mixer_setting_t s = {"Line Out Playback Volume",
                                             LINE_OUT_MAX + lround(v / 1.5)};
                        mixer_apply(card, &s, 1);
                    }
                    break;
                }
                default:
                    continue;
                }
                show = true;
            }
        }
        if (!(pfd[0].revents & POLLOUT))
            continue;
        const int16_t *in = NULL;
        if (mode == MODE_LOUD) {
            for (int i = 0; i < FM_FRAME; i++, n++)
                frame[i] = (int16_t)lrint(32000.0 * sin(2.0 * M_PI * 1000.0 * (double)n / 8000.0));
            in = frame;
        }
        fm_tx_process(&tx, in, FM_TONE_ON, out);
        if (mode == MODE_CLEAN) {
            /* On MAIN, with room left for a CTCSS tone there: the sum peaks at full scale. */
            double amp = 32767.0 * (c.tx_tone == TX_TONE_MAIN ? 1.0 - c.tx_tone_level : 1.0);
            for (int i = 0; i < FM_BLOCK; i++, m++) {
                double v = out[2 * i] + amp * sin(2.0 * M_PI * 1000.0 * (double)m / FM_RATE);
                out[2 * i] = (int16_t)lrint(fmax(-32767.0, fmin(32767.0, v)));
            }
        }
        if (pcm_write(&play, out, FM_BLOCK) < 0) {
            rc_out = -1;
            break;
        }
    }
    gpio_set(ptt, false);
    gpio_close(ptt);
    level_end(keys);
    pcm_close(&play);
    printf("Transmitter OFF.\n");
    return rc_out;
}

static unsigned rbnano_tx_clipped(radio_t *r)
{
    unsigned n = r->tx.clipped;
    r->tx.clipped = 0;
    return n;
}

const radio_ops_t radio_rbnano_ops = {
    .create        = rbnano_create,
    .handle        = rbnano_handle,
    .send          = rbnano_send,
    .set_ptt       = rbnano_set_ptt,
    .next_deadline = rbnano_next_deadline,
    .tick          = rbnano_tick,
    .describe      = rbnano_describe,
    .tx_clipped    = rbnano_tx_clipped,
    .destroy       = rbnano_destroy,
};
