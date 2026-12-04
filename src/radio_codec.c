/* The codec radio interface: the computer's audio codec at 24000 Hz and GPIO lines.
 *
 * The capture clock drives everything. Each 20 ms capture block is processed (fm_dsp),
 * delivered as one 8 kHz frame, and answered with one 20 ms playback block. Capture and
 * playback run from the same codec clock, so the playback queue stays at its prefill.
 *
 * PTT on is immediate: the transmitter is on before its first audio. PTT off and the
 * squelch tail elimination burst follow the audio: the release is counted in blocks
 * from the moment the controller releases, against the playback delay at that moment,
 * so the transmitter drops when its last audio has left the codec. */

#include "radio.h"
#include "fm_dsp.h"
#include "gpio.h"
#include "pcm.h"
#include "util.h"
#include "log.h"
#include <math.h>
#include <string.h>
#include <sys/epoll.h>

#define PERIODS          4    /* capture and playback buffers, 80 ms */
#define PREFILL_BLOCKS   2    /* playback queue, 40 ms */
#define CHICKEN_BLOCKS   10   /* 200 ms */
#define REVERSE_BLOCKS   9    /* 180 ms */
#define REVERSE_DEG      -120.0
#define NOISE_LOG_BLOCKS 250  /* 5 s */
#define STALL_MS         1000

struct radio {
    const config_t *cfg;
    const config_codec_t *c;
    radio_events_t ev;
    pcm_t cap, play;
    fm_rx_t rx;
    fm_tx_t tx;
    int ptt_fd, cos_fd, tone_fd, tx_tone_fd;

    int16_t capbuf[FM_BLOCK];
    int     capfill;
    bool    keyed;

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

static int codec_create(radio_t **out, const config_t *cfg, int epfd, const radio_events_t *ev)
{
    radio_t *r = calloc(1, sizeof(*r));
    if (!r)
        return -1;
    const config_codec_t *c = &cfg->codec;
    r->cfg = cfg;
    r->c = c;
    r->ev = *ev;
    r->ptt_fd = r->cos_fd = r->tone_fd = r->tx_tone_fd = -1;

    fm_rx_config_t rc = {
        .discriminator = c->rx_audio == RX_AUDIO_DISCRIMINATOR,
        .noise_squelch = c->rx_carrier == RX_CARRIER_NOISE,
        .noise_ref_db  = c->rx_noise_ref,
        .open_db = c->rx_noise_open, .close_db = c->rx_noise_close,
        .strong_db = c->rx_noise_strong, .weak_tail_ms = c->rx_noise_tail_ms,
        .tone_hz = c->rx_tone == RX_TONE_DECODE ? c->rx_tone_hz : 0,
        .tone_open = c->rx_tone_open, .tone_close = c->rx_tone_close,
        .gain = c->rx_gain,
    };
    fm_tx_config_t tc = {
        .flat = c->tx_audio == TX_AUDIO_FLAT,
        .preemphasis = c->tx_preemphasis, .limiter = c->tx_limiter, .limit = c->tx_limit,
        .tone_hz = c->tx_tone == TX_TONE_GENERATE ? c->tx_tone_hz : 0,
        .tone_level = c->tx_tone_level, .reverse_deg = REVERSE_DEG, .gain = c->tx_gain,
    };
    fm_rx_init(&r->rx, &rc);
    fm_tx_init(&r->tx, &tc);
    r->burst_blocks = c->tx_ste == TX_STE_CHICKEN ? CHICKEN_BLOCKS
                    : c->tx_ste == TX_STE_REVERSE ? REVERSE_BLOCKS : 0;

    r->ptt_fd = gpio_open(c->ptt_gpio, true, c->ptt_polarity == GPIO_ACTIVE_LOW, 0, "ptt");
    if (r->ptt_fd < 0)
        goto fail;
    if (c->rx_carrier == RX_CARRIER_COS
        && (r->cos_fd = gpio_open(c->cos_gpio, false, c->cos_polarity == GPIO_ACTIVE_LOW,
                                  c->gpio_debounce_ms, "cos")) < 0)
        goto fail;
    if (c->rx_tone == RX_TONE_GPIO
        && (r->tone_fd = gpio_open(c->tone_gpio, false, c->tone_polarity == GPIO_ACTIVE_LOW,
                                   c->gpio_debounce_ms, "tone")) < 0)
        goto fail;
    if (c->tx_tone == TX_TONE_GPIO
        && (r->tx_tone_fd = gpio_open(c->tx_tone_gpio, true,
                                      c->tx_tone_polarity == GPIO_ACTIVE_LOW, 0, "tx_tone")) < 0)
        goto fail;

    if (pcm_open(&r->cap, c->device, true, FM_RATE, 1, FM_BLOCK, PERIODS, 0) < 0)
        goto fail;
    if (pcm_open(&r->play, c->device, false, FM_RATE, 1, FM_BLOCK, PERIODS,
                 PREFILL_BLOCKS * FM_BLOCK) < 0)
        goto fail;

    struct epoll_event e = {.events = EPOLLIN, .data.fd = r->cap.fd};
    epoll_ctl(epfd, EPOLL_CTL_ADD, r->cap.fd, &e);
    r->stall_deadline = monotonic_ms() + STALL_MS;
    if (noise_measuring(r))
        LOGW("codec: rx_noise_ref is not set: the squelch stays CLOSED and the noise level "
             "is logged each 5 s; set rx_noise_ref to it with no signal\n");
    *out = r;
    return 0;

fail:
    pcm_close(&r->cap);
    pcm_close(&r->play);
    gpio_close(r->ptt_fd);
    gpio_close(r->cos_fd);
    gpio_close(r->tone_fd);
    gpio_close(r->tx_tone_fd);
    free(r);
    return -1;
}

static void codec_send(radio_t *r, const int16_t frame[160])
{
    memcpy(r->txframe, frame, sizeof(r->txframe));
    r->have_tx = true;
}

static void set_tx_tone_line(radio_t *r, bool on)
{
    if (r->tx_tone_fd >= 0)
        gpio_set(r->tx_tone_fd, on);
}

static void codec_set_ptt(radio_t *r, bool on, uint64_t now)
{
    (void)now;
    if (on == r->ptt)
        return;
    r->ptt = on;
    if (on) {
        /* Also a key-up during a burst: the burst stops and the tone is normal again. */
        r->releasing = false;
        gpio_set(r->ptt_fd, true);
        set_tx_tone_line(r, true);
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
        LOGW("codec: capture OVERRUN, %u in all\n", r->cap_xruns);
    }
    if (r->play.xruns != r->play_xruns) {
        r->play_xruns = r->play.xruns;
        LOGW("codec: playback UNDERRUN, %u in all\n", r->play_xruns);
    }
}

static void process_block(radio_t *r, uint64_t now)
{
    const config_codec_t *c = r->c;
    int16_t frame[FM_FRAME];
    fm_rx_status_t st;
    fm_rx_process(&r->rx, r->capbuf, frame, &st);
    r->blocks++;

    bool carrier = c->rx_carrier == RX_CARRIER_COS ? gpio_get(r->cos_fd) == 1 : st.carrier;
    if (noise_measuring(r)) {
        carrier = false;
        if (r->blocks % NOISE_LOG_BLOCKS == 0)
            LOGI("codec: noise level %.1f dBFS\n", -r->rx.quieting_db);
    }
    bool tone = c->rx_tone == RX_TONE_GPIO   ? gpio_get(r->tone_fd) == 1
              : c->rx_tone == RX_TONE_DECODE ? st.tone : true;
    bool active = carrier && tone;

    r->have_tx = false;
    bool was = r->keyed;
    if (active && !was) {
        r->keyed = true;
        if (c->rx_carrier == RX_CARRIER_NOISE)
            LOGI("codec: RX started  quieting=%.0f dB\n", r->rx.quieting_db);
        else
            LOGI("codec: RX started\n");
        r->ev.rx_key(r->ev.arg, true, now);
    }
    if (was || active)
        r->ev.rx_frame(r->ev.arg, frame, now);
    if (was && !active) {
        r->keyed = false;
        LOGI("codec: RX ended\n");
        r->ev.rx_key(r->ev.arg, false, now);
    }

    if (r->ptt)
        r->ev.tx_tick(r->ev.arg, now);

    /* After a release, the burst in the audio, then nothing. */
    fm_tone_mode_t mode = FM_TONE_ON;
    if (!r->ptt) {
        mode = FM_TONE_OFF;
        if (r->releasing && r->release_k < r->burst_blocks && c->tx_ste == TX_STE_REVERSE)
            mode = FM_TONE_REVERSE;
    }
    int16_t out[FM_BLOCK];
    fm_tx_process(&r->tx, r->have_tx ? r->txframe : NULL, mode, out);
    if (pcm_write(&r->play, out, FM_BLOCK) < 0)
        LOGE("codec: playback write: %m\n");

    if (r->releasing) {
        /* The last audio leaves the codec release_q blocks after the release: the
         * radio's tone stops there for a chicken burst, the transmitter after the burst. */
        if (r->release_k == r->release_q)
            set_tx_tone_line(r, false);
        if (r->release_k == r->release_q + r->burst_blocks) {
            gpio_set(r->ptt_fd, false);
            r->releasing = false;
            LOGD("codec: PTT line off, %d ms after the release\n", r->release_k * 20);
        }
        r->release_k++;
    }
    log_xruns(r);
}

static bool codec_handle(radio_t *r, int fd)
{
    if (fd != r->cap.fd)
        return false;
    for (;;) {
        int n = pcm_read(&r->cap, r->capbuf + r->capfill, FM_BLOCK - r->capfill);
        if (n < 0) {
            LOGE("codec: capture read: %m\n");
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

static uint64_t codec_next_deadline(const radio_t *r)
{
    return r->stall_logged ? 0 : r->stall_deadline;
}

static void codec_tick(radio_t *r, uint64_t now)
{
    if (!r->stall_logged && now >= r->stall_deadline) {
        LOGE("codec: no capture audio for %d ms\n", STALL_MS);
        r->stall_logged = true;
    }
}

static void codec_describe(const radio_t *r, char *buf, size_t len)
{
    static const char *const RXA[] = {"discriminator", "processed"};
    static const char *const RXC[] = {"cos", "noise"};
    static const char *const RXT[] = {"none", "gpio", "decode"};
    static const char *const TXA[] = {"flat", "processed"};
    static const char *const TXT[] = {"none", "gpio", "generate"};
    static const char *const STE[] = {"none", "chicken", "reverse"};
    const config_codec_t *c = r->c;
    snprintf(buf, len, "codec %s 24000 Hz  rx %s/%s/%s  tx %s/%s/%s", c->device,
             RXA[c->rx_audio], RXC[c->rx_carrier], RXT[c->rx_tone],
             TXA[c->tx_audio], TXT[c->tx_tone], STE[c->tx_ste]);
}

static void codec_destroy(radio_t *r)
{
    if (!r)
        return;
    pcm_close(&r->cap);
    pcm_close(&r->play);
    gpio_close(r->ptt_fd);
    gpio_close(r->cos_fd);
    gpio_close(r->tone_fd);
    gpio_close(r->tx_tone_fd);
    free(r);
}

const radio_ops_t radio_codec_ops = {
    .create        = codec_create,
    .handle        = codec_handle,
    .send          = codec_send,
    .set_ptt       = codec_set_ptt,
    .next_deadline = codec_next_deadline,
    .tick          = codec_tick,
    .describe      = codec_describe,
    .destroy       = codec_destroy,
};
