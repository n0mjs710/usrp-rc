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
#include <string.h>
#include <sys/epoll.h>

#define CARD             0
#define DEVICE           "hw:0,0"
#define PIN_PTT          "PA6"
#define PIN_COS          "PG11"
#define PIN_CTCSS        "PG6"
#define DEBOUNCE_MS      20
#define PERIODS          4    /* capture and playback buffers, 80 ms */
#define PREFILL_BLOCKS   2    /* playback queue, 40 ms */
#define CHICKEN_BLOCKS   10   /* 200 ms */
#define REVERSE_BLOCKS   9    /* 180 ms */
#define REVERSE_DEG      -120.0
#define NOISE_LOG_BLOCKS 250  /* 5 s */
#define STALL_MS         1000
#define LINE_OUT_MAX     31   /* 0 dB; 1.5 dB a step */

struct radio {
    const config_rbnano_t *c;
    radio_events_t ev;
    pcm_t cap, play;
    fm_rx_t rx;
    fm_tx_t tx;
    int ptt_fd, cos_fd, ctcss_fd;

    int16_t capbuf[FM_BLOCK];
    int     capfill;
    bool    keyed;
    bool    tone_logged;      /* BENCH (remove before release): last logged CTCSS decode */

    int16_t txframe[FM_FRAME];
    bool    have_tx;          /* a frame was sent for this block */
    bool    ptt;              /* the controller wants the transmitter on */
    bool    releasing;        /* released: the burst and the drop are counting */
    int     release_k;        /* blocks written since the release */
    int     release_q;        /* playback delay at the release, in blocks */
    int     burst_blocks;

    unsigned cap_xruns, play_xruns;
    unsigned blocks;
    uint64_t stall_deadline;
    bool     stall_logged;
};

static bool noise_measuring(const radio_t *r)
{
    return r->c->rx_carrier == RX_CARRIER_NOISE && r->c->rx_noise_ref == 0;
}

/* The codec's analog path. MIC1 is the only input; nothing of the input reaches the
 * output in analog. Gains are at 0 dB, except the line output, the transmit level. */
static int setup_codec(const config_rbnano_t *c)
{
    long line_out = LINE_OUT_MAX + lround(c->tx_level_db / 1.5);
    const mixer_setting_t S[] = {
        {"Mic1 Capture Switch",            1},
        {"Mic2 Capture Switch",            0},
        {"Line In Capture Switch",         0},
        {"Mixer Capture Switch",           0},
        {"Mixer Reversed Capture Switch",  0},
        {"Mic1 Boost Volume",              0},
        {"ADC Gain Capture Volume",        3},    /* 0 dB */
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
    return mixer_apply(CARD, S, (int)(sizeof(S) / sizeof(S[0])));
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
        .preemphasis = c->tx_audio == AUDIO_FLAT, .limit = c->tx_limit,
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

    if (setup_codec(c) < 0)
        goto fail;
    if (pcm_open(&r->cap, DEVICE, true, FM_RATE, 1, FM_BLOCK, PERIODS, 0) < 0)
        goto fail;
    if (pcm_open(&r->play, DEVICE, false, FM_RATE, 2, FM_BLOCK, PERIODS,
                 PREFILL_BLOCKS * FM_BLOCK) < 0)
        goto fail;

    struct epoll_event e = {.events = EPOLLIN, .data.fd = r->cap.fd};
    epoll_ctl(epfd, EPOLL_CTL_ADD, r->cap.fd, &e);
    r->stall_deadline = monotonic_ms() + STALL_MS;
    if (noise_measuring(r))
        LOGW("rb-nano: rx_noise_ref is not set: the squelch stays CLOSED and the noise level "
             "is logged each 5 s; set rx_noise_ref to it with no signal\n");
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
        gpio_set(r->ptt_fd, true);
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
    if (noise_measuring(r)) {
        carrier = false;
        if (r->blocks % NOISE_LOG_BLOCKS == 0)
            LOGI("rb-nano: noise level %.1f dBFS\n", -r->rx.quieting_db);
    }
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
    if (pcm_write(&r->play, out, FM_BLOCK) < 0)
        LOGE("rb-nano: playback write: %m\n");

    if (r->releasing) {
        /* The last audio leaves the codec release_q blocks after the release; the
         * transmitter drops after the burst that follows it. */
        if (r->release_k == r->release_q + r->burst_blocks) {
            gpio_set(r->ptt_fd, false);
            r->releasing = false;
            LOGD("rb-nano: PTT line off, %d ms after the release\n", r->release_k * 20);
        }
        r->release_k++;
    }
    log_xruns(r);
}

static bool rbnano_handle(radio_t *r, int fd)
{
    if (fd != r->cap.fd)
        return false;
    for (;;) {
        int n = pcm_read(&r->cap, r->capbuf + r->capfill, FM_BLOCK - r->capfill);
        if (n < 0) {
            LOGE("rb-nano: capture read: %m\n");
            break;
        }
        if (n == 0)
            break;
        r->capfill += n;
        if (r->capfill == FM_BLOCK) {
            r->capfill = 0;
            uint64_t now = monotonic_ms();
            r->stall_deadline = now + STALL_MS;
            r->stall_logged = false;
            process_block(r, now);
        }
    }
    log_xruns(r);
    return true;
}

static uint64_t rbnano_next_deadline(const radio_t *r)
{
    return r->stall_logged ? 0 : r->stall_deadline;
}

static void rbnano_tick(radio_t *r, uint64_t now)
{
    if (!r->stall_logged && now >= r->stall_deadline) {
        LOGE("rb-nano: no capture audio for %d ms\n", STALL_MS);
        r->stall_logged = true;
    }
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
    snprintf(buf, len, "rb-nano  rx %s, access %s (COS %s, CTCSS %s)  tx %s, tone %s, ste %s, "
             "limit %.2f, level %.1f dB", AUD[c->rx_audio], ACC[c->rx_access],
             RXC[c->rx_carrier + 1], RXT[c->rx_tone + 1], AUD[c->tx_audio], TXT[c->tx_tone],
             STE[c->tx_ste], c->tx_limit, c->tx_level_db);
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

const radio_ops_t radio_rbnano_ops = {
    .create        = rbnano_create,
    .handle        = rbnano_handle,
    .send          = rbnano_send,
    .set_ptt       = rbnano_set_ptt,
    .next_deadline = rbnano_next_deadline,
    .tick          = rbnano_tick,
    .describe      = rbnano_describe,
    .destroy       = rbnano_destroy,
};
