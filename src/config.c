#include "config.h"
#include "fm_dsp.h"
#include "log.h"
#include "util.h"
#include "usrp_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <strings.h>
#include <stddef.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include <arpa/inet.h>

void config_defaults(config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));

    strncpy(cfg->mmdvm.local_address, "127.0.0.1", sizeof(cfg->mmdvm.local_address) - 1);
    cfg->mmdvm.local_port = 4810;
    strncpy(cfg->mmdvm.rpt_address, "127.0.0.1", sizeof(cfg->mmdvm.rpt_address) - 1);
    cfg->mmdvm.rpt_port = 3810;

    cfg->radio.interface = RADIO_MMDVM;
    cfg->rbnano.rx_audio         = -1;
    cfg->rbnano.rx_access        = RX_ACCESS_COS;
    cfg->rbnano.rx_carrier       = -1;   /* cos when used: -1 shows it was not set */
    cfg->rbnano.rx_tone          = -1;
    cfg->rbnano.rx_noise_open    = 5.0;
    cfg->rbnano.rx_noise_close   = -3.0;
    cfg->rbnano.rx_noise_strong  = 3.0;
    cfg->rbnano.rx_noise_tail_ms = 250;
    cfg->rbnano.rx_tone_tail_ms  = 200;
    cfg->rbnano.rx_gain          = 1.0;
    cfg->rbnano.rx_boost_db      = 0.0;
    cfg->rbnano.tx_tone          = TX_TONE_NONE;
    cfg->rbnano.tx_tone_level    = 0.1;
    cfg->rbnano.tx_ste           = TX_STE_NONE;
    cfg->rbnano.tx_chicken_ms    = 200;
    cfg->rbnano.tx_audio         = -1;
    cfg->rbnano.tx_level_db      = 0.0;
    cfg->rbnano.tx_limit         = NAN;   /* not set: the most */

    cfg->link.enabled       = true;
    cfg->link.remote_port  = 34001;
    cfg->link.local_port   = 34002;
    strncpy(cfg->link.bind_address, "0.0.0.0", sizeof(cfg->link.bind_address) - 1);
    cfg->link.codec         = LINK_CODEC_PCM;
    cfg->link.opus_bitrate  = 8000;
    cfg->link.opus_frame_ms = 60;
    cfg->link.start_mode    = LINK_MODE_TX;
    cfg->link.send_gain     = 1.0;
    cfg->link.jitter_prefill_ms = 40;
    cfg->link.receive_gain  = 1.0;

    cfg->audio.controller_gain      = 1.0;
    cfg->audio.morse_wpm            = 20;
    cfg->audio.morse_pitch          = 700;
    cfg->audio.morse_level          = 0.9;
    cfg->audio.impolite_morse_level = 0.3;
    cfg->audio.voice_level          = 0.9;
    cfg->audio.tone_level           = 0.5;
    cfg->audio.voice_gap_ms         = 150;
    cfg->audio.ste_delay_ms         = 0;
    cfg->audio.lead_trim_ms         = 0;
    cfg->audio.keyup_delay_ms       = 0;
    cfg->audio.message_gap_ms       = 0;

    cfg->timers.hang        = 2.5;
    cfg->timers.ct_delay    = 0.5;
    cfg->timers.kerchunk    = 0.5;
    cfg->timers.timeout     = 180.0;
    cfg->timers.link_timeout = 180.0;
    cfg->timers.timeout_warning = 20.0;
    cfg->timers.id_interval = 600.0;
    cfg->timers.id_anxious  = 60.0;
    cfg->timers.tail_every  = 0;
    cfg->timers.tail_min_interval = 0.0;

    /* Off unless asked for: it mutes repeat audio and drops the link, which an
     * existing site shouldn't start doing just by upgrading. */
    cfg->dtmf.enabled       = false;
    cfg->dtmf.user_commands = true;
    cfg->dtmf.star_unmute   = false;
    cfg->dtmf.min_tone_ms   = 40;
    cfg->dtmf.max_tone_ms   = 3000;
    cfg->dtmf.interdigit_ms = 2000;
    cfg->dtmf.end_of_tx_ms  = 4000;
    cfg->dtmf.mute_hang_ms  = 1500;
    /* Catalog tones (tones.conf), which always exist: one cycle each, played again and
     * again. */
    snprintf(cfg->dtmf.cover_message, sizeof(cfg->dtmf.cover_message), "dtmf_cover");
    snprintf(cfg->events.timeout_warning_message, sizeof(cfg->events.timeout_warning_message),
             "timeout_beeps");
    cfg->dtmf.regen_tone_ms = 100;
    cfg->dtmf.regen_gap_ms  = 100;
    cfg->dtmf.regen_lead_ms = 200;
    cfg->dtmf.regen_level   = 0.5;
    /* ACC's own defaults where they exist: pad test 5, time is demo prefix 3 + 9,
     * link is prefix 7 + 2 (receive/transmit) or 3 (off). */
    strncpy(cfg->dtmf.pad_test_prefix, "5", sizeof(cfg->dtmf.pad_test_prefix) - 1);
    strncpy(cfg->dtmf.time_code, "39", sizeof(cfg->dtmf.time_code) - 1);
    strncpy(cfg->dtmf.stats_code, "38", sizeof(cfg->dtmf.stats_code) - 1);
    strncpy(cfg->dtmf.echo_code, "30", sizeof(cfg->dtmf.echo_code) - 1);
    strncpy(cfg->dtmf.regen_code, "31", sizeof(cfg->dtmf.regen_code) - 1);
    strncpy(cfg->dtmf.link_on_code, "72", sizeof(cfg->dtmf.link_on_code) - 1);
    strncpy(cfg->dtmf.link_off_code, "73", sizeof(cfg->dtmf.link_off_code) - 1);
    strncpy(cfg->dtmf.link_rx_code, "71", sizeof(cfg->dtmf.link_rx_code) - 1);
    strncpy(cfg->dtmf.link_status_code, "70", sizeof(cfg->dtmf.link_status_code) - 1);
    strncpy(cfg->dtmf.read_prefix, "4", sizeof(cfg->dtmf.read_prefix) - 1);
    /* ACC's factory prefix: known, so a new repeater works at once; the owner changes it. */
    strncpy(cfg->dtmf.control_op_prefix, "123", sizeof(cfg->dtmf.control_op_prefix) - 1);
    strncpy(cfg->external.dir, "/run/usrp-rc/ext", sizeof(cfg->external.dir) - 1);

    strncpy(cfg->events.time_message, "time_readback", sizeof(cfg->events.time_message) - 1);
    strncpy(cfg->events.stats_message, "stats_readback", sizeof(cfg->events.stats_message) - 1);
    strncpy(cfg->events.echo_message, "echo_reply", sizeof(cfg->events.echo_message) - 1);
    strncpy(cfg->events.echo_cancel_message, "echo_cancel_reply", sizeof(cfg->events.echo_cancel_message) - 1);
    strncpy(cfg->stats.file, "/var/local/usrp-rc/stats", sizeof(cfg->stats.file) - 1);
    strncpy(cfg->state.file, "/var/local/usrp-rc/state", sizeof(cfg->state.file) - 1);
    strncpy(cfg->crx.socket, "/run/usrp-rc/crx.sock", sizeof(cfg->crx.socket) - 1);
    strncpy(cfg->events.link_on_message, "link_on_reply", sizeof(cfg->events.link_on_message) - 1);
    strncpy(cfg->events.link_off_message, "link_off_reply", sizeof(cfg->events.link_off_message) - 1);
    strncpy(cfg->events.link_rx_message, "link_rx_reply", sizeof(cfg->events.link_rx_message) - 1);
    strncpy(cfg->events.link_none_message, "link_none_reply", sizeof(cfg->events.link_none_message) - 1);
    strncpy(cfg->events.repeater_up_message, "repeater_up_reply", sizeof(cfg->events.repeater_up_message) - 1);
    strncpy(cfg->events.user_commands_on_message, "user_commands_on_reply", sizeof(cfg->events.user_commands_on_message) - 1);
    strncpy(cfg->events.user_commands_off_message, "user_commands_off_reply", sizeof(cfg->events.user_commands_off_message) - 1);
    strncpy(cfg->events.repeater_down_message, "repeater_down_reply", sizeof(cfg->events.repeater_down_message) - 1);


    strncpy(cfg->log.level, "info", sizeof(cfg->log.level) - 1);
}

/* ── field table ────────────────────────────────────────────────────────
 * Every scalar setting, in one place: where it lives in the file, where it
 * lands in config_t, and what's legal. Reading, type/range checking, and
 * unknown-key detection are all driven from this, so adding a setting here
 * is all it takes for it to be parsed and validated. */

typedef enum {
    FT_STR,
    FT_INT,
    FT_DOUBLE,
    FT_BOOL,
    FT_PORT,
    FT_ENUM,      /* index into choices[] stored as the enum */
    FT_NAME_LIST, /* comma-separated message names; count stored at count_offset */
} field_type_t;

typedef struct {
    const char        *section;   /* "" = top of the file, before any [section] */
    const char        *key;
    field_type_t       type;
    size_t             offset;
    size_t             size;
    double             min, max;  /* FT_INT / FT_DOUBLE only */
    const char *const *choices;   /* FT_ENUM, or restricts an FT_STR; NULL-terminated */
    size_t             count_offset;
} field_t;

static const char *const CODEC_CHOICES[]  = {"pcm", "opus", NULL};       /* link_codec_t order */
static const char *const AUTO_OFF_CHOICES[] = {"idle", "absolute", NULL};  /* link_auto_off_mode_t order */
static const char *const LINK_MODE_CHOICES[] = {"off", "rx", "tx", NULL};  /* link_mode_t order */
static const char *const LEVEL_CHOICES[]  = {"error", "warn", "info", "debug", NULL};
static const char *const INTERFACE_CHOICES[] = {"mmdvm", "rb-nano", NULL};
static const char *const AUDIO_CHOICES[]     = {"flat", "processed", NULL};
static const char *const RX_CARRIER_CHOICES[] = {"cos", "noise", NULL};
static const char *const RX_ACCESS_CHOICES[] = {"cos", "ctcss", "or", "and", NULL};
static const char *const RX_TONE_CHOICES[]   = {"input", "decode", NULL};
static const char *const TX_TONE_CHOICES[]   = {"none", "main", "aux", NULL};
static const char *const TX_STE_CHOICES[]    = {"none", "chicken", "reverse", "reverse_180", NULL};

#define MEMBER_SIZE(type, m) sizeof(((type *)0)->m)
#define FIELD(sec, k, ft, m, lo, hi) \
    {sec, k, ft, offsetof(config_t, m), MEMBER_SIZE(config_t, m), lo, hi, NULL, 0}
#define STR(sec, k, m)      FIELD(sec, k, FT_STR, m, 0, 0)
#define PORT(sec, k, m)     FIELD(sec, k, FT_PORT, m, 0, 0)
#define BOOL(sec, k, m)     FIELD(sec, k, FT_BOOL, m, 0, 0)
#define INT(sec, k, m, lo, hi)  FIELD(sec, k, FT_INT, m, lo, hi)
#define DBL(sec, k, m, lo, hi)  FIELD(sec, k, FT_DOUBLE, m, lo, hi)
#define CHOICE(sec, k, ft, m, c) \
    {sec, k, ft, offsetof(config_t, m), MEMBER_SIZE(config_t, m), 0, 0, c, 0}
#define NAMES(k, m, cnt) \
    {"events", k, FT_NAME_LIST, offsetof(config_t, m), MEMBER_SIZE(config_t, m), 0, 0, NULL, \
     offsetof(config_t, cnt)}

static const field_t FIELDS[] = {
    STR("",       "callsign",    callsign),
    CHOICE("log", "level",       FT_STR,  log.level,   LEVEL_CHOICES),

    CHOICE("radio", "interface", FT_ENUM, radio.interface, INTERFACE_CHOICES),

    CHOICE("rb-nano", "rx_audio",   FT_ENUM, rbnano.rx_audio,   AUDIO_CHOICES),
    CHOICE("rb-nano", "rx_access",  FT_ENUM, rbnano.rx_access,  RX_ACCESS_CHOICES),
    CHOICE("rb-nano", "rx_carrier", FT_ENUM, rbnano.rx_carrier, RX_CARRIER_CHOICES),
    CHOICE("rb-nano", "rx_tone",    FT_ENUM, rbnano.rx_tone,    RX_TONE_CHOICES),
    DBL("rb-nano", "rx_tone_hz",       rbnano.rx_tone_hz, 0, 300),
    DBL("rb-nano", "rx_noise_ref",     rbnano.rx_noise_ref, -120, 0),
    DBL("rb-nano", "rx_noise_open",    rbnano.rx_noise_open, 0, 60),
    DBL("rb-nano", "rx_noise_close",   rbnano.rx_noise_close, -60, 0),
    DBL("rb-nano", "rx_noise_strong",  rbnano.rx_noise_strong, 0, 60),
    INT("rb-nano", "rx_noise_tail_ms", rbnano.rx_noise_tail_ms, 0, 2000),
    INT("rb-nano", "rx_tone_tail_ms",  rbnano.rx_tone_tail_ms, 0, 2000),
    DBL("rb-nano", "rx_boost_db",      rbnano.rx_boost_db, 0, 6),
    DBL("rb-nano", "rx_gain",          rbnano.rx_gain, 0, 10),
    CHOICE("rb-nano", "tx_tone",    FT_ENUM, rbnano.tx_tone,    TX_TONE_CHOICES),
    DBL("rb-nano", "tx_tone_hz",       rbnano.tx_tone_hz, 0, 300),
    DBL("rb-nano", "tx_tone_level",    rbnano.tx_tone_level, 0.03, 0.3),
    CHOICE("rb-nano", "tx_ste",     FT_ENUM, rbnano.tx_ste,     TX_STE_CHOICES),
    INT("rb-nano", "tx_chicken_ms",    rbnano.tx_chicken_ms, 20, 1000),
    CHOICE("rb-nano", "tx_audio",   FT_ENUM, rbnano.tx_audio,   AUDIO_CHOICES),
    DBL("rb-nano", "tx_limit",         rbnano.tx_limit, -30, 0),
    DBL("rb-nano", "tx_level_db",      rbnano.tx_level_db, -30, 0),

    STR("mmdvm",  "local_address", mmdvm.local_address),
    PORT("mmdvm", "local_port",    mmdvm.local_port),
    STR("mmdvm",  "rpt_address",   mmdvm.rpt_address),
    PORT("mmdvm", "rpt_port",      mmdvm.rpt_port),

    BOOL("link", "enabled",       link.enabled),
    STR("link",  "remote_host",   link.remote_host),
    PORT("link", "remote_port",   link.remote_port),
    PORT("link", "local_port",    link.local_port),
    STR("link",  "bind_address",  link.bind_address),
    CHOICE("link", "codec", FT_ENUM, link.codec, CODEC_CHOICES),
    INT("link",  "opus_bitrate",  link.opus_bitrate, 4000, 64000),
    INT("link",  "opus_frame_ms", link.opus_frame_ms, 20, 60),
    CHOICE("link", "start_mode", FT_ENUM, link.start_mode, LINK_MODE_CHOICES),
    INT("link",  "auto_off_min",  link.auto_off_min, 0, 10080),
    CHOICE("link", "auto_off_mode", FT_ENUM, link.auto_off_mode, AUTO_OFF_CHOICES),
    DBL("link",  "send_gain",     link.send_gain, 0, 10),
    INT("link",  "jitter_prefill_ms", link.jitter_prefill_ms, 0, 300),
    DBL("link",  "receive_gain",  link.receive_gain, 0, 10),

    /* Generous on purpose: these catch typos and nonsense, not unusual sites.
     * Tone and sample scaling clamp to full scale, so >1.0 is legal but clips. */
    DBL("audio",  "controller_gain",      audio.controller_gain, 0, 10),
    INT("audio",  "morse_wpm",            audio.morse_wpm, 5, 60),
    INT("audio",  "morse_pitch",          audio.morse_pitch, 100, 3400),
    DBL("audio",  "morse_level",          audio.morse_level, 0, 2),
    DBL("audio",  "impolite_morse_level", audio.impolite_morse_level, 0, 2),
    DBL("audio",  "voice_level",          audio.voice_level, 0, 2),
    DBL("audio",  "tone_level",           audio.tone_level, 0, 2),
    INT("audio",  "voice_gap_ms",         audio.voice_gap_ms, 0, 10000),
    INT("audio",  "ste_delay_ms",         audio.ste_delay_ms, 0, 2000),
    INT("audio",  "lead_trim_ms",         audio.lead_trim_ms, 0, 2000),
    INT("audio",  "keyup_delay_ms",       audio.keyup_delay_ms, 0, 10000),
    INT("audio",  "message_gap_ms",       audio.message_gap_ms, 0, 10000),

    DBL("timers", "hang",        timers.hang, 0, 600),
    DBL("timers", "ct_delay",    timers.ct_delay, 0, 60),
    DBL("timers", "kerchunk",    timers.kerchunk, 0, 60),
    DBL("timers", "timeout",     timers.timeout, 0, 3600),   /* 0 = off */
    DBL("timers", "link_timeout", timers.link_timeout, 0, 3600),
    DBL("timers", "timeout_warning", timers.timeout_warning, 0, 3600),   /* 0 = off */
    DBL("timers", "id_interval", timers.id_interval, 1, 86400),
    DBL("timers", "id_anxious",  timers.id_anxious, 0, 3600),
    INT("timers", "tail_every",  timers.tail_every, 0, 1000),
    DBL("timers", "tail_min_interval", timers.tail_min_interval, 0, 86400),

    BOOL("dtmf", "enabled",       dtmf.enabled),
    BOOL("dtmf", "user_commands", dtmf.user_commands),
    BOOL("dtmf", "star_unmute",   dtmf.star_unmute),
    INT("dtmf",  "min_tone_ms",   dtmf.min_tone_ms, 30, 1000),
    INT("dtmf",  "max_tone_ms",   dtmf.max_tone_ms, 100, 60000),
    INT("dtmf",  "interdigit_ms", dtmf.interdigit_ms, 100, 60000),
    INT("dtmf",  "end_of_tx_ms",  dtmf.end_of_tx_ms, 100, 600000),
    INT("dtmf",  "mute_hang_ms",  dtmf.mute_hang_ms, 0, 60000),
    STR("dtmf",  "cover_message", dtmf.cover_message),
    STR("dtmf",  "pad_test_prefix", dtmf.pad_test_prefix),
    STR("dtmf",  "time_code",     dtmf.time_code),
    STR("dtmf",  "stats_code",    dtmf.stats_code),
    STR("dtmf",  "echo_code",     dtmf.echo_code),
    STR("dtmf",  "link_on_code",  dtmf.link_on_code),
    STR("dtmf",  "link_off_code", dtmf.link_off_code),
    STR("dtmf",  "link_rx_code",  dtmf.link_rx_code),
    STR("dtmf",  "link_status_code", dtmf.link_status_code),
    STR("dtmf",  "control_op_prefix", dtmf.control_op_prefix),
    STR("dtmf",  "regen_code",    dtmf.regen_code),
    STR("dtmf",  "read_prefix",   dtmf.read_prefix),
    INT("dtmf",  "regen_tone_ms", dtmf.regen_tone_ms, 40, 1000),
    INT("dtmf",  "regen_gap_ms",  dtmf.regen_gap_ms, 40, 1000),
    INT("dtmf",  "regen_lead_ms", dtmf.regen_lead_ms, 0, 2000),
    DBL("dtmf",  "regen_level",   dtmf.regen_level, 0, 1),

    STR("stats", "file", stats.file),
    STR("state", "file", state.file),
    STR("crx",   "socket", crx.socket),

    STR("events", "startup_message",        events.startup_message),
    NAMES("initial_ids",   events.initial_ids,   events.n_initial_ids),
    NAMES("mandatory_ids", events.mandatory_ids, events.n_mandatory_ids),
    NAMES("anxious_ids",   events.anxious_ids,   events.n_anxious_ids),
    NAMES("kerchunk_ids",  events.kerchunk_ids,  events.n_kerchunk_ids),
    STR("events", "impolite_id",            events.impolite_id),
    STR("events", "ct_link_on_message",             events.ct_link_on_message),
    STR("events", "ct_link_message",        events.ct_link_message),
    STR("events", "ct_link_off_message",    events.ct_link_off_message),
    STR("events", "ct_link_rx_message",     events.ct_link_rx_message),
    NAMES("tail_messages", events.tail_messages, events.n_tail_messages),
    NAMES("kerchunk_messages", events.kerchunk_messages, events.n_kerchunk_messages),
    STR("events", "time_message",           events.time_message),
    STR("events", "stats_message",          events.stats_message),
    STR("events", "echo_message",           events.echo_message),
    STR("events", "echo_cancel_message",    events.echo_cancel_message),
    STR("events", "link_on_message",        events.link_on_message),
    STR("events", "link_off_message",       events.link_off_message),
    STR("events", "link_rx_message",        events.link_rx_message),
    STR("events", "link_none_message",      events.link_none_message),
    STR("events", "repeater_up_message",    events.repeater_up_message),
    STR("events", "user_commands_on_message",  events.user_commands_on_message),
    STR("events", "user_commands_off_message", events.user_commands_off_message),
    STR("events", "repeater_down_message",  events.repeater_down_message),
    STR("events", "timeout_message",        events.timeout_message),
    STR("events", "timeout_cancel_message", events.timeout_cancel_message),
    STR("events", "timeout_warning_message", events.timeout_warning_message),
};
#define NFIELDS (sizeof(FIELDS) / sizeof(FIELDS[0]))

#define MESSAGES_SECTION "messages"
#define MACROS_SECTION "macros"
#define SCHEDULE_SECTION "schedule"
#define EXTERNAL_SECTION "external"

static const char *const SECTIONS[] = {
    "log", "radio", "mmdvm", "rb-nano", "link", "audio", "timers", "dtmf", "stats", "state", "crx", "events", MESSAGES_SECTION,
    MACROS_SECTION, SCHEDULE_SECTION,
    EXTERNAL_SECTION, NULL,
};

static const char *const ELEM_TYPES[] = {"cw", "voice", "tone", "dtmf", NULL};

/* Searched in order, like the vocab directories: a working-directory copy
 * for running from a source tree, then the installed one. */
static const char *const TONE_CATALOGS[] = {
    "tones.conf", "/usr/local/share/usrp-rc/tones.conf",
};

/* ── error reporting ────────────────────────────────────────────────────── */

/* Problems are counted rather than returned so that one pass reports all of
 * them -- fixing a config shouldn't take one restart per typo. */
static int         s_errors;
static int         s_line;   /* line the current error refers to; 0 = none */
static const char *s_file;   /* set while reading the tone catalog, so errors say which file */

__attribute__((format(printf, 1, 2)))
static void cfg_err(const char *fmt, ...)
{
    LOGE("config: ");
    if (s_file)
        LOGE("%s ", s_file);
    if (s_line)
        LOGE("line %d: ", s_line);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    s_errors++;
}

static size_t edit_distance(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    size_t row[65];
    if (la > 64 || lb > 64)
        return (size_t)-1;
    for (size_t j = 0; j <= lb; j++)
        row[j] = j;
    for (size_t i = 1; i <= la; i++) {
        size_t diag = row[0];
        row[0] = i;
        for (size_t j = 1; j <= lb; j++) {
            size_t up = row[j];
            size_t sub = diag + (tolower((unsigned char)a[i - 1]) != tolower((unsigned char)b[j - 1]));
            size_t best = sub;
            if (up + 1 < best)         best = up + 1;
            if (row[j - 1] + 1 < best) best = row[j - 1] + 1;
            row[j] = best;
            diag = up;
        }
    }
    return row[lb];
}

static bool looks_like(const char *typed, const char *known)
{
    size_t d = edit_distance(typed, known);
    size_t len = strlen(known);
    return d <= 2 && d < len && d < strlen(typed);
}

/* Is typed a better match for known than the current best? */
static bool closer(const char *typed, const char *known, const char *best)
{
    return looks_like(typed, known) && (!best || edit_distance(typed, known) < edit_distance(typed, best));
}

static const char *closest_of(const char *typed, const char *const *known)
{
    const char *best = NULL;
    for (int i = 0; known[i]; i++)
        if (closer(typed, known[i], best))
            best = known[i];
    return best;
}

static void make_path(char *buf, size_t bufsz, const char *section, const char *key)
{
    if (section[0])
        snprintf(buf, bufsz, "%s.%s", section, key);
    else
        snprintf(buf, bufsz, "%s", key);
}

/* Settings that are gone, and what to do instead. A key that ends in '*' matches
 * every key it starts. */
static const struct { const char *section, *key, *why; } RETIRED[] = {
    {"events", "ct_message",       "renamed to events.ct_link_on_message (see UPGRADE.md)"},
    {"events", "tail_message",     "renamed to events.tail_messages, a comma-separated list"},
    {"events", "anxious_id",       "renamed to events.anxious_ids, a comma-separated list"},
    {"link",   "start_on",         "renamed to link.start_mode: tx (was true), rx or off (was false)"},
    {"audio",  "master_gain",      "renamed to audio.controller_gain (see UPGRADE.md)"},
    {"audio",  "pre_message_ms",   "renamed to audio.keyup_delay_ms (see UPGRADE.md)"},
    {"audio",  "post_message_ms",  "renamed to audio.message_gap_ms, which is also the gap between messages (see UPGRADE.md)"},
    {"dtmf",   "beep_*",           "replaced by dtmf.cover_message, a message (see UPGRADE.md)"},
    {"dtmf",   "cover_tone_*",     "replaced by dtmf.cover_message, a message (see UPGRADE.md)"},
    {"dtmf",   "local_cover_tone", "replaced by dtmf.cover_message, a message (see UPGRADE.md)"},
    {"dtmf",   "link_cover_tone",  "removed, the link gets silence during the mute; delete this line (see UPGRADE.md)"},
    {"audio",  "voice_filter",     "removed, delete this line (see UPGRADE.md)"},
    {"",       "access_mode",      "removed, delete this line (see UPGRADE.md)"},
    {"timers", "tail_after_hang",  "replaced by timers.tail_min_interval, which limits how often a tail message plays"},
};

/* What replaced a retired setting, or NULL. A NULL section matches any section. */
static const char *retired_setting(const char *section, const char *key)
{
    for (size_t i = 0; i < sizeof(RETIRED) / sizeof(RETIRED[0]); i++) {
        const char *k = RETIRED[i].key;
        size_t n = strlen(k);
        bool hit = k[n - 1] == '*' ? strncmp(key, k, n - 1) == 0 : strcmp(key, k) == 0;
        if (hit && (!section || strcmp(section, RETIRED[i].section) == 0))
            return RETIRED[i].why;
    }
    return NULL;
}

/* Report a key the table doesn't know. A key that exists verbatim in another
 * section beats a spelling match -- it's almost certainly just misplaced. */
static void err_unknown_setting(const char *section, const char *key)
{
    char have[96];
    make_path(have, sizeof(have), section, key);

    const char *why = retired_setting(section, key);
    if (why) {
        cfg_err("%s: %s\n", have, why);
        return;
    }

    const field_t *hint = NULL;
    for (size_t i = 0; i < NFIELDS && !hint; i++)
        if (strcmp(FIELDS[i].key, key) == 0)
            hint = &FIELDS[i];
    if (!hint) {
        for (size_t i = 0; i < NFIELDS; i++)
            if (strcmp(FIELDS[i].section, section) == 0 && closer(key, FIELDS[i].key, hint ? hint->key : NULL))
                hint = &FIELDS[i];
    }

    if (hint) {
        char want[96];
        make_path(want, sizeof(want), hint->section, hint->key);
        cfg_err("%s: unknown setting (did you mean %s?)\n", have, want);
    } else {
        cfg_err("%s: unknown setting\n", have);
    }
}

/* ── reading the file ───────────────────────────────────────────────────── */

/* The whole file is read into entries first, then interpreted, so the order
 * of sections doesn't matter and references can be checked against anything
 * in the file. */
typedef struct {
    int   line;
    char  section[16];
    char *key;
    char *value;
} entry_t;

typedef struct {
    entry_t *v;
    int      n;
    int      cap;
} entries_t;

static void entries_free(entries_t *es)
{
    for (int i = 0; i < es->n; i++) {
        free(es->v[i].key);
        free(es->v[i].value);
    }
    free(es->v);
    memset(es, 0, sizeof(*es));
}

static const entry_t *entry_find(const entries_t *es, const char *section, const char *key)
{
    for (int i = 0; i < es->n; i++)
        if (strcmp(es->v[i].section, section) == 0 && strcmp(es->v[i].key, key) == 0)
            return &es->v[i];
    return NULL;
}

/* Trim in place; returns the start of the trimmed text. */
static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

/* '#' starts a comment at the start of a line or after whitespace. It isn't a
 * Morse character or part of any name, so this can't eat real content. */
static void strip_comment(char *s)
{
    for (char *p = s; *p; p++) {
        if (*p == '#' && (p == s || isspace((unsigned char)p[-1]))) {
            *p = '\0';
            return;
        }
    }
}

static void read_section_header(char *line, char *section, size_t sectionsz, bool *skipping)
{
    size_t len = strlen(line);
    if (line[len - 1] != ']') {
        cfg_err("expected [section]: %s\n", line);
        *skipping = true;
        return;
    }
    line[len - 1] = '\0';
    char *name = trim(line + 1);

    for (int i = 0; SECTIONS[i]; i++) {
        if (strcmp(SECTIONS[i], name) == 0) {
            snprintf(section, sectionsz, "%s", name);
            *skipping = false;
            return;
        }
    }

    /* Don't also report every key under it. */
    *skipping = true;
    const char *hint = closest_of(name, SECTIONS);
    if (hint)
        cfg_err("[%s]: unknown section (did you mean [%s]?)\n", name, hint);
    else
        cfg_err("[%s]: unknown section\n", name);
}

static int read_entries(const char *path, entries_t *es)
{
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;

    char   *buf = NULL;
    size_t  bufsz = 0;
    int     lineno = 0;
    char    section[16] = "";
    bool    skipping = false;

    while (getline(&buf, &bufsz, fp) != -1) {
        s_line = ++lineno;
        strip_comment(buf);
        char *line = trim(buf);
        if (!line[0])
            continue;

        if (line[0] == '[') {
            read_section_header(line, section, sizeof(section), &skipping);
            continue;
        }
        if (skipping)
            continue;

        char *eq = strchr(line, '=');
        if (!eq) {
            cfg_err("expected key = value: %s\n", line);
            continue;
        }
        *eq = '\0';
        char *key = trim(line);
        char *value = trim(eq + 1);

        if (!key[0] || strcspn(key, " \t") != strlen(key)) {
            cfg_err("'%s' is not a valid setting name\n", key);
            continue;
        }
        size_t vlen = strlen(value);
        if (vlen >= 2 && value[0] == '"' && value[vlen - 1] == '"') {
            cfg_err("%s: values don't take quotes\n", key);
            continue;
        }
        const entry_t *dup = entry_find(es, section, key);
        if (dup) {
            cfg_err("%s: already set on line %d\n", key, dup->line);
            continue;
        }

        if (es->n >= es->cap) {
            es->cap = es->cap ? es->cap * 2 : 128;
            es->v = xrealloc(es->v, (size_t)es->cap * sizeof(entry_t));
        }
        entry_t *e = &es->v[es->n++];
        e->line = lineno;
        snprintf(e->section, sizeof(e->section), "%s", section);
        e->key = strdup(key);
        e->value = strdup(value);
    }

    free(buf);
    fclose(fp);
    s_line = 0;
    return 0;
}

/* ── field reading ──────────────────────────────────────────────────────── */

static void err_choices(const char *path, const char *got, const char *const *choices)
{
    char list[96] = "";
    size_t used = 0;
    for (int i = 0; choices[i]; i++)
        used += (size_t)snprintf(list + used, sizeof(list) - used, "%s%s", i ? ", " : "", choices[i]);
    cfg_err("%s: '%s' is not valid (expected one of: %s)\n", path, got, list);
}

static int choice_index(const char *const *choices, const char *s)
{
    for (int i = 0; choices[i]; i++)
        if (strcasecmp(choices[i], s) == 0)
            return i;
    return -1;
}

static bool parse_int(const char *s, long long *out)
{
    char *end;
    errno = 0;
    *out = strtoll(s, &end, 10);
    return s[0] && !*end && errno == 0;
}

static bool parse_double(const char *s, double *out)
{
    char *end;
    *out = strtod(s, &end);
    return s[0] && !*end;
}

static void read_name_list(const char *value, const char *path, const field_t *f, config_t *cfg)
{
    char (*dst)[CFG_NAME_STR] = (char (*)[CFG_NAME_STR])((char *)cfg + f->offset);
    int max = (int)(f->size / CFG_NAME_STR);
    char *copy = strdup(value);
    char *save = NULL;
    int count = 0, seen = 0;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        tok += strspn(tok, " \t");
        size_t len = strcspn(tok, " \t");
        if (tok[len + strspn(tok + len, " \t")]) {
            cfg_err("%s: '%s' needs commas between names\n", path, tok);
            continue;
        }
        tok[len] = '\0';
        if (!len)
            continue;
        seen++;
        if (strlen(tok) >= CFG_NAME_STR)
            cfg_err("%s: '%s' is too long (max %d characters)\n", path, tok, CFG_NAME_STR - 1);
        else if (count < max)
            strcpy(dst[count++], tok);
    }
    if (seen > max)
        cfg_err("%s: has %d entries (max %d)\n", path, seen, max);
    *(int *)((char *)cfg + f->count_offset) = count;
    free(copy);
}

static void read_field(const char *value, const char *path, const field_t *f, config_t *cfg)
{
    void *dst = (char *)cfg + f->offset;

    switch (f->type) {
    case FT_STR:
    case FT_ENUM: {
        int idx = f->choices ? choice_index(f->choices, value) : 0;
        if (idx < 0) {
            err_choices(path, value, f->choices);
        } else if (f->type == FT_ENUM) {
            memcpy(dst, &idx, sizeof(idx));
        } else if (strlen(value) >= f->size) {
            cfg_err("%s: is too long (max %zu characters)\n", path, f->size - 1);
        } else {
            strcpy((char *)dst, value);
        }
        return;
    }
    case FT_INT: {
        long long v;
        if (!parse_int(value, &v))
            cfg_err("%s: '%s' must be a whole number\n", path, value);
        else if ((double)v < f->min || (double)v > f->max)
            cfg_err("%s: %lld is out of range (%g to %g)\n", path, v, f->min, f->max);
        else
            *(int *)dst = (int)v;
        return;
    }
    case FT_PORT: {
        long long v;
        if (!parse_int(value, &v))
            cfg_err("%s: '%s' must be a whole number\n", path, value);
        else if (v < 1 || v > 65535)
            cfg_err("%s: %lld is not a valid port (1 to 65535)\n", path, v);
        else
            *(uint16_t *)dst = (uint16_t)v;
        return;
    }
    case FT_DOUBLE: {
        double v;
        if (!parse_double(value, &v))
            cfg_err("%s: '%s' must be a number\n", path, value);
        else if (!(v >= f->min && v <= f->max))
            cfg_err("%s: %g is out of range (%g to %g)\n", path, v, f->min, f->max);
        else
            *(double *)dst = v;
        return;
    }
    case FT_BOOL:
        if (strcasecmp(value, "true") == 0)
            *(bool *)dst = true;
        else if (strcasecmp(value, "false") == 0)
            *(bool *)dst = false;
        else
            cfg_err("%s: '%s' must be true or false\n", path, value);
        return;
    case FT_NAME_LIST:
        read_name_list(value, path, f, cfg);
        return;
    }
}

/* read_NN in [dtmf]: the message the read prefix plays for keys NN. Returns false if
 * the key isn't of that form. */
static bool read_slot(const entry_t *e, config_t *cfg)
{
    const char *k = e->key;
    if (strcmp(e->section, "dtmf") != 0 || strncmp(k, "read_", 5) != 0
        || !isdigit((unsigned char)k[5]) || !isdigit((unsigned char)k[6]) || k[7])
        return false;
    char *slot = cfg->dtmf.read_messages[(k[5] - '0') * 10 + (k[6] - '0')];
    if (!e->value[0] || strpbrk(e->value, " \t,"))
        cfg_err("dtmf.%s: needs one message name\n", k);
    else if (strlen(e->value) >= CFG_NAME_STR)
        cfg_err("dtmf.%s: '%s' is too long (max %d characters)\n", k, e->value, CFG_NAME_STR - 1);
    else
        strcpy(slot, e->value);
    return true;
}

static void read_settings(const entries_t *es, config_t *cfg)
{
    for (int i = 0; i < es->n; i++) {
        const entry_t *e = &es->v[i];
        if (strcmp(e->section, MESSAGES_SECTION) == 0 || strcmp(e->section, MACROS_SECTION) == 0
            || strcmp(e->section, SCHEDULE_SECTION) == 0 || strcmp(e->section, EXTERNAL_SECTION) == 0)
            continue;
        s_line = e->line;
        if (read_slot(e, cfg))
            continue;

        const field_t *f = NULL;
        for (size_t j = 0; j < NFIELDS && !f; j++)
            if (strcmp(FIELDS[j].section, e->section) == 0 && strcmp(FIELDS[j].key, e->key) == 0)
                f = &FIELDS[j];
        if (!f) {
            err_unknown_setting(e->section, e->key);
            continue;
        }
        char path[96];
        make_path(path, sizeof(path), e->section, e->key);
        read_field(e->value, path, f, cfg);
    }
    s_line = 0;
}

/* A producer or field name: letters, digits and _, so it is also a safe file name. */
static bool is_ident(const char *s, size_t len)
{
    if (len == 0)
        return false;
    for (size_t i = 0; i < len; i++)
        if (!isalnum((unsigned char)s[i]) && s[i] != '_')
            return false;
    return true;
}

/* [external]: dir, and one line per producer, "lifetime_seconds [fallback_message]".
 * Read before [messages], which name these producers. */
static void read_external(const entries_t *es, config_t *cfg)
{
    config_external_t *x = &cfg->external;
    for (int i = 0; i < es->n; i++) {
        const entry_t *e = &es->v[i];
        if (strcmp(e->section, EXTERNAL_SECTION) != 0)
            continue;
        s_line = e->line;
        char path[64];
        snprintf(path, sizeof(path), "external.%s", e->key);

        if (strcmp(e->key, "dir") == 0) {
            if (e->value[0] != '/' || strlen(e->value) >= sizeof(x->dir))
                cfg_err("%s: needs an absolute path, at most %zu characters\n", path, sizeof(x->dir) - 1);
            else
                strcpy(x->dir, e->value);
            continue;
        }
        if (!is_ident(e->key, strlen(e->key)) || strlen(e->key) >= CFG_NAME_STR) {
            cfg_err("%s: a producer name is letters, digits and _, at most %d characters\n",
                    path, CFG_NAME_STR - 1);
            continue;
        }
        if (x->nproducers == CFG_MAX_PRODUCERS) {
            cfg_err("%s: more than %d producers\n", path, CFG_MAX_PRODUCERS);
            continue;
        }
        config_producer_t *p = &x->producers[x->nproducers];
        memset(p, 0, sizeof(*p));
        strcpy(p->name, e->key);

        char copy[CFG_STR];
        snprintf(copy, sizeof(copy), "%s", e->value);
        char *save = NULL;
        char *life = strtok_r(copy, " \t", &save);
        char *fallback = strtok_r(NULL, " \t", &save);
        long long secs;
        if (!life || !parse_int(life, &secs) || secs < 1 || secs > 604800) {
            cfg_err("%s: needs a lifetime in seconds, 1 to 604800, then optionally a message name\n", path);
            continue;
        }
        if (strtok_r(NULL, " \t", &save)) {
            cfg_err("%s: after the lifetime, only one message name\n", path);
            continue;
        }
        if (fallback && strlen(fallback) >= CFG_NAME_STR) {
            cfg_err("%s: '%s' is too long (max %d characters)\n", path, fallback, CFG_NAME_STR - 1);
            continue;
        }
        p->lifetime_s = (int)secs;
        if (fallback)
            strcpy(p->fallback, fallback);
        x->nproducers++;
    }
    s_line = 0;
}

const config_producer_t *config_find_producer(const config_t *cfg, const char *var)
{
    const char *dot = strchr(var, '.');
    size_t len = dot ? (size_t)(dot - var) : strlen(var);
    for (int i = 0; i < cfg->external.nproducers; i++) {
        const config_producer_t *p = &cfg->external.producers[i];
        if (strlen(p->name) == len && strncmp(p->name, var, len) == 0)
            return p;
    }
    return NULL;
}

/* The bare callsign: {call} has to work for both CW and spelled-out voice, so
 * suffixes like /R or REPEATER belong in the message that wants them. */
static void check_callsign(const entries_t *es, config_t *cfg)
{
    const entry_t *e = entry_find(es, "", "callsign");
    if (e)
        s_line = e->line;
    for (char *p = cfg->callsign; *p; p++) {
        if (!isalnum((unsigned char)*p)) {
            cfg_err("callsign: '%s' must be letters and digits only (add /R or REPEATER in the message itself)\n",
                    cfg->callsign);
            break;
        }
        *p = (char)toupper((unsigned char)*p);
    }
    s_line = 0;
}

/* ── message syntax ─────────────────────────────────────────────────────── */

/* "_" -> gap, default length (*out_ms = -1). "_NNN" -> gap, NNN ms.
 * Anything else (including "_TEEN" etc.) is not a gap. */
static bool parse_voice_gap(const char *tok, int *out_ms)
{
    if (tok[0] != '_')
        return false;
    const char *rest = tok + 1;
    if (*rest == '\0') {
        *out_ms = -1;
        return true;
    }
    for (const char *p = rest; *p; p++)
        if (!isdigit((unsigned char)*p))
            return false;
    long ms = strtol(rest, NULL, 10);
    *out_ms = ms > 1000000 ? 1000000 : (int)ms;
    return true;
}

static config_elem_t *new_element(config_message_t *out, const char *path)
{
    if (out->nelements == CFG_MAX_ELEMENTS)
        cfg_err("%s: more than %d elements (each tone counts as one)\n", path, CFG_MAX_ELEMENTS);
    if (out->nelements >= CFG_MAX_ELEMENTS) {
        out->nelements = CFG_MAX_ELEMENTS + 1;   /* report once */
        return NULL;
    }
    config_elem_t *elem = &out->elements[out->nelements++];
    memset(elem, 0, sizeof(*elem));
    return elem;
}

/* Replace {call} in text; anything else in braces is a mistake. */
static void read_cw(char *text, const char *path, const config_t *cfg, config_message_t *out)
{
    config_elem_t *elem = new_element(out, path);
    if (!elem)
        return;
    elem->type = ELEM_CW;

    if (!text[0]) {
        cfg_err("%s: cw needs text, e.g. cw: {call}/R\n", path);
        return;
    }

    size_t used = 0;
    const size_t cap = sizeof(elem->cw_text);
    for (char *p = text; *p; ) {
        const char *piece = p;
        size_t len = 1;
        if (strncmp(p, "{call}", 6) == 0) {
            if (!cfg->callsign[0])
                cfg_err("%s: uses {call} but no callsign is set\n", path);
            piece = cfg->callsign;
            len = strlen(piece);
            p += 6;
        } else if (*p == '{') {
            cfg_err("%s: unknown placeholder in '%s' (only {call} works in cw)\n", path, text);
            return;
        } else {
            p++;
        }
        if (used + len >= cap) {
            cfg_err("%s: cw text is too long (max %zu characters)\n", path, cap - 1);
            return;
        }
        memcpy(elem->cw_text + used, piece, len);
        used += len;
    }
    elem->cw_text[used] = '\0';
}

/* The next word of a voice part, or NULL when it is full. Past the limit, n_voice_words
 * stays one over, so it is reported once; read_voice() sets it back. */
static config_voice_word_t *new_voice_word(config_elem_t *elem, const char *path)
{
    if (elem->n_voice_words == CFG_MAX_VOICE_WORDS)
        cfg_err("%s: more than %d words\n", path, CFG_MAX_VOICE_WORDS);
    if (elem->n_voice_words >= CFG_MAX_VOICE_WORDS) {
        elem->n_voice_words = CFG_MAX_VOICE_WORDS + 1;
        return NULL;
    }
    return &elem->voice_words[elem->n_voice_words++];
}

static void add_voice_clip(config_elem_t *elem, const char *path, const char *clip)
{
    config_voice_word_t *w = new_voice_word(elem, path);
    if (!w)
        return;
    if (strlen(clip) >= sizeof(w->clip)) {
        cfg_err("%s: clip name '%s' is too long (max %zu characters)\n", path, clip, sizeof(w->clip) - 1);
        return;
    }
    strcpy(w->clip, clip);
}

/* Spell the callsign the way it's spoken: letters are their own clips, digits
 * are ZERO..NINE. */
static void add_voice_callsign(config_elem_t *elem, const char *path, const char *callsign)
{
    static const char *const DIGITS[] = {
        "ZERO", "ONE", "TWO", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT", "NINE",
    };
    for (const char *p = callsign; *p; p++) {
        char letter[2] = {*p, '\0'};
        add_voice_clip(elem, path, isdigit((unsigned char)*p) ? DIGITS[*p - '0'] : letter);
    }
}

static voice_var_t voice_var(const char *tok)
{
    if (strcmp(tok, "{time}") == 0)     return VOICE_VAR_TIME;
    if (strcmp(tok, "{ampm}") == 0)     return VOICE_VAR_AMPM;
    if (strcmp(tok, "{greeting}") == 0) return VOICE_VAR_GREETING;
    if (strcmp(tok, "{day}") == 0)      return VOICE_VAR_DAY;
    if (strcmp(tok, "{date}") == 0)     return VOICE_VAR_DATE;
    if (strcmp(tok, "{year}") == 0)     return VOICE_VAR_YEAR;
    if (strcmp(tok, "{keyups}") == 0)        return VOICE_VAR_KEYUPS;
    if (strcmp(tok, "{keyups_local}") == 0)  return VOICE_VAR_KEYUPS_LOCAL;
    if (strcmp(tok, "{keyups_link}") == 0)   return VOICE_VAR_KEYUPS_LINK;
    if (strcmp(tok, "{minutes}") == 0)       return VOICE_VAR_MINUTES;
    if (strcmp(tok, "{minutes_local}") == 0) return VOICE_VAR_MINUTES_LOCAL;
    if (strcmp(tok, "{minutes_link}") == 0)  return VOICE_VAR_MINUTES_LINK;
    return VOICE_VAR_NONE;
}

/* {producer.field} into "producer.field", for a declared producer. */
static bool parse_producer_var(const char *tok, const char *path, const config_t *cfg,
                               char name[CFG_NAME_STR])
{
    size_t len = strlen(tok);
    const char *dot = strchr(tok, '.');
    if (tok[0] != '{' || !dot || tok[len - 1] != '}' || !is_ident(tok + 1, (size_t)(dot - tok - 1))
        || !is_ident(dot + 1, (size_t)(tok + len - 1 - dot - 1)) || len - 2 >= CFG_NAME_STR) {
        cfg_err("%s: '%s' is not a producer variable: {producer.field}, letters, digits and _\n",
                path, tok);
        return false;
    }
    snprintf(name, CFG_NAME_STR, "%.*s", (int)(len - 2), tok + 1);
    if (!config_find_producer(cfg, name)) {
        cfg_err("%s: '%s' names no producer in [external]\n", path, tok);
        return false;
    }
    return true;
}

static void read_voice(char *words, const char *path, const config_t *cfg, config_message_t *out)
{
    config_elem_t *elem = new_element(out, path);
    if (!elem)
        return;
    elem->type = ELEM_VOICE;

    char *save = NULL;
    for (char *tok = strtok_r(words, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
        int gap_ms;
        voice_var_t var = voice_var(tok);
        config_voice_word_t *w;
        if (var != VOICE_VAR_NONE) {
            if ((w = new_voice_word(elem, path)))
                w->var = var;
        } else if (strcmp(tok, "{call}") == 0) {
            if (!cfg->callsign[0])
                cfg_err("%s: uses {call} but no callsign is set\n", path);
            add_voice_callsign(elem, path, cfg->callsign);
        } else if (tok[0] == '{' && strchr(tok, '.')) {
            char name[CFG_NAME_STR];
            if (parse_producer_var(tok, path, cfg, name) && (w = new_voice_word(elem, path))) {
                w->var = VOICE_VAR_EXTERNAL;
                strcpy(w->clip, name);
            }
        } else if (strncmp(tok, "{msg:", 5) == 0) {
            /* {msg:name}: checked against the messages once they are all read */
            size_t len = strlen(tok);
            if (tok[len - 1] != '}' || len == 6 || len - 6 >= CFG_NAME_STR) {
                cfg_err("%s: '%s' is not a message reference: {msg:name}\n", path, tok);
            } else if ((w = new_voice_word(elem, path))) {
                w->var = VOICE_VAR_MESSAGE;
                snprintf(w->clip, sizeof(w->clip), "%.*s", (int)(len - 6), tok + 5);
            }
        } else if (strchr(tok, '{')) {
            cfg_err("%s: unknown placeholder '%s' (see MANUAL.md 7.5 for the list; each must be its own word)\n",
                    path, tok);
        } else if (parse_voice_gap(tok, &gap_ms)) {
            if (gap_ms > 60000)
                cfg_err("%s: pause '%s' is too long (max 60000 ms)\n", path, tok);
            if ((w = new_voice_word(elem, path))) {
                w->is_gap = true;
                w->gap_ms = gap_ms;
            }
        } else {
            add_voice_clip(elem, path, tok);
        }
    }
    if (elem->n_voice_words > CFG_MAX_VOICE_WORDS)
        elem->n_voice_words = CFG_MAX_VOICE_WORDS;
    if (elem->n_voice_words == 0)
        cfg_err("%s: voice needs at least one word\n", path);
}

/* FREQ[+FREQ]:MS[@LEVEL], or _MS for silence. */
static bool parse_tone(const char *tok, config_elem_t *elem)
{
    char *end;
    elem->amp = -1.0;   /* audio.tone_level */

    if (tok[0] == '_') {
        int ms;
        if (!parse_voice_gap(tok, &ms) || ms < 1)
            return false;
        elem->ms = ms;
        elem->amp = 0.0;
        return true;
    }

    elem->freq1 = strtod(tok, &end);
    if (end == tok)
        return false;
    if (*end == '+') {
        const char *second = end + 1;
        elem->freq2 = strtod(second, &end);
        if (end == second)
            return false;
    }
    if (*end != ':')
        return false;
    const char *ms_text = end + 1;
    long ms = strtol(ms_text, &end, 10);
    if (end == ms_text)
        return false;
    elem->ms = ms > 1000000 ? 1000000 : (int)ms;
    if (*end == '@') {
        const char *level = end + 1;
        elem->amp = strtod(level, &end);
        if (end == level)
            return false;
    }
    return *end == '\0';
}

/* KEYS[:ON[/OFF]][@LEVEL]: keys 0-9, A-D, * and #. Each key is followed by its off
 * time. Unset times come from the DTMF regen settings when the message plays. */
static bool parse_dtmf(const char *tok, config_elem_t *elem)
{
    size_t n = strspn(tok, "0123456789ABCDabcd*#");
    if (n == 0 || n >= sizeof(elem->cw_text))
        return false;
    for (size_t i = 0; i < n; i++)
        elem->cw_text[i] = (char)toupper((unsigned char)tok[i]);
    elem->cw_text[n] = '\0';
    elem->ms = elem->off_ms = -1;
    elem->amp = -1.0;
    const char *p = tok + n;
    char *end;
    if (*p == ':') {
        long on = strtol(p + 1, &end, 10);
        if (end == p + 1 || on < 1 || on > 60000)
            return false;
        elem->ms = (int)on;
        p = end;
        if (*p == '/') {
            long off = strtol(p + 1, &end, 10);
            if (end == p + 1 || off < 0 || off > 60000)
                return false;
            elem->off_ms = (int)off;
            p = end;
        }
    }
    if (*p == '@') {
        elem->amp = strtod(p + 1, &end);
        if (end == p + 1 || !(elem->amp >= 0.0 && elem->amp <= 2.0))
            return false;
        p = end;
    }
    return *p == '\0';
}

/* Key groups, and _MS pauses, which are tone silences. */
static void read_dtmf(char *text, const char *path, config_message_t *out)
{
    char *save = NULL;
    int count = 0;
    for (char *tok = strtok_r(text, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
        count++;
        config_elem_t *elem = new_element(out, path);
        if (!elem)
            continue;
        bool ok;
        if (tok[0] == '_') {
            elem->type = ELEM_TONE;
            ok = parse_tone(tok, elem);
        } else {
            elem->type = ELEM_DTMF;
            ok = parse_dtmf(tok, elem);
        }
        if (!ok)
            cfg_err("%s: bad dtmf '%s' (expected keys 0-9 A-D * #, then optionally :ON/OFF in ms and @LEVEL; or _MS for a pause)\n",
                    path, tok);
    }
    if (count == 0)
        cfg_err("%s: dtmf needs at least one key, e.g. dtmf: 123#\n", path);
}

static void read_tones(char *tones, const char *path, config_message_t *out)
{
    char *save = NULL;
    int count = 0;
    for (char *tok = strtok_r(tones, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
        count++;
        config_elem_t *elem = new_element(out, path);
        if (!elem)
            continue;
        elem->type = ELEM_TONE;
        if (!parse_tone(tok, elem)) {
            cfg_err("%s: bad tone '%s' (expected FREQ:MS, FREQ+FREQ:MS, or _MS for silence; add @LEVEL to set its level)\n",
                    path, tok);
            continue;
        }
        if (!(elem->freq1 >= 0 && elem->freq1 <= 4000) || !(elem->freq2 >= 0 && elem->freq2 <= 4000))
            cfg_err("%s: tone '%s': frequency is out of range (0 to 4000 Hz)\n", path, tok);
        if (elem->ms < 1 || elem->ms > 60000)
            cfg_err("%s: tone '%s': duration is out of range (1 to 60000 ms)\n", path, tok);
        if (strchr(tok, '@') && !(elem->amp >= 0.0 && elem->amp <= 2.0))
            cfg_err("%s: tone '%s': level is out of range (0 to 2)\n", path, tok);
    }
    if (count == 0)
        cfg_err("%s: tone needs at least one note, e.g. tone: 660:50\n", path);
}

/* End of the text in [start, end), ignoring whitespace before end. */
static const char *trim_end(const char *start, const char *end)
{
    while (end > start && isspace((unsigned char)end[-1]))
        end--;
    return end;
}

static void read_message_part(char *part, const char *path, bool catalog,
                              const config_t *cfg, config_message_t *out)
{
    part = trim(part);
    if (!part[0]) {
        cfg_err("%s: empty segment (expected cw:, voice:, tone: or dtmf:)\n", path);
        return;
    }
    char *colon = strchr(part, ':');
    size_t word_len = strcspn(part, " \t:");
    if (!colon || part + word_len != trim_end(part, colon)) {
        char word[16];
        snprintf(word, sizeof(word), "%.*s", (int)word_len, part);
        if (choice_index(ELEM_TYPES, word) >= 0)
            cfg_err("%s: '%s' needs a colon after it, e.g. %s: ...\n", path, word, word);
        else
            cfg_err("%s: expected cw:, voice:, tone: or dtmf: before '%s'\n", path, part);
        return;
    }
    *colon = '\0';
    part = trim(part);
    char *args = trim(colon + 1);

    if (catalog && strcmp(part, "tone") != 0) {
        cfg_err("%s: the tone catalog can only hold tones\n", path);
    } else if (strcmp(part, "cw") == 0) {
        read_cw(args, path, cfg, out);
    } else if (strcmp(part, "voice") == 0) {
        read_voice(args, path, cfg, out);
    } else if (strcmp(part, "tone") == 0) {
        read_tones(args, path, out);
    } else if (strcmp(part, "dtmf") == 0) {
        read_dtmf(args, path, out);
    } else {
        const char *hint = closest_of(part, ELEM_TYPES);
        if (hint)
            cfg_err("%s: unknown type '%s' (did you mean %s?)\n", path, part, hint);
        else
            cfg_err("%s: unknown type '%s' (expected cw, voice, tone or dtmf)\n", path, part);
    }
}

static config_message_t *message_slot(config_t *cfg, const char *name, int n_catalog, const char *path)
{
    /* A site message may replace a catalog tone by reusing its name. */
    for (int i = 0; i < n_catalog; i++)
        if (strcmp(cfg->messages[i].name, name) == 0)
            return &cfg->messages[i];
    if (cfg->nmessages == cfg->messages_cap) {
        int cap = cfg->messages_cap ? cfg->messages_cap * 2 : 64;
        config_message_t *grown = realloc(cfg->messages, (size_t)cap * sizeof(*grown));
        if (!grown) {
            cfg_err("%s: out of memory\n", path);
            return NULL;
        }
        cfg->messages = grown;
        cfg->messages_cap = cap;
    }
    return &cfg->messages[cfg->nmessages++];
}

static void read_messages(const entries_t *es, config_t *cfg, bool catalog)
{
    int n_catalog = cfg->nmessages;

    for (int i = 0; i < es->n; i++) {
        const entry_t *e = &es->v[i];
        if (strcmp(e->section, MESSAGES_SECTION) != 0)
            continue;
        s_line = e->line;

        char path[64];
        snprintf(path, sizeof(path), "messages.%s", e->key);
        if (strlen(e->key) >= CFG_NAME_STR) {
            cfg_err("%s: name is too long (max %d characters)\n", path, CFG_NAME_STR - 1);
            continue;
        }
        if (!e->value[0]) {
            cfg_err("%s: has no content\n", path);
            continue;
        }
        config_message_t *out = message_slot(cfg, e->key, n_catalog, path);
        if (!out)
            continue;
        memset(out, 0, sizeof(*out));
        strcpy(out->name, e->key);
        out->line = e->line;

        char *copy = strdup(e->value);
        char *rest = copy;
        for (;;) {
            char *bar = strchr(rest, '|');
            if (bar)
                *bar = '\0';
            read_message_part(rest, path, catalog, cfg, out);
            if (!bar)
                break;
            rest = bar + 1;
        }
        free(copy);
        if (out->nelements > CFG_MAX_ELEMENTS)
            out->nelements = CFG_MAX_ELEMENTS;
    }
    s_line = 0;
}

/* Replies that must exist for the commands to work out of the box. Loaded ahead
 * of the config's own messages, so reusing one of these names replaces it. */
static void load_builtin_messages(config_t *cfg)
{
    static const struct { const char *name, *words; } BUILTIN[] = {
        {"time_readback",  "F_GOOD {greeting} _ F_THE F_TIME F_IS {time} {ampm}"},
        {"link_on_reply",  "LINK TRANSMIT"},
        {"link_off_reply", "LINK OFF"},
        {"link_rx_reply",  "LINK RECEIVE"},
        {"link_none_reply", "NO LINK SERVICE"},
        {"repeater_up_reply", "REPEATER UP"},
        {"user_commands_on_reply",  "USER COMMAND _S ON"},
        {"user_commands_off_reply", "USER COMMAND _S OFF"},
        {"repeater_down_reply", "REPEATER DOWN"},
        {"stats_readback", "{keyups} KEY UP _S _ {minutes} MINUTES"},
        {"echo_reply", "ECHO TEST READY"},
        {"echo_cancel_reply", "ECHO TEST CANCEL"},
    };
    for (size_t i = 0; i < sizeof(BUILTIN) / sizeof(BUILTIN[0]); i++) {
        char words[128];
        snprintf(words, sizeof(words), "%s", BUILTIN[i].words);
        config_message_t *m = message_slot(cfg, BUILTIN[i].name, 0, BUILTIN[i].name);
        if (!m)
            return;
        memset(m, 0, sizeof(*m));
        strcpy(m->name, BUILTIN[i].name);
        read_voice(words, BUILTIN[i].name, cfg, m);
    }
}

static void load_tone_catalog(config_t *cfg)
{
    for (size_t i = 0; i < sizeof(TONE_CATALOGS) / sizeof(TONE_CATALOGS[0]); i++) {
        entries_t es = {0};
        s_file = TONE_CATALOGS[i];
        if (read_entries(TONE_CATALOGS[i], &es) != 0) {
            s_file = NULL;
            continue;
        }
        for (int j = 0; j < es.n; j++) {
            if (strcmp(es.v[j].section, MESSAGES_SECTION) != 0) {
                s_line = es.v[j].line;
                cfg_err("%s: the tone catalog can only hold [messages]\n", es.v[j].key);
                s_line = 0;
            }
        }
        read_messages(&es, cfg, true);
        entries_free(&es);
        s_file = NULL;
        return;
    }
    LOGW("config: tone catalog not found -- only tones in this config are available\n");
}

/* ── schedule ───────────────────────────────────────────────────────────── */

static const char *ordinal_suffix(int n)
{
    if (n >= 11 && n <= 13)
        return "th";
    switch (n % 10) {
    case 1:  return "st";
    case 2:  return "nd";
    case 3:  return "rd";
    default: return "th";
    }
}

/* "15th", with the suffix that number really takes. Returns the number and sets
 * *rest to what follows it, or returns 0. */
static int parse_ordinal(const char *tok, const char **rest)
{
    int n = 0, i = 0;
    while (tok[i] >= '0' && tok[i] <= '9' && i < 3)
        n = n * 10 + (tok[i++] - '0');
    if (i == 0 || tok[0] == '0' || strncasecmp(tok + i, ordinal_suffix(n), 2) != 0)
        return 0;
    *rest = tok + i + 2;
    return n;
}

static int name_index(const char *const *names, int n, const char *text)
{
    for (int i = 0; i < n; i++)
        if (strcasecmp(text, names[i]) == 0)
            return i;
    return -1;
}

static bool parse_day_rule(const char *tok, config_day_rule_t *rule)
{
    static const char *const WEEKDAYS[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
    static const char *const MONTHS[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                         "jul", "aug", "sep", "oct", "nov", "dec"};
    /* February allows the 29th, which matches in leap years. */
    static const int MONTH_DAYS[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (strcasecmp(tok, "last-day") == 0) {
        rule->type = DAY_RULE_LAST_DAY;
        return true;
    }

    const char *rest;
    int n = parse_ordinal(tok, &rest);
    if (n > 0) {
        if (!rest[0] && n <= 31) {
            *rule = (config_day_rule_t){DAY_RULE_MONTH_DAY, n, 0};
            return true;
        }
        int wday = rest[0] == '-' ? name_index(WEEKDAYS, 7, rest + 1) : -1;
        if (wday >= 0 && n <= 5) {
            *rule = (config_day_rule_t){DAY_RULE_NTH_WEEKDAY, n, wday};
            return true;
        }
        return false;
    }

    const char *dash = strchr(tok, '-');
    if (dash && dash - tok == 3) {
        char month[4];
        memcpy(month, tok, 3);
        month[3] = '\0';
        int mon = name_index(MONTHS, 12, month);
        char *end;
        long day = strtol(dash + 1, &end, 10);
        if (mon >= 0 && dash[1] >= '1' && dash[1] <= '9' && !*end && day <= MONTH_DAYS[mon]) {
            *rule = (config_day_rule_t){DAY_RULE_DATE, mon, (int)day};
            return true;
        }
    }
    return false;
}

static bool parse_days(const char *text, config_schedule_t *out)
{
    static const char *const NAMES[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
    char copy[CFG_STR];
    if (snprintf(copy, sizeof(copy), "%s", text) >= (int)sizeof(copy))
        return false;
    out->days = 0;
    out->nrules = 0;
    char *save = NULL;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        int wday = name_index(NAMES, 7, tok);
        if (strcasecmp(tok, "daily") == 0) {
            out->days |= 0x7Fu;
        } else if (strcasecmp(tok, "weekdays") == 0) {
            out->days |= 0x3Eu;
        } else if (strcasecmp(tok, "weekends") == 0) {
            out->days |= 0x41u;
        } else if (wday >= 0) {
            out->days |= 1u << wday;
        } else {
            if (out->nrules == CFG_MAX_DAY_RULES || !parse_day_rule(tok, &out->rules[out->nrules]))
                return false;
            out->nrules++;
        }
    }
    return out->days != 0 || out->nrules > 0;
}

/* HH:MM, on a 24-hour clock. */
static bool parse_time(const char *text, int *min)
{
    int h, m, used = 0;
    if (sscanf(text, "%d:%d%n", &h, &m, &used) != 2 || text[used] || h < 0 || h > 23 || m < 0 || m > 59)
        return false;
    *min = h * 60 + m;
    return true;
}

/* HH:MM-HH:MM, on a 24-hour clock. */
static bool parse_window(const char *text, int *start, int *end)
{
    int h1, m1, h2, m2, used = 0;
    if (sscanf(text, "%d:%d-%d:%d%n", &h1, &m1, &h2, &m2, &used) != 4 || text[used])
        return false;
    if (h1 < 0 || h1 > 23 || h2 < 0 || h2 > 23 || m1 < 0 || m1 > 59 || m2 < 0 || m2 > 59)
        return false;
    *start = h1 * 60 + m1;
    *end   = h2 * 60 + m2;
    return true;
}

/* Why a setting can't go in a macro, or NULL if it can. */
static const char *not_in_macro(const field_t *f)
{
    static const char *const STARTUP_SECTIONS[] = {"", "log", "radio", "mmdvm", "rb-nano", "link", "stats", "state", "crx", NULL};
    static const char *const STARTUP_KEYS[] = {
        "dtmf.enabled", "dtmf.min_tone_ms", "dtmf.cover_message",
        "dtmf.regen_code", "dtmf.regen_tone_ms", "dtmf.regen_gap_ms", "dtmf.regen_lead_ms",
        "dtmf.regen_level",
        "audio.ste_delay_ms", "audio.lead_trim_ms", NULL,
    };
    if (strcmp(f->section, "events") == 0 && strcmp(f->key, "startup_message") == 0)
        return "it only plays at startup";
    for (int i = 0; STARTUP_SECTIONS[i]; i++)
        if (strcmp(f->section, STARTUP_SECTIONS[i]) == 0)
            return "it only takes effect at startup";
    char path[96];
    make_path(path, sizeof(path), f->section, f->key);
    for (int i = 0; STARTUP_KEYS[i]; i++)
        if (strcmp(path, STARTUP_KEYS[i]) == 0)
            return "it only takes effect at startup";
    return NULL;
}

/* A macro names a setting by its key, or section.key where the key alone is
 * ambiguous. */
static const field_t *find_macro_field(const char *name, const char *path)
{
    const char *dot = strchr(name, '.');
    const field_t *found = NULL;
    int matches = 0;
    for (size_t i = 0; i < NFIELDS; i++) {
        const field_t *f = &FIELDS[i];
        bool hit = dot ? strncmp(f->section, name, (size_t)(dot - name)) == 0
                         && !f->section[dot - name] && strcmp(f->key, dot + 1) == 0
                       : strcmp(f->key, name) == 0;
        if (hit) {
            found = f;
            matches++;
        }
    }
    if (matches > 1) {
        cfg_err("%s: '%s' is in more than one section; write it as section.%s\n", path, name, name);
        return NULL;
    }
    if (found)
        return found;

    const char *hint = NULL;
    char want[96], best[96] = "";
    for (size_t i = 0; i < NFIELDS && dot && !hint; i++)
        if (strcmp(FIELDS[i].key, dot + 1) == 0) {
            make_path(best, sizeof(best), FIELDS[i].section, FIELDS[i].key);
            hint = best;
        }
    bool misplaced = hint != NULL;
    for (size_t i = 0; i < NFIELDS && !misplaced; i++) {
        if (not_in_macro(&FIELDS[i]))
            continue;
        if (dot)
            make_path(want, sizeof(want), FIELDS[i].section, FIELDS[i].key);
        else
            snprintf(want, sizeof(want), "%s", FIELDS[i].key);
        if (closer(name, want, hint)) {
            snprintf(best, sizeof(best), "%s", want);
            hint = best;
        }
    }
    if (hint)
        cfg_err("%s: '%s' is not a setting (did you mean %s?)\n", path, name, hint);
    else
        cfg_err("%s: '%s' is not a setting\n", path, name);
    return NULL;
}

static void read_override(char *tok, const char *path, config_t *scratch, config_macro_t *out)
{
    char *eq = strchr(tok, '=');
    if (!eq) {
        cfg_err("%s: expected setting=value, got '%s'\n", path, tok);
        return;
    }
    *eq = '\0';
    override_op_t op = OVERRIDE_SET;
    if (eq > tok && (eq[-1] == '+' || eq[-1] == '-')) {
        op = eq[-1] == '+' ? OVERRIDE_ADD : OVERRIDE_REMOVE;
        eq[-1] = '\0';
    }
    {
        const char *dot = strchr(tok, '.');
        char section[32] = "";
        if (dot && (size_t)(dot - tok) < sizeof(section))
            memcpy(section, tok, (size_t)(dot - tok));
        const char *why = retired_setting(dot ? section : NULL, dot ? dot + 1 : tok);
        if (why) {
            cfg_err("%s: %s: %s\n", path, tok, why);
            return;
        }
    }
    const char *key = tok, *value = eq + 1;

    const field_t *f = find_macro_field(key, path);
    if (!f)
        return;
    const char *why = not_in_macro(f);
    if (why) {
        char full[96];
        make_path(full, sizeof(full), f->section, f->key);
        cfg_err("%s: %s can't be in a macro: %s\n", path, full, why);
        return;
    }
    bool names = strcmp(f->section, "events") == 0;
    if (names && strcmp(f->key, "impolite_id") == 0 && !value[0]) {
        cfg_err("%s: impolite_id can't be empty: it's the ID of last resort\n", path);
        return;
    }
    if (op != OVERRIDE_SET && f->type != FT_NAME_LIST) {
        cfg_err("%s: %s takes one value, so it can't use += or -=\n", path, f->key);
        return;
    }
    if (op != OVERRIDE_SET && !value[0]) {
        cfg_err("%s: %s%s= needs at least one message\n", path, f->key, op == OVERRIDE_ADD ? "+" : "-");
        return;
    }
    if (out->nsets == CFG_MAX_MACRO_SETS) {
        cfg_err("%s: more than %d settings\n", path, CFG_MAX_MACRO_SETS);
        return;
    }
    if (strlen(value) >= sizeof(out->sets[0].value)) {
        cfg_err("%s: value for %s is too long\n", path, f->key);
        return;
    }

    config_override_t o = {
        .offset = f->offset,
        .size   = f->size,
        .count_offset = f->type == FT_NAME_LIST ? f->count_offset : 0,
        .op     = op,
        .names  = names,
    };
    if (f->type == FT_NAME_LIST) {
        strcpy(o.value, value);
    } else {
        /* Parsed and range-checked exactly as the same line in its own section. */
        char where[256];
        snprintf(where, sizeof(where), "%s: %s", path, f->key);
        int before = s_errors;
        read_field(value, where, f, scratch);
        if (s_errors != before)
            return;
        memcpy(o.value, (const char *)scratch + f->offset, f->size);
    }
    out->sets[out->nsets++] = o;

    if (!names)
        return;
    char copy[CFG_STR];
    strcpy(copy, value);
    int count = 0;
    char *save = NULL;
    for (char *name = strtok_r(copy, ",", &save); name; name = strtok_r(NULL, ",", &save)) {
        count++;
        if (strlen(name) >= CFG_NAME_STR)
            cfg_err("%s: '%s' is too long (max %d characters)\n", path, name, CFG_NAME_STR - 1);
    }
    int max = f->type == FT_NAME_LIST ? (int)(f->size / CFG_NAME_STR) : 1;
    if (count > max)
        cfg_err("%s: %s takes at most %d name(s)\n", path, f->key, max);
}

static int name_position(char (*names)[CFG_NAME_STR], int count, const char *name)
{
    for (int i = 0; i < count; i++)
        if (strcmp(names[i], name) == 0)
            return i;
    return -1;
}

void config_apply_override(config_t *cfg, const config_override_t *o)
{
    char *dst = (char *)cfg + o->offset;

    if (!o->count_offset) {
        memcpy(dst, o->value, o->size);
        return;
    }

    char (*names)[CFG_NAME_STR] = (char (*)[CFG_NAME_STR])dst;
    int *count = (int *)((char *)cfg + o->count_offset);
    int max = (int)(o->size / CFG_NAME_STR);
    /* The ID is a legal requirement: a macro can't remove the last one by accident. */
    int min = dst == (char *)cfg->events.mandatory_ids ? 1 : 0;

    if (o->op == OVERRIDE_SET)
        *count = 0;

    char copy[sizeof(o->value)];
    strcpy(copy, o->value);
    char *save = NULL;
    for (char *n = strtok_r(copy, ",", &save); n; n = strtok_r(NULL, ",", &save)) {
        int at = name_position(names, *count, n);
        if (o->op == OVERRIDE_REMOVE) {
            if (at >= 0 && *count > min) {
                memmove(names[at], names[at + 1], (size_t)(*count - at - 1) * CFG_NAME_STR);
                (*count)--;
            }
        } else if (*count < max && (o->op == OVERRIDE_SET || at < 0)) {
            snprintf(names[(*count)++], CFG_NAME_STR, "%s", n);
        }
    }
}

/* A list goes back name by name after += and -=, so macros that change different names
 * don't disturb each other, and a name the file lists (or doesn't) ends up as it was. */
static void revert_override(config_t *cfg, const config_t *base, const config_override_t *o)
{
    char *dst = (char *)cfg + o->offset;
    const char *src = (const char *)base + o->offset;
    if (!o->count_offset) {
        memcpy(dst, src, o->size);
        return;
    }

    char (*names)[CFG_NAME_STR] = (char (*)[CFG_NAME_STR])dst;
    char (*was)[CFG_NAME_STR] = (char (*)[CFG_NAME_STR])(uintptr_t)src;
    int *count = (int *)((char *)cfg + o->count_offset);
    int nwas = *(const int *)((const char *)base + o->count_offset);
    int max = (int)(o->size / CFG_NAME_STR);

    char copy[sizeof(o->value)];
    strcpy(copy, o->value);
    char *save = NULL;
    for (char *n = strtok_r(copy, ",", &save); n && o->op != OVERRIDE_SET; n = strtok_r(NULL, ",", &save)) {
        int at = name_position(names, *count, n);
        if (name_position(was, nwas, n) >= 0) {
            if (at < 0 && *count < max)
                snprintf(names[(*count)++], CFG_NAME_STR, "%s", n);
        } else if (at >= 0) {
            memmove(names[at], names[at + 1], (size_t)(*count - at - 1) * CFG_NAME_STR);
            (*count)--;
        }
    }
    /* The last mandatory ID never goes: an empty list is the file's again. */
    if (o->op == OVERRIDE_SET || (*count == 0 && dst == (char *)cfg->events.mandatory_ids)) {
        memcpy(dst, src, o->size);
        *count = nwas;
    }
}

void config_execute_macro(config_t *cfg, const config_macro_t *m)
{
    for (int i = 0; i < m->nsets; i++)
        config_apply_override(cfg, &m->sets[i]);
}

void config_revert_macro(config_t *cfg, const config_t *base, const config_macro_t *m)
{
    for (int i = 0; i < m->nsets; i++)
        revert_override(cfg, base, &m->sets[i]);
}

bool config_macro_reverts(const config_macro_t *m)
{
    return m->nsets > 0 || m->link >= 0;
}

const config_macro_t *config_find_macro(const config_t *cfg, int id)
{
    for (int i = 0; i < cfg->nmacros; i++)
        if (cfg->macros[i].id == id)
            return &cfg->macros[i];
    return NULL;
}

static void read_announce(const char *name, const char *path, char out[CFG_NAME_STR])
{
    if (!name[0] || strlen(name) >= CFG_NAME_STR)
        cfg_err("%s: announce= needs a message name\n", path);
    else
        strcpy(out, name);
}

/* name = [id=NN] [announce=message] [link=off|rx|tx] [stats=reset] [setting=value ...] */
static void read_macros(const entries_t *es, config_t *cfg)
{
    config_t *scratch = calloc(1, sizeof(*scratch));
    if (!scratch) {
        cfg_err("out of memory\n");
        return;
    }
    for (int i = 0; i < es->n; i++) {
        const entry_t *e = &es->v[i];
        if (strcmp(e->section, MACROS_SECTION) != 0)
            continue;
        s_line = e->line;

        char path[160];
        snprintf(path, sizeof(path), "macros.%s", e->key);
        if (strlen(e->key) >= CFG_NAME_STR) {
            cfg_err("%s: name is too long (max %d characters)\n", path, CFG_NAME_STR - 1);
            continue;
        }
        if (cfg->nmacros == CFG_MAX_MACROS) {
            cfg_err("%s: too many macros (max %d)\n", path, CFG_MAX_MACROS);
            continue;
        }

        config_macro_t *out = &cfg->macros[cfg->nmacros];
        memset(out, 0, sizeof(*out));
        strcpy(out->name, e->key);
        out->link = -1;
        out->id = -1;

        int before = s_errors;
        char *copy = strdup(e->value);
        char *save = NULL;
        for (char *tok = strtok_r(copy, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
            if (strncmp(tok, "announce=", 9) == 0) {
                read_announce(tok + 9, path, out->announce);
            } else if (strncmp(tok, "id=", 3) == 0) {
                const char *v = tok + 3;
                if (strlen(v) != 2 || !isdigit((unsigned char)v[0]) || !isdigit((unsigned char)v[1])) {
                    cfg_err("%s: id= needs two digits, 00 to 99\n", path);
                    continue;
                }
                const config_macro_t *used = config_find_macro(cfg, atoi(v));
                if (used)
                    cfg_err("%s: id=%s is already used by macros.%s\n", path, v, used->name);
                out->id = atoi(v);
            } else if (strncmp(tok, "link=", 5) == 0) {
                const char *v = tok + 5;
                if (strcmp(v, "off") == 0)
                    out->link = LINK_MODE_OFF;
                else if (strcmp(v, "rx") == 0)
                    out->link = LINK_MODE_RX;
                else if (strcmp(v, "tx") == 0 || strcmp(v, "on") == 0)
                    out->link = LINK_MODE_TX;
                else
                    cfg_err("%s: link= needs off, rx or tx (on is tx)\n", path);
                if (!cfg->link.enabled)
                    LOGW("config: %s: link=, but link.enabled is false: it does nothing\n", path);
            } else if (strncmp(tok, "stats=", 6) == 0) {
                out->stats_reset = true;
                if (strcmp(tok + 6, "reset") != 0)
                    cfg_err("%s: stats= can only be reset\n", path);
            } else {
                read_override(tok, path, scratch, out);
            }
        }
        if (s_errors == before && !config_macro_reverts(out) && !out->announce[0] && !out->stats_reset)
            cfg_err("%s: changes nothing (add at least one setting=value, link=, stats=reset or announce=)\n", path);
        cfg->nmacros++;
        free(copy);
    }
    free(scratch);
    s_line = 0;
}

static int find_macro_name(const config_t *cfg, const char *name)
{
    for (int i = 0; i < cfg->nmacros; i++)
        if (strcmp(cfg->macros[i].name, name) == 0)
            return i;
    return -1;
}

/* name = DAYS HH:MM-HH:MM [{producer.field}] [macro] [announce=message]
 * name = {producer.field} [macro] [announce=message]
 * name = once DAYS HH:MM [macro] [announce=message] */
static void read_schedule(const entries_t *es, config_t *cfg)
{
    for (int i = 0; i < es->n; i++) {
        const entry_t *e = &es->v[i];
        if (strcmp(e->section, SCHEDULE_SECTION) != 0)
            continue;
        s_line = e->line;

        char path[160];
        snprintf(path, sizeof(path), "schedule.%s", e->key);
        if (strlen(e->key) >= CFG_NAME_STR) {
            cfg_err("%s: name is too long (max %d characters)\n", path, CFG_NAME_STR - 1);
            continue;
        }
        if (cfg->nschedule == CFG_MAX_SCHEDULE) {
            cfg_err("%s: too many schedule entries (max %d)\n", path, CFG_MAX_SCHEDULE);
            continue;
        }

        config_schedule_t *out = &cfg->schedule[cfg->nschedule];
        memset(out, 0, sizeof(*out));
        strcpy(out->name, e->key);
        out->macro = -1;

        int before = s_errors;
        char *copy = strdup(e->value);
        char *save = NULL;
        char *tok = strtok_r(copy, " \t", &save);
        if (tok && strcasecmp(tok, "once") == 0) {
            out->once = true;
            tok = strtok_r(NULL, " \t", &save);
        }
        if (tok && tok[0] != '{' && !strchr(tok, '=')) {
            char *days = tok, *when = strtok_r(NULL, " \t", &save);
            int min;
            out->timed = true;
            if (!parse_days(days, out))
                cfg_err("%s: '%s' is not valid days (use sun..sat, daily, weekdays, weekends, 2nd-tue, 15th, last-day or dec-8, comma-separated; at most %d of the last four kinds)\n",
                        path, days, CFG_MAX_DAY_RULES);
            if (!when)
                cfg_err("%s: expected %s after '%s'\n", path,
                        out->once ? "HH:MM" : "DAYS HH:MM-HH:MM", days);
            else if (out->once && parse_window(when, &out->start_min, &out->end_min))
                cfg_err("%s: a one-shot has one time, HH:MM; remove 'once' for a window\n", path);
            else if (out->once && !parse_time(when, &out->start_min))
                cfg_err("%s: '%s' is not a valid time (expected HH:MM, 24-hour)\n", path, when);
            else if (!out->once && parse_time(when, &min))
                cfg_err("%s: one time needs 'once' before the days, or give an end time for a window\n", path);
            else if (!out->once && !parse_window(when, &out->start_min, &out->end_min))
                cfg_err("%s: '%s' is not a valid time window (expected HH:MM-HH:MM, 24-hour)\n", path, when);
            else if (!out->once && out->start_min == out->end_min)
                cfg_err("%s: window '%s' starts and ends at the same time\n", path, when);
            tok = when ? strtok_r(NULL, " \t", &save) : NULL;
        } else if (out->once) {
            cfg_err("%s: 'once' needs DAYS HH:MM\n", path);
        }
        if (tok && tok[0] == '{') {
            if (out->once)
                cfg_err("%s: a one-shot can't have a producer field\n", path);
            parse_producer_var(tok, path, cfg, out->field);
            tok = strtok_r(NULL, " \t", &save);
        }

        for (; tok; tok = strtok_r(NULL, " \t", &save)) {
            if (strncmp(tok, "announce=", 9) == 0) {
                read_announce(tok + 9, path, out->announce);
            } else if (strchr(tok, '=')) {
                /* The whole line is out of date: one error is enough. */
                cfg_err("%s: '%s' goes in [macros]; name the macro here (see UPGRADE.md)\n", path, tok);
                break;
            } else if (out->macro >= 0) {
                cfg_err("%s: '%s': only one macro to a line\n", path, tok);
            } else if ((out->macro = find_macro_name(cfg, tok)) < 0) {
                const char *hint = NULL;
                for (int m = 0; m < cfg->nmacros; m++)
                    if (closer(tok, cfg->macros[m].name, hint))
                        hint = cfg->macros[m].name;
                if (hint)
                    cfg_err("%s: no macro named '%s' (did you mean '%s'?)\n", path, tok, hint);
                else
                    cfg_err("%s: no macro named '%s'\n", path, tok);
            }
        }
        if (s_errors == before && out->macro < 0 && !out->announce[0])
            cfg_err("%s: does nothing (add a macro or announce=)\n", path);
        else if (s_errors == before && !out->timed && !out->field[0])
            cfg_err("%s: expected DAYS HH:MM-HH:MM, {producer.field} or once DAYS HH:MM\n", path);

        cfg->nschedule++;
        free(copy);
    }
    s_line = 0;
}

/* ── validation ─────────────────────────────────────────────────────────── */

/* True if m holds a {msg:} reference, or, with producers, a {producer.field}. */
static bool message_refers(const config_message_t *m, bool producers)
{
    for (int i = 0; i < m->nelements; i++) {
        const config_elem_t *e = &m->elements[i];
        for (int w = 0; e->type == ELEM_VOICE && w < e->n_voice_words; w++) {
            voice_var_t v = e->voice_words[w].var;
            if (v == VOICE_VAR_MESSAGE || (producers && v == VOICE_VAR_EXTERNAL))
                return true;
        }
    }
    return false;
}

static void check_message_ref(const config_t *cfg, const char *path, const char *name)
{
    if (config_find_message(cfg, name))
        return;

    const char *hint = NULL;
    for (int i = 0; i < cfg->nmessages; i++)
        if (closer(name, cfg->messages[i].name, hint))
            hint = cfg->messages[i].name;
    if (hint)
        cfg_err("%s: no message named '%s' (did you mean '%s'?)\n", path, name, hint);
    else
        cfg_err("%s: no message named '%s'\n", path, name);
}

/* The names an [events] setting holds. Every [events] setting is a message name, so
 * walking FIELDS covers all of them, including any added later. */
static int event_names(const config_t *cfg, const field_t *f, const char (**names)[CFG_NAME_STR])
{
    *names = (const char (*)[CFG_NAME_STR])((const char *)cfg + f->offset);
    return f->type == FT_NAME_LIST ? *(const int *)((const char *)cfg + f->count_offset) : 1;
}

/* Every place a setting names a message, one name at a time: the [events] settings,
 * read_NN, producer fallbacks, macros, the schedule and {msg:} references. validate()
 * checks each one and message_in_use() keeps each one, so a new kind goes only here.
 * A true return from fn stops the walk. */
typedef bool (*message_ref_fn)(void *arg, const char *section, const char *key, const char *name);

static bool message_refs(const config_t *cfg, message_ref_fn fn, void *arg)
{
    for (size_t i = 0; i < NFIELDS; i++) {
        if (strcmp(FIELDS[i].section, "events") != 0)
            continue;
        const char (*names)[CFG_NAME_STR];
        int n = event_names(cfg, &FIELDS[i], &names);
        for (int j = 0; j < n; j++)
            if (names[j][0] && fn(arg, "events", FIELDS[i].key, names[j]))
                return true;
    }
    if (cfg->dtmf.cover_message[0] && fn(arg, "dtmf", "cover_message", cfg->dtmf.cover_message))
        return true;
    for (int i = 0; i < CFG_READ_SLOTS; i++) {
        char key[16];
        snprintf(key, sizeof(key), "read_%02d", i);
        if (cfg->dtmf.read_messages[i][0] && fn(arg, "dtmf", key, cfg->dtmf.read_messages[i]))
            return true;
    }
    for (int i = 0; i < cfg->external.nproducers; i++) {
        const config_producer_t *p = &cfg->external.producers[i];
        if (p->fallback[0] && fn(arg, EXTERNAL_SECTION, p->name, p->fallback))
            return true;
    }
    for (int i = 0; i < cfg->nschedule; i++) {
        const config_schedule_t *w = &cfg->schedule[i];
        if (w->announce[0] && fn(arg, SCHEDULE_SECTION, w->name, w->announce))
            return true;
    }
    for (int i = 0; i < cfg->nmacros; i++) {
        const config_macro_t *c = &cfg->macros[i];
        if (c->announce[0] && fn(arg, MACROS_SECTION, c->name, c->announce))
            return true;
        for (int j = 0; j < c->nsets; j++) {
            if (!c->sets[j].names)
                continue;
            char copy[CFG_STR];
            snprintf(copy, sizeof(copy), "%s", c->sets[j].value);
            char *save = NULL;
            for (char *n = strtok_r(copy, ",", &save); n; n = strtok_r(NULL, ",", &save))
                if (strlen(n) < CFG_NAME_STR && fn(arg, MACROS_SECTION, c->name, n))
                    return true;
        }
    }
    for (int i = 0; i < cfg->nmessages; i++) {
        const config_message_t *m = &cfg->messages[i];
        for (int j = 0; j < m->nelements; j++) {
            const config_elem_t *e = &m->elements[j];
            for (int w = 0; e->type == ELEM_VOICE && w < e->n_voice_words; w++)
                if (e->voice_words[w].var == VOICE_VAR_MESSAGE
                    && fn(arg, MESSAGES_SECTION, m->name, e->voice_words[w].clip))
                    return true;
        }
    }
    return false;
}

static int count_names(const char *value)
{
    int count = 0;
    char copy[CFG_STR];
    snprintf(copy, sizeof(copy), "%s", value);
    char *save = NULL;
    for (char *n = strtok_r(copy, ",", &save); n; n = strtok_r(NULL, ",", &save))
        count++;
    return count;
}

/* Which macros act together depends on the clock and the operator, so these are warnings about what could
 * happen. At run time, a list simply stops growing at its limit, and the last
 * mandatory ID stays. */
static void check_macro_lists(const config_t *cfg)
{
    const config_events_t *ev = &cfg->events;
    static const struct { const char *key; size_t offset; size_t count_offset; } LISTS[] = {
        {"initial_ids",   offsetof(config_t, events.initial_ids),   offsetof(config_t, events.n_initial_ids)},
        {"mandatory_ids", offsetof(config_t, events.mandatory_ids), offsetof(config_t, events.n_mandatory_ids)},
        {"tail_messages", offsetof(config_t, events.tail_messages), offsetof(config_t, events.n_tail_messages)},
        {"anxious_ids",   offsetof(config_t, events.anxious_ids),   offsetof(config_t, events.n_anxious_ids)},
        {"kerchunk_ids",  offsetof(config_t, events.kerchunk_ids),  offsetof(config_t, events.n_kerchunk_ids)},
        {"kerchunk_messages", offsetof(config_t, events.kerchunk_messages), offsetof(config_t, events.n_kerchunk_messages)},
    };
    for (size_t l = 0; l < sizeof(LISTS) / sizeof(LISTS[0]); l++) {
        int most = *(const int *)((const char *)cfg + LISTS[l].count_offset);
        for (int i = 0; i < cfg->nmacros; i++)
            for (int j = 0; j < cfg->macros[i].nsets; j++) {
                const config_override_t *o = &cfg->macros[i].sets[j];
                if (o->offset == LISTS[l].offset && o->op == OVERRIDE_ADD)
                    most += count_names(o->value);
            }
        if (most > CFG_MAX_ID_ROTATION)
            LOGW("config: macros: += could put more than %d names in %s; any past that are left out\n",
                 CFG_MAX_ID_ROTATION, LISTS[l].key);
    }

    for (int i = 0; i < cfg->nmacros; i++)
        for (int j = 0; j < cfg->macros[i].nsets; j++) {
            const config_override_t *o = &cfg->macros[i].sets[j];
            if (o->offset != offsetof(config_t, events.mandatory_ids))
                continue;
            if (o->op == OVERRIDE_SET && !o->value[0])
                LOGW("config: macros.%s: mandatory_ids= leaves no mandatory ID, so it will use impolite_id\n",
                     cfg->macros[i].name);
            if (o->op != OVERRIDE_REMOVE)
                continue;
            int kept = 0;
            for (int n = 0; n < ev->n_mandatory_ids; n++) {
                char list[CFG_STR + 2];
                char want[CFG_NAME_STR + 2];
                snprintf(list, sizeof(list), ",%s,", o->value);
                snprintf(want, sizeof(want), ",%s,", ev->mandatory_ids[n]);
                if (!strstr(list, want))
                    kept++;
            }
            if (ev->n_mandatory_ids > 0 && kept == 0)
                LOGW("config: macros.%s: mandatory_ids-= would remove every ID; the last one stays\n",
                     cfg->macros[i].name);
        }
}

/* Where the settings being checked come from: NULL for the file as written, or a
 * macro, whose settings are checked as they'd be after it executes. */
static const char *s_where;

#define USER(key, kind, n, type, name) {#key, offsetof(config_dtmf_t, key), NULL, kind, n, type, name}
/* Control op numbers are ACC's where the function matches. */
#define CTRL(code, kind, n, type, name) \
    {"control_op_prefix + " code, offsetof(config_dtmf_t, control_op_prefix), code, kind, n, type, name}
const config_dtmf_code_t CONFIG_DTMF_CODES[] = {
    USER(time_code,        CODE_WHOLE,   0, COMMAND_TIME,          "time"),
    USER(stats_code,       CODE_WHOLE,   0, COMMAND_STATS,         "usage"),
    USER(echo_code,        CODE_WHOLE,   0, COMMAND_ECHO,          "echo test"),
    USER(link_on_code,     CODE_WHOLE,   0, COMMAND_LINK_ON,       "link on"),
    USER(link_off_code,    CODE_WHOLE,   0, COMMAND_LINK_OFF,      "link off"),
    USER(link_rx_code,     CODE_WHOLE,   0, COMMAND_LINK_RX,       "link receive only"),
    USER(link_status_code, CODE_WHOLE,   0, COMMAND_LINK_STATUS,   "link status"),
    CTRL("00",             CODE_WHOLE,   0, COMMAND_REPEATER_UP,   "repeater up"),
    CTRL("01",             CODE_WHOLE,   0, COMMAND_REPEATER_DOWN, "repeater down"),
    CTRL("11",             CODE_WHOLE,   0, COMMAND_USER_ON,       "user commands on"),
    CTRL("12",             CODE_WHOLE,   0, COMMAND_USER_OFF,      "user commands off"),
    USER(regen_code,       CODE_CAPTURE, 0, COMMAND_REGEN,         "regen"),
    USER(pad_test_prefix,  CODE_CAPTURE, 0, COMMAND_PAD_TEST,      "DTMF test +"),
    USER(read_prefix,      CODE_KEYS,    2, COMMAND_READ,          "read"),
    CTRL("33",             CODE_KEYS,    1, COMMAND_FORCE_ID,      "force ID"),
    CTRL("19",             CODE_KEYS,    3, COMMAND_MACRO,         "macro"),
    /* 8x: test and diagnostics */
    CTRL("80",             CODE_KEYS,   10, COMMAND_TEST_TONE,     "test tone"),
};
#undef USER
#undef CTRL
const size_t CONFIG_NDTMF_CODES = sizeof(CONFIG_DTMF_CODES) / sizeof(CONFIG_DTMF_CODES[0]);

const char *config_dtmf_code(const config_dtmf_t *d, size_t i, char buf[CFG_DTMF_CODE_STR])
{
    const config_dtmf_code_t *c = &CONFIG_DTMF_CODES[i];
    const char *setting = (const char *)d + c->offset;
    if (!c->op_code)
        return setting;
    if (!setting[0])
        return "";
    snprintf(buf, CFG_DTMF_CODE_STR, "%s%s", setting, c->op_code);
    return buf;
}

#define WHERE_FMT "%s%s"
#define WHERE_ARGS s_where ? s_where : "", s_where ? ": " : ""

/* Rules between settings, so they apply to every combination a macro can make. */
static void check_consistency(const config_t *cfg)
{
    const config_events_t *ev = &cfg->events;

    const config_dtmf_code_t *CODES = CONFIG_DTMF_CODES;
    const size_t NCODES = CONFIG_NDTMF_CODES;
    char codes[NCODES][CFG_DTMF_CODE_STR];
    for (size_t i = 0; i < NCODES; i++) {
        char buf[CFG_DTMF_CODE_STR];
        snprintf(codes[i], sizeof(codes[i]), "%s", config_dtmf_code(&cfg->dtmf, i, buf));
    }
#define CODE(i) (codes[i])
    for (size_t i = 0; i < NCODES; i++) {
        const char *code = CODE(i);
        /* # and D are the cancel and enter keys, so a code could never be typed. */
        if (code[strspn(code, "0123456789*ABC")])
            cfg_err(WHERE_FMT "dtmf.%s: '%s' can only use 0-9, *, A, B and C\n", WHERE_ARGS, CODES[i].key, code);
        /* Only the pad test and the read prefix may be one key: a one-key code takes
         * that key away from every other code. */
        if (CODES[i].type != COMMAND_PAD_TEST && CODES[i].type != COMMAND_READ && strlen(code) == 1)
            cfg_err(WHERE_FMT "dtmf.%s: '%s' must be at least 2 keys\n", WHERE_ARGS, CODES[i].key, code);
        /* A leading * is the unmute key, so no code may start with it. */
        if (code[0] == '*' && !CODES[i].op_code)
            cfg_err(WHERE_FMT "dtmf.%s: '%s' cannot start with *, which is the unmute key\n", WHERE_ARGS,
                    CODES[i].key, code);
        for (size_t j = 0; j < i; j++)
            if (code[0] && strcmp(code, CODE(j)) == 0)
                cfg_err(WHERE_FMT "dtmf.%s: '%s' is already used by dtmf.%s\n", WHERE_ARGS,
                        CODES[i].key, code, CODES[j].key);
    }
    for (size_t i = 0; i < NCODES; i++) {
        const char *own = CODE(i);
        if (!own[0])
            continue;
        /* A capture code takes every key after it, and a code + keys the keys after it,
         * so no other code can start with one. */
        if (CODES[i].kind != CODE_WHOLE) {
            for (size_t j = 0; j < NCODES; j++)
                if (j != i && strcmp(CODE(j), own) != 0 && strncmp(CODE(j), own, strlen(own)) == 0)
                    cfg_err(WHERE_FMT "dtmf.%s: '%s' starts with dtmf.%s '%s', which takes %s after it\n",
                            WHERE_ARGS, CODES[j].key, CODE(j), CODES[i].key, own,
                            CODES[i].kind == CODE_CAPTURE ? "every key"
                            : CODES[i].nkeys == 1 ? "the key" : "the two keys");
        }
    }
    /* The prefix sets aside everything after it for control op codes, today's and
     * those to come, so no user code may start with it. */
    const char *prefix = cfg->dtmf.control_op_prefix;
    if (prefix[0] == '*')
        cfg_err(WHERE_FMT "dtmf.control_op_prefix: '%s' cannot start with *, which is the unmute key\n",
                WHERE_ARGS, prefix);
    for (size_t i = 0; prefix[0] && i < NCODES; i++)
        if (!CODES[i].op_code && strncmp(CODE(i), prefix, strlen(prefix)) == 0)
            cfg_err(WHERE_FMT "dtmf.%s: '%s' starts with dtmf.control_op_prefix '%s'\n",
                    WHERE_ARGS, CODES[i].key, CODE(i), prefix);
#undef CODE
    if (cfg->dtmf.mute_hang_ms >= cfg->dtmf.interdigit_ms)
        cfg_err(WHERE_FMT "dtmf.mute_hang_ms (%d) must be less than dtmf.interdigit_ms (%d)\n", WHERE_ARGS,
                cfg->dtmf.mute_hang_ms, cfg->dtmf.interdigit_ms);

    if (ev->n_anxious_ids && cfg->timers.id_anxious >= cfg->timers.id_interval)
        cfg_err(WHERE_FMT "timers.id_anxious (%g) must be less than timers.id_interval (%g)\n", WHERE_ARGS,
                cfg->timers.id_anxious, cfg->timers.id_interval);
}

/* Settings that are legal but worth a second look. For a macro, only what it
 * changes: the file's own settings have already had their say. */
static bool message_uses(const config_t *cfg, const char *name, int type)
{
    const config_message_t *m = name[0] ? config_find_message(cfg, name) : NULL;
    for (int i = 0; m && i < m->nelements; i++)
        if ((int)m->elements[i].type == type)
            return true;
    return false;
}

/* Does any ID other than the impolite one use this kind of part? */
static bool id_uses(const config_t *cfg, int type)
{
    const config_events_t *ev = &cfg->events;
    for (int i = 0; i < ev->n_initial_ids; i++)
        if (message_uses(cfg, ev->initial_ids[i], type))
            return true;
    for (int i = 0; i < ev->n_mandatory_ids; i++)
        if (message_uses(cfg, ev->mandatory_ids[i], type))
            return true;
    for (int i = 0; i < ev->n_anxious_ids; i++)
        if (message_uses(cfg, ev->anxious_ids[i], type))
            return true;
    for (int i = 0; i < ev->n_kerchunk_ids; i++)
        if (message_uses(cfg, ev->kerchunk_ids[i], type))
            return true;
    return false;
}

static bool cw_id_fast(const config_t *c)
{
    return c->audio.morse_wpm > 20
        && (id_uses(c, ELEM_CW) || message_uses(c, c->events.impolite_id, ELEM_CW));
}
static bool cw_id_silent(const config_t *c)     { return c->audio.morse_level == 0.0 && id_uses(c, ELEM_CW); }
static bool voice_id_silent(const config_t *c)
{
    return c->audio.voice_level == 0.0
        && (id_uses(c, ELEM_VOICE) || message_uses(c, c->events.impolite_id, ELEM_VOICE));
}
static bool impolite_silent(const config_t *c)
{
    return c->audio.impolite_morse_level == 0.0 && message_uses(c, c->events.impolite_id, ELEM_CW);
}

/* Settings that are legal but worth a second look. For a macro, only what it
 * changes: the file's own settings have already had their say. The ID warnings
 * cite US rules; elsewhere they may not apply, so they don't stop a start. */
static bool warning_from_keyup(const config_t *c)
{
    return c->timers.timeout_warning > 0.0 && c->timers.timeout > 0.0
        && c->timers.timeout_warning >= c->timers.timeout;
}

static void warn_settings(const config_t *cfg, const config_t *base)
{
#define NEWLY(member, test) (cfg->member test && !(base && base->member test))
#define NEWLY_P(pred) (pred(cfg) && !(base && pred(base)))
    if (NEWLY(timers.timeout, == 0.0))
        LOGW("config: " WHERE_FMT "timers.timeout is 0: a local carrier can hold the transmitter on with no limit\n",
             WHERE_ARGS);
    if (NEWLY_P(warning_from_keyup))
        LOGW("config: " WHERE_FMT "timers.timeout_warning (%g s) is not shorter than timers.timeout: "
             "the warning plays from the key-up\n", WHERE_ARGS, cfg->timers.timeout_warning);
    if (cfg->link.enabled && NEWLY(timers.link_timeout, == 0.0))
        LOGW("config: " WHERE_FMT "timers.link_timeout is 0: the link can hold the transmitter on with no limit\n",
             WHERE_ARGS);
    if (NEWLY(timers.id_interval, > 600.0))
        LOGW("config: " WHERE_FMT "timers.id_interval is %g s; in the US the limit is 10 minutes (FCC 97.119(a))\n",
             WHERE_ARGS, cfg->timers.id_interval);
    if (NEWLY_P(cw_id_fast))
        LOGW("config: " WHERE_FMT "audio.morse_wpm is %d and an ID uses CW; in the US an automatic CW ID "
             "may not exceed 20 wpm (FCC 97.119(b)(1))\n", WHERE_ARGS, cfg->audio.morse_wpm);
    if (NEWLY(audio.controller_gain, == 0.0))
        LOGW("config: " WHERE_FMT "audio.controller_gain is 0: IDs and all other controller audio are silent\n",
             WHERE_ARGS);
    if (NEWLY_P(cw_id_silent))
        LOGW("config: " WHERE_FMT "audio.morse_level is 0: CW IDs are silent\n", WHERE_ARGS);
    if (NEWLY_P(voice_id_silent))
        LOGW("config: " WHERE_FMT "audio.voice_level is 0: voice IDs are silent\n", WHERE_ARGS);
    if (NEWLY_P(impolite_silent))
        LOGW("config: " WHERE_FMT "audio.impolite_morse_level is 0: the impolite ID is silent\n", WHERE_ARGS);
#undef NEWLY_P
#undef NEWLY
}

/* The sockets take numeric IPv4 addresses only, so a name would stop the start. */
static void check_address(const char *path, const char *value)
{
    struct in_addr a;
    if (value[0] && inet_pton(AF_INET, value, &a) != 1)
        cfg_err("%s: '%s' must be an IPv4 address, such as 127.0.0.1\n", path, value);
}

typedef struct {
    const entries_t *es;
    const config_t  *cfg;
} ref_check_t;

static bool check_ref(void *arg, const char *section, const char *key, const char *name)
{
    const ref_check_t *r = arg;
    const entry_t *e = entry_find(r->es, section, key);
    s_line = e ? e->line : 0;
    char path[96];
    make_path(path, sizeof(path), section, key);
    check_message_ref(r->cfg, path, name);
    return false;
}

static bool ctcss_tone(double hz)
{
    return fm_ctcss_index(hz) >= 0;
}

/* The combinations in the manual, Radio interface: each error is one that cannot work.
 * A setting that rx_access does not use is a warning, and is set to -1. */
static void validate_rbnano(config_rbnano_t *c)
{
    static const char *const ACCESS[] = {"cos", "ctcss", "or", "and"};
    bool use_cos = c->rx_access != RX_ACCESS_CTCSS, use_tone = c->rx_access != RX_ACCESS_COS;

    if (c->rx_audio < 0)
        cfg_err("rb-nano.rx_audio is required: flat or processed\n");
    if (!use_cos && c->rx_carrier >= 0)
        LOGW("config: rb-nano.rx_carrier is set, but rx_access = ctcss does not use it\n");
    if (!use_tone && c->rx_tone >= 0)
        LOGW("config: rb-nano.rx_tone is set, but rx_access = cos does not use it\n");
    if (use_tone && c->rx_tone < 0)
        cfg_err("rb-nano.rx_tone is required with rx_access = %s: input or decode\n",
                ACCESS[c->rx_access]);
    c->rx_carrier = !use_cos ? -1 : c->rx_carrier < 0 ? RX_CARRIER_COS : c->rx_carrier;
    if (!use_tone)
        c->rx_tone = -1;

    if (c->rx_audio == AUDIO_PROCESSED && c->rx_carrier == RX_CARRIER_NOISE)
        cfg_err("rb-nano.rx_carrier = noise needs rx_audio = flat: processed audio has no noise\n");
    if (c->rx_carrier == RX_CARRIER_NOISE && c->rx_noise_ref == 0)
        cfg_err("rb-nano.rx_noise_ref is required with rx_carrier = noise: measure it with usrp-rc --rx-level\n");
    if (c->rx_audio == AUDIO_PROCESSED && c->rx_tone == RX_TONE_DECODE)
        cfg_err("rb-nano.rx_tone = decode needs rx_audio = flat: processed audio has no tone\n");
    if (c->rx_tone == RX_TONE_DECODE && !ctcss_tone(c->rx_tone_hz))
        cfg_err("rb-nano.rx_tone_hz: %.1f is not a CTCSS tone\n", c->rx_tone_hz);

    if (c->tx_tone != TX_TONE_NONE && !ctcss_tone(c->tx_tone_hz))
        cfg_err("rb-nano.tx_tone_hz: %.1f is not a CTCSS tone\n", c->tx_tone_hz);
    if (c->tx_audio < 0)
        cfg_err("rb-nano.tx_audio is required: flat or processed\n");
    if (c->tx_tone == TX_TONE_MAIN && c->tx_audio == AUDIO_PROCESSED)
        cfg_err("rb-nano.tx_tone = main needs tx_audio = flat: a microphone input removes the tone\n");
    if (c->tx_ste != TX_STE_NONE && c->tx_tone == TX_TONE_NONE)
        cfg_err("rb-nano.tx_ste needs a generated tone: tx_tone = main or aux\n");
    if (c->tx_chicken_ms % 20 != 0)
        cfg_err("rb-nano.tx_chicken_ms: %d is not a multiple of 20 ms\n", c->tx_chicken_ms);

    /* tx_limit: a level in dBFS, 0 = off (no level can be 0), or not set: the most. */
    double max_db = config_tx_limit_max_db(c);
    c->tx_limit_off = c->tx_limit == 0.0;
    c->tx_limit_db = isnan(c->tx_limit) || c->tx_limit_off ? max_db : c->tx_limit;
    if (!c->tx_limit_off && c->tx_limit_db > max_db + 0.005)
        cfg_err("rb-nano.tx_limit: %.2f dBFS is above %.2f dBFS, the most that leaves the "
                "clipper its 2 dB%s; 0 = off\n", c->tx_limit_db, max_db,
                c->tx_tone == TX_TONE_MAIN ? " and the CTCSS tone its share" : "");
    if (c->tx_limit_off)
        LOGW("config: rb-nano.tx_limit = 0: no clipper. Loud audio can clip the DAC and "
             "overdeviate the transmitter\n");
}

double config_tx_limit_max_db(const config_rbnano_t *c)
{
    double share = c->tx_tone == TX_TONE_MAIN ? c->tx_tone_level : 0.0;
    return -2.0 + 20.0 * log10(1.0 - share);
}

static void validate(const entries_t *es, const config_t *cfg)
{
    const config_events_t *ev = &cfg->events;

    check_address("mmdvm.local_address", cfg->mmdvm.local_address);
    check_address("mmdvm.rpt_address", cfg->mmdvm.rpt_address);
    if (cfg->link.jitter_prefill_ms % 20 != 0)
        cfg_err("link.jitter_prefill_ms: %d is not a multiple of 20 ms\n", cfg->link.jitter_prefill_ms);
    if (cfg->link.enabled) {
        if (cfg->link.remote_host[0] == '\0')
            cfg_err("link.remote_host is required (or set link.enabled = false)\n");
        check_address("link.remote_host", cfg->link.remote_host);
        check_address("link.bind_address", cfg->link.bind_address);
        if (cfg->link.codec == LINK_CODEC_OPUS && cfg->link.opus_frame_ms != 20
            && cfg->link.opus_frame_ms != 40 && cfg->link.opus_frame_ms != 60)
            cfg_err("link.opus_frame_ms must be 20, 40, or 60\n");
        /* A USRP Opus packet carries at most USRP_OPUS_MAX_BYTES of audio. */
        long frame_bytes = (long)cfg->link.opus_bitrate * cfg->link.opus_frame_ms / 8000;
        if (cfg->link.codec == LINK_CODEC_OPUS && frame_bytes > (long)USRP_OPUS_MAX_BYTES)
            cfg_err("link.opus_bitrate %d at %d ms frames is %ld bytes a frame, over the %u-byte "
                    "limit; lower one of them\n", cfg->link.opus_bitrate, cfg->link.opus_frame_ms,
                    frame_bytes, USRP_OPUS_MAX_BYTES);
    }

    message_refs(cfg, check_ref, &(ref_check_t){es, cfg});
    if (!ev->impolite_id[0])
        cfg_err("events.impolite_id is required: it's the ID of last resort if mandatory_ids is empty\n");

    /* One level only: a referenced message refers to nothing, so nothing can loop. */
    for (int i = 0; i < cfg->nmessages; i++) {
        const config_message_t *m = &cfg->messages[i];
        s_line = m->line;
        for (int j = 0; j < m->nelements; j++) {
            const config_elem_t *el = &m->elements[j];
            for (int w = 0; el->type == ELEM_VOICE && w < el->n_voice_words; w++) {
                const config_message_t *t = config_find_message(cfg, el->voice_words[w].clip);
                if (el->voice_words[w].var == VOICE_VAR_MESSAGE && t && message_refers(t, false))
                    cfg_err("messages.%s: {msg:%s} refers to a message that refers to another; only one level\n",
                            m->name, t->name);
            }
        }
    }
    /* A fallback plays in place of a producer's words, so it can't use any itself. */
    for (int i = 0; i < cfg->external.nproducers; i++) {
        const config_producer_t *p = &cfg->external.producers[i];
        const config_message_t *fm = p->fallback[0] ? config_find_message(cfg, p->fallback) : NULL;
        const entry_t *e = entry_find(es, EXTERNAL_SECTION, p->name);
        s_line = e ? e->line : 0;
        if (fm && message_refers(fm, true))
            cfg_err("external.%s: the fallback '%s' can't contain {msg:} or {producer.field}\n",
                    p->name, p->fallback);
    }
    s_line = 0;

    int before = s_errors;
    check_consistency(cfg);
    warn_settings(cfg, NULL);

    /* Each macro on its own, over the file's settings. One that clashes only with
     * another isn't caught, but each on its own must work. Skipped if the file itself
     * is inconsistent, or every macro repeats it. */
    if (s_errors == before && cfg->nmacros > 0) {
        config_t *open = malloc(sizeof(*open));
        if (open) {
            char where[64];
            for (int i = 0; i < cfg->nmacros; i++) {
                *open = *cfg;
                for (int j = 0; j < cfg->macros[i].nsets; j++)
                    config_apply_override(open, &cfg->macros[i].sets[j]);
                snprintf(where, sizeof(where), "macros.%s", cfg->macros[i].name);
                s_where = where;
                check_consistency(open);
                warn_settings(open, cfg);
                s_where = NULL;
            }
            free(open);
        }
    }

    check_macro_lists(cfg);

    for (int i = 0; i < cfg->nmacros; i++) {
        bool used = cfg->macros[i].id >= 0;
        for (int j = 0; j < cfg->nschedule; j++)
            used |= cfg->schedule[j].macro == i;
        if (!used)
            LOGW("config: macros.%s: no id= and not in [schedule]: nothing executes it\n", cfg->macros[i].name);
    }

    /* The count can be set by a macro as well as the messages, so this only
     * warns when no combination could ever play one. */
    bool tail_used = ev->n_tail_messages > 0, tail_counted = cfg->timers.tail_every > 0;
    for (int i = 0; i < cfg->nmacros; i++)
        for (int j = 0; j < cfg->macros[i].nsets; j++) {
            const config_override_t *o = &cfg->macros[i].sets[j];
            if (o->offset == offsetof(config_t, events.tail_messages) && o->value[0])
                tail_used = true;
            if (o->offset == offsetof(config_t, timers.tail_every) && *(const int *)o->value > 0)
                tail_counted = true;
        }
    if (tail_used && !tail_counted)
        LOGW("config: a tail message is set, but timers.tail_every is 0, so it won't play\n");

    /* Not an error, as impolite_id covers it. Misspelling the key can't land here --
     * that's already an unknown-setting error. */
    if (ev->n_mandatory_ids == 0)
        LOGW("config: events.mandatory_ids is empty -- mandatory IDs will use events.impolite_id\n");
}

/* ── public ─────────────────────────────────────────────────────────────── */

int config_load(config_t *cfg, const char *path)
{
    config_defaults(cfg);
    s_errors = 0;
    s_line = 0;
    s_file = NULL;

    entries_t es = {0};
    if (read_entries(path, &es) != 0) {
        LOGE("config: cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }

    read_settings(&es, cfg);
    read_external(&es, cfg);
    check_callsign(&es, cfg);
    log_set_level(cfg->log.level);

    load_tone_catalog(cfg);
    load_builtin_messages(cfg);
    read_messages(&es, cfg, false);
    read_macros(&es, cfg);
    read_schedule(&es, cfg);

    if (cfg->radio.interface == RADIO_RBNANO)
        validate_rbnano(&cfg->rbnano);
    validate(&es, cfg);
    entries_free(&es);
    return s_errors ? -1 : 0;
}

static bool names_message(void *arg, const char *section, const char *key, const char *name)
{
    (void)section;
    (void)key;
    return strcmp(name, (const char *)arg) == 0;
}

static bool message_in_use(const config_t *cfg, const char *name)
{
    return message_refs(cfg, names_message, (void *)name);
}

void config_prune_messages(config_t *cfg)
{
    int kept = 0;
    for (int i = 0; i < cfg->nmessages; i++) {
        if (!message_in_use(cfg, cfg->messages[i].name)) {
            LOGD("config: message '%s' isn't used, not keeping it\n", cfg->messages[i].name);
            continue;
        }
        if (kept != i)
            cfg->messages[kept] = cfg->messages[i];
        kept++;
    }
    cfg->nmessages = kept;
    if (kept > 0) {
        config_message_t *fit = realloc(cfg->messages, (size_t)kept * sizeof(*fit));
        if (fit) {
            cfg->messages = fit;
            cfg->messages_cap = kept;
        }
    }
}

void config_free(config_t *cfg)
{
    free(cfg->messages);
    cfg->messages = NULL;
    cfg->nmessages = 0;
    cfg->messages_cap = 0;
}

const config_message_t *config_find_message(const config_t *cfg, const char *name)
{
    if (!name || !name[0])
        return NULL;
    for (int i = 0; i < cfg->nmessages; i++) {
        if (strcmp(cfg->messages[i].name, name) == 0)
            return &cfg->messages[i];
    }
    return NULL;
}
