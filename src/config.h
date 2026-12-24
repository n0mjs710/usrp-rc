#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "usrp_protocol.h"

#define CFG_MAX_ELEMENTS     32
#define CFG_MAX_ID_ROTATION  8
#define CFG_MAX_VOICE_WORDS  32
#define CFG_STR              128

/* Short identifier strings: vocab clip names, message names, and message-
 * name references (ct_link_on_message, initial_ids, etc.). None of these are free
 * text -- they're names you make up and refer back to -- so 32 bytes (31
 * usable characters) is deliberately tight to keep config_t's size down;
 * the longest real stock clip name is 18 characters. Longer values
 * are a config error. Use CFG_STR instead for fields that hold actual
 * content (e.g. CW text) rather than a name. */
#define CFG_NAME_STR         32

typedef enum {
    ELEM_CW,
    ELEM_VOICE,
    ELEM_TONE,
    ELEM_DTMF,   /* a group of keys: keys holds them, ms and off_ms the timing */
} elem_type_t;

typedef enum {
    VOICE_VAR_NONE = 0,
    VOICE_VAR_TIME,       /* {time}: the current time, in 12-hour form */
    VOICE_VAR_AMPM,       /* {ampm} */
    VOICE_VAR_GREETING,   /* {greeting}: morning, afternoon or evening */
    VOICE_VAR_DAY,        /* {day}: day of the week */
    VOICE_VAR_DATE,       /* {date}: month and day */
    VOICE_VAR_YEAR,       /* {year}: as a whole number, "two thousand twenty six" */
    VOICE_VAR_KEYUPS,        /* {keyups}: key-ups since the last reset, local and link */
    VOICE_VAR_KEYUPS_LOCAL,  /* {keyups_local} */
    VOICE_VAR_KEYUPS_LINK,   /* {keyups_link} */
    VOICE_VAR_MINUTES,       /* {minutes}: minutes of traffic, likewise */
    VOICE_VAR_MINUTES_LOCAL, /* {minutes_local} */
    VOICE_VAR_MINUTES_LINK,  /* {minutes_link} */
    VOICE_VAR_SMETER,        /* {smeter}: the last S meter reading, "S seven" */
    VOICE_VAR_EXTERNAL,   /* {producer.field}: a file an external producer writes;
                           * the word's clip holds "producer.field" */
    VOICE_VAR_MESSAGE,    /* {msg:name}: another message, played in its place;
                           * the word's clip holds the name */
} voice_var_t;

/* One word in a voice element's space-separated clip list: either a real
 * clip name, or a pause ("_" = cfg->audio.voice_gap_ms default, "_NNN" =
 * NNN ms explicit — recognized only when '_' is followed solely by digits
 * or nothing, so clip names like "_TEEN" are unaffected). */
typedef struct {
    bool        is_gap;
    int         gap_ms;             /* valid when is_gap; -1 = use configured default */
    voice_var_t var;                /* filled in when the message plays */
    char        clip[CFG_NAME_STR]; /* !is_gap: the clip; with VOICE_VAR_EXTERNAL,
                                     * "producer.field"; with VOICE_VAR_MESSAGE, the name */
} config_voice_word_t;

typedef struct {
    elem_type_t type;
    union {
        char cw_text[CFG_STR];   /* cw */
        char keys[CFG_STR];      /* dtmf: the keys */
        struct {
            /* voice: one or more words, played back to back.
             * `voice: THISIS _ W ONE` in the config splits into 4 words here. */
            config_voice_word_t voice_words[CFG_MAX_VOICE_WORDS];
            int n_voice_words;
        };
    };
    /* tone, and dtmf */
    double   freq1;
    double   freq2;
    int      ms;      /* dtmf: each key's on time; < 0 = dtmf.regen_tone_ms */
    int      off_ms;  /* dtmf: the silence after each key; < 0 = dtmf.regen_gap_ms */
    double   amp;     /* < 0 = use cfg->audio.tone_level */
} config_elem_t;

typedef struct {
    char           name[CFG_NAME_STR];
    config_elem_t *elements;   /* nelements of them; room for CFG_MAX_ELEMENTS while read */
    int            nelements;
    int            line;   /* where it was defined, for error messages */
} config_message_t;

typedef enum {
    LINK_CODEC_PCM  = 0,
    LINK_CODEC_OPUS = 1,
} link_codec_t;

typedef enum {
    LINK_AUTO_OFF_IDLE,       /* auto_off_min with no link traffic */
    LINK_AUTO_OFF_ABSOLUTE,   /* auto_off_min after the link turns on, traffic or not */
} link_auto_off_mode_t;

typedef struct {
    char     local_address[64];
    uint16_t local_port;
    char     rpt_address[64];
    uint16_t rpt_port;
} config_mmdvm_t;

typedef enum { RADIO_MMDVM, RADIO_RBNANO } radio_interface_t;

typedef struct {
    radio_interface_t interface;
} config_radio_t;

/* [rb-nano]: the rb-nano interface board for the NanoPi NEO. Its pins and audio device
 * are fixed by the board, not settings. rx_audio and tx_audio have no default: -1 until
 * set. flat = the radio's audio path is bypassed (discriminator out, modulator in);
 * processed = the radio's own audio path (speaker or line out, mic in).
 * rx_access says what makes the receiver active: COS, CTCSS, either or both. After the
 * load, rx_carrier and rx_tone are -1 when rx_access does not use them. */
typedef enum { AUDIO_FLAT, AUDIO_PROCESSED } audio_path_t;
typedef enum { RX_ACCESS_COS, RX_ACCESS_CTCSS, RX_ACCESS_OR, RX_ACCESS_AND } rx_access_t;
typedef enum { RX_CARRIER_COS, RX_CARRIER_NOISE } rx_carrier_t;
typedef enum { RX_TONE_INPUT, RX_TONE_DECODE } rx_tone_t;
typedef enum { TX_OUTPUT_MAIN, TX_OUTPUT_AUX } tx_output_t;
typedef enum { TX_TONE_NONE, TX_TONE_MAIN, TX_TONE_AUX } tx_tone_t;
/* reverse: Motorola, -120 degrees for 180 ms. reverse_180: 180 degrees for 150 ms. */
typedef enum { TX_STE_NONE, TX_STE_CHICKEN, TX_STE_REVERSE, TX_STE_REVERSE_180 } tx_ste_t;

/* S meter readings: 1 to 9, then S9 plus 20. 0 is no reading. */
#define SMETER_MAX 10

typedef struct {
    int    rx_audio;           /* audio_path_t */
    int    rx_access;          /* rx_access_t */
    int    rx_carrier;         /* rx_carrier_t */
    int    rx_tone;            /* rx_tone_t */
    double rx_tone_hz;
    double rx_noise_ref;       /* dBFS; 0 = not set */
    double rx_noise_open;      /* dB of quieting */
    double rx_noise_close;     /* dB relative to rx_noise_open, 0 or below */
    double rx_noise_strong;    /* dB relative to rx_noise_open, 0 or above */
    int    rx_noise_tail_ms;
    int    rx_tone_tail_ms;    /* decode: tail after the tone is lost */
    char   smeter_scale_text[80];   /* as in the file */
    double smeter_scale[SMETER_MAX];   /* from it: quieting for S1 to S9 and S9 plus 20 */
    double rx_boost_db;        /* codec ADC gain, 0 to 6 dB, 1.5 dB a step */
    double rx_gain;
    int    tx_output;          /* tx_output_t: where the voice goes */
    int    tx_tone;            /* tx_tone_t */
    double tx_tone_hz;
    double tx_tone_level;
    int    tx_ste;             /* tx_ste_t */
    int    tx_chicken_ms;      /* chicken burst, in 20 ms blocks */
    int    tx_audio;           /* audio_path_t */
    double tx_limit;           /* as in the file: dBFS, 0 = off, NAN = not set: the most */
    bool   tx_limit_off;       /* from tx_limit: no clipper */
    double tx_limit_db;        /* from tx_limit: the clip level, dBFS */
    double tx_level_db;        /* the codec's analog line output */
} config_rbnano_t;

/* The S meter reading for a level in dB on a scale of rising levels: 1 to 9, and
 * SMETER_MAX for S9 plus 20. Below the scale is 1: the squelch heard it. */
int config_smeter(const double scale[SMETER_MAX], double db);

/* Is the generated tone on the output that has the voice? */
bool config_tx_mixed(const config_rbnano_t *c);

/* The highest tx_limit, dBFS: the clipper and its filter need 2 dB of headroom, and a
 * tone mixed with the voice needs its share of full scale. */
double config_tx_limit_max_db(const config_rbnano_t *c);

/* off: nothing to or from the link. rx: link audio is repeated, nothing is sent to it.
 * tx: both ways. */
typedef enum { LINK_MODE_OFF, LINK_MODE_RX, LINK_MODE_TX } link_mode_t;

typedef struct {
    bool         enabled;   /* false = standalone local repeater; no link socket at all */
    char         remote_host[256];
    uint16_t     remote_port;
    uint16_t     local_port;
    char         bind_address[64];
    link_codec_t codec;
    int          opus_bitrate;
    int          opus_frame_ms;
    int          start_mode; /* link_mode_t at startup; DTMF commands change it after that */
    int          auto_off_min;   /* turns the link off after this; 0 = never */
    link_auto_off_mode_t auto_off_mode;
    int          jitter_prefill_ms;   /* link audio held at each link key-up before it plays */
    double       send_gain;      /* local audio to the link; 1.0 = untouched */
    double       receive_gain;   /* audio from the link; 1.0 = untouched */
    char         name[USRP_NAME_MAX + 1];        /* registers with a reflector; empty = static */
    char         passphrase[USRP_PASS_MAX + 1];  /* the reflector group's passphrase */
    bool         ct_by_name;     /* [link_ct] picks the link courtesy tone; macros change it */
} config_link_t;

/* [link_ct]: the courtesy tone for a link transmission, by the name of the repeater the
 * reflector says keyed it. */
#define CFG_MAX_LINK_CTS 64

typedef struct {
    char name[USRP_NAME_MAX + 1];
    char message[CFG_NAME_STR];
} config_link_ct_t;

typedef struct {
    double   controller_gain;   /* final multiplier on all rendered controller audio */
    int      morse_wpm;
    int      morse_pitch;
    double   morse_level;
    double   impolite_morse_level;
    double   voice_level;       /* site clips */
    double   synth_level;       /* stock words */
    int      synth_clock;       /* Hz, of the stock voice's speech chip */
    double   tone_level;     /* tones without their own @LEVEL */
    int      voice_gap_ms;   /* default pause length for a bare "_" word */
    int      ste_delay_ms;
    int      lead_trim_ms;   /* mute this much mmdvm-RX audio at the start of each transmission */
    int      keyup_delay_ms;    /* before controller audio that keys the transmitter */
    int      message_gap_ms;    /* between items, and after the last before the drop */
} config_audio_t;

typedef struct {
    int    tail_every;        /* play the tail message every this many tails; 0 = off */
    double tail_min_interval; /* but at least this many seconds apart; 0 = no limit */
    double hang;
    double ct_delay;
    double kerchunk;
    double timeout;        /* local; 0 = off */
    double link_timeout;   /* link; resets each time the link unkeys; 0 = off */
    double timeout_warning;   /* s before either time-out: the warning plays; 0 = off */
    double id_interval;
    double id_anxious;
} config_timers_t;

/* Enough for ACC's longest command prefix (7 digits). */
#define CFG_DTMF_PREFIX_STR 8
/* A whole control op code: the prefix + a fixed number of up to 3 keys. */
#define CFG_DTMF_CODE_STR (CFG_DTMF_PREFIX_STR + 3)
/* read_00 to read_99: the read prefix takes exactly two keys. */
#define CFG_READ_SLOTS 100

typedef struct {
    bool enabled;
    int  min_tone_ms;     /* a tone must hold this long to count as a digit */
    bool user_commands;   /* user commands from the receiver run; control op 11 and 12 set it */
    bool star_unmute;     /* a leading * passes the rest of the transmission's DTMF unmuted */
    int  max_tone_ms;     /* a tone held longer than this discards the sequence */
    int  interdigit_ms;   /* a longer gap between digits discards what came before */
    int  end_of_tx_ms;    /* a longer gap from last digit to unkey discards the sequence */
    int  mute_hang_ms;    /* repeat audio stays muted this long after the last tone */
    char cover_message[CFG_NAME_STR];   /* plays again and again on the repeater during the
                                           mute; empty = silence. The link gets silence. */
    char pad_test_prefix[CFG_DTMF_PREFIX_STR];   /* empty = pad test off */
    char time_code[CFG_DTMF_PREFIX_STR];         /* empty = command off, likewise below */
    char stats_code[CFG_DTMF_PREFIX_STR];
    char smeter_code[CFG_DTMF_PREFIX_STR];
    char echo_code[CFG_DTMF_PREFIX_STR];
    char link_on_code[CFG_DTMF_PREFIX_STR];
    char link_off_code[CFG_DTMF_PREFIX_STR];
    char link_rx_code[CFG_DTMF_PREFIX_STR];
    char link_status_code[CFG_DTMF_PREFIX_STR];
    char control_op_prefix[CFG_DTMF_PREFIX_STR]; /* + a fixed control op code; empty = tier off */
    char regen_code[CFG_DTMF_PREFIX_STR];        /* + keys to send */
    char read_prefix[CFG_DTMF_PREFIX_STR];       /* + two keys: play read_messages[NN] */
    char read_messages[CFG_READ_SLOTS][CFG_NAME_STR];   /* read_NN; empty = no message */
    int    regen_tone_ms;
    int    regen_gap_ms;
    int    regen_lead_ms;   /* silence after keying the link, before the first tone */
    double regen_level;
} config_dtmf_t;

/* What each DTMF code does when matched; the commands are carried out in main.c. */
typedef enum {
    COMMAND_PAD_TEST,   /* read `digits` back to the user */
    COMMAND_TIME,
    COMMAND_STATS,
    COMMAND_SMETER,
    COMMAND_LINK_ON,
    COMMAND_LINK_OFF,
    COMMAND_LINK_RX,
    COMMAND_USER_ON,    /* control op: user commands from the receiver run again */
    COMMAND_USER_OFF,   /* control op: they don't; the terminal is not affected */
    COMMAND_LINK_STATUS,
    COMMAND_REPEATER_UP,
    COMMAND_REPEATER_DOWN,
    COMMAND_FORCE_ID,   /* digits: "0" initial, "1" impolite, "2" anxious, "3" mandatory, "4" kerchunk */
    COMMAND_MACRO,      /* digits: macro id NN; then "1" execute or "0" revert, if it reverts */
    COMMAND_TEST_TONE,  /* digits: Hz (4), dB below full scale (2), seconds (1-4; 0 = the most) */
    COMMAND_NO_LINK,    /* a link command on a repeater with no link */
    COMMAND_REGEN,      /* send `digits` as fresh DTMF, here and over the link */
    COMMAND_ECHO,       /* record the next local transmission and play it back */
    COMMAND_READ,       /* play the message dtmf.read_messages[digits] */
    COMMAND_NEXT_MESSAGE, /* digits: "0" the next tail message, "1" the next kerchunk message */
} command_type_t;

typedef enum {
    CODE_WHOLE,     /* the code alone */
    CODE_CAPTURE,   /* the code + every key after it, # and D included, to the unkey */
    CODE_KEYS,      /* the code + exactly `nkeys` keys 0-9; for a macro, one fewer is allowed */
} code_kind_t;

/* Every DTMF code, in matching order: whole codes win over the code + argument forms.
 * --check validates them and command.c matches against them, both from this list.
 *
 * A user code is its own setting. A control op code is fixed: the operator's
 * control_op_prefix + `op_code`, published in the manual and never remapped. */
typedef struct {
    const char    *key;      /* in [dtmf], for messages */
    size_t         offset;   /* in config_dtmf_t: the code, or for control op the prefix */
    const char    *op_code;  /* NULL = a user code */
    code_kind_t    kind;
    int            nkeys;    /* CODE_KEYS only */
    command_type_t type;
    const char    *name;     /* for the log */
} config_dtmf_code_t;

extern const config_dtmf_code_t CONFIG_DTMF_CODES[];
extern const size_t CONFIG_NDTMF_CODES;

/* The whole code for CONFIG_DTMF_CODES[i]: the setting, or the prefix + op_code. An
 * empty string means the command is off. `buf` holds a control op code. */
const char *config_dtmf_code(const config_dtmf_t *d, size_t i, char buf[CFG_DTMF_CODE_STR]);

typedef struct {
    char startup_message[CFG_NAME_STR];
    char initial_ids[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_initial_ids;
    char mandatory_ids[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_mandatory_ids;
    char anxious_ids[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_anxious_ids;
    char kerchunk_ids[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_kerchunk_ids;
    char impolite_id[CFG_NAME_STR];
    char ct_link_on_message[CFG_NAME_STR];
    char ct_link_message[CFG_NAME_STR];
    char ct_link_off_message[CFG_NAME_STR];   /* local traffic while the link is off */
    char ct_link_rx_message[CFG_NAME_STR];    /* local traffic while the link is receive only */
    char tail_messages[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_tail_messages;
    char kerchunk_messages[CFG_MAX_ID_ROTATION][CFG_NAME_STR];
    int  n_kerchunk_messages;
    char time_message[CFG_NAME_STR];
    char stats_message[CFG_NAME_STR];
    char smeter_message[CFG_NAME_STR];
    char echo_message[CFG_NAME_STR];          /* echo test prompt */
    char echo_cancel_message[CFG_NAME_STR];   /* no keyup to record before the tail ended */
    char link_on_message[CFG_NAME_STR];
    char link_off_message[CFG_NAME_STR];
    char link_rx_message[CFG_NAME_STR];        /* link receive only */
    char link_none_message[CFG_NAME_STR];      /* link commands when there's no link */
    char repeater_up_message[CFG_NAME_STR];
    char user_commands_on_message[CFG_NAME_STR];
    char user_commands_off_message[CFG_NAME_STR];
    char repeater_down_message[CFG_NAME_STR];
    char timeout_message[CFG_NAME_STR];
    char timeout_cancel_message[CFG_NAME_STR];
    char timeout_warning_message[CFG_NAME_STR];   /* again and again, mixed, near a time-out */
} config_events_t;

/* The rotating lists in [events]. Control op 33 N plays the impolite ID as LIST_IMPOLITE;
 * LIST_NONE is a key that names no list. */
typedef enum {
    LIST_NONE = -2,
    LIST_IMPOLITE = -1,
    LIST_INITIAL_IDS,
    LIST_MANDATORY_IDS,
    LIST_ANXIOUS_IDS,
    LIST_KERCHUNK_IDS,
    LIST_TAIL_MESSAGES,
    LIST_KERCHUNK_MESSAGES,
    CONFIG_NLISTS
} config_list_t;

typedef struct {
    const char *key;     /* in [events] */
    const char *label;   /* in the log: "initial", "tail" */
    size_t      names;   /* offsets in config_events_t */
    size_t      count;
    bool        id;      /* a list of IDs */
} config_list_info_t;

extern const config_list_info_t CONFIG_LISTS[CONFIG_NLISTS];

int         config_list_n(const config_events_t *ev, config_list_t l);
const char *config_list_name(const config_events_t *ev, config_list_t l, int i);

typedef struct {
    char level[16];   /* "error", "warn", "info", or "debug" */
} config_log_t;

typedef struct {
    char file[256];   /* where usage survives a restart; empty = memory only */
} config_stats_t;

typedef struct {
    char file[256];   /* where repeater down survives a restart; empty = not kept */
} config_state_t;

typedef struct {
    char socket[108];   /* the control terminal's Unix socket (sun_path size); empty = off */
} config_crx_t;

#define CFG_MAX_SCHEDULE      32
#define CFG_MAX_MACROS        32
#define CFG_MAX_MACRO_SETS    16
#define CFG_MAX_DAY_RULES     8

/* One setting changed by a macro. Offsets are into
 * config_t. Everything is parsed at load: a list's names, for =, += and -=, and any
 * other value as it is stored, ready to copy in. */
typedef enum { OVERRIDE_SET, OVERRIDE_ADD, OVERRIDE_REMOVE } override_op_t;

typedef struct {
    size_t offset;
    size_t size;
    size_t count_offset;   /* for a list of names; 0 = not a list */
    override_op_t op;      /* add and remove only apply to a list */
    bool   names;          /* message names */
    union {
        char value[CFG_STR];   /* not a list: the value, parsed, ready to copy in */
        char list[CFG_MAX_ID_ROTATION][CFG_NAME_STR];   /* a list: its names */
    };
    int    nnames;
} config_override_t;

/* [macros]: a named set of changes to the running settings. Executing it writes them all;
 * reverting it loads the config file's values for what it names. Nothing keeps
 * track of either: the last write wins. */
typedef struct {
    char              name[CFG_NAME_STR];
    int               id;          /* id=NN: a control operator can execute it; -1 = can't */
    int               link;        /* link=: a link_mode_t, -1 not set. Reverts to link.start_mode */
    bool              stats_reset; /* stats=reset */
    char              announce[CFG_NAME_STR];  /* played when executed by command only */
    config_override_t sets[CFG_MAX_MACRO_SETS];
    int               nsets;
} config_macro_t;

/* A day that isn't simply a day of the week. A rule that a given month or year has
 * no match for, like a 5th Tuesday, just doesn't match. */
typedef enum {
    DAY_RULE_NTH_WEEKDAY,   /* "2nd-tue": a = 1-5, b = tm_wday */
    DAY_RULE_MONTH_DAY,     /* "15th": a = day of the month */
    DAY_RULE_LAST_DAY,      /* "last-day" */
    DAY_RULE_DATE,          /* "dec-8": a = tm_mon, b = day of the month; every year */
} day_rule_type_t;

typedef struct {
    day_rule_type_t type;
    int             a, b;
} config_day_rule_t;

typedef struct {
    char              name[CFG_NAME_STR];
    unsigned          days;        /* bit 0 = Sunday, as struct tm's tm_wday */
    config_day_rule_t rules[CFG_MAX_DAY_RULES];
    int               nrules;
    bool              timed;       /* has days and a time, or a time window */
    bool              once;        /* a one-shot: executes its macro at start_min. Otherwise a
                                    * window: executes it at the open, reverts it at the close */
    int               start_min;   /* minutes past midnight */
    int               end_min;     /* exclusive; below start_min = runs past midnight */
    char              field[CFG_NAME_STR];     /* "producer.field": open only while it has
                                                * current words; empty = no condition */
    int               macro;       /* index into config_t.macros; -1 = only announces */
    char              announce[CFG_NAME_STR];  /* message to play at the one-shot or the open */
} config_schedule_t;

#define CFG_CALLSIGN_STR 16

/* [external]: programs outside usrp-rc that write words to files, spoken as
 * {producer.field}. usrp-rc only reads the files. */
#define CFG_MAX_PRODUCERS 16

typedef struct {
    char name[CFG_NAME_STR];
    int  lifetime_s;               /* a file older than this is stale */
    char fallback[CFG_NAME_STR];   /* plays for each variable with no words; empty = none */
} config_producer_t;

typedef struct {
    char              dir[256];    /* each producer writes dir/<producer>/<field> */
    config_producer_t producers[CFG_MAX_PRODUCERS];
    int               nproducers;
} config_external_t;

typedef struct {
    char             callsign[CFG_CALLSIGN_STR];  /* letters and digits; {call} in messages */
    char             comment[CFG_STR];   /* what this version is for; usrp-crx shows it */
    config_radio_t   radio;
    config_mmdvm_t   mmdvm;
    config_rbnano_t  rbnano;
    config_link_t    link;
    config_audio_t   audio;
    config_timers_t  timers;
    config_events_t  events;
    config_dtmf_t    dtmf;
    config_stats_t   stats;
    config_state_t   state;
    config_crx_t     crx;
    config_log_t     log;
    config_external_t external;
    config_link_ct_t  link_cts[CFG_MAX_LINK_CTS];
    int               nlink_cts;

    config_message_t *messages;   /* everything defined, until config_prune_messages() */
    int               nmessages;
    int               messages_cap;

    config_macro_t    macros[CFG_MAX_MACROS];
    int               nmacros;

    config_schedule_t schedule[CFG_MAX_SCHEDULE];
    int               nschedule;
} config_t;

/* A macro's settings, written to cfg or put back to what the file (base) has. */
void config_execute_macro(config_t *cfg, const config_macro_t *m);
void config_revert_macro(config_t *cfg, const config_t *base, const config_macro_t *m);

/* Is there anything in this macro to revert? */
bool config_macro_reverts(const config_macro_t *m);

/* By id=NN, or NULL. */
const config_macro_t *config_find_macro(const config_t *cfg, int id);

void config_defaults(config_t *cfg);

/* For the tests: setting i of the settings table, the default as the file writes it
 * (NULL: empty, 0 or not set). NULL past the last. */
const char *config_setting(size_t i, const char **section, const char **def);

/* Load and validate, along with the tone catalog. Every problem found is
 * logged, not just the first. Returns 0 only if the file is entirely valid:
 * unknown settings, wrong types, out-of-range values and dangling message
 * references are all errors. On failure cfg is still populated as far as
 * parsing got, so a caller can carry on checking and report further problems,
 * but must not run with it. */
int  config_load(config_t *cfg, const char *path);
/* The same, from the text of a file. */
int  config_parse(config_t *cfg, const char *text);

/* For a reload: gives next the running value of each setting that is read only at startup.
 * Returns how many are different, with their names in names, spaces between. */
int  config_keep_startup(config_t *next, const config_t *running, char *names, size_t n);

/* Is any setting different? Messages, macros and schedule entries are not compared. */
bool config_settings_differ(const config_t *a, const config_t *b);

/* What an editor needs to know of a setting. False past the last. */
typedef struct {
    const char *section, *key;
    const char *def;               /* NULL: empty, 0 or not set */
    const char *const *choices;    /* NULL-terminated, or NULL */
    bool   number;                 /* from min to max */
    double min, max;
    bool   message, list;          /* a message name; a list of them */
    bool   restart;                /* takes effect only at a restart */
    bool   in_macro;               /* a macro can change it */
} config_setting_info_t;
bool config_setting_info(size_t i, config_setting_info_t *out);
const char *const *config_sections(void);          /* NULL-terminated */
const char *config_voice_variable(size_t i);       /* "{time}"; NULL past the last */

/* Drop every message that no [events] setting, macro or schedule entry names. Run after
 * message_validate(), so unused messages are still checked. */
void config_prune_messages(config_t *cfg);

void config_free(config_t *cfg);


/* Look up a message by name; returns NULL if not found or name is empty. */
const config_message_t *config_find_message(const config_t *cfg, const char *name);

/* The [link_ct] message for a link transmission from this repeater, or NULL: none, or
 * link.ct_by_name is off. */
const char *config_link_ct(const config_t *cfg, const char *name);

/* What goes with each link mode: its name in the log ("RX ONLY"), and the [events]
 * messages for the reply to a link command and for the local courtesy tone. */
const char *config_link_mode_log(link_mode_t m);
const char *config_link_mode_name(link_mode_t m);   /* as the file writes it: "rx" */
const char *config_link_mode_reply(const config_events_t *ev, link_mode_t m);
const char *config_link_mode_ct(const config_events_t *ev, link_mode_t m);

/* The name of a choice setting's value, as the file writes it ("flat", "cos"), or "-"
 * for a value that is not set. */
const char *config_choice(const char *section, const char *key, int value);

/* The producer a {producer.field} word names, by the part before the dot; NULL if none. */
const config_producer_t *config_find_producer(const config_t *cfg, const char *var);
