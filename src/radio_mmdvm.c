/* The mmdvm radio interface: MMDVM-Host's FM Network protocol over UDP.
 *
 * MMDVM-Host marks each received transmission with FMS ... FME, and sends its audio as
 * FMD of any even length up to 160 samples: fm_reframe makes 160-sample frames of it.
 * Toward MMDVM-Host there is no key marker: MMDVM-Host accepts only FMD from a gateway,
 * so the flow of frames is the PTT. A 20 ms pacing timer runs while PTT is on. */

#include "radio.h"
#include "fm_protocol.h"
#include "fm_reframe.h"
#include "net.h"
#include "util.h"
#include "log.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <sys/socket.h>

/* One of our frames fits in an FMD packet. */
_Static_assert(AUDIO_FRAME <= FM_MAX_SAMPLES, "an audio frame fits in one FMD packet");

/* A backstop: FME ends each transmission. FMP keepalives must not feed it: they
 * arrive each 5 s whether or not anyone is talking. Matches rusrp's
 * network_timeout_ms. */
#define RX_WATCHDOG_MS 500

struct radio {
    const config_t *cfg;
    radio_events_t  ev;
    int             sock;
    bool            keyed;
    uint64_t        watchdog_deadline; /* armed only while keyed */
    uint64_t        pace_deadline;     /* armed while PTT is on */
    fm_reframe_t    reframe;
    uint64_t        recv_err_logged_ms;
};

static int mmdvm_create(radio_t **out, const config_t *cfg, int epfd, const radio_events_t *ev)
{
    radio_t *r = calloc(1, sizeof(*r));
    if (!r)
        return -1;
    r->cfg = cfg;
    r->ev  = *ev;
    r->sock = make_udp_socket(cfg->mmdvm.local_address, cfg->mmdvm.local_port,
                              cfg->mmdvm.rpt_address,   cfg->mmdvm.rpt_port);
    if (r->sock < 0) {
        free(r);
        return -1;
    }
    struct epoll_event e = {.events = EPOLLIN, .data.fd = r->sock};
    epoll_ctl(epfd, EPOLL_CTL_ADD, r->sock, &e);
    *out = r;
    return 0;
}

static void mmdvm_send(radio_t *r, const int16_t frame[AUDIO_FRAME])
{
    uint8_t buf[FM_MAX_PKT_LEN];
    size_t len = fm_build_data(buf, frame, AUDIO_FRAME);
    send(r->sock, buf, len, 0);
}

/* Each packet of a transmission keys it, if it isn't already, and feeds the watchdog. */
static void rx_start(radio_t *r, uint64_t now)
{
    r->watchdog_deadline = now + RX_WATCHDOG_MS;
    if (r->keyed)
        return;
    r->keyed = true;
    r->ev.rx_key(r->ev.arg, true, now);
}

/* The transmission is over: FME, or the watchdog, which `why` names as a warning. On the
 * watchdog, the partial frame is discarded rather than bleed into the next one. */
static void rx_end(radio_t *r, uint64_t now, const char *why)
{
    if (!r->keyed)
        return;
    r->keyed = false;
    r->watchdog_deadline = 0;
    if (why) {
        LOGW("mmdvm: RX ended, %s\n", why);
        fm_reframe_reset(&r->reframe);
    } else {
        LOGI("mmdvm: RX ended\n");
    }
    r->ev.rx_key(r->ev.arg, false, now);
}

static bool mmdvm_handle(radio_t *r, int fd)
{
    if (fd != r->sock)
        return false;

    uint8_t buf[FM_MAX_PKT_LEN + 64];
    fm_packet_t pkt;
    for (;;) {
        ssize_t n = recv(r->sock, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                log_recv_error("mmdvm", &r->recv_err_logged_ms, monotonic_ms());
            break;
        }
        if (fm_parse(buf, (size_t)n, &pkt) != 0)
            continue;

        uint64_t now = monotonic_ms();

        /* Keepalives are not traffic. */
        if (pkt.type == FM_PKT_PING || pkt.type == FM_PKT_NONE)
            continue;

        int16_t frame[AUDIO_FRAME];
        switch (pkt.type) {
        case FM_PKT_START:
            /* A repeat START without an END between is treated as one key-up. */
            if (pkt.callsign[0])
                LOGI("mmdvm: RX started  callsign=%s\n", pkt.callsign);
            else
                LOGI("mmdvm: RX started\n");
            fm_reframe_reset(&r->reframe);
            rx_start(r, now);
            break;

        case FM_PKT_DATA:
            /* FMD can come without FMS if we started mid-transmission. */
            rx_start(r, now);
            fm_reframe_push(&r->reframe, pkt.audio, pkt.nsamples);
            while (fm_reframe_pop(&r->reframe, frame))
                r->ev.rx_frame(r->ev.arg, frame, now);
            break;

        case FM_PKT_END:
            /* Pad the partial frame out and send it on, or it would start the next
             * transmission. */
            if (fm_reframe_flush(&r->reframe, frame))
                r->ev.rx_frame(r->ev.arg, frame, now);
            rx_end(r, now, NULL);
            break;

        case FM_PKT_PING:
        case FM_PKT_NONE:
            break;   /* skipped above */
        }
    }
    return true;
}

static void mmdvm_set_ptt(radio_t *r, bool on, uint64_t now)
{
    r->pace_deadline = on ? now + AUDIO_FRAME_MS : 0;
}

static uint64_t mmdvm_next_deadline(const radio_t *r)
{
    uint64_t a = r->pace_deadline, b = r->watchdog_deadline;
    if (!a) return b;
    if (!b) return a;
    return a < b ? a : b;
}

static void mmdvm_tick(radio_t *r, uint64_t now)
{
    if (r->pace_deadline && now >= r->pace_deadline) {
        /* Step the deadline, not now + 20, so late wakeups don't slow the cadence;
         * after a long stall, start again from now rather than send a burst. */
        r->pace_deadline += AUDIO_FRAME_MS;
        if (r->pace_deadline + 60 < now)
            r->pace_deadline = now + AUDIO_FRAME_MS;
        r->ev.tx_tick(r->ev.arg, now);
    }
    if (r->watchdog_deadline && now >= r->watchdog_deadline)
        rx_end(r, now, "watchdog timeout, no FME received");
}

static void mmdvm_describe(const radio_t *r, char *buf, size_t len)
{
    snprintf(buf, len, "mmdvm %s:%u <-> %s:%u",
             r->cfg->mmdvm.local_address, r->cfg->mmdvm.local_port,
             r->cfg->mmdvm.rpt_address,   r->cfg->mmdvm.rpt_port);
}

static void mmdvm_destroy(radio_t *r)
{
    if (!r)
        return;
    close(r->sock);
    free(r);
}

const radio_ops_t radio_mmdvm_ops = {
    .create        = mmdvm_create,
    .handle        = mmdvm_handle,
    .send          = mmdvm_send,
    .set_ptt       = mmdvm_set_ptt,
    .next_deadline = mmdvm_next_deadline,
    .tick          = mmdvm_tick,
    .describe      = mmdvm_describe,
    .destroy       = mmdvm_destroy,
};
