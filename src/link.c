/* The link: USRP over UDP. See link.h. */

#include "link.h"
#include "jitter_buffer.h"
#include "net.h"
#include "opus_codec.h"
#include "usrp_protocol.h"
#include "util.h"
#include "log.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <sys/socket.h>

/* No-packet timeout on the link before we treat it as unkeyed even without an
 * explicit UNKEY frame. Matches rusrp's own default network_timeout_ms. */
#define LINK_WATCHDOG_MS 500

/* With link.name set: a registration PING this often, well inside the shortest common
 * UDP NAT timeout of about 30 s, and the reflector counts as not responding after
 * this long with no reply. */
#define REGISTER_MS        15000
#define REGISTER_SILENT_MS 45000

/* A link packet's audio is one of our frames. */
_Static_assert(USRP_AUDIO_FRAMES == AUDIO_FRAME, "a USRP voice packet is one audio frame");

struct link {
    const config_t *cfg;
    link_events_t   ev;
    int             sock;

    jitter_buffer_t *jb;
    opus_codec_t    *opus;     /* whatever the codec: either is accepted on receive */
    opus_framer_t    framer;   /* local audio to an Opus link */

    uint32_t tx_seq;           /* each 20 ms frame and each key packet takes one */
    bool     keyed;            /* we have the link keyed */

    bool     rx;               /* a link transmission is being received */
    unsigned rx_opus;          /* Opus audio packets in it */
    uint64_t watchdog_deadline;

    uint64_t register_deadline;   /* the next registration PING; 0 = no link.name */
    uint64_t register_reply_ms;   /* the reflector's last reply, or the start */
    enum { REG_WAITING, REG_REGISTERED, REG_REJECTED, REG_SILENT } reg;

    uint64_t recv_err_logged_ms;
};

int link_create(link_t **out, const config_t *cfg, int epfd, const link_events_t *ev)
{
    *out = NULL;
    if (!cfg->link.enabled)
        return 0;
    link_t *l = calloc(1, sizeof(*l));
    if (!l)
        return -1;
    l->cfg = cfg;
    l->ev = *ev;
    l->sock = -1;
    if (jitter_buffer_create(&l->jb, (unsigned)cfg->link.jitter_prefill_ms) != 0) {
        LOGE("usrp-rc: failed to init jitter buffer\n");
        link_destroy(l);
        return -1;
    }
    if (opus_codec_create(&l->opus, cfg->link.opus_bitrate, cfg->link.opus_frame_ms) != 0) {
        LOGE("usrp-rc: failed to init opus codec\n");
        link_destroy(l);
        return -1;
    }
    opus_framer_init(&l->framer, l->opus);
    l->sock = make_udp_socket(cfg->link.bind_address, cfg->link.local_port,
                              cfg->link.remote_host, cfg->link.remote_port);
    if (l->sock < 0) {
        link_destroy(l);
        return -1;
    }
    struct epoll_event e = {.events = EPOLLIN, .data.fd = l->sock};
    epoll_ctl(epfd, EPOLL_CTL_ADD, l->sock, &e);
    if (cfg->link.name[0])
        l->register_deadline = l->register_reply_ms = monotonic_ms();
    *out = l;
    return 0;
}

void link_destroy(link_t *l)
{
    if (!l)
        return;
    if (l->sock >= 0)
        close(l->sock);
    if (l->opus)
        opus_codec_destroy(l->opus);
    jitter_buffer_destroy(l->jb);
    free(l);
}

/* ── sending ─────────────────────────────────────────────────────────────── */

static void send_opus(link_t *l, const uint8_t *opus, int len, uint32_t seq)
{
    if (len <= 0)
        return;
    uint8_t pkt[USRP_HEADER_LEN + USRP_OPUS_MAX_BYTES];
    size_t n = usrp_build_opus_voice(pkt, seq, 1, opus, (size_t)len);
    send(l->sock, pkt, n, 0);
}

void link_send(link_t *l, const int16_t frame[AUDIO_FRAME])
{
    if (!l)
        return;
    l->ev.traffic(l->ev.arg);
    if (l->cfg->link.codec == LINK_CODEC_PCM) {
        uint8_t buf[USRP_PKT_LEN];
        usrp_build_voice(buf, l->tx_seq++, 1, frame);
        send(l->sock, buf, USRP_PKT_LEN, 0);
        return;
    }
    uint8_t opus[USRP_OPUS_MAX_BYTES];
    uint32_t first;
    int len = opus_framer_push(&l->framer, frame, l->tx_seq++, opus, &first);
    send_opus(l, opus, len, first);
}

/* An Opus stream stays all Opus: it keys with 20 ms of encoded silence and unkeys
 * with a bare header, so a PCM-only peer such as ASL never sees part of it. */
static void send_key(link_t *l, bool keyup)
{
    uint8_t buf[USRP_PKT_LEN];
    if (l->cfg->link.codec == LINK_CODEC_PCM) {
        usrp_build_key(buf, l->tx_seq++, keyup ? 1 : 0);
        send(l->sock, buf, USRP_PKT_LEN, 0);
        return;
    }
    uint8_t opus_buf[USRP_OPUS_MAX_BYTES];
    int len = keyup ? opus_codec_encode_key(l->opus, opus_buf) : 0;
    if (len < 0)
        len = 0;
    size_t n = usrp_build_opus_voice(buf, l->tx_seq++, keyup ? 1 : 0, opus_buf, (size_t)len);
    send(l->sock, buf, n, 0);
}

bool link_key(link_t *l, bool on)
{
    if (!l || on == l->keyed)
        return false;
    l->keyed = on;
    if (!on && l->cfg->link.codec == LINK_CODEC_OPUS) {
        uint8_t opus[USRP_OPUS_MAX_BYTES];
        uint32_t first;
        int len = opus_framer_flush(&l->framer, &l->tx_seq, opus, &first);
        send_opus(l, opus, len, first);
    }
    send_key(l, on);
    return true;
}

bool link_keyed(const link_t *l)
{
    return l && l->keyed;
}

/* ── receiving ───────────────────────────────────────────────────────────── */

bool link_pull(link_t *l, int16_t frame[AUDIO_FRAME])
{
    if (!l) {
        memset(frame, 0, AUDIO_FRAME * sizeof(int16_t));
        return false;
    }
    return jitter_buffer_pull(l->jb, frame);
}

void link_rx_report(link_t *l, const char **codec, uint64_t *overflow, uint64_t *silence)
{
    *codec = l->rx_opus ? "opus" : "pcm";
    *overflow = jitter_buffer_overflow_count(l->jb);
    *silence = jitter_buffer_silence_count(l->jb);
}

void link_rx_end(link_t *l, uint64_t now, const char *why)
{
    if (!l || !l->rx)
        return;
    l->rx = false;
    l->watchdog_deadline = 0;
    l->ev.rx_end(l->ev.arg, now, why);   /* ahead of the flush: it reports the counts */
    jitter_buffer_flush(l->jb);
}

/* The reflector's reply: one log line for each change. */
static void register_reply(link_t *l, const char *word, uint64_t now)
{
    int reg = strcmp(word, "REGISTERED") == 0 ? REG_REGISTERED
            : strcmp(word, "REJECTED") == 0   ? REG_REJECTED : -1;
    if (!l->register_deadline || reg < 0)
        return;
    l->register_reply_ms = now;
    if (reg == (int)l->reg)
        return;
    l->reg = reg;
    if (reg == REG_REGISTERED)
        LOGI("link: REGISTERED as %s\n", l->cfg->link.name);
    else
        LOGE("link: REJECTED as %s: check link.name and link.passphrase\n", l->cfg->link.name);
}

static void on_packet(link_t *l, uint8_t *buf, size_t n)
{
    const char *word;
    if (usrp_ping_strings(buf, n, &word, 1) == 1) {
        register_reply(l, word, monotonic_ms());
        return;
    }
    usrp_packet_t pkt;
    char source[USRP_NAME_MAX + 1];
    bool named = usrp_source(buf, n, source);
    if (!named && usrp_parse(buf, n, &pkt) != 0)
        return;

    if (!l->ev.listening(l->ev.arg))
        return;   /* keep draining the socket, but don't act on any of it */
    if (named) {
        l->ev.rx_source(l->ev.arg, source);
        return;
    }

    uint64_t now = monotonic_ms();
    if (!pkt.keyup) {
        link_rx_end(l, now, NULL);
        return;
    }
    l->watchdog_deadline = now + LINK_WATCHDOG_MS;
    l->ev.traffic(l->ev.arg);
    if (!l->rx) {
        l->rx = true;
        l->rx_opus = 0;
        l->ev.rx_start(l->ev.arg, now);
    }

    bool keep = l->ev.wanted(l->ev.arg);
    if (!keep)
        jitter_buffer_flush(l->jb);

    if (pkt.has_audio) {
        pcm_scale(pkt.audio, AUDIO_FRAME, l->cfg->link.receive_gain);
        if (keep)
            jitter_buffer_push(l->jb, pkt.audio);
    } else if (pkt.type == USRP_TYPE_OPUS && pkt.opus_len > 0) {
        l->rx_opus++;
        int16_t pcm[OPUS_MAX_DECODE_SAMPLES];
        int dn = opus_codec_decode(l->opus, pkt.opus, (int)pkt.opus_len, pcm);
        if (dn > 0)
            pcm_scale(pcm, (size_t)dn, l->cfg->link.receive_gain);
        for (int i = 0; keep && i < dn / AUDIO_FRAME; i++)
            jitter_buffer_push(l->jb, pcm + i * AUDIO_FRAME);
    }
}

bool link_handle(link_t *l, int fd)
{
    if (!l || fd != l->sock)
        return false;
    uint8_t buf[USRP_PKT_LEN + 64];
    for (;;) {
        ssize_t n = recv(l->sock, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                log_recv_error("link", &l->recv_err_logged_ms, monotonic_ms());
            return true;
        }
        on_packet(l, buf, (size_t)n);
    }
}

/* ── timers ──────────────────────────────────────────────────────────────── */

uint64_t link_next_deadline(const link_t *l)
{
    if (!l)
        return 0;
    uint64_t a = l->watchdog_deadline, b = l->register_deadline;
    if (!a) return b;
    if (!b) return a;
    return a < b ? a : b;
}

/* Registers with the reflector and keeps the NAT mapping open. Link audio holds the
 * mapping open by itself, and an older reflector takes a PING from the talker for an
 * unkey, so none is sent while the link is keyed. */
static void link_register(link_t *l, uint64_t now)
{
    l->register_deadline = now + REGISTER_MS;
    if (!l->keyed) {
        uint8_t buf[USRP_PING_MAX];
        size_t n = usrp_build_ping(buf, l->cfg->link.name, l->cfg->link.passphrase);
        send(l->sock, buf, n, 0);
    }
    if (l->reg != REG_SILENT && now - l->register_reply_ms >= REGISTER_SILENT_MS) {
        l->reg = REG_SILENT;
        LOGW("link: reflector NOT RESPONDING to registration as %s\n", l->cfg->link.name);
    }
}

void link_tick(link_t *l, uint64_t now)
{
    if (!l)
        return;
    /* A backstop: the link ends a transmission with an unkey. */
    if (l->watchdog_deadline && now >= l->watchdog_deadline)
        link_rx_end(l, now, "watchdog timeout, no unkey received");
    if (l->register_deadline && now >= l->register_deadline)
        link_register(l, now);
}
