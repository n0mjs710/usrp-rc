/* The rb-nano radio interface: the rb-nano board on a NanoPi NEO. The H3 codec at
 * 24000 Hz carries the audio, and GPIO lines carry PTT, COS and CTCSS detect.
 * The pins and the codec's connections are fixed by the board: rbnano.h.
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
#include "rbnano.h"
#include "fm_dsp.h"
#include "gpio.h"
#include "mixer.h"
#include "pcm.h"
#include "util.h"
#include "log.h"
#include <math.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <unistd.h>


#define SMETER_BLOCKS 10   /* 200 ms: people talk soon after the key-up */

struct radio {
    const config_rbnano_t *c;
    radio_events_t ev;
    pcm_t cap, play;
    fm_rx_t rx;
    fm_tx_t tx;
    int ptt_fd, cos_fd, ctcss_fd, led_fd;
    int epfd;
    bool cap_polled;          /* the capture fd is in the epoll set */

    int16_t capbuf[FM_BLOCK];
    int     capfill;
    bool    keyed;
    int     smeter_blocks;    /* blocks in the S meter reading, up to SMETER_BLOCKS */
    double  smeter_db;        /* the highest quieting in them */

    int16_t txframe[AUDIO_FRAME];
    bool    have_tx;          /* a frame was sent for this block */
    bool    ptt;              /* the controller wants the transmitter on */
    bool    ptt_line;         /* the PTT line is on */
    bool    releasing;        /* released: the burst and the drop are counting */
    int     release_k;        /* blocks written since the release */
    int     release_q;        /* playback delay at the release, in blocks */
    int     burst_blocks;

    unsigned cap_xruns, play_xruns;
    unsigned dropped;         /* blocks dropped to bring the playback queue back */
    uint64_t stall_deadline;  /* no capture audio by then: a stall */
    bool     stalled;
    bool     play_failed;     /* a playback write failed: logged, retried each STALL_MS */
    uint64_t play_retry;
};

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
int rbnano_setup_codec(int card, const config_rbnano_t *c)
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

/* The codec found and set up as at start: its card, and the device in `device`, or -1. */
int rbnano_open_codec(const config_rbnano_t *c, char device[16])
{
    int card = mixer_find_card(RBNANO_CARD);
    if (card < 0 || rbnano_setup_codec(card, c) < 0)
        return -1;
    snprintf(device, 16, "hw:%d,0", card);
    return card;
}

/* The two streams, as the interface and the level tools all run them. */
int rbnano_open_capture(pcm_t *p, const char *device)
{
    return pcm_open(p, device, true, FM_RATE, 1, FM_BLOCK, CAP_PERIODS, 0);
}

int rbnano_open_playback(pcm_t *p, const char *device)
{
    return pcm_open(p, device, false, FM_RATE, 2, FM_BLOCK, PLAY_PERIODS, PREFILL_BLOCKS * FM_BLOCK);
}

/* The clipper's level as a fraction of full scale; 0 = no clipper. */
double rbnano_tx_limit(const config_rbnano_t *c)
{
    return c->tx_limit_off ? 0.0 : pow(10.0, c->tx_limit_db / 20.0);
}

fm_tx_config_t rbnano_tx_config(const config_rbnano_t *c)
{
    return (fm_tx_config_t){
        .preemphasis = c->tx_audio == AUDIO_FLAT,
        .limit = rbnano_tx_limit(c),
        .voice_aux = c->tx_output == TX_OUTPUT_AUX,
        .tone_hz = c->tx_tone != TX_TONE_NONE ? c->tx_tone_hz : 0,
        .tone_level = c->tx_tone_level, .tone_aux = c->tx_tone == TX_TONE_AUX,
        .reverse_deg = c->tx_ste == TX_STE_REVERSE_180 ? REVERSE_180_DEG : REVERSE_DEG,
    };
}

static int rbnano_create(radio_t **out, const config_t *cfg, int epfd, const radio_events_t *ev)
{
    radio_t *r = calloc(1, sizeof(*r));
    if (!r)
        return -1;
    const config_rbnano_t *c = &cfg->rbnano;
    r->c = c;
    r->ev = *ev;
    r->ptt_fd = r->cos_fd = r->ctcss_fd = r->led_fd = -1;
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
    fm_tx_config_t tc = rbnano_tx_config(c);
    fm_rx_init(&r->rx, &rc);
    fm_tx_init(&r->tx, &tc);
    r->burst_blocks = c->tx_ste == TX_STE_CHICKEN     ? c->tx_chicken_ms / 20
                    : c->tx_ste == TX_STE_REVERSE     ? REVERSE_BLOCKS
                    : c->tx_ste == TX_STE_REVERSE_180 ? REVERSE_180_BLOCKS : 0;

    if ((r->ptt_fd = gpio_open(PIN_PTT, true, false, 0, "ptt")) < 0)
        goto fail;
    if ((r->led_fd = gpio_open(PIN_RX_LED, true, true, 0, "rx led")) < 0)
        goto fail;
    if (c->rx_carrier == RX_CARRIER_COS
        && (r->cos_fd = gpio_open(PIN_COS, false, true, DEBOUNCE_MS, "cos")) < 0)
        goto fail;
    if (c->rx_tone == RX_TONE_INPUT
        && (r->ctcss_fd = gpio_open(PIN_CTCSS, false, true, DEBOUNCE_MS, "ctcss")) < 0)
        goto fail;

    char device[16];
    if (rbnano_open_codec(c, device) < 0 || rbnano_open_capture(&r->cap, device) < 0
        || rbnano_open_playback(&r->play, device) < 0)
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
    gpio_close(r->led_fd);
    gpio_close(r->cos_fd);
    gpio_close(r->ctcss_fd);
    free(r);
    return -1;
}

static void rbnano_send(radio_t *r, const int16_t frame[AUDIO_FRAME])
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

static int rbnano_smeter(const radio_t *r)
{
    return r->smeter_blocks ? config_smeter(r->c->smeter_scale, r->smeter_db) : 0;
}

static void process_block(radio_t *r, uint64_t now)
{
    const config_rbnano_t *c = r->c;
    /* Back from a stall with the transmitter still wanted. */
    if (r->ptt)
        set_line(r, true);
    int16_t frame[AUDIO_FRAME];
    fm_rx_status_t st;
    /* With rx_access = or, a tone keeps the audio on with the noise squelch closed: the
     * tone as it stands before this block. */
    bool tone_in = c->rx_tone == RX_TONE_INPUT && gpio_get(r->ctcss_fd) == 1;
    r->rx.keep_open = c->rx_access == RX_ACCESS_OR && (tone_in || r->rx.tone);
    fm_rx_process(&r->rx, r->capbuf, frame, &st);

    bool carrier = c->rx_carrier == RX_CARRIER_COS   ? gpio_get(r->cos_fd) == 1
                 : c->rx_carrier == RX_CARRIER_NOISE ? st.carrier : false;
    bool tone = c->rx_tone == RX_TONE_INPUT ? tone_in
              : c->rx_tone == RX_TONE_DECODE && st.tone;
    bool active = c->rx_access == RX_ACCESS_COS   ? carrier
                : c->rx_access == RX_ACCESS_CTCSS ? tone
                : c->rx_access == RX_ACCESS_OR    ? carrier || tone
                :                                   carrier && tone;

    r->have_tx = false;
    bool was = r->keyed;
    if (active && !was) {
        r->keyed = true;
        gpio_set(r->led_fd, true);
        r->smeter_blocks = 0;
        LOGI("rb-nano: RX started\n");
        r->ev.rx_key(r->ev.arg, true, now);
    }
    /* The highest, not the average: the noise envelope is still falling at first, and
     * voice in the noise band reads as less quieting. */
    if (active && c->rx_carrier == RX_CARRIER_NOISE && r->smeter_blocks < SMETER_BLOCKS)
        r->smeter_db = r->smeter_blocks++ ? fmax(r->smeter_db, r->rx.quieting_db) : r->rx.quieting_db;
    if (was || active)
        r->ev.rx_frame(r->ev.arg, frame, now);
    if (was && !active) {
        r->keyed = false;
        gpio_set(r->led_fd, false);
        int s = rbnano_smeter(r);
        if (s)
            LOGI("rb-nano: RX ended  S%d%s  quieting=%.0f dB\n", s < SMETER_MAX ? s : 9,
                 s < SMETER_MAX ? "" : "+20", r->smeter_db);
        else
            LOGI("rb-nano: RX ended\n");
        r->ev.rx_key(r->ev.arg, false, now);
    }

    if (r->ptt)
        r->ev.tx_tick(r->ev.arg, now);

    /* After a release, the burst in the audio, then nothing. A chicken burst is no tone
     * with the transmitter still on. */
    fm_tone_mode_t mode = FM_TONE_ON;
    if (!r->ptt) {
        mode = FM_TONE_OFF;
        if (r->releasing && r->release_k < r->burst_blocks && c->tx_ste >= TX_STE_REVERSE)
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
#define NAME(key, v) config_choice("rb-nano", key, v)
    const config_rbnano_t *c = r->c;
    char limit[24];
    if (c->tx_limit_off)
        snprintf(limit, sizeof(limit), "off");
    else
        snprintf(limit, sizeof(limit), "%.2f dBFS", c->tx_limit_db);
    snprintf(buf, len, "rb-nano  rx %s, access %s (COS %s, CTCSS %s)  tx %s on %s, CTCSS %s, ste %s, "
             "limit %s, level %.1f dB, rx boost %.1f dB", NAME("rx_audio", c->rx_audio),
             NAME("rx_access", c->rx_access), NAME("rx_carrier", c->rx_carrier),
             NAME("rx_tone", c->rx_tone), NAME("tx_audio", c->tx_audio), NAME("tx_output", c->tx_output),
             NAME("tx_tone", c->tx_tone), NAME("tx_ste", c->tx_ste), limit, c->tx_level_db, c->rx_boost_db);
#undef NAME
}

static void rbnano_destroy(radio_t *r)
{
    if (!r)
        return;
    pcm_close(&r->cap);
    pcm_close(&r->play);
    gpio_close(r->ptt_fd);
    gpio_close(r->led_fd);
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
    gpio_close(gpio_open(PIN_RX_LED, true, true, 0, "rx led"));
    return 0;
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
    .smeter        = rbnano_smeter,
    .destroy       = rbnano_destroy,
};
