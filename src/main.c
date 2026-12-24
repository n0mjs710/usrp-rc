#include "audio.h"
#include "config.h"
#include "radio.h"
#include "net.h"
#include "vocab.h"
#include "message.h"
#include "ste.h"
#include "port.h"
#include "link.h"
#include "command.h"
#include "crx.h"
#include "schedule.h"
#include "stats.h"
#include "util.h"
#include "log.h"
#include "version.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <math.h>
#include <time.h>

#define DEFAULT_CONFIG SYSCONFDIR "/usrp-rc/usrp-rc.conf"
#define MAX_EVENTS 8

/* How often usage is written out, if it changed. Easy on the SD card; a power failure
 * loses at most this much of it. */
#define STATS_SAVE_INTERVAL_MS (15u * 60u * 1000u)

static volatile sig_atomic_t g_stop = 0;   /* only a signal sets it: it also ends a restart */

static volatile sig_atomic_t g_reload;
static int g_wake = -1;   /* an eventfd: a reload is asked for by a signal, or is loaded */

static void sig_handler(int sig)
{
    if (sig == SIGUSR1) {
        g_reload = 1;
        uint64_t one = 1;
        int e = errno;
        if (write(g_wake, &one, sizeof(one)) < 0) {}
        errno = e;
        return;
    }
    g_stop = 1;
}

#define ECHO_SAMPLES (10 * AUDIO_RATE)

typedef struct {
    config_t        cfg;
    vocab_cache_t  *vocab;
    port_t         *port;
    ste_t          *ste;
    command_session_t *cmd;   /* NULL = dtmf.enabled is false */
    crx_t          *crx;      /* the control terminal; NULL = none */
    link_t         *link;     /* NULL = link.enabled is false */

    const radio_ops_t *radio_ops;
    radio_t *radio;
    int epfd;

    stats_t  *stats;
    uint64_t  stats_deadline;

    config_t        base;     /* as loaded; cfg is the running copy that macros change */
    bool     window_open[CFG_MAX_SCHEDULE];
    long     once_minute;       /* the last minute one-shots ran for: each runs once */
    bool     started;           /* the port has started: the schedule can announce */
    uint64_t schedule_deadline;

    const char *config_path;
    struct reload *reload;      /* being read; NULL = none */
    uint64_t trial_deadline;    /* the configuration in use goes back to the file's; 0 = no trial */
    char     trial_path[128];   /* where its text is */
    bool     restart;           /* start again after the stop */
    bool     restart_trial;     /* and with the text on trial */
    struct { vocab_cache_t *v[8]; int n; } old_vocabs;   /* from before a reload, until nothing plays them */

    bool rx_keyed;   /* the radio port receiver */
    bool     local_to_link;   /* this local transmission goes to the link, as decided at its keyup */
    uint64_t link_off_deadline;   /* link.auto_off_min; 0 = not running */

    playlist_t regen;         /* DTMF regen on its way to the link */
    bool     regen_on;
    uint64_t regen_deadline;

    int16_t *echo;            /* echo test recording, ECHO_SAMPLES; allocated on first use */
    size_t   echo_len;
    bool     echo_recording;

    uint64_t port_deadline;   /* port_next_deadline_ms(), for the timer table */
    uint64_t radio_deadline;  /* the radio's next_deadline(), for the timer table */
    uint64_t link_deadline;   /* link_next_deadline(), for the timer table */
    uint64_t ptt_start_ms;    /* set on each PTT-on edge; used to log PTT-off duration */
} app_t;

/* The port holds the link mode: it picks the local courtesy tone by it. */
static link_mode_t link_mode(const app_t *a)
{
    return port_link_mode(a->port);
}

/* ── outbound frame builders ───────────────────────────────────────────── */

static void send_radio_voice(app_t *a, const int16_t frame[AUDIO_FRAME])
{
    a->radio_ops->send(a->radio, frame);
}

static void link_traffic(app_t *a);

/* ── port PTT callback ───────────────────────────────────────────────────── */

static void on_port_ptt(void *arg, bool active, const char *reason)
{
    app_t *a = arg;
    uint64_t now = monotonic_ms();
    a->radio_ops->set_ptt(a->radio, active, now);
    if (active) {
        a->ptt_start_ms = now;
        if (a->radio_ops->tx_clipped)
            a->radio_ops->tx_clipped(a->radio);   /* count this transmission only */
        LOGI("ptt: ON   reason=%s\n", reason);
    } else {
        double duration_s = (double)(now - a->ptt_start_ms) / 1000.0;
        unsigned clipped = a->radio_ops->tx_clipped ? a->radio_ops->tx_clipped(a->radio) : 0;
        if (clipped)
            LOGW("ptt: OFF  reason=%s  duration=%.1fs  DAC CLIPPED %u\n", reason, duration_s, clipped);
        else
            LOGI("ptt: OFF  reason=%s  duration=%.1fs\n", reason, duration_s);
    }
}

/* ── 20 ms radio TX tick: controller audio or link-forward audio ─────────── */

static void radio_tx_tick(void *arg, uint64_t now)
{
    app_t *a = arg;
    if (port_local_gate_open(a->port))
        return;   /* repeat path already sends frames synchronously per packet */

    int16_t frame[AUDIO_FRAME];
    if (port_link_gate_open(a->port))
        link_pull(a->link, frame);
    else
        port_ctrl_pull(a->port, frame, now);
    port_mix_apply(a->port, frame, now);
    send_radio_voice(a, frame);
}

/* ── radio RX handling ─────────────────────────────────────────────────── */

/* Is the local station being sent to the link right now? */
static bool local_to_link_now(const app_t *a)
{
    return a->rx_keyed && a->local_to_link && port_local_gate_open(a->port);
}

/* The one place the link is keyed and unkeyed, worked out after each event like PTT.
 * It is keyed while regen plays or the local station is sent to it; off, down, an echo
 * recording or a time-out all leave nothing to send. Unkeying pads out any partial Opus
 * frame first. */
static void update_link_tx(app_t *a)
{
    bool want = a->link && link_mode(a) == LINK_MODE_TX && !port_repeater_down(a->port)
             && (a->regen_on || local_to_link_now(a));
    if (!link_key(a->link, want))
        return;
    if (want)
        LOGI("link: KEY -> peer%s\n", a->regen_on ? " (DTMF)" : "");
    else
        LOGI("link: UNKEY -> peer\n");
}

static void local_key_edge(app_t *a, uint64_t now)
{
    a->local_to_link = true;
    if (a->regen_on) {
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
    port_on_local_keyup(a->port, true, now);
    update_link_tx(a);
}

/* Regen goes to the link on its own 20 ms clock, as the receiver has unkeyed and the
 * repeater may not be transmitting yet. */
static void regen_stop(app_t *a, const char *why)
{
    if (!a->regen_on)
        return;
    LOGI("link: DTMF %s\n", why);
    a->regen_on = false;
    playlist_clear(&a->regen);
    a->regen_deadline = 0;
    update_link_tx(a);
}

static void regen_start(app_t *a, playlist_t tones, uint64_t now)
{
    regen_stop(a, "cut short");
    if (!tones.n)
        return;
    a->regen = tones;
    a->regen_on = true;
    a->regen_deadline = now;
    update_link_tx(a);
}

static void regen_tick(app_t *a, uint64_t now)
{
    (void)now;
    int16_t frame[AUDIO_FRAME] = {0};
    playlist_take(&a->regen, frame, AUDIO_FRAME);
    link_send(a->link, frame);
    a->regen_deadline += AUDIO_FRAME_MS;
    if (!playlist_left(&a->regen))
        regen_stop(a, "sent");
}

/* ── the link's events ─────────────────────────────────────────────────── */

static void on_link_rx_start(void *arg, uint64_t now)
{
    app_t *a = arg;
    port_on_link_keyup(a->port, true, now);
}

/* The link's transmission is over: its unkey, the link turned off or the repeater
 * down (each already logged), or a watchdog timeout, which `why` names as a warning. */
static void on_link_rx_end(void *arg, uint64_t now, const char *why)
{
    app_t *a = arg;
    const char *codec;
    uint64_t overflow, silence;
    link_rx_report(a->link, &codec, &overflow, &silence);
    const char *source = port_link_source(a->port);
    char from[USRP_NAME_MAX + 8] = "";
    if (source[0])
        snprintf(from, sizeof(from), " from %s", source);
    if (why)
        LOGW("link: RX ended%s, %s  codec=%s overflow=%llu silence=%llu\n", from, why, codec,
             (unsigned long long)overflow, (unsigned long long)silence);
    else
        LOGI("link: RX ended%s  codec=%s overflow=%llu silence=%llu\n", from, codec,
             (unsigned long long)overflow, (unsigned long long)silence);
    port_on_link_keyup(a->port, false, now);
}

static void on_link_source(void *arg, const char *name)
{
    app_t *a = arg;
    port_set_link_source(a->port, name);
}

static void on_link_traffic(void *arg)
{
    link_traffic(arg);
}

static bool link_listening(void *arg)
{
    return link_mode(arg) != LINK_MODE_OFF;
}

static bool link_wanted(void *arg)
{
    const app_t *a = arg;
    return port_link_gate_open(a->port);
}

/* Nothing more to or from the link: the link turned off, or the repeater down. */
static void link_cut(app_t *a)
{
    regen_stop(a, "cut short");
    link_rx_end(a->link, monotonic_ms(), NULL);
}

/* link.auto_off_min starts again: each time the link turns on, and in idle mode at
 * each frame of traffic, so it can't run out during a transmission. */
static void link_auto_off_restart(app_t *a, uint64_t now)
{
    a->link_off_deadline = link_mode(a) != LINK_MODE_OFF && a->cfg.link.auto_off_min > 0
        ? now + (uint64_t)a->cfg.link.auto_off_min * 60000u : 0;
}

static void link_traffic(app_t *a)
{
    if (a->link_off_deadline && a->cfg.link.auto_off_mode == LINK_AUTO_OFF_IDLE)
        link_auto_off_restart(a, monotonic_ms());
}

/* `why` completes "link: turned ON (TX) ...". Turning it on when it is already on still
 * restarts the auto-off timer. Out of tx, nothing more goes to the link: regen stops. */
static void set_link(app_t *a, link_mode_t mode, const char *why)
{
    if (link_mode(a) != mode)
        LOGI("link: turned %s %s\n", config_link_mode_log(mode), why);
    port_set_link_mode(a->port, mode);
    link_auto_off_restart(a, monotonic_ms());
    if (mode == LINK_MODE_OFF)
        link_cut(a);
    else if (mode == LINK_MODE_RX)
        regen_stop(a, "cut short");
    update_link_tx(a);
}

static void reply_with_message(app_t *a, const char *name)
{
    if (!name[0])
        return;
    playlist_t r = message_render(&a->cfg, a->vocab, name, false);
    port_queue_reply(a->port, r, monotonic_ms());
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

/* Writes everything in the macro to the running settings. announce is a message or
 * empty: the macro's own by command, the schedule entry's otherwise. */
static void macro_execute(app_t *a, const config_macro_t *m, const char *announce, const char *why)
{
    LOGI("macro: '%s' EXECUTED %s%s%s\n", m->name, why, announce[0] ? ", ANNOUNCE " : "", announce);
    config_execute_macro(&a->cfg, m);
    if (m->link >= 0 && a->cfg.link.enabled) {
        char by[CFG_NAME_STR + 16];
        snprintf(by, sizeof(by), "by macro '%s'", m->name);
        set_link(a, m->link, by);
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

/* Loads the config file's values, for what the macro names and nothing else. */
static void macro_revert(app_t *a, const config_macro_t *m, const char *why)
{
    LOGI("macro: '%s' REVERTED %s\n", m->name, why);
    config_revert_macro(&a->cfg, &a->base, m);
    if (m->link >= 0 && a->cfg.link.enabled && (int)link_mode(a) != a->base.link.start_mode) {
        char by[CFG_NAME_STR + 32];
        snprintf(by, sizeof(by), "by macro '%s' revert", m->name);
        set_link(a, a->base.link.start_mode, by);
    }
}

static int smeter(const app_t *a)
{
    return a->radio_ops->smeter ? a->radio_ops->smeter(a->radio) : 0;
}

static void run_command(app_t *a, const command_t *c)
{
    switch (c->type) {
    case COMMAND_PAD_TEST: {
        const char *clips[COMMAND_MAX_DIGITS];
        int n = 0;
        for (const char *d = c->digits; *d; d++)
            clips[n++] = command_digit_clip(*d);
        playlist_t r = message_render_clips(&a->cfg, a->vocab, clips, n);
        port_queue_reply(a->port, r, monotonic_ms());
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
    case COMMAND_SMETER:
        if (smeter(a))
            reply_with_message(a, a->cfg.events.smeter_message);
        else
            LOGW("dtmf: S meter: NO READING, it needs rb-nano.rx_carrier = noise and a received signal\n");
        break;
    case COMMAND_LINK_ON:
    case COMMAND_LINK_RX:
    case COMMAND_LINK_OFF:
        set_link(a, c->type == COMMAND_LINK_ON ? LINK_MODE_TX
                  : c->type == COMMAND_LINK_RX ? LINK_MODE_RX : LINK_MODE_OFF, "by command");
        reply_with_message(a, config_link_mode_reply(&a->cfg.events, link_mode(a)));
        break;
    case COMMAND_LINK_STATUS:
        reply_with_message(a, config_link_mode_reply(&a->cfg.events, link_mode(a)));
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
        if (link_mode(a) == LINK_MODE_TX && a->link && !port_repeater_down(a->port)) {
            /* Silence before the unkey, or ASL never sees the last digit end and
             * stays keyed. */
            playlist_t up = {0};
            playlist_dtmf(&up, c->digits, d->regen_lead_ms, d->regen_tone_ms, d->regen_gap_ms,
                          2 * d->regen_gap_ms, d->regen_level);
            regen_start(a, up, monotonic_ms());
        }
        playlist_t l = {0};
        playlist_dtmf(&l, c->digits, 0, d->regen_tone_ms, d->regen_gap_ms, 0, d->regen_level);
        playlist_gain(&l, a->cfg.audio.controller_gain);
        port_queue_reply(a->port, l, monotonic_ms());
        break;
    }
    case COMMAND_FORCE_ID:
        port_force_id(a->port, command_list(c->type, c->digits[0]), monotonic_ms());
        break;
    case COMMAND_NEXT_MESSAGE:
        reply_with_message(a, port_next_message(a->port, command_list(c->type, c->digits[0])));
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
    case COMMAND_TEST_TONE: {
        /* command.c only accepts 0030-3000 Hz. The longest is the time-out, or an hour
         * with no time-out. */
        int hz = atoi((char[]){c->digits[0], c->digits[1], c->digits[2], c->digits[3], 0});
        int db = (c->digits[4] - '0') * 10 + (c->digits[5] - '0');
        int secs = atoi(c->digits + 6);
        int most = a->cfg.timers.timeout > 0.0 ? (int)a->cfg.timers.timeout : 3600;
        if (secs == 0 || secs > most)
            secs = most;
        LOGI("test: tone %d Hz, -%d dBFS, %d s\n", hz, db, secs);
        port_test_tone(a->port, hz, pow(10.0, -db / 20.0), secs, monotonic_ms());
        break;
    }
    case COMMAND_USER_ON:
    case COMMAND_USER_OFF: {
        bool on = c->type == COMMAND_USER_ON;
        if (a->cfg.dtmf.user_commands != on)
            LOGI("dtmf: user commands %s by command\n", on ? "ON" : "OFF");
        a->cfg.dtmf.user_commands = on;
        reply_with_message(a, on ? a->cfg.events.user_commands_on_message
                                 : a->cfg.events.user_commands_off_message);
        break;
    }
    case COMMAND_REPEATER_UP:
    case COMMAND_REPEATER_DOWN: {
        bool down = c->type == COMMAND_REPEATER_DOWN;
        const char *name = down ? a->cfg.events.repeater_down_message : a->cfg.events.repeater_up_message;
        playlist_t r = {0};
        if (name[0])
            r = message_render(&a->cfg, a->vocab, name, false);
        port_set_repeater_down(a->port, down, r, monotonic_ms());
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
 * not the controller. User commands from the receiver run only with dtmf.user_commands;
 * the control terminal is not affected. */
static bool command_allowed(const app_t *a, const command_t *c, const char *who,
                            bool receiver)
{
    const char *why = NULL;
    if (a->echo_recording)
        why = "echo test recording";
    else if (!c->control_op && port_repeater_down(a->port))
        why = "repeater down";
    else if (!c->control_op && port_local_timed_out(a->port))
        why = "timed out";
    else if (!c->control_op && receiver && !a->cfg.dtmf.user_commands)
        why = "user commands off";
    if (why)
        LOGI("%s: command dropped, %s\n", who, why);
    return !why;
}

static void run_or_drop_command(app_t *a, const command_t *c)
{
    if (command_allowed(a, c, "dtmf", true))
        run_command(a, c);
}

/* An entry at the control terminal: the same rule, the same commands. */
static bool crx_run(void *arg, const command_t *c, const char *who)
{
    app_t *a = arg;
    if (!command_allowed(a, c, who, false))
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
    char link_status[8];
    snprintf(link_status, sizeof(link_status), "%s", config_link_mode_name(link_mode(a)));
    for (char *q = link_status; *q; q++)
        *q = (char)toupper((unsigned char)*q);

    char st[256];
    snprintf(st, sizeof(st), "call=%s rep=%s link=%s tx=%s rx=%s id=%s",
             a->cfg.callsign[0] ? a->cfg.callsign : "-",
             port_repeater_down(a->port) ? "DOWN" : port_local_timed_out(a->port) ? "TIMEOUT" : "UP",
             !a->cfg.link.enabled ? "none"
                 : link_status,
             port_ptt(a->port) ? "ON" : "OFF",
             local && link ? "both" : local ? "local" : link ? "link" : "none",
             id);
    crx_status(a->crx, st);
}

static void local_unkey_edge(app_t *a, uint64_t now)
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
        have = command_session_end_of_tx(a->cmd, &c) && command_allowed(a, &c, "dtmf", true);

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

    port_on_local_keyup(a->port, false, now);
    if (have)
        run_command(a, &c);
    if (echo) {
        LOGI("echo: playing back %.1f s\n", (double)echo_len / AUDIO_RATE);
        playlist_t l = {0};
        playlist_own(&l, echo, echo_len);
        port_queue_reply(a->port, l, now);
    }
}

/* One frame of received RF audio, fanned out to the local repeat path and
 * the link. */
static void radio_rx_frame(void *arg, const int16_t frame_in[AUDIO_FRAME], uint64_t now)
{
    app_t *a = arg;
    /* Ahead of the delay line, so with STE on the mute beats the tone out. */
    bool muted = false;
    if (a->cmd) {
        command_t c;
        if (command_session_frame(a->cmd, frame_in, &c))
            run_or_drop_command(a, &c);
        muted = command_session_muted(a->cmd);
        /* The second tone of one entry: the link unkeys, as for regen and echo. A single
         * false digit only mutes. */
        if (a->local_to_link && command_session_entry(a->cmd)) {
            LOGI("link: DTMF entry, this transmission stays local\n");
            a->local_to_link = false;
            update_link_tx(a);
        }
    }

    /* Timed out or down, the receiver is still heard for commands, but its audio goes
     * nowhere. */
    if (!port_local_gate_open(a->port))
        return;

    /* STE delay line, shared by both destinations: real audio once the
     * buffer has filled, silence (not silence-by-omission) until then,
     * so both flows key up immediately but with a gapless, delayed
     * audio stream instead of a dropout. */
    int16_t ste_out[AUDIO_FRAME];
    if (!ste_push(a->ste, frame_in, ste_out))
        memset(ste_out, 0, sizeof(ste_out));

    /* During a DTMF mute the repeater carries dtmf.cover_message and the link silence:
     * a cover tone from here must not pass for one at the far end. */
    static const int16_t silence[AUDIO_FRAME];
    int16_t cover[AUDIO_FRAME];
    const int16_t *local = ste_out, *link = ste_out;
    if (muted) {
        command_session_fill_mute(a->cmd, cover);
        local = cover;
        link  = silence;
    }

    /* What was repeated, so the playback can't carry DTMF either. */
    if (a->echo_recording && a->echo_len < ECHO_SAMPLES) {
        size_t n = ECHO_SAMPLES - a->echo_len < AUDIO_FRAME ? ECHO_SAMPLES - a->echo_len : AUDIO_FRAME;
        memcpy(a->echo + a->echo_len, local, n * sizeof(int16_t));
        a->echo_len += n;
    }

    /* Flow 1: local repeat, radio RX -> radio TX (+ impolite-ID mix). */
    int16_t frame[AUDIO_FRAME];
    memcpy(frame, local, sizeof(frame));
    port_mix_apply(a->port, frame, now);
    send_radio_voice(a, frame);

    /* Flow 2: radio RX -> link TX. */
    if (link_keyed(a->link) && a->local_to_link) {
        int16_t up[AUDIO_FRAME];
        if (a->cfg.link.send_gain != 1.0) {
            memcpy(up, link, sizeof(up));
            pcm_scale(up, AUDIO_FRAME, a->cfg.link.send_gain);
            link = up;
        }
        link_send(a->link, link);
    }
}

static void radio_rx_key(void *arg, bool keyed, uint64_t now)
{
    app_t *a = arg;
    a->rx_keyed = keyed;
    if (keyed)
        local_key_edge(a, now);
    else
        local_unkey_edge(a, now);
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
    out->smeter        = smeter(a);
}

static void drop_old_vocabs(app_t *a);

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

/* Runs once a minute, on the minute. Windows work from the wall clock each time, so a clock
 * step or a daylight saving change sorts itself out by the next run; a one-shot is an event,
 * and one whose minute is missed is gone. Closes come first, so one window's close can't undo
 * the next one's open; the rest goes in file order. */
static void schedule_tick(app_t *a, uint64_t now)
{
    time_t t = time(NULL);
    struct tm when;
    localtime_r(&t, &when);
    a->schedule_deadline = now + (uint64_t)(60 - when.tm_sec) * 1000;
    if (a->old_vocabs.n)
        drop_old_vocabs(a);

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
        if (e->macro >= 0 && config_macro_reverts(&a->base.macros[e->macro])) {
            char why[CFG_NAME_STR + 16];
            snprintf(why, sizeof(why), "by schedule '%s'", e->name);
            macro_revert(a, &a->base.macros[e->macro], why);
        }
    }
    long minute = (long)(t / 60);
    bool once = a->started && minute != a->once_minute;
    a->once_minute = minute;
    for (int i = 0; i < a->base.nschedule; i++) {
        const config_schedule_t *e = &a->base.schedule[i];
        bool due = once && schedule_once_due(e, &when);
        if (!due && !opened[i])
            continue;
        LOGI("schedule: '%s' %s\n", e->name, due ? "due" : "opened");
        schedule_execute(a, e);
    }
}

/* ── reload ────────────────────────────────────────────────────────────── */
/*
 * A thread reads and checks the configuration, as the audio can't wait for it. The main
 * loop then takes it over between two frames: cfg stays where it is, so every module sees
 * the new settings at once, as with a macro. A configuration on trial is the same, from
 * text that a terminal sent. The file is not changed until it is confirmed, so whatever
 * happens, a start uses the last one that was.
 */

typedef enum { LOAD_FILE, LOAD_RESTART, LOAD_TRY, LOAD_REVERT } load_kind_t;

typedef struct reload {
    load_kind_t kind;
    int       seconds;       /* LOAD_TRY */
    char     *text;
    const char *path;
    char      who[64];
    pthread_t thread;
    bool      done;          /* written before the wake, read after it */
    config_t  cfg;
    vocab_cache_t *vocab;
    bool      ok;
    struct { log_level_t level; char *text; } log[64];
    int       nlog;
} reload_t;

static const char *const VOCAB_DIRS[] = {"user_8k", DATADIR "/user_8k"};

static void reload_log(void *arg, log_level_t level, const char *text)
{
    reload_t *r = arg;
    if (r->nlog < (int)(sizeof(r->log) / sizeof(r->log[0]))) {
        r->log[r->nlog].level = level;
        r->log[r->nlog++].text = strdup(text);
    }
}

static void *reload_thread(void *arg)
{
    reload_t *r = arg;
    log_capture(reload_log, r);
    int rc = r->text ? config_parse(&r->cfg, r->text) : config_load(&r->cfg, r->path);
    if (vocab_cache_create(&r->vocab, VOCAB_DIRS, 2) != 0)
        rc = -1;
    if (r->vocab) {
        int bad = message_validate(&r->cfg, r->vocab);
        if (bad == 0)
            bad = message_check_macros(&r->cfg, r->vocab);
        if (bad)
            rc = -1;
    }
    config_prune_messages(&r->cfg);
    r->ok = rc == 0;
    log_capture(NULL, NULL);
    __atomic_store_n(&r->done, true, __ATOMIC_RELEASE);
    uint64_t one = 1;
    if (write(g_wake, &one, sizeof(one)) < 0) {}
    return NULL;
}

static void reload_free(reload_t *r)
{
    config_free(&r->cfg);
    vocab_cache_destroy(r->vocab);
    for (int i = 0; i < r->nlog; i++)
        free(r->log[i].text);
    free(r->text);
    free(r);
}

static void reload_start(app_t *a, load_kind_t kind, int seconds, char *text, const char *who)
{
    reload_t *r = a->reload ? NULL : calloc(1, sizeof(*r));
    if (r) {
        r->kind = kind;
        r->seconds = seconds;
        r->text = text;
        r->path = a->config_path;
        snprintf(r->who, sizeof(r->who), "%s", who);
        if (pthread_create(&r->thread, NULL, reload_thread, r) == 0) {
            a->reload = r;
            return;
        }
        r->text = NULL;
        reload_free(r);
    }
    free(text);
    LOGW("reload: not started for %s: %s\n", who, a->reload ? "another one is not finished" : "out of memory");
    crx_say(a->crx, "@error usrp-rc is busy, try again");
    crx_say(a->crx, "@reload fail");
}

static void on_crx_config(void *arg, crx_config_op_t op, int seconds, char *text, const char *who)
{
    app_t *a = arg;
    if (op == CRX_REVERT && !a->trial_deadline) {
        crx_say(a->crx, "@error no configuration is on trial");
        crx_say(a->crx, "@reload fail");
        return;
    }
    static const load_kind_t KIND[] = {
        [CRX_RELOAD] = LOAD_FILE, [CRX_RESTART] = LOAD_RESTART, [CRX_TRY] = LOAD_TRY, [CRX_REVERT] = LOAD_REVERT,
    };
    reload_start(a, KIND[op], seconds, text, who);
}

static void trial_expired(app_t *a, uint64_t now)
{
    LOGW("reload: the configuration on trial was NOT CONFIRMED\n");
    a->trial_deadline = now + 5000;   /* again, if the file can't be used just now */
    reload_start(a, LOAD_REVERT, 0, NULL, "the trial timer");
}

/* The text on trial, for a start with it, and for a terminal that connects later. */
static bool trial_write(app_t *a, const char *text)
{
    unlink(a->trial_path);
    int fd = open(a->trial_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    struct stat st;   /* as the socket: its group may read it */
    if (stat(a->cfg.crx.socket, &st) == 0 && fchown(fd, (uid_t)-1, st.st_gid) == 0)
        fchmod(fd, 0640);
    size_t n = strlen(text);
    bool ok = write(fd, text, n) == (ssize_t)n;
    return close(fd) == 0 && ok;
}

static void trial_set(app_t *a, uint64_t until)
{
    a->trial_deadline = until;
    if (!until)
        unlink(a->trial_path);
    crx_trial(a->crx, until, a->trial_path);
}

static void load_cover(app_t *a)
{
    if (!a->cmd)
        return;
    size_t n = 0;
    int16_t *cover = NULL;
    if (a->cfg.dtmf.cover_message[0]) {
        playlist_t r = message_render(&a->cfg, a->vocab, a->cfg.dtmf.cover_message, false);
        cover = playlist_flatten(&r, &n);
    }
    command_session_set_cover(a->cmd, cover, n);
}

static void drop_old_vocabs(app_t *a)
{
    if (port_holds_audio(a->port))
        return;
    while (a->old_vocabs.n)
        vocab_cache_destroy(a->old_vocabs.v[--a->old_vocabs.n]);
}

static int schedule_by_name(const config_t *cfg, const char *name)
{
    for (int i = 0; i < cfg->nschedule; i++)
        if (strcmp(cfg->schedule[i].name, name) == 0)
            return i;
    return -1;
}

/* Takes over the new configuration. Settings come from it, and each window that stays open
 * sets its macro's again. The schedule then opens and closes the others as usual. */
static void reload_apply(app_t *a, reload_t *r, uint64_t now)
{
    /* What the open windows account for, on top of the file. Anything else is undone. */
    config_t *want = malloc(sizeof(*want));
    if (want) {
        *want = a->base;
        for (int i = 0; i < a->base.nschedule; i++)
            if (a->window_open[i] && a->base.schedule[i].macro >= 0)
                config_execute_macro(want, &a->base.macros[a->base.schedule[i].macro]);
    }
    bool undone = want && config_settings_differ(&a->cfg, want);
    free(want);
    int  old_auto_off = a->cfg.link.auto_off_min;

    /* A window that is gone, or its macro's link=, can't set the link back: that is done here. */
    bool open[CFG_MAX_SCHEDULE] = {0}, link_back = false;
    int  link_was[CFG_MAX_SCHEDULE];
    for (int i = 0; i < a->base.nschedule; i++) {
        const config_schedule_t *e = &a->base.schedule[i];
        if (!a->window_open[i])
            continue;
        int link = e->macro >= 0 ? a->base.macros[e->macro].link : -1;
        int j = schedule_by_name(&r->cfg, e->name);
        if (j >= 0) {
            open[j] = true;
            link_was[j] = link;
            int m = r->cfg.schedule[j].macro;
            link_back |= link >= 0 && (m < 0 || r->cfg.macros[m].link < 0);
        } else {
            LOGI("schedule: '%s' closed: it is not in the new configuration\n", e->name);
            link_back |= link >= 0;
        }
    }

    config_free(&a->cfg);
    a->cfg = r->cfg;
    a->base = a->cfg;
    memset(&r->cfg, 0, sizeof(r->cfg));

    drop_old_vocabs(a);
    if (a->old_vocabs.n < (int)(sizeof(a->old_vocabs.v) / sizeof(a->old_vocabs.v[0]))) {
        a->old_vocabs.v[a->old_vocabs.n++] = a->vocab;
        a->vocab = r->vocab;
        r->vocab = NULL;
        port_set_vocab(a->port, a->vocab);
    } else {
        LOGW("reload: site clips NOT READ AGAIN: a message still plays\n");
    }

    log_set_level(a->cfg.log.level);
    lpc_set_clock(a->cfg.audio.synth_clock);
    load_cover(a);
    if (a->cfg.link.auto_off_min != old_auto_off)
        link_auto_off_restart(a, now);
    if (link_back && a->cfg.link.enabled)
        set_link(a, a->base.link.start_mode, "by a reload: no longer set by its window");

    memcpy(a->window_open, open, sizeof(open));
    for (int i = 0; i < a->base.nschedule; i++) {
        const config_schedule_t *e = &a->base.schedule[i];
        if (!open[i] || e->macro < 0)
            continue;
        const config_macro_t *m = &a->base.macros[e->macro];
        LOGI("macro: '%s' set again, '%s' is open\n", m->name, e->name);
        config_execute_macro(&a->cfg, m);
        if (m->link >= 0 && (link_back || m->link != link_was[i]) && a->cfg.link.enabled)
            set_link(a, m->link, "by a reload");
    }
    if (undone)
        LOGI("reload: settings changed by commands are UNDONE\n");
    if (a->base.nschedule > 0)
        schedule_tick(a, now);
    else
        a->schedule_deadline = 0;
    update_link_tx(a);
}

static void reload_done(app_t *a, uint64_t now)
{
    reload_t *r = a->reload;
    a->reload = NULL;
    pthread_join(r->thread, NULL);
    for (int i = 0; i < r->nlog; i++) {
        if (r->log[i].level == LOG_LEVEL_ERROR && !r->ok)
            crx_say(a->crx, "@error %.*s", (int)strcspn(r->log[i].text, "\n"), r->log[i].text);
        if (r->log[i].level <= LOG_LEVEL_WARN)
            log_print(r->log[i].level, "%s", r->log[i].text);
    }
    if (!r->ok) {
        LOGE("reload: FAILED for %s, nothing changed\n", r->who);
        crx_say(a->crx, "@reload fail");
        reload_free(r);
        return;
    }

    char waits[512];
    int  nwaits = config_keep_startup(&r->cfg, &a->base, waits, sizeof(waits));
    bool trial = r->kind == LOAD_TRY;
    if (trial && !trial_write(a, r->text)) {
        LOGE("reload: can't write %s: %s\n", a->trial_path, strerror(errno));
        crx_say(a->crx, "@error can't write %s", a->trial_path);
        crx_say(a->crx, "@reload fail");
        reload_free(r);
        return;
    }

    /* A trial shows nothing if the settings on trial wait, and its end has to end them. */
    if (r->kind == LOAD_RESTART || (nwaits && r->kind != LOAD_FILE)) {
        LOGI("reload: RESTART for %s%s%s\n", r->who, nwaits ? ", to use " : "", waits);
        crx_say(a->crx, "@reload ok");
        if (trial)
            trial_set(a, now + (uint64_t)r->seconds * 1000);
        else if (a->trial_deadline)
            trial_set(a, 0);
        a->restart = true;
        a->restart_trial = trial;
        reload_free(r);
        return;
    }

    reload_apply(a, r, now);
    if (trial)
        LOGI("reload: ON TRIAL for %s, %d s to confirm%s%s\n", r->who, r->seconds,
             a->cfg.comment[0] ? ": " : "", a->cfg.comment);
    else
        LOGI("reload: DONE for %s%s%s\n", r->who, a->cfg.comment[0] ? ": " : "", a->cfg.comment);
    if (nwaits)
        LOGW("reload: after a RESTART only: %s\n", waits);
    if (trial || a->trial_deadline)
        trial_set(a, trial ? now + (uint64_t)r->seconds * 1000 : 0);
    crx_say(a->crx, "@reload ok%s%s", nwaits ? " " : "", waits);
    reload_free(r);
}

static void on_wake(app_t *a)
{
    uint64_t n;
    if (read(g_wake, &n, sizeof(n)) < 0) {}
    if (a->reload && __atomic_load_n(&a->reload->done, __ATOMIC_ACQUIRE))
        reload_done(a, monotonic_ms());
    if (g_reload) {
        g_reload = 0;
        reload_start(a, LOAD_FILE, 0, NULL, "a signal");
    }
}

/* ── timer aggregation ─────────────────────────────────────────────────── */

static void stats_tick(app_t *a, uint64_t now)
{
    stats_save_async(a->stats);
    a->stats_deadline = now + STATS_SAVE_INTERVAL_MS;
}

/* A time-out can close the local station's path to the link. */
static void port_tick(app_t *a, uint64_t now)
{
    port_check_timers(a->port, now);
    update_link_tx(a);
}

static void radio_tick(app_t *a, uint64_t now)
{
    a->radio_ops->tick(a->radio, now);
}

static void link_tick_timer(app_t *a, uint64_t now)
{
    link_tick(a->link, now);
}

static void link_auto_off(app_t *a, uint64_t now)
{
    (void)now;
    char why[64];
    snprintf(why, sizeof(why), "by auto-off, %d min%s", a->cfg.link.auto_off_min,
             a->cfg.link.auto_off_mode == LINK_AUTO_OFF_IDLE ? " with no traffic" : "");
    set_link(a, LINK_MODE_OFF, why);
    reply_with_message(a, config_link_mode_reply(&a->cfg.events, LINK_MODE_OFF));
}

/* Every timer: an absolute deadline in app_t (0 = off), fired in this order. The schedule
 * goes first, as everything after it reads the settings, and the port's timers ahead of
 * the radio's pacing tick that plays what they queue. */
static const struct {
    size_t offset;
    void (*fire)(app_t *a, uint64_t now);
} TIMERS[] = {
    {offsetof(app_t, schedule_deadline),       schedule_tick},
    {offsetof(app_t, stats_deadline),          stats_tick},
    {offsetof(app_t, port_deadline),           port_tick},
    {offsetof(app_t, radio_deadline),          radio_tick},
    {offsetof(app_t, regen_deadline),          regen_tick},
    {offsetof(app_t, link_deadline),           link_tick_timer},
    {offsetof(app_t, link_off_deadline),       link_auto_off},
    {offsetof(app_t, trial_deadline),          trial_expired},
};
#define NTIMERS (sizeof(TIMERS) / sizeof(TIMERS[0]))

static uint64_t *deadline(app_t *a, size_t i)
{
    return (uint64_t *)((char *)a + TIMERS[i].offset);
}

/* The modules keep their own deadlines; the table reads a copy of each. */
static void refresh_deadlines(app_t *a)
{
    a->port_deadline  = port_next_deadline_ms(a->port);
    a->radio_deadline = a->radio_ops->next_deadline(a->radio);
    a->link_deadline  = link_next_deadline(a->link);
}

static int next_timeout_ms(app_t *a, uint64_t now)
{
    refresh_deadlines(a);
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
    refresh_deadlines(a);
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
    const char *export_dir = NULL;
    bool check_only = false, ptt_off = false, rx_level = false, tx_level = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check") == 0) {
            check_only = true;
        } else if (strcmp(argv[i], "--ptt-off") == 0) {
            ptt_off = true;
        } else if (strcmp(argv[i], "--rx-level") == 0) {
            rx_level = true;
        } else if (strcmp(argv[i], "--tx-level") == 0) {
            tx_level = true;
        } else if (strcmp(argv[i], "--export-voice") == 0 && i + 1 < argc) {
            export_dir = argv[++i];
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("usrp-rc %s\n", USRP_RC_VERSION);
            return 0;
        } else if (argv[i][0] == '-') {
            LOGE("usage: usrp-rc [--check | --ptt-off | --rx-level | --tx-level | --export-voice DIR] [--version] [config-file]\n");
            return 2;
        } else {
            config_path = argv[i];
        }
    }

    /* rb-nano receive level: before the config, which may not be done yet. */
    if (rx_level)
        return radio_rbnano_rx_level() < 0 ? 1 : 0;

    /* Too large for the thread stack: config_t's schedule alone is tens of kB. */
    app_t *a = calloc(1, sizeof(*a));
    if (!a) {
        LOGE("usrp-rc: out of memory\n");
        return 1;
    }

    /* Carry on past a bad config far enough to check message content too, so
     * one run reports everything. Nothing below starts until all of it passes:
     * better off the air than on it with a setting quietly ignored. */
    if (ptt_off)
        log_fix_level(LOG_LEVEL_ERROR);
    a->config_path = config_path;

    /* A start with a configuration on trial: "until path", set only by our own restart. Any
     * other start, after a crash too, uses the file. */
    char trial_file[sizeof(a->trial_path)] = "";
    const char *env = getenv("USRP_RC_TRIAL");
    if (env && !check_only && !ptt_off && !export_dir && !tx_level) {
        unsigned long long until;
        if (sscanf(env, "%llu %127s", &until, trial_file) == 2)
            a->trial_deadline = until;
    }
    unsetenv("USRP_RC_TRIAL");
    int config_rc = config_load(&a->cfg, trial_file[0] ? trial_file : config_path);
    log_set_level(a->cfg.log.level);

    /* systemd's ExecStopPost, after any exit, a crash too: a radio interface that drives
     * a PTT line sets it off. The kernel does not when a process dies holding it. */
    if (ptt_off) {
        int rc = a->cfg.radio.interface == RADIO_RBNANO ? radio_rbnano_ptt_off() : 0;
        config_free(&a->cfg);
        free(a);
        return rc < 0 ? 1 : 0;
    }

    if (export_dir) {
        int rc = config_rc != 0 ? -1 : vocab_export(export_dir, a->cfg.audio.synth_clock);
        config_free(&a->cfg);
        free(a);
        return rc < 0 ? 1 : 0;
    }

    if (vocab_cache_create(&a->vocab, VOCAB_DIRS, 2) != 0) {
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

    /* rb-nano transmit level: the transmit settings of a config that passes. */
    if (tx_level) {
        if (a->cfg.radio.interface != RADIO_RBNANO) {
            LOGE("usrp-rc: --tx-level needs [radio] interface = rb-nano\n");
            return 1;
        }
        return radio_rbnano_tx_level(&a->cfg.rbnano) < 0 ? 1 : 0;
    }

    if (check_only) {
        printf("usrp-rc: %s OK (%d messages defined, %d in use)\n", config_path, defined, a->cfg.nmessages);
        return 0;
    }

    LOGI("usrp-rc: %d messages defined, %d in use\n", defined, a->cfg.nmessages);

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

    port_set_link_mode(a->port, a->cfg.link.enabled ? a->cfg.link.start_mode : LINK_MODE_OFF);
    link_auto_off_restart(a, monotonic_ms());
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
    load_cover(a);

    g_wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_wake < 0) {
        perror("eventfd");
        return 1;
    }

    struct sigaction sa = { .sa_handler = sig_handler };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT,  &sa, NULL);
    sigaction(SIGUSR1, &sa, NULL);   /* reload: systemctl reload */
    sigaction(SIGHUP,  &sa, NULL);   /* a stop like the others: PTT off on the way out */
    signal(SIGPIPE, SIG_IGN);

    lpc_set_clock(a->cfg.audio.synth_clock);   /* now, not in the first word */

    a->epfd = epoll_create1(0);
    if (a->epfd < 0) {
        perror("epoll_create1");
        return 1;
    }
    struct epoll_event wake = {.events = EPOLLIN, .data.fd = g_wake};
    epoll_ctl(a->epfd, EPOLL_CTL_ADD, g_wake, &wake);

    const radio_events_t rev = {
        .rx_key = radio_rx_key, .rx_frame = radio_rx_frame, .tx_tick = radio_tx_tick, .arg = a,
    };
    a->radio_ops = a->cfg.radio.interface == RADIO_RBNANO ? &radio_rbnano_ops : &radio_mmdvm_ops;
    if (a->radio_ops->create(&a->radio, &a->cfg, a->epfd, &rev) != 0)
        return 1;

    const link_events_t lev = {
        .rx_start = on_link_rx_start, .rx_end = on_link_rx_end, .rx_source = on_link_source,
        .traffic = on_link_traffic, .listening = link_listening, .wanted = link_wanted, .arg = a,
    };
    if (link_create(&a->link, &a->cfg, a->epfd, &lev) != 0)
        return 1;

    char radio_desc[256];
    a->radio_ops->describe(a->radio, radio_desc, sizeof(radio_desc));
    if (a->cfg.link.enabled)
        LOGI("usrp-rc: %s   link %s:%u <-> %s:%u (%s)%s%s\n", radio_desc,
             a->cfg.link.bind_address,   a->cfg.link.local_port,
             a->cfg.link.remote_host,    a->cfg.link.remote_port,
             a->cfg.link.codec == LINK_CODEC_OPUS ? "opus" : "pcm",
             a->cfg.link.name[0] ? ", registers as " : "", a->cfg.link.name);
    else
        LOGI("usrp-rc: %s   link disabled (standalone repeater)\n", radio_desc);

    char *full_path = realpath(config_path, NULL);
    int crx_rc = crx_create(&a->crx, &a->cfg, full_path ? full_path : config_path, a->epfd,
                            crx_run, on_crx_config, a);
    free(full_path);
    if (crx_rc != 0) {
        LOGE("usrp-rc: failed to init the control terminal\n");
        return 1;
    }
    /* Only a terminal starts a trial, so its text goes next to the socket. */
    snprintf(a->trial_path, sizeof(a->trial_path), "%.*s.trial", (int)sizeof(a->trial_path) - 8, a->cfg.crx.socket);
    if (a->trial_deadline) {
        LOGW("usrp-rc: this configuration is ON TRIAL, %d s to confirm\n",
             (int)((a->trial_deadline - monotonic_ms()) / 1000));
        snprintf(a->trial_path, sizeof(a->trial_path), "%s", trial_file);
        crx_trial(a->crx, a->trial_deadline, a->trial_path);
    } else if (a->crx) {
        unlink(a->trial_path);
    }

    /* Ahead of the startup message, so it already sees any open window. */
    if (a->base.nschedule > 0)
        schedule_tick(a, monotonic_ms());

    port_start(a->port, monotonic_ms());
    a->started = true;
    for (int i = 0; i < a->base.nschedule; i++)
        if (a->window_open[i])
            reply_with_message(a, a->base.schedule[i].announce);

    LOGI("usrp-rc %s: ready\n", USRP_RC_VERSION);

    struct epoll_event events[MAX_EVENTS];
    while (!g_stop && !a->restart) {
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
            int fd = events[i].data.fd;
            if (fd == g_wake) {
                on_wake(a);
                continue;
            }
            if (a->radio_ops->handle(a->radio, fd))
                continue;
            if (link_handle(a->link, fd))
                continue;
            if (a->crx)
                crx_handle(a->crx, fd);
        }
        check_all_timers(a, monotonic_ms());
        if (a->crx && crx_connected(a->crx))
            crx_update_status(a);
    }

    LOGI("usrp-rc: %s\n", a->restart ? "restarting" : "stopping");
    if (a->reload) {
        pthread_join(a->reload->thread, NULL);
        reload_free(a->reload);
    }
    crx_destroy(a->crx);
    regen_stop(a, "cut short");
    port_set_link_mode(a->port, LINK_MODE_OFF);   /* don't leave the peer keyed */
    update_link_tx(a);
    close(a->epfd);
    a->radio_ops->destroy(a->radio);
    link_destroy(a->link);
    ste_destroy(a->ste);
    command_session_destroy(a->cmd);
    stats_save(a->stats);
    stats_destroy(a->stats);
    port_destroy(a->port);
    free(a->echo);
    vocab_cache_destroy(a->vocab);
    while (a->old_vocabs.n)
        vocab_cache_destroy(a->old_vocabs.v[--a->old_vocabs.n]);
    config_free(&a->cfg);

    if (a->restart) {
        if (a->restart_trial) {
            char env_trial[sizeof(a->trial_path) + 32];
            snprintf(env_trial, sizeof(env_trial), "%llu %s", (unsigned long long)a->trial_deadline, a->trial_path);
            setenv("USRP_RC_TRIAL", env_trial, 1);
        }
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        if (g_stop) {   /* a stop came during the shutdown */
            LOGI("usrp-rc: stopping\n");
            return 0;
        }
        execvp(argv[0], argv);
        LOGE("usrp-rc: can't start again: %s\n", strerror(errno));
        return 1;   /* systemd starts it, with the file */
    }
    free(a);
    return 0;
}
