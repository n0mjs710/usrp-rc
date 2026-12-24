#include "config.h"
#include "clips.h"
#include "crx.h"
#include "audio.h"
#include "ini.h"
#include "fm_dsp.h"
#include "lpc.h"
#include "log.h"
#include "usrp_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <strings.h>
#include <stddef.h>
#include <errno.h>
#include <ctype.h>
#include <arpa/inet.h>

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
    const char        *def;       /* the default, as the file writes it; NULL = empty or 0,
                                   * and for FT_ENUM not set (-1) */
} field_t;

static const char *const CODEC_CHOICES[]  = {"pcm", "opus", NULL};       /* link_codec_t order */
static const char *const AUTO_OFF_CHOICES[] = {"idle", "absolute", NULL};  /* link_auto_off_mode_t order */
static const char *const LINK_MODE_CHOICES[] = {"off", "rx", "tx", NULL};  /* link_mode_t order */

#define EV(m) offsetof(config_events_t, m)
static const struct { const char *log; size_t reply, ct; } LINK_MODES[] = {
    [LINK_MODE_OFF] = {"OFF",     EV(link_off_message), EV(ct_link_off_message)},
    [LINK_MODE_RX]  = {"RX ONLY", EV(link_rx_message),  EV(ct_link_rx_message)},
    [LINK_MODE_TX]  = {"ON (TX)", EV(link_on_message),  EV(ct_link_on_message)},
};
#undef EV
static const char *const LEVEL_CHOICES[]  = {"error", "warn", "info", "debug", NULL};
static const char *const INTERFACE_CHOICES[] = {"mmdvm", "rb-nano", NULL};
static const char *const AUDIO_CHOICES[]     = {"flat", "processed", NULL};
static const char *const RX_CARRIER_CHOICES[] = {"cos", "noise", NULL};
static const char *const RX_ACCESS_CHOICES[] = {"cos", "ctcss", "or", "and", NULL};
static const char *const RX_TONE_CHOICES[]   = {"input", "decode", NULL};
static const char *const TX_OUTPUT_CHOICES[] = {"main", "aux", NULL};
static const char *const TX_TONE_CHOICES[]   = {"none", "main", "aux", NULL};
static const char *const TX_STE_CHOICES[]    = {"none", "chicken", "reverse", "reverse_180", NULL};

#define MEMBER_SIZE(type, m) sizeof(((type *)0)->m)
#define FIELD(sec, k, ft, m, lo, hi, def) \
    {sec, k, ft, offsetof(config_t, m), MEMBER_SIZE(config_t, m), lo, hi, NULL, 0, def}
#define STR(sec, k, m, def)          FIELD(sec, k, FT_STR, m, 0, 0, def)
#define PORT(sec, k, m, def)         FIELD(sec, k, FT_PORT, m, 0, 0, def)
#define BOOL(sec, k, m, def)         FIELD(sec, k, FT_BOOL, m, 0, 0, def)
#define INT(sec, k, m, lo, hi, def)  FIELD(sec, k, FT_INT, m, lo, hi, def)
#define DBL(sec, k, m, lo, hi, def)  FIELD(sec, k, FT_DOUBLE, m, lo, hi, def)
#define CHOICE(sec, k, ft, m, c, def) \
    {sec, k, ft, offsetof(config_t, m), MEMBER_SIZE(config_t, m), 0, 0, c, 0, def}
#define NAMES(k, m, cnt) \
    {"events", k, FT_NAME_LIST, offsetof(config_t, m), MEMBER_SIZE(config_t, m), 0, 0, NULL, \
     offsetof(config_t, cnt), NULL}

static const field_t FIELDS[] = {
    STR("",       "callsign",    callsign, NULL),
    STR("",       "comment",     comment,  NULL),
    CHOICE("log", "level",       FT_STR,  log.level,   LEVEL_CHOICES, "info"),

    CHOICE("radio", "interface", FT_ENUM, radio.interface, INTERFACE_CHOICES, "mmdvm"),

    CHOICE("rb-nano", "rx_audio",   FT_ENUM, rbnano.rx_audio,   AUDIO_CHOICES, NULL),
    CHOICE("rb-nano", "rx_access",  FT_ENUM, rbnano.rx_access,  RX_ACCESS_CHOICES, "cos"),
    CHOICE("rb-nano", "rx_carrier", FT_ENUM, rbnano.rx_carrier, RX_CARRIER_CHOICES, NULL),
    CHOICE("rb-nano", "rx_tone",    FT_ENUM, rbnano.rx_tone,    RX_TONE_CHOICES, NULL),
    DBL("rb-nano", "rx_tone_hz",       rbnano.rx_tone_hz, 0, 300, NULL),
    DBL("rb-nano", "rx_noise_ref",     rbnano.rx_noise_ref, -120, 0, NULL),
    DBL("rb-nano", "rx_noise_open",    rbnano.rx_noise_open, 0, 60, "5"),
    DBL("rb-nano", "rx_noise_close",   rbnano.rx_noise_close, -60, 0, "-3"),
    DBL("rb-nano", "rx_noise_strong",  rbnano.rx_noise_strong, 0, 60, "3"),
    INT("rb-nano", "rx_noise_tail_ms", rbnano.rx_noise_tail_ms, 0, 2000, "250"),
    INT("rb-nano", "rx_tone_tail_ms",  rbnano.rx_tone_tail_ms, 0, 2000, "200"),
    STR("rb-nano", "smeter_scale",     rbnano.smeter_scale_text, "5 9.5 12.5 15.5 19 22 26 28.5 31 44"),
    DBL("rb-nano", "rx_boost_db",      rbnano.rx_boost_db, 0, 6, "0"),
    DBL("rb-nano", "rx_gain",          rbnano.rx_gain, 0, 10, "1.0"),
    CHOICE("rb-nano", "tx_output",  FT_ENUM, rbnano.tx_output,  TX_OUTPUT_CHOICES, "main"),
    CHOICE("rb-nano", "tx_tone",    FT_ENUM, rbnano.tx_tone,    TX_TONE_CHOICES, "none"),
    DBL("rb-nano", "tx_tone_hz",       rbnano.tx_tone_hz, 0, 300, NULL),
    DBL("rb-nano", "tx_tone_level",    rbnano.tx_tone_level, 0.03, 0.3, "0.1"),
    CHOICE("rb-nano", "tx_ste",     FT_ENUM, rbnano.tx_ste,     TX_STE_CHOICES, "none"),
    INT("rb-nano", "tx_chicken_ms",    rbnano.tx_chicken_ms, 20, 1000, "200"),
    CHOICE("rb-nano", "tx_audio",   FT_ENUM, rbnano.tx_audio,   AUDIO_CHOICES, NULL),
    DBL("rb-nano", "tx_limit",         rbnano.tx_limit, -30, 0, NULL),
    DBL("rb-nano", "tx_level_db",      rbnano.tx_level_db, -30, 0, "0"),

    STR("mmdvm",  "local_address", mmdvm.local_address, "127.0.0.1"),
    PORT("mmdvm", "local_port",    mmdvm.local_port, "4810"),
    STR("mmdvm",  "rpt_address",   mmdvm.rpt_address, "127.0.0.1"),
    PORT("mmdvm", "rpt_port",      mmdvm.rpt_port, "3810"),

    BOOL("link", "enabled",       link.enabled, "true"),
    STR("link",  "remote_host",   link.remote_host, NULL),
    PORT("link", "remote_port",   link.remote_port, "34001"),
    PORT("link", "local_port",    link.local_port, "34002"),
    STR("link",  "bind_address",  link.bind_address, "0.0.0.0"),
    CHOICE("link", "codec", FT_ENUM, link.codec, CODEC_CHOICES, "pcm"),
    INT("link",  "opus_bitrate",  link.opus_bitrate, 4000, 64000, "8000"),
    INT("link",  "opus_frame_ms", link.opus_frame_ms, 20, 60, "60"),
    CHOICE("link", "start_mode", FT_ENUM, link.start_mode, LINK_MODE_CHOICES, "tx"),
    INT("link",  "auto_off_min",  link.auto_off_min, 0, 10080, "0"),
    CHOICE("link", "auto_off_mode", FT_ENUM, link.auto_off_mode, AUTO_OFF_CHOICES, "idle"),
    DBL("link",  "send_gain",     link.send_gain, 0, 10, "1.0"),
    INT("link",  "jitter_prefill_ms", link.jitter_prefill_ms, 0, 300, "40"),
    DBL("link",  "receive_gain",  link.receive_gain, 0, 10, "1.0"),
    STR("link",  "name",          link.name, NULL),
    STR("link",  "passphrase",    link.passphrase, NULL),
    BOOL("link", "ct_by_name",    link.ct_by_name, "true"),

    /* Generous on purpose: these catch typos and nonsense, not unusual sites.
     * Tone and sample scaling clamp to full scale, so >1.0 is legal but clips. */
    DBL("audio",  "controller_gain",      audio.controller_gain, 0, 10, "1.0"),
    INT("audio",  "morse_wpm",            audio.morse_wpm, 5, 60, "20"),
    INT("audio",  "morse_pitch",          audio.morse_pitch, 100, 3400, "700"),
    DBL("audio",  "morse_level",          audio.morse_level, 0, 2, "0.9"),
    DBL("audio",  "impolite_morse_level", audio.impolite_morse_level, 0, 2, "0.3"),
    DBL("audio",  "voice_level",          audio.voice_level, 0, 2, "0.9"),
    DBL("audio",  "synth_level",          audio.synth_level, 0, 2, "0.7"),
    INT("audio",  "synth_clock",          audio.synth_clock, LPC_CLOCK_MIN, LPC_CLOCK_MAX, "8000"),
    DBL("audio",  "tone_level",           audio.tone_level, 0, 2, "0.5"),
    INT("audio",  "voice_gap_ms",         audio.voice_gap_ms, 0, 10000, "150"),
    INT("audio",  "ste_delay_ms",         audio.ste_delay_ms, 0, 2000, "0"),
    INT("audio",  "lead_trim_ms",         audio.lead_trim_ms, 0, 2000, "0"),
    INT("audio",  "keyup_delay_ms",       audio.keyup_delay_ms, 0, 10000, "0"),
    INT("audio",  "message_gap_ms",       audio.message_gap_ms, 0, 10000, "0"),

    DBL("timers", "hang",        timers.hang, 0, 600, "2.5"),
    DBL("timers", "ct_delay",    timers.ct_delay, 0, 60, "0.5"),
    DBL("timers", "kerchunk",    timers.kerchunk, 0, 60, "0.5"),
    DBL("timers", "timeout",     timers.timeout, 0, 3600, "180"),   /* 0 = off */
    DBL("timers", "link_timeout", timers.link_timeout, 0, 3600, "180"),
    DBL("timers", "timeout_warning", timers.timeout_warning, 0, 3600, "20"),   /* 0 = off */
    DBL("timers", "id_interval", timers.id_interval, 1, 86400, "600"),
    DBL("timers", "id_anxious",  timers.id_anxious, 0, 3600, "60"),
    INT("timers", "tail_every",  timers.tail_every, 0, 1000, "0"),
    DBL("timers", "tail_min_interval", timers.tail_min_interval, 0, 86400, "0"),

    BOOL("dtmf", "enabled",       dtmf.enabled, "false"),
    BOOL("dtmf", "user_commands", dtmf.user_commands, "true"),
    BOOL("dtmf", "star_unmute",   dtmf.star_unmute, "false"),
    INT("dtmf",  "min_tone_ms",   dtmf.min_tone_ms, 30, 1000, "40"),
    INT("dtmf",  "max_tone_ms",   dtmf.max_tone_ms, 100, 60000, "3000"),
    INT("dtmf",  "interdigit_ms", dtmf.interdigit_ms, 100, 60000, "2000"),
    INT("dtmf",  "end_of_tx_ms",  dtmf.end_of_tx_ms, 100, 600000, "4000"),
    INT("dtmf",  "mute_hang_ms",  dtmf.mute_hang_ms, 0, 60000, "1500"),
    STR("dtmf",  "cover_message", dtmf.cover_message, "dtmf_cover"),
    STR("dtmf",  "pad_test_prefix", dtmf.pad_test_prefix, "5"),
    STR("dtmf",  "time_code",     dtmf.time_code, "39"),
    STR("dtmf",  "stats_code",    dtmf.stats_code, "38"),
    STR("dtmf",  "smeter_code",   dtmf.smeter_code, "37"),
    STR("dtmf",  "echo_code",     dtmf.echo_code, "30"),
    STR("dtmf",  "link_on_code",  dtmf.link_on_code, "72"),
    STR("dtmf",  "link_off_code", dtmf.link_off_code, "73"),
    STR("dtmf",  "link_rx_code",  dtmf.link_rx_code, "71"),
    STR("dtmf",  "link_status_code", dtmf.link_status_code, "70"),
    STR("dtmf",  "control_op_prefix", dtmf.control_op_prefix, "123"),
    STR("dtmf",  "regen_code",    dtmf.regen_code, "31"),
    STR("dtmf",  "read_prefix",   dtmf.read_prefix, "4"),
    INT("dtmf",  "regen_tone_ms", dtmf.regen_tone_ms, 40, 1000, "100"),
    INT("dtmf",  "regen_gap_ms",  dtmf.regen_gap_ms, 40, 1000, "100"),
    INT("dtmf",  "regen_lead_ms", dtmf.regen_lead_ms, 0, 2000, "200"),
    DBL("dtmf",  "regen_level",   dtmf.regen_level, 0, 1, "0.5"),

    STR("stats", "file", stats.file, STATEDIR "/stats"),
    STR("state", "file", state.file, STATEDIR "/state"),
    STR("crx",   "socket", crx.socket, CRX_SOCKET),
    /* read_external() reads it, with the producers, and checks the path */
    STR("external", "dir", external.dir, "/run/usrp-rc/ext"),

    STR("events", "startup_message",        events.startup_message, NULL),
    NAMES("initial_ids",   events.initial_ids,   events.n_initial_ids),
    NAMES("mandatory_ids", events.mandatory_ids, events.n_mandatory_ids),
    NAMES("anxious_ids",   events.anxious_ids,   events.n_anxious_ids),
    NAMES("kerchunk_ids",  events.kerchunk_ids,  events.n_kerchunk_ids),
    STR("events", "impolite_id",            events.impolite_id, NULL),
    STR("events", "ct_link_on_message",             events.ct_link_on_message, NULL),
    STR("events", "ct_link_message",        events.ct_link_message, NULL),
    STR("events", "ct_link_off_message",    events.ct_link_off_message, NULL),
    STR("events", "ct_link_rx_message",     events.ct_link_rx_message, NULL),
    NAMES("tail_messages", events.tail_messages, events.n_tail_messages),
    NAMES("kerchunk_messages", events.kerchunk_messages, events.n_kerchunk_messages),
    STR("events", "time_message",           events.time_message, "time_readback"),
    STR("events", "stats_message",          events.stats_message, "stats_readback"),
    STR("events", "smeter_message",         events.smeter_message, "smeter_readback"),
    STR("events", "echo_message",           events.echo_message, "echo_reply"),
    STR("events", "echo_cancel_message",    events.echo_cancel_message, "echo_cancel_reply"),
    STR("events", "link_on_message",        events.link_on_message, "link_on_reply"),
    STR("events", "link_off_message",       events.link_off_message, "link_off_reply"),
    STR("events", "link_rx_message",        events.link_rx_message, "link_rx_reply"),
    STR("events", "link_none_message",      events.link_none_message, "link_none_reply"),
    STR("events", "repeater_up_message",    events.repeater_up_message, "repeater_up_reply"),
    STR("events", "user_commands_on_message",  events.user_commands_on_message, "user_commands_on_reply"),
    STR("events", "user_commands_off_message", events.user_commands_off_message, "user_commands_off_reply"),
    STR("events", "repeater_down_message",  events.repeater_down_message, "repeater_down_reply"),
    STR("events", "timeout_message",        events.timeout_message, NULL),
    STR("events", "timeout_cancel_message", events.timeout_cancel_message, NULL),
    STR("events", "timeout_warning_message", events.timeout_warning_message, "timeout_beeps"),
};
#define NFIELDS (sizeof(FIELDS) / sizeof(FIELDS[0]))

static const char *not_in_macro(const field_t *f);

#define MESSAGES_SECTION "messages"
#define MACROS_SECTION "macros"
#define SCHEDULE_SECTION "schedule"
#define EXTERNAL_SECTION "external"
#define LINK_CT_SECTION "link_ct"

static const char *const SECTIONS[] = {
    "log", "radio", "mmdvm", "rb-nano", "link", "audio", "timers", "dtmf", "stats", "state", "crx", "events", MESSAGES_SECTION,
    MACROS_SECTION, SCHEDULE_SECTION,
    EXTERNAL_SECTION, LINK_CT_SECTION, NULL,
};

static const char *const ELEM_TYPES[] = {"cw", "voice", "tone", "dtmf", NULL};

/* Searched in order, like the vocab directories: a working-directory copy
 * for running from a source tree, then the installed one. */
static const char *const TONE_CATALOGS[] = {
    "tones.conf", DATADIR "/tones.conf",
};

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
        ini_err("%s: %s\n", have, why);
        return;
    }

    const field_t *hint = NULL;
    for (size_t i = 0; i < NFIELDS && !hint; i++)
        if (strcmp(FIELDS[i].key, key) == 0)
            hint = &FIELDS[i];
    if (!hint) {
        for (size_t i = 0; i < NFIELDS; i++)
            if (strcmp(FIELDS[i].section, section) == 0 && ini_closer(key, FIELDS[i].key, hint ? hint->key : NULL))
                hint = &FIELDS[i];
    }

    if (hint) {
        char want[96];
        make_path(want, sizeof(want), hint->section, hint->key);
        ini_err("%s: unknown setting (did you mean %s?)\n", have, want);
    } else {
        ini_err("%s: unknown setting\n", have);
    }
}

/* ── field reading ──────────────────────────────────────────────────────── */

static void err_choices(const char *path, const char *got, const char *const *choices)
{
    char list[96] = "";
    size_t used = 0;
    for (int i = 0; choices[i]; i++)
        used += (size_t)snprintf(list + used, sizeof(list) - used, "%s%s", i ? ", " : "", choices[i]);
    ini_err("%s: '%s' is not valid (expected one of: %s)\n", path, got, list);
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

/* A name of a message, a macro or a schedule entry fits in CFG_NAME_STR; else an error. */
static bool name_fits(const char *name, const char *path)
{
    if (strlen(name) < CFG_NAME_STR)
        return true;
    ini_err("%s: '%s' is too long (max %d characters)\n", path, name, CFG_NAME_STR - 1);
    return false;
}

/* A setting that holds one message name, copied into out; else an error. */
static bool read_message_name(const char *value, const char *path, char out[CFG_NAME_STR])
{
    if (!value[0] || strpbrk(value, " \t,")) {
        ini_err("%s: needs one message name\n", path);
        return false;
    }
    if (!name_fits(value, path))
        return false;
    strcpy(out, value);
    return true;
}

/* Names separated by commas into out, up to max of them: an [events] list or a macro's
 * list value. Each problem is an error at path. Returns how many. */
static int parse_names(const char *value, const char *path, int max, char (*out)[CFG_NAME_STR])
{
    char *copy = strdup(value);
    char *save = NULL;
    int count = 0, seen = 0;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        tok += strspn(tok, " \t");
        size_t len = strcspn(tok, " \t");
        if (tok[len + strspn(tok + len, " \t")]) {
            ini_err("%s: '%s' needs commas between names\n", path, tok);
            continue;
        }
        tok[len] = '\0';
        if (!len)
            continue;
        seen++;
        if (name_fits(tok, path) && count < max)
            strcpy(out[count++], tok);
    }
    if (seen > max)
        ini_err("%s: has %d entries (max %d)\n", path, seen, max);
    free(copy);
    return count;
}

static void read_name_list(const char *value, const char *path, const field_t *f, config_t *cfg)
{
    char (*dst)[CFG_NAME_STR] = (char (*)[CFG_NAME_STR])((char *)cfg + f->offset);
    *(int *)((char *)cfg + f->count_offset) = parse_names(value, path, (int)(f->size / CFG_NAME_STR), dst);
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
            ini_err("%s: is too long (max %zu characters)\n", path, f->size - 1);
        } else {
            strcpy((char *)dst, value);
        }
        return;
    }
    case FT_INT: {
        long long v;
        if (!parse_int(value, &v))
            ini_err("%s: '%s' must be a whole number\n", path, value);
        else if ((double)v < f->min || (double)v > f->max)
            ini_err("%s: %lld is out of range (%g to %g)\n", path, v, f->min, f->max);
        else
            *(int *)dst = (int)v;
        return;
    }
    case FT_PORT: {
        long long v;
        if (!parse_int(value, &v))
            ini_err("%s: '%s' must be a whole number\n", path, value);
        else if (v < 1 || v > 65535)
            ini_err("%s: %lld is not a valid port (1 to 65535)\n", path, v);
        else
            *(uint16_t *)dst = (uint16_t)v;
        return;
    }
    case FT_DOUBLE: {
        double v;
        if (!parse_double(value, &v))
            ini_err("%s: '%s' must be a number\n", path, value);
        else if (!(v >= f->min && v <= f->max))
            ini_err("%s: %g is out of range (%g to %g)\n", path, v, f->min, f->max);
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
            ini_err("%s: '%s' must be true or false\n", path, value);
        return;
    case FT_NAME_LIST:
        read_name_list(value, path, f, cfg);
        return;
    }
}

/* Every default comes from FIELDS, read as a line of the file would be, so it is held
 * to the same range. A choice with no default is not set (-1). */
void config_defaults(config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    for (size_t i = 0; i < NFIELDS; i++) {
        const field_t *f = &FIELDS[i];
        if (f->def) {
            char path[96];
            make_path(path, sizeof(path), f->section, f->key);
            read_field(f->def, path, f, cfg);
        } else if (f->type == FT_ENUM) {
            *(int *)((char *)cfg + f->offset) = -1;
        }
    }
    cfg->rbnano.tx_limit = NAN;   /* not set: the most */
}

const char *config_setting(size_t i, const char **section, const char **def)
{
    if (i >= NFIELDS)
        return NULL;
    *section = FIELDS[i].section;
    *def = FIELDS[i].def;
    return FIELDS[i].key;
}

/* Everything read once, at startup. A reload keeps these as they run. */
static bool needs_restart(const field_t *f)
{
    static const char *const SECTIONS_[] = {"radio", "mmdvm", "rb-nano", "stats", "state", "crx", NULL};
    static const char *const KEYS[] = {
        "link.enabled", "link.remote_host", "link.remote_port", "link.local_port", "link.bind_address",
        "link.codec", "link.opus_bitrate", "link.opus_frame_ms", "link.jitter_prefill_ms",
        "link.name", "link.passphrase", "audio.ste_delay_ms", "audio.lead_trim_ms",
        "dtmf.enabled", "dtmf.min_tone_ms", NULL,
    };
    for (int i = 0; SECTIONS_[i]; i++)
        if (strcmp(f->section, SECTIONS_[i]) == 0)
            return true;
    char path[96];
    make_path(path, sizeof(path), f->section, f->key);
    for (int i = 0; KEYS[i]; i++)
        if (strcmp(path, KEYS[i]) == 0)
            return true;
    return false;
}

static bool field_differs(const config_t *a, const config_t *b, const field_t *f)
{
    const char *x = (const char *)a + f->offset, *y = (const char *)b + f->offset;
    return f->type == FT_STR ? strcmp(x, y) != 0 : memcmp(x, y, f->size) != 0;
}

int config_keep_startup(config_t *next, const config_t *running, char *names, size_t n)
{
    int count = 0;
    size_t len = 0;
    if (n)
        names[0] = '\0';
    for (size_t i = 0; i < NFIELDS; i++) {
        const field_t *f = &FIELDS[i];
        if (!needs_restart(f) || !field_differs(next, running, f))
            continue;
        count++;
        if (len < n)
            len += (size_t)snprintf(names + len, n - len, "%s%s.%s", len ? " " : "", f->section, f->key);
        memcpy((char *)next + f->offset, (const char *)running + f->offset, f->size);
    }
    next->rbnano = running->rbnano;   /* and what its load works out */
    return count;
}

bool config_settings_differ(const config_t *a, const config_t *b)
{
    for (size_t i = 0; i < NFIELDS; i++)
        if (field_differs(a, b, &FIELDS[i]))
            return true;
    return false;
}

const char *const *config_sections(void)
{
    return SECTIONS;
}

bool config_setting_info(size_t i, config_setting_info_t *out)
{
    if (i >= NFIELDS)
        return false;
    const field_t *f = &FIELDS[i];
    static const char *const BOOLS[] = {"true", "false", NULL};
    *out = (config_setting_info_t){
        .section = f->section, .key = f->key, .def = f->def,
        .choices = f->type == FT_BOOL ? BOOLS : f->choices,
        .number  = f->type == FT_INT || f->type == FT_DOUBLE || f->type == FT_PORT,
        .min     = f->type == FT_PORT ? 1 : f->min,
        .max     = f->type == FT_PORT ? 65535 : f->max,
        .message = strcmp(f->section, "events") == 0 || strcmp(f->key, "cover_message") == 0,
        .list    = f->type == FT_NAME_LIST,
        .restart = needs_restart(f),
        .in_macro = !not_in_macro(f),
    };
    return true;
}

/* read_NN in [dtmf]: the message the read prefix plays for keys NN. Returns false if
 * the key isn't of that form. */
static bool read_slot(const ini_entry_t *e, config_t *cfg)
{
    const char *k = e->key;
    if (strcmp(e->section, "dtmf") != 0 || strncmp(k, "read_", 5) != 0
        || !isdigit((unsigned char)k[5]) || !isdigit((unsigned char)k[6]) || k[7])
        return false;
    char path[16];
    snprintf(path, sizeof(path), "dtmf.%s", k);
    read_message_name(e->value, path, cfg->dtmf.read_messages[(k[5] - '0') * 10 + (k[6] - '0')]);
    return true;
}

static void read_settings(const ini_t *es, config_t *cfg)
{
    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, MESSAGES_SECTION) == 0 || strcmp(e->section, MACROS_SECTION) == 0
            || strcmp(e->section, SCHEDULE_SECTION) == 0 || strcmp(e->section, EXTERNAL_SECTION) == 0
            || strcmp(e->section, LINK_CT_SECTION) == 0)
            continue;
        ini_line = e->line;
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
    ini_line = 0;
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

/* [link_ct]: name = message, one line per repeater on the reflector. */
static void read_link_ct(const ini_t *es, config_t *cfg)
{
    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, LINK_CT_SECTION) != 0)
            continue;
        ini_line = e->line;
        char path[64];
        snprintf(path, sizeof(path), "link_ct.%s", e->key);
        if (!usrp_valid_name(e->key)) {
            ini_err("%s: a repeater name is 1 to %u letters, digits, '-', '_' or '/'\n",
                    path, USRP_NAME_MAX);
            continue;
        }
        if (cfg->nlink_cts == CFG_MAX_LINK_CTS) {
            ini_err("%s: more than %d repeaters\n", path, CFG_MAX_LINK_CTS);
            continue;
        }
        config_link_ct_t *c = &cfg->link_cts[cfg->nlink_cts];
        if (!read_message_name(e->value, path, c->message))
            continue;
        strcpy(c->name, e->key);
        cfg->nlink_cts++;
    }
    ini_line = 0;
}

const char *config_link_ct(const config_t *cfg, const char *name)
{
    if (!cfg->link.ct_by_name || !name || !name[0])
        return NULL;
    for (int i = 0; i < cfg->nlink_cts; i++)
        if (strcmp(cfg->link_cts[i].name, name) == 0)
            return cfg->link_cts[i].message;
    return NULL;
}

/* [external]: dir, and one line per producer, "lifetime_seconds [fallback_message]".
 * Read before [messages], which name these producers. */
static void read_external(const ini_t *es, config_t *cfg)
{
    config_external_t *x = &cfg->external;
    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, EXTERNAL_SECTION) != 0)
            continue;
        ini_line = e->line;
        char path[64];
        snprintf(path, sizeof(path), "external.%s", e->key);

        if (strcmp(e->key, "dir") == 0) {
            if (e->value[0] != '/' || strlen(e->value) >= sizeof(x->dir))
                ini_err("%s: needs an absolute path, at most %zu characters\n", path, sizeof(x->dir) - 1);
            else
                strcpy(x->dir, e->value);
            continue;
        }
        if (!is_ident(e->key, strlen(e->key)) || strlen(e->key) >= CFG_NAME_STR) {
            ini_err("%s: a producer name is letters, digits and _, at most %d characters\n",
                    path, CFG_NAME_STR - 1);
            continue;
        }
        if (x->nproducers == CFG_MAX_PRODUCERS) {
            ini_err("%s: more than %d producers\n", path, CFG_MAX_PRODUCERS);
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
            ini_err("%s: needs a lifetime in seconds, 1 to 604800, then optionally a message name\n", path);
            continue;
        }
        if (strtok_r(NULL, " \t", &save)) {
            ini_err("%s: after the lifetime, only one message name\n", path);
            continue;
        }
        if (fallback && !name_fits(fallback, path))
            continue;
        p->lifetime_s = (int)secs;
        if (fallback)
            strcpy(p->fallback, fallback);
        x->nproducers++;
    }
    ini_line = 0;
}

const char *config_link_mode_log(link_mode_t m)
{
    return LINK_MODES[m].log;
}

const char *config_link_mode_name(link_mode_t m)
{
    return LINK_MODE_CHOICES[m];
}

const char *config_link_mode_reply(const config_events_t *ev, link_mode_t m)
{
    return (const char *)ev + LINK_MODES[m].reply;
}

const char *config_link_mode_ct(const config_events_t *ev, link_mode_t m)
{
    return (const char *)ev + LINK_MODES[m].ct;
}

const char *config_choice(const char *section, const char *key, int value)
{
    for (size_t i = 0; i < NFIELDS; i++)
        if (FIELDS[i].choices && strcmp(FIELDS[i].section, section) == 0
            && strcmp(FIELDS[i].key, key) == 0)
            return value >= 0 ? FIELDS[i].choices[value] : "-";
    return "?";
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
static void check_callsign(const ini_t *es, config_t *cfg)
{
    const ini_entry_t *e = ini_find(es, "", "callsign");
    if (e)
        ini_line = e->line;
    for (char *p = cfg->callsign; *p; p++) {
        if (!isalnum((unsigned char)*p)) {
            ini_err("callsign: '%s' must be letters and digits only (add /R or REPEATER in the message itself)\n",
                    cfg->callsign);
            break;
        }
        *p = (char)toupper((unsigned char)*p);
    }
    ini_line = 0;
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
        ini_err("%s: more than %d elements (each tone counts as one)\n", path, CFG_MAX_ELEMENTS);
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
        ini_err("%s: cw needs text, e.g. cw: {call}/R\n", path);
        return;
    }

    size_t used = 0;
    const size_t cap = sizeof(elem->cw_text);
    for (char *p = text; *p; ) {
        const char *piece = p;
        size_t len = 1;
        if (strncmp(p, "{call}", 6) == 0) {
            if (!cfg->callsign[0])
                ini_err("%s: uses {call} but no callsign is set\n", path);
            piece = cfg->callsign;
            len = strlen(piece);
            p += 6;
        } else if (*p == '{') {
            ini_err("%s: unknown placeholder in '%s' (only {call} works in cw)\n", path, text);
            return;
        } else {
            p++;
        }
        if (used + len >= cap) {
            ini_err("%s: cw text is too long (max %zu characters)\n", path, cap - 1);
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
        ini_err("%s: more than %d words\n", path, CFG_MAX_VOICE_WORDS);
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
    if (name_fits(clip, path))
        strcpy(w->clip, clip);
}

/* Spell the callsign the way it's spoken: letters are their own clips, digits
 * are ZERO..NINE. */
static void add_voice_callsign(config_elem_t *elem, const char *path, const char *callsign)
{
    for (const char *p = callsign; *p; p++) {
        char letter[2] = {*p, '\0'};
        add_voice_clip(elem, path, isdigit((unsigned char)*p) ? NUMBER_CLIPS[*p - '0'] : letter);
    }
}

static const struct { const char *name; voice_var_t var; } VOICE_VARS[] = {
    {"{time}", VOICE_VAR_TIME},
    {"{ampm}", VOICE_VAR_AMPM},
    {"{greeting}", VOICE_VAR_GREETING},
    {"{day}", VOICE_VAR_DAY},
    {"{date}", VOICE_VAR_DATE},
    {"{year}", VOICE_VAR_YEAR},
    {"{keyups}", VOICE_VAR_KEYUPS},
    {"{keyups_local}", VOICE_VAR_KEYUPS_LOCAL},
    {"{keyups_link}", VOICE_VAR_KEYUPS_LINK},
    {"{minutes}", VOICE_VAR_MINUTES},
    {"{minutes_local}", VOICE_VAR_MINUTES_LOCAL},
    {"{minutes_link}", VOICE_VAR_MINUTES_LINK},
    {"{smeter}", VOICE_VAR_SMETER},
};

const char *config_voice_variable(size_t i)
{
    return i < sizeof(VOICE_VARS) / sizeof(VOICE_VARS[0]) ? VOICE_VARS[i].name : NULL;
}

static voice_var_t voice_var(const char *tok)
{
    for (size_t i = 0; i < sizeof(VOICE_VARS) / sizeof(VOICE_VARS[0]); i++)
        if (strcmp(tok, VOICE_VARS[i].name) == 0)
            return VOICE_VARS[i].var;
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
        ini_err("%s: '%s' is not a producer variable: {producer.field}, letters, digits and _\n",
                path, tok);
        return false;
    }
    snprintf(name, CFG_NAME_STR, "%.*s", (int)(len - 2), tok + 1);
    if (!config_find_producer(cfg, name)) {
        ini_err_missing("%s: '%s' names no producer in [external]\n", path, tok);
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
                ini_err("%s: uses {call} but no callsign is set\n", path);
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
                ini_err("%s: '%s' is not a message reference: {msg:name}\n", path, tok);
            } else if ((w = new_voice_word(elem, path))) {
                w->var = VOICE_VAR_MESSAGE;
                snprintf(w->clip, sizeof(w->clip), "%.*s", (int)(len - 6), tok + 5);
            }
        } else if (strchr(tok, '{')) {
            ini_err("%s: unknown placeholder '%s' (see MANUAL.md 7.7 for the list; each must be its own word)\n",
                    path, tok);
        } else if (parse_voice_gap(tok, &gap_ms)) {
            if (gap_ms > 60000)
                ini_err("%s: pause '%s' is too long (max 60000 ms)\n", path, tok);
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
        ini_err("%s: voice needs at least one word\n", path);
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
    if (n == 0 || n >= sizeof(elem->keys))
        return false;
    for (size_t i = 0; i < n; i++)
        elem->keys[i] = (char)toupper((unsigned char)tok[i]);
    elem->keys[n] = '\0';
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
            ini_err("%s: bad dtmf '%s' (expected keys 0-9 A-D * #, then optionally :ON/OFF in ms and @LEVEL; or _MS for a pause)\n",
                    path, tok);
    }
    if (count == 0)
        ini_err("%s: dtmf needs at least one key, e.g. dtmf: 123#\n", path);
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
            ini_err("%s: bad tone '%s' (expected FREQ:MS, FREQ+FREQ:MS, or _MS for silence; add @LEVEL to set its level)\n",
                    path, tok);
            continue;
        }
        if (!(elem->freq1 >= 0 && elem->freq1 <= 4000) || !(elem->freq2 >= 0 && elem->freq2 <= 4000))
            ini_err("%s: tone '%s': frequency is out of range (0 to 4000 Hz)\n", path, tok);
        if (elem->ms < 1 || elem->ms > 60000)
            ini_err("%s: tone '%s': duration is out of range (1 to 60000 ms)\n", path, tok);
        if (strchr(tok, '@') && !(elem->amp >= 0.0 && elem->amp <= 2.0))
            ini_err("%s: tone '%s': level is out of range (0 to 2)\n", path, tok);
    }
    if (count == 0)
        ini_err("%s: tone needs at least one note, e.g. tone: 660:50\n", path);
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
    part = ini_trim(part);
    if (!part[0]) {
        ini_err("%s: empty segment (expected cw:, voice:, tone: or dtmf:)\n", path);
        return;
    }
    char *colon = strchr(part, ':');
    size_t word_len = strcspn(part, " \t:");
    if (!colon || part + word_len != trim_end(part, colon)) {
        char word[16];
        snprintf(word, sizeof(word), "%.*s", (int)word_len, part);
        if (choice_index(ELEM_TYPES, word) >= 0)
            ini_err("%s: '%s' needs a colon after it, e.g. %s: ...\n", path, word, word);
        else
            ini_err("%s: expected cw:, voice:, tone: or dtmf: before '%s'\n", path, part);
        return;
    }
    *colon = '\0';
    part = ini_trim(part);
    char *args = ini_trim(colon + 1);

    if (catalog && strcmp(part, "tone") != 0) {
        ini_err("%s: the tone catalog can only hold tones\n", path);
    } else if (strcmp(part, "cw") == 0) {
        read_cw(args, path, cfg, out);
    } else if (strcmp(part, "voice") == 0) {
        read_voice(args, path, cfg, out);
    } else if (strcmp(part, "tone") == 0) {
        read_tones(args, path, out);
    } else if (strcmp(part, "dtmf") == 0) {
        read_dtmf(args, path, out);
    } else {
        const char *hint = ini_closest(part, ELEM_TYPES);
        if (hint)
            ini_err("%s: unknown type '%s' (did you mean %s?)\n", path, part, hint);
        else
            ini_err("%s: unknown type '%s' (expected cw, voice, tone or dtmf)\n", path, part);
    }
}

/* An empty message named `name`, with room for CFG_MAX_ELEMENTS while it is read; see
 * message_fit(). A site message may replace a catalog tone by reusing its name. */
static config_message_t *message_slot(config_t *cfg, const char *name, int n_catalog, const char *path)
{
    config_message_t *m = NULL;
    bool added = false;
    for (int i = 0; i < n_catalog && !m; i++)
        if (strcmp(cfg->messages[i].name, name) == 0)
            m = &cfg->messages[i];
    if (m) {
        free(m->elements);
    } else {
        if (cfg->nmessages == cfg->messages_cap) {
            int cap = cfg->messages_cap ? cfg->messages_cap * 2 : 64;
            config_message_t *grown = realloc(cfg->messages, (size_t)cap * sizeof(*grown));
            if (!grown) {
                ini_err("%s: out of memory\n", path);
                return NULL;
            }
            cfg->messages = grown;
            cfg->messages_cap = cap;
        }
        m = &cfg->messages[cfg->nmessages++];
        added = true;
    }
    memset(m, 0, sizeof(*m));
    snprintf(m->name, sizeof(m->name), "%s", name);
    m->elements = calloc(CFG_MAX_ELEMENTS, sizeof(config_elem_t));
    if (!m->elements) {
        ini_err("%s: out of memory\n", path);
        if (added)
            cfg->nmessages--;
        return NULL;
    }
    return m;
}

/* Read: the message keeps only the elements it has. */
static void message_fit(config_message_t *m)
{
    if (m->nelements > CFG_MAX_ELEMENTS)
        m->nelements = CFG_MAX_ELEMENTS;
    config_elem_t *fit = realloc(m->elements, (size_t)(m->nelements ? m->nelements : 1) * sizeof(*fit));
    if (fit)
        m->elements = fit;
}

static void read_messages(const ini_t *es, config_t *cfg, bool catalog)
{
    int n_catalog = cfg->nmessages;

    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, MESSAGES_SECTION) != 0)
            continue;
        ini_line = e->line;

        char path[64];
        snprintf(path, sizeof(path), "messages.%s", e->key);
        if (!name_fits(e->key, path))
            continue;
        if (!e->value[0]) {
            ini_err("%s: has no content\n", path);
            continue;
        }
        config_message_t *out = message_slot(cfg, e->key, n_catalog, path);
        if (!out)
            continue;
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
        message_fit(out);
    }
    ini_line = 0;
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
        {"smeter_readback", "{smeter}"},
        {"echo_reply", "ECHO TEST READY"},
        {"echo_cancel_reply", "ECHO TEST CANCEL"},
    };
    for (size_t i = 0; i < sizeof(BUILTIN) / sizeof(BUILTIN[0]); i++) {
        char words[128];
        snprintf(words, sizeof(words), "%s", BUILTIN[i].words);
        config_message_t *m = message_slot(cfg, BUILTIN[i].name, 0, BUILTIN[i].name);
        if (!m)
            return;
        read_voice(words, BUILTIN[i].name, cfg, m);
        message_fit(m);
    }
}

static void load_tone_catalog(config_t *cfg)
{
    for (size_t i = 0; i < sizeof(TONE_CATALOGS) / sizeof(TONE_CATALOGS[0]); i++) {
        ini_t es = {0};
        ini_file = TONE_CATALOGS[i];
        if (ini_read(TONE_CATALOGS[i], SECTIONS, &es) != 0) {
            ini_file = NULL;
            continue;
        }
        for (int j = 0; j < es.n; j++) {
            if (strcmp(es.v[j].section, MESSAGES_SECTION) != 0) {
                ini_line = es.v[j].line;
                ini_err("%s: the tone catalog can only hold [messages]\n", es.v[j].key);
                ini_line = 0;
            }
        }
        read_messages(&es, cfg, true);
        ini_free(&es);
        ini_file = NULL;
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

/* In tm_wday order. */
static const char *const WEEKDAYS[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

static int name_index(const char *const *names, int n, const char *text)
{
    for (int i = 0; i < n; i++)
        if (strcasecmp(text, names[i]) == 0)
            return i;
    return -1;
}

static bool parse_day_rule(const char *tok, config_day_rule_t *rule)
{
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
    char copy[CFG_STR];
    if (snprintf(copy, sizeof(copy), "%s", text) >= (int)sizeof(copy))
        return false;
    out->days = 0;
    out->nrules = 0;
    char *save = NULL;
    for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        int wday = name_index(WEEKDAYS, 7, tok);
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
    static const char *const STARTUP_SECTIONS[] = {"", "log", "radio", "mmdvm", "rb-nano", "link", "stats", "state", "crx",
                                                   "external", NULL};
    static const char *const STARTUP_KEYS[] = {
        "dtmf.enabled", "dtmf.min_tone_ms", "dtmf.cover_message",
        "dtmf.regen_code", "dtmf.regen_tone_ms", "dtmf.regen_gap_ms", "dtmf.regen_lead_ms",
        "dtmf.regen_level",
        "audio.ste_delay_ms", "audio.lead_trim_ms", NULL,
    };
    if (strcmp(f->section, "events") == 0 && strcmp(f->key, "startup_message") == 0)
        return "it only plays at startup";
    if (strcmp(f->section, "link") == 0 && strcmp(f->key, "ct_by_name") == 0)
        return NULL;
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
        ini_err("%s: '%s' is in more than one section; write it as section.%s\n", path, name, name);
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
        if (ini_closer(name, want, hint)) {
            snprintf(best, sizeof(best), "%s", want);
            hint = best;
        }
    }
    if (hint)
        ini_err("%s: '%s' is not a setting (did you mean %s?)\n", path, name, hint);
    else
        ini_err("%s: '%s' is not a setting\n", path, name);
    return NULL;
}

static void read_override(char *tok, const char *path, config_t *scratch, config_macro_t *out)
{
    char *eq = strchr(tok, '=');
    if (!eq) {
        ini_err("%s: expected setting=value, got '%s'\n", path, tok);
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
            ini_err("%s: %s: %s\n", path, tok, why);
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
        ini_err("%s: %s can't be in a macro: %s\n", path, full, why);
        return;
    }
    bool names = strcmp(f->section, "events") == 0;
    if (names && strcmp(f->key, "impolite_id") == 0 && !value[0]) {
        ini_err("%s: impolite_id can't be empty: it's the ID of last resort\n", path);
        return;
    }
    if (op != OVERRIDE_SET && f->type != FT_NAME_LIST) {
        ini_err("%s: %s takes one value, so it can't use += or -=\n", path, f->key);
        return;
    }
    if (op != OVERRIDE_SET && !value[0]) {
        ini_err("%s: %s%s= needs at least one message\n", path, f->key, op == OVERRIDE_ADD ? "+" : "-");
        return;
    }
    if (out->nsets == CFG_MAX_MACRO_SETS) {
        ini_err("%s: more than %d settings\n", path, CFG_MAX_MACRO_SETS);
        return;
    }
    if (f->type != FT_NAME_LIST && strlen(value) >= sizeof(out->sets[0].value)) {
        ini_err("%s: value for %s is too long\n", path, f->key);
        return;
    }
    if (names && f->type != FT_NAME_LIST && strchr(value, ',')) {
        ini_err("%s: %s takes at most 1 name\n", path, f->key);
        return;
    }

    config_override_t o = {
        .offset = f->offset,
        .size   = f->size,
        .count_offset = f->type == FT_NAME_LIST ? f->count_offset : 0,
        .op     = op,
        .names  = names,
    };
    /* Parsed and range-checked exactly as the same line in its own section. */
    char where[256];
    snprintf(where, sizeof(where), "%s: %s", path, f->key);
    int before = ini_errors;
    if (f->type == FT_NAME_LIST) {
        o.nnames = parse_names(value, where, (int)(f->size / CFG_NAME_STR), o.list);
    } else {
        read_field(value, where, f, scratch);
        memcpy(o.value, (const char *)scratch + f->offset, f->size);
    }
    if (ini_errors == before)
        out->sets[out->nsets++] = o;
}

static int name_position(const char (*names)[CFG_NAME_STR], int count, const char *name)
{
    for (int i = 0; i < count; i++)
        if (strcmp(names[i], name) == 0)
            return i;
    return -1;
}

static void apply_override(config_t *cfg, const config_override_t *o)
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

    for (int i = 0; i < o->nnames; i++) {
        const char *n = o->list[i];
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

    for (int i = 0; i < o->nnames && o->op != OVERRIDE_SET; i++) {
        const char *n = o->list[i];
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
        apply_override(cfg, &m->sets[i]);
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
    if (!name[0])
        ini_err("%s: announce= needs a message name\n", path);
    else if (name_fits(name, path))
        strcpy(out, name);
}

/* name = [id=NN] [announce=message] [link=off|rx|tx] [stats=reset] [setting=value ...] */
static void read_macros(const ini_t *es, config_t *cfg)
{
    config_t *scratch = calloc(1, sizeof(*scratch));
    if (!scratch) {
        ini_err("out of memory\n");
        return;
    }
    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, MACROS_SECTION) != 0)
            continue;
        ini_line = e->line;

        char path[160];
        snprintf(path, sizeof(path), "macros.%s", e->key);
        if (!name_fits(e->key, path))
            continue;
        if (cfg->nmacros == CFG_MAX_MACROS) {
            ini_err("%s: too many macros (max %d)\n", path, CFG_MAX_MACROS);
            continue;
        }

        config_macro_t *out = &cfg->macros[cfg->nmacros];
        memset(out, 0, sizeof(*out));
        strcpy(out->name, e->key);
        out->link = -1;
        out->id = -1;

        int before = ini_errors;
        char *copy = strdup(e->value);
        char *save = NULL;
        for (char *tok = strtok_r(copy, " \t", &save); tok; tok = strtok_r(NULL, " \t", &save)) {
            if (strncmp(tok, "announce=", 9) == 0) {
                read_announce(tok + 9, path, out->announce);
            } else if (strncmp(tok, "id=", 3) == 0) {
                const char *v = tok + 3;
                if (strlen(v) != 2 || !isdigit((unsigned char)v[0]) || !isdigit((unsigned char)v[1])) {
                    ini_err("%s: id= needs two digits, 00 to 99\n", path);
                    continue;
                }
                const config_macro_t *used = config_find_macro(cfg, atoi(v));
                if (used)
                    ini_err("%s: id=%s is already used by macros.%s\n", path, v, used->name);
                out->id = atoi(v);
            } else if (strncmp(tok, "link=", 5) == 0) {
                const char *v = tok + 5;
                out->link = strcasecmp(v, "on") == 0 ? LINK_MODE_TX
                                                     : choice_index(LINK_MODE_CHOICES, v);
                if (out->link < 0)
                    ini_err("%s: link= needs off, rx or tx (on is tx)\n", path);
                if (!cfg->link.enabled)
                    LOGW("config: %s: link=, but link.enabled is false: it does nothing\n", path);
            } else if (strncmp(tok, "stats=", 6) == 0) {
                out->stats_reset = true;
                if (strcmp(tok + 6, "reset") != 0)
                    ini_err("%s: stats= can only be reset\n", path);
            } else {
                read_override(tok, path, scratch, out);
            }
        }
        if (ini_errors == before && !config_macro_reverts(out) && !out->announce[0] && !out->stats_reset)
            ini_err("%s: changes nothing (add at least one setting=value, link=, stats=reset or announce=)\n", path);
        cfg->nmacros++;
        free(copy);
    }
    free(scratch);
    ini_line = 0;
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
static void read_schedule(const ini_t *es, config_t *cfg)
{
    for (int i = 0; i < es->n; i++) {
        const ini_entry_t *e = &es->v[i];
        if (strcmp(e->section, SCHEDULE_SECTION) != 0)
            continue;
        ini_line = e->line;

        char path[160];
        snprintf(path, sizeof(path), "schedule.%s", e->key);
        if (!name_fits(e->key, path))
            continue;
        if (cfg->nschedule == CFG_MAX_SCHEDULE) {
            ini_err("%s: too many schedule entries (max %d)\n", path, CFG_MAX_SCHEDULE);
            continue;
        }

        config_schedule_t *out = &cfg->schedule[cfg->nschedule];
        memset(out, 0, sizeof(*out));
        strcpy(out->name, e->key);
        out->macro = -1;

        int before = ini_errors;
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
                ini_err("%s: '%s' is not valid days (use sun..sat, daily, weekdays, weekends, 2nd-tue, 15th, last-day or dec-8, comma-separated; at most %d of the last four kinds)\n",
                        path, days, CFG_MAX_DAY_RULES);
            if (!when)
                ini_err("%s: expected %s after '%s'\n", path,
                        out->once ? "HH:MM" : "DAYS HH:MM-HH:MM", days);
            else if (out->once && parse_window(when, &out->start_min, &out->end_min))
                ini_err("%s: a one-shot has one time, HH:MM; remove 'once' for a window\n", path);
            else if (out->once && !parse_time(when, &out->start_min))
                ini_err("%s: '%s' is not a valid time (expected HH:MM, 24-hour)\n", path, when);
            else if (!out->once && parse_time(when, &min))
                ini_err("%s: one time needs 'once' before the days, or give an end time for a window\n", path);
            else if (!out->once && !parse_window(when, &out->start_min, &out->end_min))
                ini_err("%s: '%s' is not a valid time window (expected HH:MM-HH:MM, 24-hour)\n", path, when);
            else if (!out->once && out->start_min == out->end_min)
                ini_err("%s: window '%s' starts and ends at the same time\n", path, when);
            tok = when ? strtok_r(NULL, " \t", &save) : NULL;
        } else if (out->once) {
            ini_err("%s: 'once' needs DAYS HH:MM\n", path);
        }
        if (tok && tok[0] == '{') {
            if (out->once)
                ini_err("%s: a one-shot can't have a producer field\n", path);
            parse_producer_var(tok, path, cfg, out->field);
            tok = strtok_r(NULL, " \t", &save);
        }

        for (; tok; tok = strtok_r(NULL, " \t", &save)) {
            if (strncmp(tok, "announce=", 9) == 0) {
                read_announce(tok + 9, path, out->announce);
            } else if (strchr(tok, '=')) {
                /* The whole line is out of date: one error is enough. */
                ini_err("%s: '%s' goes in [macros]; name the macro here (see UPGRADE.md)\n", path, tok);
                break;
            } else if (out->macro >= 0) {
                ini_err("%s: '%s': only one macro to a line\n", path, tok);
            } else if ((out->macro = find_macro_name(cfg, tok)) < 0) {
                const char *hint = NULL;
                for (int m = 0; m < cfg->nmacros; m++)
                    if (ini_closer(tok, cfg->macros[m].name, hint))
                        hint = cfg->macros[m].name;
                if (hint)
                    ini_err_missing("%s: no macro named '%s' (did you mean '%s'?)\n", path, tok, hint);
                else
                    ini_err_missing("%s: no macro named '%s'\n", path, tok);
            }
        }
        if (ini_errors == before && out->macro < 0 && !out->announce[0])
            ini_err("%s: does nothing (add a macro or announce=)\n", path);
        else if (ini_errors == before && !out->timed && !out->field[0])
            ini_err("%s: expected DAYS HH:MM-HH:MM, {producer.field} or once DAYS HH:MM\n", path);

        cfg->nschedule++;
        free(copy);
    }
    ini_line = 0;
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
        if (ini_closer(name, cfg->messages[i].name, hint))
            hint = cfg->messages[i].name;
    if (hint)
        ini_err_missing("%s: no message named '%s' (did you mean '%s'?)\n", path, name, hint);
    else
        ini_err_missing("%s: no message named '%s'\n", path, name);
}

/* The names an [events] setting holds. Every [events] setting is a message name, so
 * walking FIELDS covers all of them, including any added later. */
static int event_names(const config_t *cfg, const field_t *f, const char (**names)[CFG_NAME_STR])
{
    *names = (const char (*)[CFG_NAME_STR])((const char *)cfg + f->offset);
    return f->type == FT_NAME_LIST ? *(const int *)((const char *)cfg + f->count_offset) : 1;
}

/* Every place a setting names a message, one name at a time: the [events] settings,
 * read_NN, producer fallbacks, [link_ct], macros, the schedule and {msg:} references. validate()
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
    for (int i = 0; i < cfg->nlink_cts; i++)
        if (fn(arg, LINK_CT_SECTION, cfg->link_cts[i].name, cfg->link_cts[i].message))
            return true;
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
            const config_override_t *o = &c->sets[j];
            if (o->names && !o->count_offset && o->value[0] && fn(arg, MACROS_SECTION, c->name, o->value))
                return true;
            for (int k = 0; o->count_offset && k < o->nnames; k++)
                if (fn(arg, MACROS_SECTION, c->name, o->list[k]))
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

/* Which macros act together depends on the clock and the operator, so these are warnings about what could
 * happen. At run time, a list simply stops growing at its limit, and the last
 * mandatory ID stays. */
static void check_macro_lists(const config_t *cfg)
{
    const config_events_t *ev = &cfg->events;
    for (int l = 0; l < CONFIG_NLISTS; l++) {
        int most = config_list_n(ev, l);
        for (int i = 0; i < cfg->nmacros; i++)
            for (int j = 0; j < cfg->macros[i].nsets; j++) {
                const config_override_t *o = &cfg->macros[i].sets[j];
                if (o->offset == offsetof(config_t, events) + CONFIG_LISTS[l].names
                    && o->op == OVERRIDE_ADD)
                    most += o->nnames;
            }
        if (most > CFG_MAX_ID_ROTATION)
            LOGW("config: macros: += could put more than %d names in %s; any past that are left out\n",
                 CFG_MAX_ID_ROTATION, CONFIG_LISTS[l].key);
    }

    for (int i = 0; i < cfg->nmacros; i++)
        for (int j = 0; j < cfg->macros[i].nsets; j++) {
            const config_override_t *o = &cfg->macros[i].sets[j];
            if (o->offset != offsetof(config_t, events.mandatory_ids))
                continue;
            if (o->op == OVERRIDE_SET && o->nnames == 0)
                LOGW("config: macros.%s: mandatory_ids= leaves no mandatory ID, so it will use impolite_id\n",
                     cfg->macros[i].name);
            if (o->op != OVERRIDE_REMOVE)
                continue;
            int kept = 0;
            for (int n = 0; n < ev->n_mandatory_ids; n++)
                kept += name_position(o->list, o->nnames, ev->mandatory_ids[n]) < 0;
            if (ev->n_mandatory_ids > 0 && kept == 0)
                LOGW("config: macros.%s: mandatory_ids-= would remove every ID; the last one stays\n",
                     cfg->macros[i].name);
        }
}

#define LIST(k, label, id) \
    {#k, label, offsetof(config_events_t, k), offsetof(config_events_t, n_##k), id}
const config_list_info_t CONFIG_LISTS[CONFIG_NLISTS] = {
    LIST(initial_ids,       "initial",   true),
    LIST(mandatory_ids,     "mandatory", true),
    LIST(anxious_ids,       "anxious",   true),
    LIST(kerchunk_ids,      "kerchunk",  true),
    LIST(tail_messages,     "tail",      false),
    LIST(kerchunk_messages, "kerchunk",  false),
};
#undef LIST

int config_list_n(const config_events_t *ev, config_list_t l)
{
    return *(const int *)((const char *)ev + CONFIG_LISTS[l].count);
}

const char *config_list_name(const config_events_t *ev, config_list_t l, int i)
{
    return ((const char (*)[CFG_NAME_STR])((const char *)ev + CONFIG_LISTS[l].names))[i];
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
    USER(smeter_code,      CODE_WHOLE,   0, COMMAND_SMETER,        "S meter"),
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
    CTRL("34",             CODE_KEYS,    1, COMMAND_NEXT_MESSAGE,  "next message"),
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
    for (size_t i = 0; i < NCODES; i++) {
        const char *code = codes[i];
        /* # and D are the cancel and enter keys, so a code could never be typed. */
        if (code[strspn(code, "0123456789*ABC")])
            ini_err(WHERE_FMT "dtmf.%s: '%s' can only use 0-9, *, A, B and C\n", WHERE_ARGS, CODES[i].key, code);
        /* Only the pad test and the read prefix may be one key: a one-key code takes
         * that key away from every other code. */
        if (CODES[i].type != COMMAND_PAD_TEST && CODES[i].type != COMMAND_READ && strlen(code) == 1)
            ini_err(WHERE_FMT "dtmf.%s: '%s' must be at least 2 keys\n", WHERE_ARGS, CODES[i].key, code);
        /* A leading * is the unmute key, so no code may start with it. */
        if (code[0] == '*' && !CODES[i].op_code)
            ini_err(WHERE_FMT "dtmf.%s: '%s' cannot start with *, which is the unmute key\n", WHERE_ARGS,
                    CODES[i].key, code);
        for (size_t j = 0; j < i; j++)
            if (code[0] && strcmp(code, codes[j]) == 0)
                ini_err(WHERE_FMT "dtmf.%s: '%s' is already used by dtmf.%s\n", WHERE_ARGS,
                        CODES[i].key, code, CODES[j].key);
    }
    for (size_t i = 0; i < NCODES; i++) {
        const char *own = codes[i];
        if (!own[0])
            continue;
        /* A capture code takes every key after it, and a code + keys the keys after it,
         * so no other code can start with one. */
        if (CODES[i].kind != CODE_WHOLE) {
            char takes[24] = "every key";
            if (CODES[i].kind == CODE_KEYS)
                snprintf(takes, sizeof(takes), "%d key%s", CODES[i].nkeys, CODES[i].nkeys == 1 ? "" : "s");
            for (size_t j = 0; j < NCODES; j++)
                if (j != i && strcmp(codes[j], own) != 0 && strncmp(codes[j], own, strlen(own)) == 0)
                    ini_err(WHERE_FMT "dtmf.%s: '%s' starts with dtmf.%s '%s', which takes %s after it\n",
                            WHERE_ARGS, CODES[j].key, codes[j], CODES[i].key, own, takes);
        }
    }
    /* The prefix sets aside everything after it for control op codes, today's and
     * those to come, so no user code may start with it. */
    const char *prefix = cfg->dtmf.control_op_prefix;
    if (prefix[0] == '*')
        ini_err(WHERE_FMT "dtmf.control_op_prefix: '%s' cannot start with *, which is the unmute key\n",
                WHERE_ARGS, prefix);
    for (size_t i = 0; prefix[0] && i < NCODES; i++)
        if (!CODES[i].op_code && strncmp(codes[i], prefix, strlen(prefix)) == 0)
            ini_err(WHERE_FMT "dtmf.%s: '%s' starts with dtmf.control_op_prefix '%s'\n",
                    WHERE_ARGS, CODES[i].key, codes[i], prefix);
    if (cfg->dtmf.mute_hang_ms >= cfg->dtmf.interdigit_ms)
        ini_err(WHERE_FMT "dtmf.mute_hang_ms (%d) must be less than dtmf.interdigit_ms (%d)\n", WHERE_ARGS,
                cfg->dtmf.mute_hang_ms, cfg->dtmf.interdigit_ms);

    if (ev->n_anxious_ids && cfg->timers.id_anxious >= cfg->timers.id_interval)
        ini_err(WHERE_FMT "timers.id_anxious (%g) must be less than timers.id_interval (%g)\n", WHERE_ARGS,
                cfg->timers.id_anxious, cfg->timers.id_interval);
}

/* Does the named message have a part of this type? */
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
    for (int l = 0; l < CONFIG_NLISTS; l++)
        for (int i = 0; CONFIG_LISTS[l].id && i < config_list_n(&cfg->events, l); i++)
            if (message_uses(cfg, config_list_name(&cfg->events, l, i), type))
                return true;
    return false;
}

static bool cw_id_fast(const config_t *c)
{
    return c->audio.morse_wpm > 20
        && (id_uses(c, ELEM_CW) || message_uses(c, c->events.impolite_id, ELEM_CW));
}
static bool cw_id_silent(const config_t *c)     { return c->audio.morse_level == 0.0 && id_uses(c, ELEM_CW); }
static bool voice_id(const config_t *c)
{
    return id_uses(c, ELEM_VOICE) || message_uses(c, c->events.impolite_id, ELEM_VOICE);
}
static bool voice_id_silent(const config_t *c)  { return c->audio.voice_level == 0.0 && voice_id(c); }
static bool synth_id_silent(const config_t *c)  { return c->audio.synth_level == 0.0 && voice_id(c); }
static bool impolite_silent(const config_t *c)
{
    return c->audio.impolite_morse_level == 0.0 && message_uses(c, c->events.impolite_id, ELEM_CW);
}

static bool warning_from_keyup(const config_t *c)
{
    return c->timers.timeout_warning > 0.0 && c->timers.timeout > 0.0
        && c->timers.timeout_warning >= c->timers.timeout;
}

/* Settings that are legal but worth a second look. For a macro, only what it
 * changes: the file's own settings have already had their say. The ID warnings
 * cite US rules; elsewhere they may not apply, so they don't stop a start. */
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
        LOGW("config: " WHERE_FMT "audio.voice_level is 0: site clips in voice IDs are silent\n", WHERE_ARGS);
    if (NEWLY_P(synth_id_silent))
        LOGW("config: " WHERE_FMT "audio.synth_level is 0: stock words in voice IDs are silent\n", WHERE_ARGS);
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
        ini_err("%s: '%s' must be an IPv4 address, such as 127.0.0.1\n", path, value);
}

typedef struct {
    const ini_t *es;
    const config_t  *cfg;
} ref_check_t;

static bool check_ref(void *arg, const char *section, const char *key, const char *name)
{
    const ref_check_t *r = arg;
    const ini_entry_t *e = ini_find(r->es, section, key);
    ini_line = e ? e->line : 0;
    char path[96];
    make_path(path, sizeof(path), section, key);
    check_message_ref(r->cfg, path, name);
    return false;
}

static bool ctcss_tone(double hz)
{
    return fm_ctcss_index(hz) >= 0;
}

int config_smeter(const double scale[SMETER_MAX], double db)
{
    int s = 1;
    while (s < SMETER_MAX && db >= scale[s])
        s++;
    return s;
}

/* Ten rising numbers. */
static bool read_smeter_scale(const char *p, double scale[SMETER_MAX])
{
    for (int i = 0; i < SMETER_MAX; i++) {
        char *end;
        scale[i] = strtod(p, &end);
        if (end == p || (*end && *end != ' ') || !isfinite(scale[i]) || (i && scale[i] <= scale[i - 1]))
            return false;
        p = end;
    }
    return p[strspn(p, " ")] == '\0';
}

/* The combinations in the manual, Radio interface: each error is one that cannot work.
 * A setting that rx_access does not use is a warning, and is set to -1. */
static void validate_rbnano(config_rbnano_t *c)
{
    bool use_cos = c->rx_access != RX_ACCESS_CTCSS, use_tone = c->rx_access != RX_ACCESS_COS;

    if (c->rx_audio < 0)
        ini_err("rb-nano.rx_audio is required: flat or processed\n");
    if (!use_cos && c->rx_carrier >= 0)
        LOGW("config: rb-nano.rx_carrier is set, but rx_access = ctcss does not use it\n");
    if (!use_tone && c->rx_tone >= 0)
        LOGW("config: rb-nano.rx_tone is set, but rx_access = cos does not use it\n");
    if (use_tone && c->rx_tone < 0)
        ini_err("rb-nano.rx_tone is required with rx_access = %s: input or decode\n",
                RX_ACCESS_CHOICES[c->rx_access]);
    c->rx_carrier = !use_cos ? -1 : c->rx_carrier < 0 ? RX_CARRIER_COS : c->rx_carrier;
    if (!use_tone)
        c->rx_tone = -1;

    if (c->rx_audio == AUDIO_PROCESSED && c->rx_carrier == RX_CARRIER_NOISE)
        ini_err("rb-nano.rx_carrier = noise needs rx_audio = flat: processed audio has no noise\n");
    if (c->rx_carrier == RX_CARRIER_NOISE && c->rx_noise_ref == 0)
        ini_err("rb-nano.rx_noise_ref is required with rx_carrier = noise: measure it with usrp-rc --rx-level\n");
    if (c->rx_audio == AUDIO_PROCESSED && c->rx_tone == RX_TONE_DECODE)
        ini_err("rb-nano.rx_tone = decode needs rx_audio = flat: processed audio has no tone\n");
    if (c->rx_tone == RX_TONE_DECODE && !ctcss_tone(c->rx_tone_hz))
        ini_err("rb-nano.rx_tone_hz: %.1f is not a CTCSS tone\n", c->rx_tone_hz);

    if (c->tx_tone != TX_TONE_NONE && !ctcss_tone(c->tx_tone_hz))
        ini_err("rb-nano.tx_tone_hz: %.1f is not a CTCSS tone\n", c->tx_tone_hz);
    if (c->tx_audio < 0)
        ini_err("rb-nano.tx_audio is required: flat or processed\n");
    if (config_tx_mixed(c) && c->tx_audio == AUDIO_PROCESSED)
        ini_err("rb-nano.tx_tone = %s needs tx_audio = flat: the voice is on that output, and a "
                "microphone input removes the tone\n", TX_TONE_CHOICES[c->tx_tone]);
    if (c->tx_ste != TX_STE_NONE && c->tx_tone == TX_TONE_NONE)
        ini_err("rb-nano.tx_ste needs a generated tone: tx_tone = main or aux\n");
    if (c->tx_chicken_ms % AUDIO_FRAME_MS != 0)
        ini_err("rb-nano.tx_chicken_ms: %d is not a multiple of 20 ms\n", c->tx_chicken_ms);

    if (!read_smeter_scale(c->smeter_scale_text, c->smeter_scale))
        ini_err("rb-nano.smeter_scale: '%s' is not %d rising numbers with spaces between\n",
                c->smeter_scale_text, SMETER_MAX);

    /* tx_limit: a level in dBFS, 0 = off (no level can be 0), or not set: the most. */
    double max_db = config_tx_limit_max_db(c);
    c->tx_limit_off = c->tx_limit == 0.0;
    c->tx_limit_db = isnan(c->tx_limit) || c->tx_limit_off ? max_db : c->tx_limit;
    if (!c->tx_limit_off && c->tx_limit_db > max_db + 0.005)
        ini_err("rb-nano.tx_limit: %.2f dBFS is above %.2f dBFS, the most that leaves the "
                "clipper its 2 dB%s; 0 = off\n", c->tx_limit_db, max_db,
                config_tx_mixed(c) ? " and the CTCSS tone its share" : "");
    if (c->tx_limit_off)
        LOGW("config: rb-nano.tx_limit = 0: no clipper. Loud audio can clip the DAC and "
             "overdeviate the transmitter\n");
}

bool config_tx_mixed(const config_rbnano_t *c)
{
    return c->tx_tone == (c->tx_output == TX_OUTPUT_AUX ? TX_TONE_AUX : TX_TONE_MAIN);
}

double config_tx_limit_max_db(const config_rbnano_t *c)
{
    double share = config_tx_mixed(c) ? c->tx_tone_level : 0.0;
    return -2.0 + 20.0 * log10(1.0 - share);
}

static void validate(const ini_t *es, const config_t *cfg)
{
    const config_events_t *ev = &cfg->events;

    check_address("mmdvm.local_address", cfg->mmdvm.local_address);
    check_address("mmdvm.rpt_address", cfg->mmdvm.rpt_address);
    if (cfg->link.jitter_prefill_ms % AUDIO_FRAME_MS != 0)
        ini_err("link.jitter_prefill_ms: %d is not a multiple of 20 ms\n", cfg->link.jitter_prefill_ms);
    if (cfg->link.opus_frame_ms % AUDIO_FRAME_MS != 0)
        ini_err("link.opus_frame_ms must be 20, 40, or 60\n");
    if (cfg->link.enabled) {
        if (cfg->link.remote_host[0] == '\0')
            ini_err("link.remote_host is required (or set link.enabled = false)\n");
        check_address("link.remote_host", cfg->link.remote_host);
        check_address("link.bind_address", cfg->link.bind_address);
        /* A USRP Opus packet carries at most USRP_OPUS_MAX_BYTES of audio. */
        long frame_bytes = (long)cfg->link.opus_bitrate * cfg->link.opus_frame_ms / 8000;
        if (cfg->link.codec == LINK_CODEC_OPUS && frame_bytes > (long)USRP_OPUS_MAX_BYTES)
            ini_err("link.opus_bitrate %d at %d ms frames is %ld bytes a frame, over the %u-byte "
                    "limit; lower one of them\n", cfg->link.opus_bitrate, cfg->link.opus_frame_ms,
                    frame_bytes, USRP_OPUS_MAX_BYTES);
        if (cfg->link.name[0] && !usrp_valid_name(cfg->link.name))
            ini_err("link.name: '%s' must be letters, digits, '-', '_' or '/'\n", cfg->link.name);
        if (cfg->link.name[0] && !cfg->link.passphrase[0])
            ini_err("link.passphrase is required with link.name\n");
        if (cfg->link.passphrase[0] && !cfg->link.name[0])
            ini_err("link.passphrase needs link.name\n");
        if (strpbrk(cfg->link.passphrase, " \t"))
            ini_err("link.passphrase: can't contain spaces\n");
    }

    message_refs(cfg, check_ref, &(ref_check_t){es, cfg});
    if (!ev->impolite_id[0])
        ini_err("events.impolite_id is required: it's the ID of last resort if mandatory_ids is empty\n");

    /* One level only: a referenced message refers to nothing, so nothing can loop. */
    for (int i = 0; i < cfg->nmessages; i++) {
        const config_message_t *m = &cfg->messages[i];
        ini_line = m->line;
        for (int j = 0; j < m->nelements; j++) {
            const config_elem_t *el = &m->elements[j];
            for (int w = 0; el->type == ELEM_VOICE && w < el->n_voice_words; w++) {
                const config_message_t *t = config_find_message(cfg, el->voice_words[w].clip);
                if (el->voice_words[w].var == VOICE_VAR_MESSAGE && t && message_refers(t, false))
                    ini_err("messages.%s: {msg:%s} refers to a message that refers to another; only one level\n",
                            m->name, t->name);
            }
        }
    }
    /* A fallback plays in place of a producer's words, so it can't use any itself. */
    for (int i = 0; i < cfg->external.nproducers; i++) {
        const config_producer_t *p = &cfg->external.producers[i];
        const config_message_t *fm = p->fallback[0] ? config_find_message(cfg, p->fallback) : NULL;
        const ini_entry_t *e = ini_find(es, EXTERNAL_SECTION, p->name);
        ini_line = e ? e->line : 0;
        if (fm && message_refers(fm, true))
            ini_err("external.%s: the fallback '%s' can't contain {msg:} or {producer.field}\n",
                    p->name, p->fallback);
    }
    ini_line = 0;

    int before = ini_errors;
    check_consistency(cfg);
    warn_settings(cfg, NULL);

    /* Each macro on its own, over the file's settings. One that clashes only with
     * another isn't caught, but each on its own must work. Skipped if the file itself
     * is inconsistent, or every macro repeats it. */
    if (ini_errors == before && cfg->nmacros > 0) {
        config_t *open = malloc(sizeof(*open));
        if (open) {
            char where[64];
            for (int i = 0; i < cfg->nmacros; i++) {
                *open = *cfg;
                config_execute_macro(open, &cfg->macros[i]);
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
            if (o->offset == offsetof(config_t, events.tail_messages) && o->nnames > 0)
                tail_used = true;
            int every = 0;
            if (o->offset == offsetof(config_t, timers.tail_every))
                memcpy(&every, o->value, sizeof(every));
            tail_counted |= every > 0;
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
    char *text = ini_read_file(path);
    if (!text) {
        LOGE("config: cannot open %s: %s\n", path, strerror(errno));
        config_defaults(cfg);
        return -1;
    }
    int rc = config_parse(cfg, text);
    free(text);
    return rc;
}

int config_parse(config_t *cfg, const char *text)
{
    ini_errors = 0;
    ini_line = 0;
    ini_file = NULL;
    config_defaults(cfg);

    ini_t es = {0};
    ini_parse(text, SECTIONS, &es);

    read_settings(&es, cfg);
    read_external(&es, cfg);
    read_link_ct(&es, cfg);
    check_callsign(&es, cfg);

    load_tone_catalog(cfg);
    load_builtin_messages(cfg);
    read_messages(&es, cfg, false);
    read_macros(&es, cfg);
    read_schedule(&es, cfg);

    if (cfg->radio.interface == RADIO_RBNANO)
        validate_rbnano(&cfg->rbnano);
    validate(&es, cfg);
    ini_free(&es);
    return ini_errors ? -1 : 0;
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
            free(cfg->messages[i].elements);
            cfg->messages[i].nelements = 0;   /* the checks of the next ones still pass here */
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
    for (int i = 0; i < cfg->nmessages; i++)
        free(cfg->messages[i].elements);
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
