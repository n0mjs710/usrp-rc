#include "config.h"
#include "usrp_protocol.h"
#include "fm_protocol.h"
#include "fm_reframe.h"
#include "opus_codec.h"
#include "jitter_buffer.h"
#include "vocab.h"
#include "message.h"
#include "ste.h"
#include "port.h"
#include "command.h"
#include "crx.h"
#include "schedule.h"
#include "stats.h"
#include "tone.h"
#include "sbuf.h"
#include "util.h"
#include "log.h"
#include "version.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <time.h>

#define DEFAULT_CONFIG "/etc/usrp-rc/usrp-rc.conf"
#define MAX_EVENTS 8

/* No-packet timeout on each port before we treat it as unkeyed even without an
 * explicit UNKEY frame.
 * Matches rusrp's own default network_timeout_ms.
 *
 * On the mmdvm side this is now a pure backstop: MMDVM-Host's FM protocol
 * marks end-of-transmission explicitly with FME, so the normal path never
 * reaches the watchdog. Note FMP keepalives must NOT feed it — they arrive
 * every 5 s whether or not anyone is talking. */
#define WATCHDOG_MS 500

/* How often usage is written out, if it changed. Easy on the SD card; a power failure
 * loses at most this much of it. */
#define STATS_SAVE_INTERVAL_MS (15u * 60u * 1000u)

static volatile sig_atomic_t g_stop = 0;

static void sig_handler(int sig)
{
    (void)sig;
    g_stop = 1;
}

#define ECHO_SAMPLES (10 * 8000)

typedef struct {
    config_t        cfg;
    vocab_cache_t  *vocab;
    port_t         *port;
    ste_t          *ste;
    command_session_t *cmd;   /* NULL = dtmf.enabled is false */
    crx_t          *crx;      /* the control terminal; NULL = none */
    jitter_buffer_t *jb;
    opus_codec_t   *opus;   /* always created: either codec is accepted on receive */

    int mmdvm_sock;
    int link_sock;
    int epfd;

    stats_t  *stats;
    uint64_t  stats_deadline;

    config_t        base;     /* as loaded; cfg is this with the macros that are on applied */
    bool     macro_on[CFG_MAX_MACROS];   /* executed, and has settings or link= to revert */
    bool     window_open[CFG_MAX_SCHEDULE];
    long     once_minute;       /* the last minute one-shots ran for: each runs once */
    bool     started;           /* the port has started: the schedule can announce */
    uint64_t schedule_deadline;

    bool prev_mmdvm_keyup;
    bool prev_link_keyup;
    unsigned link_rx_opus;   /* Opus audio packets in this link transmission */

    /* No mmdvm-side sequence counter: MMDVM-Host's FM protocol has no
     * sequence field. Only the link (still USRP) needs one. */
    uint32_t link_tx_seq;
    bool     local_to_link;   /* this local transmission goes to the link, as decided at its keyup */
    bool     link_keyed;      /* we have the link keyed: see update_link_tx() */
    bool     link_up;         /* off by DTMF command: no audio to or from the link */
    uint64_t link_off_deadline;   /* link.auto_off_min; 0 = not running */

    int16_t *regen;           /* DTMF regen on its way to the link; NULL = none */
    size_t   regen_len;
    size_t   regen_pos;
    uint64_t regen_deadline;

    int16_t *echo;            /* echo test recording, ECHO_SAMPLES; allocated on first use */
    size_t   echo_len;
    bool     echo_recording;

    uint64_t mmdvm_watchdog_deadline;   /* armed only while keyed */
    uint64_t link_watchdog_deadline;
    uint64_t port_deadline;             /* port_next_deadline_ms(), for the timer table */

    uint64_t pace_deadline;   /* 20 ms mmdvm-TX pacing timer; armed while port PTT is on */
    uint64_t ptt_start_ms;    /* set on each PTT-on edge; used to log PTT-off duration */

    /* MMDVM-Host sends variable-length FMD payloads; everything downstream
     * wants exactly 160 samples. See fm_reframe.h. */
    fm_reframe_t mmdvm_rx_reframe;
    char         mmdvm_peer_callsign[FM_CALLSIGN_MAX];

    int16_t opus_accum[480];
    int     opus_accum_n;

    uint64_t mmdvm_recv_err_logged_ms;
    uint64_t link_recv_err_logged_ms;
} app_t;

/* Repeated recv() errors (most commonly ECONNREFUSED: the peer's ICMP port-
 * unreachable landing on our connected UDP socket, e.g. while a link peer
 * is down or not yet configured) would otherwise spam once per audio frame.
 * Log immediately, then at most once every 5 s per socket while it persists. */
#define RECV_ERR_LOG_INTERVAL_MS 5000

static void log_recv_error(const char *label, uint64_t *last_logged_ms, uint64_t now)
{
    if (*last_logged_ms != 0 && now - *last_logged_ms < RECV_ERR_LOG_INTERVAL_MS)
        return;
    *last_logged_ms = now;
    LOGE("%s recv: %s (peer unreachable? check [%s] config — suppressing repeats for %ds)\n",
            label, strerror(errno), label, RECV_ERR_LOG_INTERVAL_MS / 1000);
}

/* ── socket setup ──────────────────────────────────────────────────────── */

static int make_udp_socket(const char *bind_addr, uint16_t bind_port,
                           const char *peer_addr, uint16_t peer_port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("socket"); return -1; }

    struct sockaddr_in local = { .sin_family = AF_INET, .sin_port = htons(bind_port) };
    if (inet_pton(AF_INET, bind_addr, &local.sin_addr) != 1) {
        LOGE("invalid bind address: %s\n", bind_addr);
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&local, sizeof(local)) < 0) {
        LOGE("bind %s:%u: %s\n", bind_addr, bind_port, strerror(errno));
        close(fd);
        return -1;
    }

    struct sockaddr_in peer = { .sin_family = AF_INET, .sin_port = htons(peer_port) };
    if (inet_pton(AF_INET, peer_addr, &peer.sin_addr) != 1) {
        LOGE("invalid peer address: %s\n", peer_addr);
        close(fd);
        return -1;
    }
    if (connect(fd, (struct sockaddr *)&peer, sizeof(peer)) < 0) {
        LOGE("connect %s:%u: %s\n", peer_addr, peer_port, strerror(errno));
        close(fd);
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    return fd;
}

/* ── outbound frame builders ───────────────────────────────────────────── */

/* MMDVM-Host's FM protocol has no PTT bit: the flow of frames is the PTT. */
static void send_mmdvm_voice(app_t *a, const int16_t frame[160])
{
    uint8_t buf[FM_MAX_PKT_LEN];
    size_t len = fm_build_data(buf, frame, 160u);
    send(a->mmdvm_sock, buf, len, 0);
}

static void flush_opus_uplink(app_t *a)
{
    uint8_t pkt[USRP_PKT_LEN];
    uint8_t opus_buf[USRP_OPUS_MAX_BYTES];
    int opus_len = opus_codec_encode(a->opus, a->opus_accum, opus_buf);
    if (opus_len > 0) {
        int frame_samples = opus_codec_frame_samples(a->opus);
        int sub_frames    = frame_samples / 160;
        uint32_t seq = a->link_tx_seq;
        a->link_tx_seq += (uint32_t)sub_frames;
        size_t pkt_len = usrp_build_opus_voice(pkt, seq, 1, opus_buf, (size_t)opus_len);
        send(a->link_sock, pkt, pkt_len, 0);
    }
    a->opus_accum_n = 0;
}

static void link_traffic(app_t *a);

static void send_link_voice(app_t *a, const int16_t frame[160])
{
    if (a->link_sock < 0)
        return;
    link_traffic(a);
    if (a->cfg.link.codec == LINK_CODEC_PCM) {
        uint8_t buf[USRP_PKT_LEN];
        usrp_build_voice(buf, a->link_tx_seq++, 1, frame);
        send(a->link_sock, buf, USRP_PKT_LEN, 0);
        return;
    }
    int frame_samples = opus_codec_frame_samples(a->opus);
    memcpy(a->opus_accum + a->opus_accum_n, frame, 160 * sizeof(int16_t));
    a->opus_accum_n += 160;
    if (a->opus_accum_n >= frame_samples)
        flush_opus_uplink(a);
}

/* An Opus stream stays all Opus: it keys with 20 ms of encoded silence and unkeys
 * with a bare header, so a PCM-only peer such as ASL never sees part of it. */
static void send_link_key(app_t *a, bool keyup)
{
    if (a->link_sock < 0)
        return;
    uint8_t buf[USRP_PKT_LEN];
    if (a->cfg.link.codec == LINK_CODEC_PCM) {
        usrp_build_key(buf, a->link_tx_seq++, keyup ? 1 : 0);
        send(a->link_sock, buf, USRP_PKT_LEN, 0);
        return;
    }
    uint8_t opus_buf[OPUS_MAX_FRAME_BYTES];
    int len = keyup ? opus_codec_encode_key(a->opus, opus_buf) : 0;
    if (len < 0)
        len = 0;
    size_t n = usrp_build_opus_voice(buf, a->link_tx_seq++, keyup ? 1 : 0, opus_buf, (size_t)len);
    send(a->link_sock, buf, n, 0);
}

/* ── port PTT callback: arm/disarm mmdvm-TX pacing ──────────────────────── */

/* There is no key/unkey marker to send here. MMDVM-Host's FM protocol
 * accepts only FMD from a gateway (FMNetwork.cpp discards FMS/FME on that
 * direction), so PTT is expressed purely by starting and stopping the FMD
 * flow -- which is exactly what arming and disarming the pacing timer
 * below does. */
static void on_port_ptt(void *arg, bool active, const char *reason)
{
    app_t *a = arg;
    uint64_t now = monotonic_ms();
    a->pace_deadline = active ? now + 20 : 0;
    if (active) {
        a->ptt_start_ms = now;
        LOGI("ptt: ON   reason=%s\n", reason);
    } else {
        double duration_s = (double)(now - a->ptt_start_ms) / 1000.0;
        LOGI("ptt: OFF  reason=%s  duration=%.1fs\n", reason, duration_s);
    }
}

/* ── 20 ms mmdvm-TX pacing tick: controller audio or link-forward audio ──── */

static void pace_tick(app_t *a, uint64_t now)
{
    if (!port_ptt(a->port)) {
        a->pace_deadline = 0;
        return;
    }
    /* Step the deadline, not now + 20, so late wakeups don't slow the cadence;
     * after a long stall, start again from now rather than send a burst. */
    a->pace_deadline += 20;
    if (a->pace_deadline + 60 < now)
        a->pace_deadline = now + 20;

    if (port_mmdvm_gate_open(a->port))
        return;   /* repeat path already sends frames synchronously per packet */

    int16_t frame[160];
    if (port_link_gate_open(a->port))
        jitter_buffer_pull(a->jb, frame);
    else
        port_ctrl_pull(a->port, frame, now);
    port_mix_apply(a->port, frame, now);
    send_mmdvm_voice(a, frame);
}

/* ── mmdvm RX handling ─────────────────────────────────────────────────── */

/* Is the local station being sent to the link right now? */
static bool local_to_link_now(const app_t *a)
{
    return a->prev_mmdvm_keyup && a->local_to_link && port_mmdvm_gate_open(a->port);
}

/* The one place the link is keyed and unkeyed, worked out after each event like PTT.
 * It is keyed while regen plays or the local station is sent to it; off, down, an echo
 * recording or a time-out all leave nothing to send. Unkeying pads out any partial Opus
 * frame first. */
static void update_link_tx(app_t *a)
{
    bool want = a->link_sock >= 0 && a->link_up && !port_repeater_down(a->port)
             && (a->regen || local_to_link_now(a));
    if (want == a->link_keyed)
        return;
    a->link_keyed = want;
    if (want) {
        send_link_key(a, true);
        LOGI("link: KEY -> peer%s\n", a->regen ? " (DTMF)" : "");
        return;
    }
    if (a->cfg.link.codec == LINK_CODEC_OPUS && a->opus_accum_n > 0) {
        int frame_samples = opus_codec_frame_samples(a->opus);
        memset(a->opus_accum + a->opus_accum_n, 0,
               (size_t)(frame_samples - a->opus_accum_n) * sizeof(int16_t));
        a->opus_accum_n = frame_samples;
        flush_opus_uplink(a);
    }
    send_link_key(a, false);
    LOGI("link: UNKEY -> peer\n");
}

static void mmdvm_key_edge(app_t *a, uint64_t now)
{
    a->local_to_link = true;
    if (a->regen) {
        LOGI("link: still sending DTMF, this transmission stays local\n");
        a->local_to_link = false;
    }
    if (port_take_echo(a->port)) {
        /* Not to the link: listeners there can't hear the prompt or the playback. */
        LOGI("echo: recording, this transmission stays local\n");
        if (!a->echo)
            a->echo = xrealloc(NULL, ECHO_SAMPLES * sizeof(int16_t));
        a->echo_len = 0;
        a->echo_recording = true;
        a->local_to_link = false;
    }
    port_on_mmdvm_keyup(a->port, true, now);
    update_link_tx(a);
}

/* Regen goes to the link on its own 20 ms clock, as the receiver has unkeyed and the
 * repeater may not be transmitting yet. */
static void regen_stop(app_t *a, const char *why)
{
    if (!a->regen)
        return;
    LOGI("link: DTMF %s\n", why);
    free(a->regen);
    a->regen = NULL;
    a->regen_deadline = 0;
    update_link_tx(a);
}

static void regen_start(app_t *a, int16_t *samples, size_t n, uint64_t now)
{
    regen_stop(a, "cut short");
    if (!samples)
        return;
    a->regen = samples;
    a->regen_len = n;
    a->regen_pos = 0;
    a->regen_deadline = now;
    update_link_tx(a);
}

static void regen_tick(app_t *a, uint64_t now)
{
    (void)now;
    int16_t frame[160] = {0};
    size_t left = a->regen_len - a->regen_pos;
    size_t take = left < 160 ? left : 160;
    memcpy(frame, a->regen + a->regen_pos, take * sizeof(int16_t));
    a->regen_pos += take;
    send_link_voice(a, frame);
    a->regen_deadline += 20;
    if (a->regen_pos >= a->regen_len)
        regen_stop(a, "sent");
}

/* The link's transmission is over: its unkey, the link turned off or the repeater
 * down (each already logged), or a watchdog timeout, which `why` names as a warning. */
static void link_rx_end(app_t *a, uint64_t now, const char *why)
{
    if (!a->prev_link_keyup)
        return;
    a->prev_link_keyup = false;
    a->link_watchdog_deadline = 0;
    uint64_t overflow = jitter_buffer_overflow_count(a->jb);
    uint64_t silence  = jitter_buffer_silence_count(a->jb);
    const char *codec = a->link_rx_opus ? "opus" : "pcm";
    if (why)
        LOGW("link: RX ended, %s  codec=%s overflow=%llu silence=%llu\n", why, codec,
             (unsigned long long)overflow, (unsigned long long)silence);
    else
        LOGI("link: RX ended  codec=%s overflow=%llu silence=%llu\n", codec,
             (unsigned long long)overflow, (unsigned long long)silence);
    jitter_buffer_flush(a->jb);
    port_on_link_keyup(a->port, false, now);
}

/* Nothing more to or from the link: the link turned off, or the repeater down. */
static void link_cut(app_t *a)
{
    regen_stop(a, "cut short");
    link_rx_end(a, monotonic_ms(), NULL);
}

/* link.auto_off_min starts again: each time the link turns on, and in idle mode at
 * each frame of traffic, so it can't run out during a transmission. */
static void link_auto_off_restart(app_t *a, uint64_t now)
{
    a->link_off_deadline = a->link_up && a->cfg.link.auto_off_min > 0
        ? now + (uint64_t)a->cfg.link.auto_off_min * 60000u : 0;
}

static void link_traffic(app_t *a)
{
    if (a->link_off_deadline && a->cfg.link.auto_off_mode == LINK_AUTO_OFF_IDLE)
        link_auto_off_restart(a, monotonic_ms());
}

/* `why` completes "link: turned on ...". Turning it on when it is already on still
 * restarts the auto-off timer. */
static void set_link(app_t *a, bool up, const char *why)
{
    if (a->link_up != up)
        LOGI("link: turned %s %s\n", up ? "ON" : "OFF", why);
    a->link_up = up;
    link_auto_off_restart(a, monotonic_ms());
    port_set_link_up(a->port, up);
    if (!up)
        link_cut(a);
    update_link_tx(a);
}

static void reply_with_message(app_t *a, const char *name)
{
    if (!name[0])
        return;
    rendered_audio_t r = message_render(&a->cfg, a->vocab, name, -1.0);
    port_queue_reply(a->port, r.samples, r.n, monotonic_ms());
}

/* Repeater down survives a restart, so a power cut doesn't quietly put a repeater back
 * on the air that its operator took off. */
static void save_repeater_state(app_t *a, bool down)
{
    const char *path = a->cfg.state.file;
    if (!path[0])
        return;
    char tmp[300];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    bool ok = fp && fprintf(fp, "repeater = %s\n", down ? "down" : "up") > 0;
    if (fp)
        ok = fclose(fp) == 0 && ok;
    if (!ok || rename(tmp, path) != 0) {
        LOGW("state: can't save %s: %s\n", path, strerror(errno));
        unlink(tmp);
    }
}

static bool load_repeater_down(const app_t *a)
{
    const char *path = a->cfg.state.file;
    if (!path[0])
        return false;
    FILE *fp = fopen(path, "r");
    if (!fp)
        return false;
    char line[64];
    bool down = false;
    while (fgets(line, sizeof(line), fp))
        if (strncmp(line, "repeater = down", 15) == 0)
            down = true;
    fclose(fp);
    return down;
}

/* Does everything in the macro, whether or not it's already on. announce is a message or
 * empty: the macro's own by command, the schedule entry's otherwise. */
static void macro_execute(app_t *a, const config_macro_t *m, const char *announce, const char *why)
{
    LOGI("macro: '%s' EXECUTED %s%s%s\n", m->name, why, announce[0] ? ", ANNOUNCE " : "", announce);
    a->macro_on[m - a->base.macros] = config_macro_reverts(m);
    macros_apply(&a->base, a->macro_on, &a->cfg);
    if (m->link >= 0 && a->cfg.link.enabled) {
        char by[CFG_NAME_STR + 16];
        snprintf(by, sizeof(by), "by macro '%s'", m->name);
        set_link(a, m->link == 1, by);
    }
    if (a->started)
        reply_with_message(a, announce);
    /* After the announcement is rendered, so it can speak the figures. A window found open
     * at startup was already executed once: a restart doesn't reset them again. */
    if (m->stats_reset && a->started) {
        stats_reset(a->stats);
        LOGI("stats: RESET by macro '%s'\n", m->name);
    }
}

static void macro_revert(app_t *a, const config_macro_t *m, const char *why)
{
    bool *on = &a->macro_on[m - a->base.macros];
    if (!*on) {
        LOGI("macro: '%s' already reverted\n", m->name);
        return;
    }
    LOGI("macro: '%s' REVERTED %s\n", m->name, why);
    *on = false;
    macros_apply(&a->base, a->macro_on, &a->cfg);
    /* The opposite, whatever the link was before: if it's already there, nothing happens. */
    if (m->link >= 0 && a->cfg.link.enabled && a->link_up == (m->link == 1)) {
        char by[CFG_NAME_STR + 32];
        snprintf(by, sizeof(by), "by macro '%s' revert", m->name);
        set_link(a, m->link == 0, by);
    }
}

static void run_command(app_t *a, const command_t *c)
{
    switch (c->type) {
    case COMMAND_PAD_TEST: {
        const char *clips[COMMAND_MAX_DIGITS];
        int n = 0;
        for (const char *d = c->digits; *d; d++)
            clips[n++] = command_digit_clip(*d);
        rendered_audio_t r = message_render_clips(&a->cfg, a->vocab, clips, n);
        port_queue_reply(a->port, r.samples, r.n, monotonic_ms());
        break;
    }
    case COMMAND_TIME:
        reply_with_message(a, a->cfg.events.time_message);
        break;
    case COMMAND_READ:
        /* command.c only accepts an index that names a message. */
        reply_with_message(a, a->cfg.dtmf.read_messages[atoi(c->digits) % CFG_READ_SLOTS]);
        break;
    case COMMAND_STATS:
        reply_with_message(a, a->cfg.events.stats_message);
        break;
    case COMMAND_LINK_ON:
        set_link(a, true, "by command");
        reply_with_message(a, a->cfg.events.link_on_message);
        break;
    case COMMAND_LINK_OFF:
        set_link(a, false, "by command");
        reply_with_message(a, a->cfg.events.link_off_message);
        break;
    case COMMAND_LINK_STATUS:
        reply_with_message(a, a->link_up ? a->cfg.events.link_on_message : a->cfg.events.link_off_message);
        break;
    case COMMAND_ECHO:
        port_arm_echo(a->port);
        reply_with_message(a, a->cfg.events.echo_message);
        break;
    case COMMAND_NO_LINK:
        reply_with_message(a, a->cfg.events.link_none_message);
        break;
    case COMMAND_REGEN: {
        const config_dtmf_t *d = &a->cfg.dtmf;
        size_t n;
        if (a->link_up && a->link_sock >= 0 && !port_repeater_down(a->port)) {
            /* Silence before the unkey, or ASL never sees the last digit end and
             * stays keyed. */
            int16_t *t = tone_render_dtmf(c->digits, d->regen_lead_ms, d->regen_tone_ms,
                                          d->regen_gap_ms, 2 * d->regen_gap_ms,
                                          d->regen_level, &n);
            regen_start(a, t, n, monotonic_ms());
        }
        int16_t *t = tone_render_dtmf(c->digits, 0, d->regen_tone_ms, d->regen_gap_ms,
                                      0, d->regen_level, &n);
        if (t) {
            sbuf_t b = {.data = t, .len = n, .cap = n};
            sbuf_scale(&b, a->cfg.audio.master_gain);
        }
        port_queue_reply(a->port, t, n, monotonic_ms());
        break;
    }
    case COMMAND_FORCE_ID:
        port_force_id(a->port, c->digits[0], monotonic_ms());
        break;
    case COMMAND_MACRO: {
        /* command.c only accepts a macro's id, and 0 only where there's something to revert. */
        const config_macro_t *m = config_find_macro(&a->base, (c->digits[0] - '0') * 10 + (c->digits[1] - '0'));
        if (c->digits[2] == '0')
            macro_revert(a, m, "by command");
        else
            macro_execute(a, m, m->announce, "by command");
        break;
    }
    case COMMAND_REPEATER_UP:
    case COMMAND_REPEATER_DOWN: {
        bool down = c->type == COMMAND_REPEATER_DOWN;
        const char *name = down ? a->cfg.events.repeater_down_message : a->cfg.events.repeater_up_message;
        rendered_audio_t r = {0};
        if (name[0])
            r = message_render(&a->cfg, a->vocab, name, -1.0);
        port_set_repeater_down(a->port, down, r.samples, r.n, monotonic_ms());
        if (down)
            link_cut(a);
        update_link_tx(a);
        save_repeater_state(a, down);
        break;
    }
    }
}

/* The one rule for when a command may run. Nothing does during an echo test recording.
 * Timed out or down, only control op commands do, as in ACC: down stops the repeating,
 * not the controller. */
static bool command_allowed(const app_t *a, const command_t *c, const char *who)
{
    const char *why = NULL;
    if (a->echo_recording)
        why = "echo test recording";
    else if (!c->control_op && port_repeater_down(a->port))
        why = "repeater down";
    else if (!c->control_op && port_local_timed_out(a->port))
        why = "timed out";
    if (why)
        LOGI("%s: command dropped, %s\n", who, why);
    return !why;
}

static void run_or_drop_command(app_t *a, const command_t *c)
{
    if (command_allowed(a, c, "dtmf"))
        run_command(a, c);
}

/* An entry at the control terminal: the same rule, the same commands. */
static bool crx_run(void *arg, const command_t *c, const char *who)
{
    app_t *a = arg;
    if (!command_allowed(a, c, who))
        return false;
    run_command(a, c);
    return true;
}

/* For the terminal's status line: see crx.h. */
static void crx_update_status(app_t *a)
{
    uint64_t due;
    char id[24];
    if (!port_id_pending(a->port, &due))
        snprintf(id, sizeof(id), "-");
    else
        snprintf(id, sizeof(id), "%llu", (unsigned long long)due);   /* 0 = not timed yet */
    bool local = port_rx_local(a->port), link = port_rx_link(a->port);

    char st[256];
    snprintf(st, sizeof(st), "call=%s rep=%s link=%s tx=%s rx=%s id=%s",
             a->cfg.callsign[0] ? a->cfg.callsign : "-",
             port_repeater_down(a->port) ? "DOWN" : port_local_timed_out(a->port) ? "TIMEOUT" : "UP",
             !a->cfg.link.enabled ? "none" : a->link_up ? "ON" : "OFF",
             port_ptt(a->port) ? "ON" : "OFF",
             local && link ? "both" : local ? "local" : link ? "link" : "none",
             id);
    crx_status(a->crx, st);
}

static void mmdvm_unkey_edge(app_t *a, uint64_t now)
{
    ste_reset(a->ste);
    update_link_tx(a);

    /* What was entered and recorded is settled while the port still knows whether this
     * transmission timed out; it runs once the port has seen the unkey. Timed out, a
     * command has to end in D: an unkey doesn't enter it. */
    command_t c;
    bool have = false;
    if (a->cmd && port_local_timed_out(a->port))
        command_session_end_of_tx_discard(a->cmd, "timed out, a command must end with D");
    else if (a->cmd)
        have = command_session_end_of_tx(a->cmd, &c) && command_allowed(a, &c, "dtmf");

    int16_t *echo = NULL;
    size_t echo_len = a->echo_len;
    if (a->echo_recording) {
        a->echo_recording = false;
        a->echo_len = 0;
        if (port_local_timed_out(a->port)) {
            LOGI("echo: timed out, nothing to play back\n");
        } else if (echo_len) {
            echo = a->echo;   /* the port takes it; the next test allocates again */
            a->echo = NULL;
        }
    }

    port_on_mmdvm_keyup(a->port, false, now);
    if (have)
        run_command(a, &c);
    if (echo) {
        LOGI("echo: playing back %.1f s\n", (double)echo_len / 8000.0);
        port_queue_reply(a->port, echo, echo_len, now);
    }
}

/* One reframed 160-sample frame of received RF audio, fanned out to the
 * local repeat path and the link. Split out of handle_mmdvm() because a
 * single FMD datagram can now yield zero, one, or more of these. */
static void mmdvm_rx_frame(app_t *a, const int16_t frame_in[160], uint64_t now)
{
    /* Ahead of the delay line, so with STE on the mute beats the tone out. */
    bool muted = false;
    if (a->cmd) {
        command_t c;
        if (command_session_frame(a->cmd, frame_in, &c))
            run_or_drop_command(a, &c);
        muted = command_session_muted(a->cmd);
    }

    /* Timed out or down, the receiver is still heard for commands, but its audio goes
     * nowhere. */
    if (!port_mmdvm_gate_open(a->port))
        return;

    /* STE delay line, shared by both destinations: real audio once the
     * buffer has filled, silence (not silence-by-omission) until then,
     * so both flows key up immediately but with a gapless, delayed
     * audio stream instead of a dropout. */
    int16_t ste_out[160];
    if (!ste_push(a->ste, frame_in, ste_out))
        memset(ste_out, 0, sizeof(ste_out));

    /* During a DTMF mute each path carries the cover tone, or silence where it is off. */
    int16_t cover[160], silence[160] = {0};
    const int16_t *local = ste_out, *link = ste_out;
    if (muted) {
        command_session_fill_mute(a->cmd, cover);
        local = a->cfg.dtmf.local_cover_tone ? cover : silence;
        link  = a->cfg.dtmf.link_cover_tone ? cover : silence;
    }

    /* What was repeated, so the playback can't carry DTMF either. */
    if (a->echo_recording && a->echo_len < ECHO_SAMPLES) {
        size_t n = ECHO_SAMPLES - a->echo_len < 160 ? ECHO_SAMPLES - a->echo_len : 160;
        memcpy(a->echo + a->echo_len, local, n * sizeof(int16_t));
        a->echo_len += n;
    }

    /* Flow 1: local repeat, mmdvm RX -> mmdvm TX (+ impolite-ID mix). */
    int16_t frame[160];
    memcpy(frame, local, sizeof(frame));
    port_mix_apply(a->port, frame, now);
    send_mmdvm_voice(a, frame);

    /* Flow 2: mmdvm RX -> link TX. */
    if (a->link_keyed && a->local_to_link)
        send_link_voice(a, link);
}

/* Each packet of a transmission keys it, if it isn't already, and feeds the watchdog. */
static void mmdvm_rx_start(app_t *a, uint64_t now)
{
    a->mmdvm_watchdog_deadline = now + WATCHDOG_MS;
    if (a->prev_mmdvm_keyup)
        return;
    a->prev_mmdvm_keyup = true;
    mmdvm_key_edge(a, now);
}

/* The transmission is over: FME, or the watchdog, which `why` names as a warning. On the
 * watchdog, the partial frame is discarded rather than bleed into the next one. */
static void mmdvm_rx_end(app_t *a, uint64_t now, const char *why)
{
    if (!a->prev_mmdvm_keyup)
        return;
    a->prev_mmdvm_keyup = false;
    a->mmdvm_watchdog_deadline = 0;
    if (why) {
        LOGW("mmdvm: RX ended, %s\n", why);
        fm_reframe_reset(&a->mmdvm_rx_reframe);
    } else {
        LOGI("mmdvm: RX ended\n");
    }
    mmdvm_unkey_edge(a, now);
}

static void handle_mmdvm(app_t *a)
{
    uint8_t buf[FM_MAX_PKT_LEN + 64];
    fm_packet_t pkt;

    for (;;) {
        ssize_t n = recv(a->mmdvm_sock, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                log_recv_error("mmdvm", &a->mmdvm_recv_err_logged_ms, monotonic_ms());
            break;
        }
        if (fm_parse(buf, (size_t)n, &pkt) != 0)
            continue;

        uint64_t now = monotonic_ms();

        /* Keepalives are not traffic: they arrive every 5 s regardless of
         * whether anyone is talking, so they must not feed the watchdog. */
        if (pkt.type == FM_PKT_PING || pkt.type == FM_PKT_NONE)
            continue;

        switch (pkt.type) {
        case FM_PKT_START:
            /* Explicit start-of-transmission -- no edge inference needed.
             * A repeat START without an intervening END shouldn't happen,
             * but treat it idempotently rather than double-keying. */
            if (pkt.callsign[0]) {
                memcpy(a->mmdvm_peer_callsign, pkt.callsign, sizeof(a->mmdvm_peer_callsign));
                LOGI("mmdvm: RX started  callsign=%s\n", a->mmdvm_peer_callsign);
            } else {
                LOGI("mmdvm: RX started\n");
            }
            fm_reframe_reset(&a->mmdvm_rx_reframe);
            mmdvm_rx_start(a, now);
            break;

        case FM_PKT_DATA: {
            /* MMDVM-Host can start sending FMD without a preceding FMS if
             * we came up mid-transmission; key up on first audio too. */
            mmdvm_rx_start(a, now);
            fm_reframe_push(&a->mmdvm_rx_reframe, pkt.audio, pkt.nsamples);

            int16_t frame[160];
            while (fm_reframe_pop(&a->mmdvm_rx_reframe, frame))
                mmdvm_rx_frame(a, frame, now);
            break;
        }

        case FM_PKT_END: {
            /* Don't strand the tail: pad the partial frame out and push it
             * through, or it would be prepended to the next transmission. */
            int16_t frame[160];
            if (fm_reframe_flush(&a->mmdvm_rx_reframe, frame))
                mmdvm_rx_frame(a, frame, now);
            mmdvm_rx_end(a, now, NULL);
            break;
        }

        default:
            break;
        }
    }
}

/* ── link RX handling ──────────────────────────────────────────────────── */

static void handle_link(app_t *a)
{
    uint8_t buf[USRP_PKT_LEN + 64];
    usrp_packet_t pkt;

    for (;;) {
        ssize_t n = recv(a->link_sock, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK)
                log_recv_error("link", &a->link_recv_err_logged_ms, monotonic_ms());
            return;
        }
        if (usrp_parse(buf, (size_t)n, &pkt) != 0)
            continue;

        if (!a->link_up)
            continue;   /* keep draining the socket, but don't act on any of it */

        uint64_t now = monotonic_ms();
        if (!pkt.keyup) {
            link_rx_end(a, now, NULL);
            continue;
        }
        a->link_watchdog_deadline = now + WATCHDOG_MS;
        link_traffic(a);
        if (!a->prev_link_keyup) {
            a->prev_link_keyup = true;
            a->link_rx_opus = 0;
            port_on_link_keyup(a->port, true, now);
        }

        /* Link audio that isn't being repeated, as a local station has priority, the link
         * timed out or the repeater is down, is not kept: it would play late. */
        bool keep = port_link_gate_open(a->port);
        if (!keep)
            jitter_buffer_flush(a->jb);

        if (pkt.has_audio) {
            if (keep)
                jitter_buffer_push(a->jb, pkt.audio);
        } else if (pkt.type == USRP_TYPE_OPUS && pkt.opus_len > 0) {
            a->link_rx_opus++;
            int16_t pcm[OPUS_MAX_DECODE_SAMPLES];
            int dn = opus_codec_decode(a->opus, pkt.opus, (int)pkt.opus_len, pcm);
            for (int i = 0; keep && i < dn / 160; i++)
                jitter_buffer_push(a->jb, pcm + i * 160);
        }
    }
}

/* ── usage ─────────────────────────────────────────────────────────────── */

static void on_port_activity(void *arg, bool link, double seconds)
{
    app_t *a = arg;
    stats_record(a->stats, link, seconds);
}

static void stats_for_messages(void *arg, message_stats_t *out)
{
    app_t *a = arg;
    double local = stats_seconds(a->stats, false), link = stats_seconds(a->stats, true);
    out->keyups_local  = stats_keyups(a->stats, false);
    out->keyups_link   = stats_keyups(a->stats, true);
    out->keyups        = out->keyups_local + out->keyups_link;
    out->minutes_local = (long)(local / 60.0 + 0.5);
    out->minutes_link  = (long)(link / 60.0 + 0.5);
    out->minutes       = (long)((local + link) / 60.0 + 0.5);
}

/* ── schedule ──────────────────────────────────────────────────────────── */

static void schedule_execute(app_t *a, const config_schedule_t *e)
{
    char why[CFG_NAME_STR + 16];
    snprintf(why, sizeof(why), "by schedule '%s'", e->name);
    if (e->macro >= 0)
        macro_execute(a, &a->base.macros[e->macro], e->announce, why);
    else if (a->started)
        reply_with_message(a, e->announce);
}

/* Another window that's open with the same macro keeps it on. */
static bool macro_held(const app_t *a, int macro)
{
    for (int i = 0; i < a->base.nschedule; i++)
        if (a->window_open[i] && a->base.schedule[i].macro == macro)
            return true;
    return false;
}

/* Runs once a minute, on the minute. Windows work from the wall clock each time, so a clock
 * step or a daylight saving change sorts itself out by the next run; a one-shot is an event,
 * and one whose minute is missed is gone. Closes come first and opens last, so what starts
 * in a minute has the final say over what ends in it. */
static void schedule_tick(app_t *a, uint64_t now)
{
    time_t t = time(NULL);
    struct tm when;
    localtime_r(&t, &when);
    a->schedule_deadline = now + (uint64_t)(60 - when.tm_sec) * 1000;

    bool opened[CFG_MAX_SCHEDULE] = {0}, closed[CFG_MAX_SCHEDULE] = {0};
    for (int i = 0; i < a->base.nschedule; i++) {
        const config_schedule_t *e = &a->base.schedule[i];
        bool field_on = e->field[0] && message_field_current(&a->base, a->vocab, e->field);
        bool open = schedule_window_open(e, &when, field_on);
        opened[i] = open && !a->window_open[i];
        closed[i] = !open && a->window_open[i];
        a->window_open[i] = open;
    }
    for (int i = 0; i < a->base.nschedule; i++) {
        const config_schedule_t *e = &a->base.schedule[i];
        if (!closed[i])
            continue;
        LOGI("schedule: '%s' closed\n", e->name);
        if (e->macro >= 0 && config_macro_reverts(&a->base.macros[e->macro]) && !macro_held(a, e->macro)) {
            char why[CFG_NAME_STR + 16];
            snprintf(why, sizeof(why), "by schedule '%s'", e->name);
            macro_revert(a, &a->base.macros[e->macro], why);
        }
    }
    long minute = (long)(t / 60);
    for (int i = 0; i < a->base.nschedule && a->started && minute != a->once_minute; i++)
        if (schedule_once_due(&a->base.schedule[i], &when)) {
            LOGI("schedule: '%s' due\n", a->base.schedule[i].name);
            schedule_execute(a, &a->base.schedule[i]);
        }
    a->once_minute = minute;
    for (int i = 0; i < a->base.nschedule; i++)
        if (opened[i]) {
            LOGI("schedule: '%s' opened\n", a->base.schedule[i].name);
            schedule_execute(a, &a->base.schedule[i]);
        }
}

/* ── timer aggregation ─────────────────────────────────────────────────── */

static void stats_tick(app_t *a, uint64_t now)
{
    stats_save(a->stats);
    a->stats_deadline = now + STATS_SAVE_INTERVAL_MS;
}

/* A time-out can close the local station's path to the link. */
static void port_tick(app_t *a, uint64_t now)
{
    port_check_timers(a->port, now);
    update_link_tx(a);
}

/* Backstops: MMDVM-Host ends a transmission with FME, and the link with an unkey. */
static void mmdvm_watchdog(app_t *a, uint64_t now)
{
    mmdvm_rx_end(a, now, "watchdog timeout, no FME received");
}

static void link_watchdog(app_t *a, uint64_t now)
{
    link_rx_end(a, now, "watchdog timeout, no unkey received");
}

static void link_auto_off(app_t *a, uint64_t now)
{
    (void)now;
    char why[64];
    snprintf(why, sizeof(why), "by auto-off, %d min%s", a->cfg.link.auto_off_min,
             a->cfg.link.auto_off_mode == LINK_AUTO_OFF_IDLE ? " with no traffic" : "");
    set_link(a, false, why);
    reply_with_message(a, a->cfg.events.link_off_message);
}

/* Every timer: an absolute deadline in app_t (0 = off), fired in this order. The schedule
 * goes first, as everything after it reads the settings, and the port's timers ahead of
 * the pacing tick that plays what they queue. */
static const struct {
    size_t offset;
    void (*fire)(app_t *a, uint64_t now);
} TIMERS[] = {
    {offsetof(app_t, schedule_deadline),       schedule_tick},
    {offsetof(app_t, stats_deadline),          stats_tick},
    {offsetof(app_t, port_deadline),           port_tick},
    {offsetof(app_t, pace_deadline),           pace_tick},
    {offsetof(app_t, regen_deadline),          regen_tick},
    {offsetof(app_t, mmdvm_watchdog_deadline), mmdvm_watchdog},
    {offsetof(app_t, link_watchdog_deadline),  link_watchdog},
    {offsetof(app_t, link_off_deadline),       link_auto_off},
};
#define NTIMERS (sizeof(TIMERS) / sizeof(TIMERS[0]))

static uint64_t *deadline(app_t *a, size_t i)
{
    return (uint64_t *)((char *)a + TIMERS[i].offset);
}

static int next_timeout_ms(app_t *a, uint64_t now)
{
    a->port_deadline = port_next_deadline_ms(a->port);
    uint64_t min = 0;
    for (size_t i = 0; i < NTIMERS; i++) {
        uint64_t d = *deadline(a, i);
        if (d && (min == 0 || d < min))
            min = d;
    }
    if (min == 0) return -1;
    if (min <= now) return 0;
    uint64_t diff = min - now;
    return diff > (uint64_t)INT_MAX ? INT_MAX : (int)diff;
}

static void check_all_timers(app_t *a, uint64_t now)
{
    a->port_deadline = port_next_deadline_ms(a->port);
    for (size_t i = 0; i < NTIMERS; i++) {
        uint64_t d = *deadline(a, i);
        if (d && now >= d)
            TIMERS[i].fire(a, now);
    }
}

/* ── main ──────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    const char *config_path = DEFAULT_CONFIG;
    bool check_only = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check") == 0) {
            check_only = true;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("usrp-rc %s\n", USRP_RC_VERSION);
            return 0;
        } else if (argv[i][0] == '-') {
            LOGE("usage: usrp-rc [--check] [--version] [config-file]\n");
            return 2;
        } else {
            config_path = argv[i];
        }
    }

    /* Too large for the thread stack: config_t's schedule alone is tens of kB. */
    app_t *a = calloc(1, sizeof(*a));
    if (!a) {
        LOGE("usrp-rc: out of memory\n");
        return 1;
    }
    a->link_sock = -1;

    /* Carry on past a bad config far enough to check message content too, so
     * one run reports everything. Nothing below starts until all of it passes:
     * better off the air than on it with a setting quietly ignored. */
    int config_rc = config_load(&a->cfg, config_path);

    const char *vocab_dirs[] = {
        "user_8k", "vocab_8k",
        "/usr/local/share/usrp-rc/user_8k", "/usr/local/share/usrp-rc/vocab_8k",
    };
    if (vocab_cache_create(&a->vocab, vocab_dirs, 4) != 0) {
        LOGE("usrp-rc: failed to init vocab cache\n");
        return 1;
    }

    int content_errors = message_validate(&a->cfg, a->vocab);
    if (content_errors == 0)
        content_errors = message_check_macros(&a->cfg, a->vocab);
    if (config_rc != 0 || content_errors != 0) {
        LOGE("usrp-rc: config errors in %s -- not starting\n", config_path);
        return 1;
    }

    int defined = a->cfg.nmessages;
    config_prune_messages(&a->cfg);
    a->base = a->cfg;

    if (check_only) {
        printf("usrp-rc: %s OK (%d messages defined, %d in use)\n", config_path, defined, a->cfg.nmessages);
        return 0;
    }

    if (a->cfg.link.enabled) {
        printf("usrp-rc: mmdvm %s:%u <-> %s:%u   link %s:%u <-> %s:%u (%s)\n",
               a->cfg.mmdvm.local_address, a->cfg.mmdvm.local_port,
               a->cfg.mmdvm.rpt_address,   a->cfg.mmdvm.rpt_port,
               a->cfg.link.bind_address,   a->cfg.link.local_port,
               a->cfg.link.remote_host,    a->cfg.link.remote_port,
               a->cfg.link.codec == LINK_CODEC_OPUS ? "opus" : "pcm");
    } else {
        printf("usrp-rc: mmdvm %s:%u <-> %s:%u   link disabled (standalone repeater)\n",
               a->cfg.mmdvm.local_address, a->cfg.mmdvm.local_port,
               a->cfg.mmdvm.rpt_address,   a->cfg.mmdvm.rpt_port);
    }
    printf("usrp-rc: %d messages defined, %d in use\n", defined, a->cfg.nmessages);

    if (port_create(&a->port, &a->cfg, a->vocab) != 0) {
        LOGE("usrp-rc: failed to init port state machine\n");
        return 1;
    }
    port_set_ptt_callback(a->port, on_port_ptt, a);

    if (stats_create(&a->stats, a->cfg.stats.file) != 0) {
        LOGE("usrp-rc: failed to init usage statistics\n");
        return 1;
    }
    a->stats_deadline = monotonic_ms() + STATS_SAVE_INTERVAL_MS;
    port_set_activity_callback(a->port, on_port_activity, a);
    message_set_stats_source(stats_for_messages, a);

    a->link_up = a->cfg.link.enabled && a->cfg.link.start_on;
    link_auto_off_restart(a, monotonic_ms());
    port_set_link_up(a->port, a->link_up);
    if (load_repeater_down(a))
        port_restore_repeater_down(a->port);

    if (ste_create(&a->ste, a->cfg.audio.ste_delay_ms, a->cfg.audio.lead_trim_ms) != 0) {
        LOGE("usrp-rc: failed to init STE buffer\n");
        return 1;
    }

    if (a->cfg.dtmf.enabled && command_session_create(&a->cmd, &a->cfg) != 0) {
        LOGE("usrp-rc: failed to init DTMF control\n");
        return 1;
    }

    if (a->cfg.link.enabled) {
        if (jitter_buffer_create(&a->jb, JITTER_PREFILL_DEFAULT) != 0) {
            LOGE("usrp-rc: failed to init jitter buffer\n");
            return 1;
        }
        if (opus_codec_create(&a->opus, a->cfg.link.opus_bitrate, a->cfg.link.opus_frame_ms) != 0) {
            LOGE("usrp-rc: failed to init opus codec\n");
            return 1;
        }
    }

    struct sigaction sa = { .sa_handler = sig_handler };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT,  &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    a->mmdvm_sock = make_udp_socket(a->cfg.mmdvm.local_address, a->cfg.mmdvm.local_port,
                                    a->cfg.mmdvm.rpt_address,   a->cfg.mmdvm.rpt_port);
    if (a->mmdvm_sock < 0)
        return 1;

    if (a->cfg.link.enabled) {
        a->link_sock = make_udp_socket(a->cfg.link.bind_address, a->cfg.link.local_port,
                                       a->cfg.link.remote_host,  a->cfg.link.remote_port);
        if (a->link_sock < 0) {
            close(a->mmdvm_sock);
            return 1;
        }
    }

    a->epfd = epoll_create1(0);
    if (a->epfd < 0) {
        perror("epoll_create1");
        close(a->mmdvm_sock);
        close(a->link_sock);
        return 1;
    }

    struct epoll_event ev = {0};
    ev.events  = EPOLLIN;
    ev.data.fd = a->mmdvm_sock;
    epoll_ctl(a->epfd, EPOLL_CTL_ADD, a->mmdvm_sock, &ev);
    if (a->link_sock >= 0) {
        ev.data.fd = a->link_sock;
        epoll_ctl(a->epfd, EPOLL_CTL_ADD, a->link_sock, &ev);
    }

    if (crx_create(&a->crx, &a->cfg, a->epfd, crx_run, a) != 0) {
        LOGE("usrp-rc: failed to init the control terminal\n");
        return 1;
    }

    /* Ahead of the startup message, so it already sees any open window. */
    if (a->base.nschedule > 0)
        schedule_tick(a, monotonic_ms());

    port_start(a->port, monotonic_ms());
    a->started = true;
    for (int i = 0; i < a->base.nschedule; i++)
        if (a->window_open[i])
            reply_with_message(a, a->base.schedule[i].announce);

    printf("usrp-rc %s: ready\n", USRP_RC_VERSION);

    struct epoll_event events[MAX_EVENTS];
    while (!g_stop) {
        uint64_t now = monotonic_ms();
        int timeout_ms = next_timeout_ms(a, now);

        int n = epoll_wait(a->epfd, events, MAX_EVENTS, timeout_ms);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("epoll_wait");
            break;
        }

        /* Packets first: after a stall, one already waiting must refresh its
         * watchdog before the watchdog is checked. */
        for (int i = 0; i < n; i++) {
            if (events[i].data.fd == a->mmdvm_sock)
                handle_mmdvm(a);
            else if (events[i].data.fd == a->link_sock)
                handle_link(a);
            else if (a->crx)
                crx_handle(a->crx, events[i].data.fd);
        }
        check_all_timers(a, monotonic_ms());
        if (a->crx && crx_connected(a->crx))
            crx_update_status(a);
    }

    printf("usrp-rc: stopping\n");
    crx_destroy(a->crx);
    regen_stop(a, "cut short");
    a->link_up = false;   /* don't leave the peer keyed */
    update_link_tx(a);
    close(a->epfd);
    close(a->mmdvm_sock);
    if (a->link_sock >= 0) close(a->link_sock);
    if (a->opus) opus_codec_destroy(a->opus);
    jitter_buffer_destroy(a->jb);
    ste_destroy(a->ste);
    command_session_destroy(a->cmd);
    stats_save(a->stats);
    stats_destroy(a->stats);
    port_destroy(a->port);
    free(a->echo);
    vocab_cache_destroy(a->vocab);
    config_free(&a->cfg);
    free(a);
    return 0;
}
