/* Config loader: every way of getting a config wrong must be reported, by
 * name and line, and fail the load. Each case runs a real file through
 * config_load with stderr captured so the message itself can be asserted on.
 *
 * Run from the repo root (usrp-rc.conf.sample, tests/harness.conf and tones.conf
 * are relative paths). */
#include "test.h"
#include "../src/config.h"
#include "../src/message.h"
#include "../src/lpc.h"
#include "../src/vocab.h"
#include "../src/log.h"
#include "../src/schedule.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

#define BASE "[link]\nenabled = false\n"

typedef struct {
    const char *name;
    const char *conf;
    const char *expect;   /* NULL = must load cleanly; else must fail, logging this */
} test_case_t;

static const test_case_t CASES[] = {
    {"minimal config",            BASE, NULL},

    /* [rb-nano]: each combination the manual lists as an error, and the valid extremes. */
#define RBNANO "[radio]\ninterface = rb-nano\n[rb-nano]\n"
    {"rb-nano: radio does everything", BASE RBNANO
        "rx_audio = processed\nrx_carrier = cos\ntx_audio = processed\n", NULL},
    {"rb-nano: rx_access and rx_carrier default to cos", BASE RBNANO
        "rx_audio = processed\ntx_audio = processed\n", NULL},
    {"rb-nano: usrp-rc does everything", BASE RBNANO
        "rx_audio = flat\nrx_access = and\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\nrx_tone = decode\nrx_tone_hz = 100\n"
        "tx_tone = main\ntx_tone_hz = 100\ntx_ste = reverse\n", NULL},
    {"rb-nano: tone on aux, unprocessed main", BASE RBNANO
        "rx_audio = processed\nrx_access = and\nrx_tone = input\n"
        "tx_tone = aux\ntx_tone_hz = 100\ntx_audio = processed\ntx_ste = chicken\n", NULL},
    {"rb-nano: voice and tone on aux", BASE RBNANO
        "rx_audio = processed\ntx_output = aux\ntx_tone = aux\ntx_tone_hz = 100\ntx_audio = flat\n", NULL},
    {"rb-nano: voice on aux, tone alone on main, processed", BASE RBNANO
        "rx_audio = processed\ntx_output = aux\ntx_tone = main\ntx_tone_hz = 100\ntx_audio = processed\ntx_limit = -2\n", NULL},
    {"rb-nano: voice and tone on aux, processed", BASE RBNANO
        "rx_audio = processed\ntx_output = aux\ntx_tone = aux\ntx_tone_hz = 100\ntx_audio = processed\n",
        "rb-nano.tx_tone = aux needs tx_audio = flat"},
    {"rb-nano: tx_limit above the most with voice and tone on aux", BASE RBNANO
        "rx_audio = processed\ntx_output = aux\ntx_tone = aux\ntx_tone_hz = 100\ntx_audio = flat\ntx_limit = -2.5\n", "above -2.92 dBFS"},
    {"rb-nano: no rx_audio", BASE RBNANO "rx_carrier = cos\ntx_audio = flat\n", "rb-nano.rx_audio is required"},
    {"rb-nano: no tx_audio", BASE RBNANO "rx_audio = flat\nrx_carrier = cos\n", "rb-nano.tx_audio is required"},
    {"rb-nano: 180 degree reverse burst, chicken time set", BASE RBNANO
        "rx_audio = processed\ntx_audio = flat\ntx_tone = main\ntx_tone_hz = 100\n"
        "tx_ste = reverse_180\ntx_chicken_ms = 300\n", NULL},
    {"rb-nano: chicken time not a multiple of 20 ms", BASE RBNANO
        "rx_audio = processed\ntx_audio = flat\ntx_tone = main\ntx_tone_hz = 100\n"
        "tx_ste = chicken\ntx_chicken_ms = 250\n", "not a multiple of 20 ms"},
    {"rb-nano: rx_boost_db above 6 dB", BASE RBNANO
        "rx_audio = flat\ntx_audio = flat\nrx_boost_db = 7.5\n", "out of range"},
    {"rb-nano: S meter scale", BASE RBNANO
        "rx_audio = flat\ntx_audio = flat\nsmeter_scale = 3 4 5 6 7 8 9 10 11 12.5\n", NULL},
    {"rb-nano: S meter scale of nine", BASE RBNANO
        "rx_audio = flat\ntx_audio = flat\nsmeter_scale = 3 4 5 6 7 8 9 10 11\n", "10 rising numbers"},
    {"rb-nano: S meter scale of eleven", BASE RBNANO
        "rx_audio = flat\ntx_audio = flat\nsmeter_scale = 3 4 5 6 7 8 9 10 11 12 13\n", "10 rising numbers"},
    {"rb-nano: S meter scale not rising", BASE RBNANO
        "rx_audio = flat\ntx_audio = flat\nsmeter_scale = 3 4 5 6 6 8 9 10 11 12\n", "10 rising numbers"},
    {"rb-nano: noise squelch with no reference", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\ntx_audio = flat\n",
        "rb-nano.rx_noise_ref is required with rx_carrier = noise"},
    {"rb-nano: noise squelch on processed audio", BASE RBNANO
        "rx_audio = processed\nrx_carrier = noise\nrx_noise_ref = -30\n",
        "rb-nano.rx_carrier = noise needs rx_audio = flat"},
    {"rb-nano: decode on processed audio", BASE RBNANO
        "rx_audio = processed\nrx_access = and\nrx_tone = decode\nrx_tone_hz = 100\n",
        "rb-nano.rx_tone = decode needs rx_audio = flat"},
    {"rb-nano: ctcss access with no rx_tone", BASE RBNANO
        "rx_audio = flat\nrx_access = ctcss\ntx_audio = flat\n",
        "rb-nano.rx_tone is required with rx_access = ctcss: input or decode"},
    {"rb-nano: or access with no rx_tone", BASE RBNANO
        "rx_audio = flat\nrx_access = or\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\n",
        "rb-nano.rx_tone is required with rx_access = or"},
    {"rb-nano: ctcss access, tone input only", BASE RBNANO
        "rx_audio = processed\nrx_access = ctcss\nrx_tone = input\ntx_audio = processed\n", NULL},
    {"rb-nano: or access, noise squelch or decode", BASE RBNANO
        "rx_audio = flat\nrx_access = or\nrx_carrier = noise\nrx_noise_ref = -30\nrx_tone = decode\nrx_tone_hz = 100\ntx_audio = flat\n", NULL},
    {"rb-nano: unused rx_tone is a warning only", BASE RBNANO
        "rx_audio = processed\nrx_tone = decode\nrx_tone_hz = 100\ntx_audio = processed\n", NULL},
    {"rb-nano: unused rx_carrier is a warning only", BASE RBNANO
        "rx_audio = processed\nrx_access = ctcss\nrx_carrier = noise\nrx_noise_ref = -30\nrx_tone = input\ntx_audio = processed\n", NULL},
    {"rb-nano: rx_tone none is gone", BASE RBNANO
        "rx_audio = flat\nrx_tone = none\ntx_audio = flat\n", "'none' is not valid (expected one of: input, decode)"},
    {"rb-nano: not a CTCSS tone", BASE RBNANO
        "rx_audio = flat\nrx_access = and\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\nrx_tone = decode\nrx_tone_hz = 101\n",
        "rb-nano.rx_tone_hz: 101.0 is not a CTCSS tone"},
    {"rb-nano: tone on main with processed tx audio", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_tone = main\ntx_tone_hz = 100\ntx_audio = processed\n",
        "rb-nano.tx_tone = main needs tx_audio = flat"},
    {"rb-nano: burst with no tone", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_ste = chicken\n",
        "rb-nano.tx_ste needs a generated tone"},
    {"rb-nano: tx_limit above the most with a tone on main", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_tone = main\ntx_tone_hz = 100\n"
        "tx_limit = -2.5\ntx_tone_level = 0.1\n", "above -2.92 dBFS"},
    {"rb-nano: tx_limit at the most with no tone", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_limit = -2\n", NULL},
    {"rb-nano: tx_limit above -2 dBFS", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_limit = -1\n", "above -2.00 dBFS"},
    {"rb-nano: tx_limit 0 is off, allowed", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_limit = 0\n", NULL},
    {"rb-nano: tx_limit 0.0 is off, also with a tone on main", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_tone = main\ntx_tone_hz = 100\ntx_limit = 0.0\n", NULL},
    {"rb-nano: tx_limit below -30 dBFS", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_limit = -31\n", "out of range"},
    {"rb-nano: tx_tone_level below the floor", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_tone_level = 0.02\n", "out of range"},
    {"rb-nano: level out of range", BASE RBNANO
        "rx_audio = flat\nrx_carrier = noise\nrx_noise_ref = -30\ntx_audio = flat\ntx_level_db = -40\n", "out of range"},
    {"rb-nano: settings ignored with mmdvm", BASE "[rb-nano]\nrx_audio = processed\nrx_carrier = noise\nrx_noise_ref = -30\n", NULL},
    {"integer accepted for float", BASE "[timers]\nhang = 9\n", NULL},
    {"empty event = turned off",  BASE "[events]\nct_link_on_message =\n", NULL},
    {"comment after a value",     BASE "[timers]\nhang = 9   # seconds\n", NULL},
    {"sections in any order",     "[messages]\nm = cw: ID\n[events]\nct_link_on_message = m\n" BASE, NULL},
    {"catalog tone by name",      BASE "[events]\nct_link_on_message = yellow_jacket\n", NULL},
    {"silent tone",               BASE "[messages]\nm = tone: 0:30 _30\n", NULL},
    {"dual tone with level",      BASE "[messages]\nm = tone: 500+700:100@0.25\n", NULL},

    {"misspelled key",      BASE "[timers]\nhnag = 9.0\n", "line 4: timers.hnag: unknown setting (did you mean timers.hang?)"},
    {"misspelled section",  BASE "[timer]\nhang = 9.0\n", "line 3: [timer]: unknown section (did you mean [timers]?)"},
    {"key in wrong section", BASE "[audio]\nhang = 9.0\n", "line 4: audio.hang: unknown setting (did you mean timers.hang?)"},
    {"unknown top-level key", "wibble = 1\n" BASE, "line 1: wibble: unknown setting"},
    {"no equals sign",      BASE "[timers]\nhang 9\n", "line 4: expected key = value: hang 9"},
    {"unterminated section", "[timers\nhang = 1.0\n", "line 1: expected [section]"},
    {"key set twice",       BASE "[timers]\nhang = 1.0\nhang = 2.0\n", "line 5: hang: already set on line 4"},
    {"quoted value",        BASE "[events]\nct_link_on_message = \"honk\"\n", "line 4: ct_link_on_message: values don't take quotes"},

    {"text for number",     BASE "[timers]\nhang = fast\n", "timers.hang: 'fast' must be a number"},
    {"trailing junk",       BASE "[timers]\nhang = 9s\n", "timers.hang: '9s' must be a number"},
    {"float for int",       BASE "[audio]\nmorse_wpm = 20.5\n", "audio.morse_wpm: '20.5' must be a whole number"},
    {"text for bool",       BASE "[dtmf]\nenabled = yes\n", "dtmf.enabled: 'yes' must be true or false"},
    {"start_on is renamed", BASE "[link]\nstart_on = true\n", "renamed to link.start_mode"},
    {"link starts receive only", BASE "[link]\nstart_mode = rx\n", NULL},
    {"user commands off at start", BASE "[dtmf]\nuser_commands = false\n", NULL},
    {"star unmute on",      BASE "[dtmf]\nstar_unmute = true\n", NULL},
    {"code starts with *",  BASE "[dtmf]\ntime_code = *39\n",
                            "dtmf.time_code: '*39' cannot start with *, which is the unmute key"},
    {"prefix starts with *", BASE "[dtmf]\ncontrol_op_prefix = *12\n",
                            "dtmf.control_op_prefix: '*12' cannot start with *, which is the unmute key"},
    {"a macro turns user commands off", BASE "[macros]\nquiet = user_commands=false\n[schedule]\nq = daily 00:00-06:00 quiet\n", NULL},
    {"removed voice_filter", BASE "[audio]\nvoice_filter = true\n", "audio.voice_filter: removed, delete this line"},
    {"bad port",            BASE "[mmdvm]\nlocal_port = 70000\n", "mmdvm.local_port: 70000 is not a valid port"},
    {"zero port",           BASE "[mmdvm]\nrpt_port = 0\n", "mmdvm.rpt_port: 0 is not a valid port"},
    {"bad codec",           BASE "codec = opsu\n", "link.codec: 'opsu' is not valid (expected one of: pcm, opus)"},
    {"removed access mode", "access_mode = cos\n" BASE, "access_mode: removed, delete this line"},
    {"renamed beep",        BASE "[dtmf]\nbeep_hz = 600\n", "dtmf.beep_hz: replaced by dtmf.cover_message"},
    {"removed cover tone",  BASE "[dtmf]\ncover_tone_hz = 600\n", "dtmf.cover_tone_hz: replaced by dtmf.cover_message"},
    {"removed local cover", BASE "[dtmf]\nlocal_cover_tone = false\n", "dtmf.local_cover_tone: replaced by dtmf.cover_message"},
    {"removed link cover",  BASE "[dtmf]\nlink_cover_tone = false\n", "dtmf.link_cover_tone: removed, the link gets silence during the mute"},
    {"renamed pre_message", BASE "[audio]\npre_message_ms = 200\n", "audio.pre_message_ms: renamed to audio.keyup_delay_ms"},
    {"renamed post_message", BASE "[audio]\npost_message_ms = 200\n", "audio.post_message_ms: renamed to audio.message_gap_ms"},
    {"bad log level",       BASE "[log]\nlevel = loud\n", "log.level: 'loud' is not valid"},

    {"negative hang",       BASE "[timers]\nhang = -5.0\n", "timers.hang: -5 is out of range"},
    {"negative timeout",    BASE "[timers]\ntimeout = -1\n", "timers.timeout: -1 is out of range"},
    {"timeouts can be off", BASE "[timers]\ntimeout = 0\nlink_timeout = 0\n", NULL},
    {"link timeout range",  BASE "[timers]\nlink_timeout = 4000\n", "timers.link_timeout: 4000 is out of range"},
    {"nan rejected",        BASE "[timers]\nhang = nan\n", "is out of range"},
    {"renamed anxious ID",  BASE "[events]\nanxious_id = x\n", "events.anxious_id: renamed to events.anxious_ids"},
    {"anxious ID in a macro", BASE "[macros]\na = anxious_id=x\n[schedule]\na = mon 01:00-02:00 a\n", "anxious_id: renamed to events.anxious_ids"},
    {"retired name in a macro", BASE "[macros]\na = audio.master_gain=0.5\n[schedule]\na = mon 01:00-02:00 a\n", "audio.master_gain: renamed to audio.controller_gain"},
    {"anxious ID list",     BASE "[messages]\nm = cw: A\nn = cw: B\n[events]\nanxious_ids = m,n\n", NULL},
    {"kerchunk lists",      BASE "[messages]\nm = cw: A\nn = cw: B\n[events]\nkerchunk_ids = m,n\nkerchunk_messages = n,m\n", NULL},
    {"kerchunk dangling",   BASE "[events]\nkerchunk_messages = nope\n", "events.kerchunk_messages: no message named 'nope'"},
    {"renamed master gain", BASE "[audio]\nmaster_gain = 0.5\n", "audio.master_gain: renamed to audio.controller_gain"},
    {"absurd gain",         BASE "[audio]\ncontroller_gain = 50.0\n", "audio.controller_gain: 50 is out of range"},
    {"negative wpm",        BASE "[audio]\nmorse_wpm = -3\n", "audio.morse_wpm: -3 is out of range"},
    {"anxious not before deadline", BASE "[messages]\nm = cw: ID\n[events]\nanxious_ids = m\n[timers]\nid_interval = 60\nid_anxious = 60\n",
                                    "timers.id_anxious (60) must be less than"},
    {"missing remote_host", "[link]\nenabled = true\n", "link.remote_host is required"},
    {"registration",        "[link]\nremote_host = 127.0.0.1\nname = k0usy-lawrence\npassphrase = sunflower\n", NULL},
    {"name, no passphrase", "[link]\nremote_host = 127.0.0.1\nname = k0usy-lawrence\n", "link.passphrase is required with link.name"},
    {"passphrase, no name", "[link]\nremote_host = 127.0.0.1\npassphrase = sunflower\n", "link.passphrase needs link.name"},
    {"name with a space",   "[link]\nremote_host = 127.0.0.1\nname = k0usy lawrence\npassphrase = x\n", "link.name: 'k0usy lawrence' must be"},
    {"name too long",       "[link]\nremote_host = 127.0.0.1\nname = k0usy-lawrence-kansas\npassphrase = x\n", "link.name: is too long (max 16"},
    {"passphrase spaces",   "[link]\nremote_host = 127.0.0.1\nname = a\npassphrase = sun flower\n", "link.passphrase: can't contain spaces"},
    {"bad opus frame",      "[link]\nremote_host = x\ncodec = opus\nopus_frame_ms = 30\n", "link.opus_frame_ms must be"},

    {"dtmf settings",       BASE "[dtmf]\nenabled = true\nmin_tone_ms = 50\npad_test_prefix = 85\n", NULL},
    {"dtmf prefix can be off", BASE "[dtmf]\npad_test_prefix =\n", NULL},
    {"dtmf prefix uses #",  BASE "[dtmf]\npad_test_prefix = 8#\n", "dtmf.pad_test_prefix: '8#' can only use"},
    {"dtmf prefix too long", BASE "[dtmf]\npad_test_prefix = 12345678\n", "dtmf.pad_test_prefix: is too long"},
    {"dtmf min tone range", BASE "[dtmf]\nmin_tone_ms = 5\n", "dtmf.min_tone_ms: 5 is out of range"},
    {"dtmf mute hang vs interdigit", BASE "[dtmf]\nmute_hang_ms = 4000\ninterdigit_ms = 4000\n",
                            "dtmf.mute_hang_ms (4000) must be less than dtmf.interdigit_ms (4000)"},

    {"voice variables",     BASE "[messages]\na = voice: F_THE F_TIME F_IS {time} {ampm} _ {greeting}\n", NULL},
    {"replacing a built-in reply", BASE "[messages]\nlink_on_reply = cw: LINK\n", NULL},
    {"silencing a reply",   BASE "[events]\nlink_off_message =\n", NULL},
    {"date and usage variables", BASE "[messages]\na = voice: {day} {date} {year} {keyups} {keyups_local} {keyups_link} {minutes} {minutes_local} {minutes_link} {smeter}\n", NULL},
    {"stats file setting",  BASE "[stats]\nfile = /tmp/x\n", NULL},
    {"stats file off",      BASE "[stats]\nfile =\n", NULL},
    {"variable in cw",      "callsign = W1XYZ\n" BASE "[messages]\na = cw: {time}\n", "only {call} works in cw"},
    {"variable joined to a word", BASE "[messages]\na = voice: {time}Z\n", "unknown placeholder '{time}Z'"},
    {"dtmf code uses D",    BASE "[dtmf]\ntime_code = 3D\n", "dtmf.time_code: '3D' can only use"},
    {"dtmf code used twice", BASE "[dtmf]\nlink_on_code = 39\n", "dtmf.link_on_code: '39' is already used by dtmf.time_code"},
    {"control op code clash", BASE "[dtmf]\ncontrol_op_prefix = 12\nlink_status_code = 1200\n",
                            "dtmf.link_status_code: '1200' starts with dtmf.control_op_prefix '12'"},
    {"repeater code is gone", BASE "[dtmf]\nrepeater_code = 11\n", "dtmf.repeater_code: unknown setting"},
    {"producer declared",   BASE "[external]\nwx = 5400\n[messages]\nm = voice: {wx.temp}\n", NULL},
    {"producer fallback",   BASE "[external]\nwx = 5400 wxna\n[messages]\nwxna = voice: NEGATIVE\nm = voice: {wx.temp}\n", NULL},
    {"external dir",        BASE "[external]\ndir = /tmp/ext\n", NULL},
    {"undeclared producer", BASE "[messages]\nm = voice: {wx.temp}\n", "messages.m: '{wx.temp}' names no producer in [external]"},
    {"bad producer variable", BASE "[external]\nwx = 60\n[messages]\nm = voice: {wx.te-mp}\n",
                            "messages.m: '{wx.te-mp}' is not a producer variable"},
    {"producer variable in cw", "callsign = W1XYZ\n" BASE "[external]\nwx = 60\n[messages]\nm = cw: {wx.temp}\n", "only {call} works in cw"},
    {"producer without lifetime", BASE "[external]\nwx =\n", "external.wx: needs a lifetime in seconds"},
    {"producer lifetime zero", BASE "[external]\nwx = 0\n", "external.wx: needs a lifetime in seconds"},
    {"producer lifetime text", BASE "[external]\nwx = soon\n", "external.wx: needs a lifetime in seconds"},
    {"fallback isn't a message", BASE "[external]\nwx = 60 nope\n", "external.wx: no message named 'nope'"},
    {"two fallbacks",       BASE "[external]\nwx = 60 a b\n", "external.wx: after the lifetime, only one message name"},
    {"bad producer name",   BASE "[external]\nw-x = 60\n", "external.w-x: a producer name is letters, digits and _"},
    {"relative external dir", BASE "[external]\ndir = ext\n", "external.dir: needs an absolute path"},
    {"message reference",   BASE "[messages]\na = voice: HELLO\nm = voice: {msg:a} THERE\n", NULL},
    {"reference to nothing", BASE "[messages]\nm = voice: {msg:nope}\n", "messages.m: no message named 'nope'"},
    {"reference two deep",  BASE "[messages]\na = voice: HELLO\nb = voice: {msg:a}\nm = voice: {msg:b}\n",
                            "messages.m: {msg:b} refers to a message that refers to another; only one level"},
    {"reference to itself", BASE "[messages]\nm = voice: HELLO {msg:m}\n",
                            "messages.m: {msg:m} refers to a message that refers to another"},
    {"empty reference",     BASE "[messages]\nm = voice: {msg:}\n", "messages.m: '{msg:}' is not a message reference"},
    {"reference in cw",     BASE "[messages]\na = voice: HELLO\nm = cw: {msg:a}\n", "only {call} works in cw"},
    {"fallback with a producer", BASE "[external]\nwx = 60 na\n[messages]\nna = voice: {wx.temp}\n",
                            "external.wx: the fallback 'na' can't contain {msg:} or {producer.field}"},
    {"fallback with a reference", BASE "[external]\nwx = 60 na\n[messages]\na = voice: HELLO\nna = voice: {msg:a}\n",
                            "external.wx: the fallback 'na' can't contain {msg:} or {producer.field}"},
    {"read slot",           BASE "[dtmf]\nread_17 = m\n[messages]\nm = cw: A\n", NULL},
    {"read slot names a missing message", BASE "[dtmf]\nread_17 = nope\n", "dtmf.read_17: no message named 'nope'"},
    {"read slot with two names", BASE "[dtmf]\nread_17 = a, b\n", "dtmf.read_17: needs one message name"},
    {"read slot with one digit", BASE "[dtmf]\nread_7 = m\n[messages]\nm = cw: A\n", "dtmf.read_7: unknown setting"},
    {"read prefix can be off", BASE "[dtmf]\nread_prefix =\n", NULL},
    {"code under read prefix", BASE "[dtmf]\ntime_code = 49\n",
                            "dtmf.time_code: '49' starts with dtmf.read_prefix '4', which takes 2 keys after it"},
    {"opus frame too big",   "[link]\nremote_host = 127.0.0.1\ncodec = opus\nopus_bitrate = 64000\nopus_frame_ms = 60\n", "480 bytes a frame, over the 256-byte limit"},
    {"jitter prefill 0",     BASE "[link]\nremote_host = 127.0.0.1\njitter_prefill_ms = 0\n", NULL},
    {"jitter prefill 300",   BASE "[link]\nremote_host = 127.0.0.1\njitter_prefill_ms = 300\n", NULL},
    {"jitter prefill steps", BASE "[link]\nremote_host = 127.0.0.1\njitter_prefill_ms = 50\n",
                             "link.jitter_prefill_ms: 50 is not a multiple of 20 ms"},
    {"jitter prefill range", BASE "[link]\nremote_host = 127.0.0.1\njitter_prefill_ms = 320\n",
                             "link.jitter_prefill_ms: 320 is out of range"},
    {"link host is a name",  "[link]\nremote_host = localhost\n", "link.remote_host: 'localhost' must be an IPv4 address"},
    {"manual window",        BASE "[macros]\nwx = id=07 timeout=0\n", NULL},
    {"window id twice",      BASE "[macros]\na = id=07 timeout=0\nb = id=07 hang=1\n[schedule]\nb = tue 19:00-20:00 b\n",
                            "macros.b: id=07 is already used by macros.a"},
    {"window id one digit",  BASE "[macros]\nwx = id=7 timeout=0\n", "macros.wx: id= needs two digits"},
    {"window that never opens", BASE "[macros]\nwx = timeout=0\n", NULL},
    {"window link",          BASE "[link]\nremote_host = 127.0.0.1\n[macros]\nnet = link=off\n[schedule]\nnet = tue 19:00-20:00 net\n", NULL},
    {"old usage variable",   BASE "[messages]\na = voice: {keyups_day}\n", "unknown placeholder '{keyups_day}'"},
    {"macro stats reset",    BASE "[macros]\nz = id=08 stats=reset\n", NULL},
    {"macro stats value",    BASE "[macros]\nz = stats=off\n", "macros.z: stats= can only be reset"},
    {"macro empty",          BASE "[macros]\nz = id=08\n", "macros.z: changes nothing"},
    {"macro announce",       BASE "[messages]\nhi = cw: A\n[macros]\nz = id=08 announce=hi\n", NULL},
    {"macro announce dangling", BASE "[macros]\nz = id=08 announce=nope\n", "macros.z: no message named 'nope'"},
    {"one-shot",             BASE "[macros]\nz = stats=reset\n[schedule]\nd = once daily 00:00 z\n", NULL},
    {"one-shot settings",    BASE "[macros]\nz = hang=1\n[schedule]\nd = once mon,2nd-tue 06:30 z\n", NULL},
    {"one-shot announce only", BASE "[messages]\nhi = cw: A\n[schedule]\nd = once tue 19:15 announce=hi\n", NULL},
    {"one-shot with a window", BASE "[macros]\nz = stats=reset\n[schedule]\nd = once daily 00:00-00:01 z\n", "schedule.d: a one-shot has one time"},
    {"one time, no once",    BASE "[macros]\nz = stats=reset\n[schedule]\nd = daily 00:00 z\n", "schedule.d: one time needs 'once'"},
    {"one-shot bad time",    BASE "[macros]\nz = stats=reset\n[schedule]\nd = once daily 24:00 z\n", "schedule.d: '24:00' is not a valid time"},
    {"one-shot no time",     BASE "[macros]\nz = stats=reset\n[schedule]\nd = once daily\n", "schedule.d: expected HH:MM after 'daily'"},
    {"once alone",           BASE "[schedule]\nd = once\n", "schedule.d: 'once' needs DAYS HH:MM"},
    {"one-shot field",       BASE "[external]\nsite = 60\n[macros]\nz = hang=1\n[schedule]\nd = once daily 00:00 {site.a} z\n", "schedule.d: a one-shot can't have a producer field"},
    {"macro typo",           BASE "[macros]\nlocal_net = hang=1\n[schedule]\nd = daily 00:00-01:00 locl_net\n", "schedule.d: no macro named 'locl_net' (did you mean 'local_net'?)"},
    {"two macros",           BASE "[macros]\ny = hang=1\nz = hang=2\n[schedule]\nd = daily 00:00-01:00 y z\n", "schedule.d: 'z': only one macro"},
    {"macro with two windows", BASE "[macros]\nz = hang=1\n[schedule]\nd = daily 00:00-01:00 z\ne = mon 05:00-06:00 z\n", NULL},
    {"1.2 setting in a window", BASE "[schedule]\nd = daily 00:00-01:00 hang=1\n", "schedule.d: 'hang=1' goes in [macros]"},
    {"1.2 id in a window",   BASE "[schedule]\nd = id=07 timeout=0\n", "schedule.d: 'id=07' goes in [macros]"},
    {"window link value",    BASE "[link]\nremote_host = 127.0.0.1\n[macros]\nnet = link=maybe\n[schedule]\nnet = tue 19:00-20:00 net\n",
                            "macros.net: link= needs off, rx or tx"},
    {"window link rx",       BASE "[link]\nremote_host = 127.0.0.1\n[macros]\nnet = link=rx\n[schedule]\nnet = tue 19:00-20:00 net\n", NULL},
    {"link auto-off",        BASE "[link]\nauto_off_min = 120\nauto_off_mode = absolute\n", NULL},
    {"link auto-off mode",   BASE "[link]\nauto_off_mode = sometimes\n", "link.auto_off_mode: 'sometimes' is not valid"},
    {"link auto-off range",  BASE "[link]\nauto_off_min = 20000\n", "link.auto_off_min: 20000 is out of range"},
    {"mmdvm address bad",    BASE "[mmdvm]\nrpt_address = 127.0.0.300\n", "mmdvm.rpt_address: '127.0.0.300' must be an IPv4 address"},
    {"dtmf code too short",  BASE "[dtmf]\ntime_code = 3\n", "dtmf.time_code: '3' must be at least 2 keys"},
    {"regen code too short", BASE "[dtmf]\nregen_code = 6\n", "dtmf.regen_code: '6' must be at least 2 keys"},
    {"code under pad test",  BASE "[dtmf]\ntime_code = 55\n", "dtmf.time_code: '55' starts with dtmf.pad_test_prefix '5', which takes every key after it"},
    {"regen under pad test", BASE "[dtmf]\nregen_code = 59\n", "dtmf.regen_code: '59' starts with dtmf.pad_test_prefix '5'"},
    {"code under regen",     BASE "[dtmf]\nregen_code = 69\nlink_on_code = 691\n", "dtmf.link_on_code: '691' starts with dtmf.regen_code '69'"},
    {"prefix under regen",   BASE "[dtmf]\nregen_code = 69\ncontrol_op_prefix = 690\n",
                            "dtmf.control_op_prefix + 00: '69000' starts with dtmf.regen_code '69'"},
    {"user code under prefix", BASE "[dtmf]\ntime_code = 1239\n",
                            "dtmf.time_code: '1239' starts with dtmf.control_op_prefix '123'"},
    {"prefix uses D",        BASE "[dtmf]\ncontrol_op_prefix = 1D\n", "dtmf.control_op_prefix + 00: '1D00' can only use"},
    {"user code above prefix", BASE "[dtmf]\ncontrol_op_prefix = 391\n", NULL},
    {"code under default regen", BASE "[dtmf]\ntime_code = 315\n", "dtmf.time_code: '315' starts with dtmf.regen_code '31'"},
    {"regen level range",    BASE "[dtmf]\nregen_level = 1.5\n", "regen_level"},
    {"control op prefix",    BASE "[dtmf]\ncontrol_op_prefix = 8642\n", NULL},
    {"control op tier off",  BASE "[dtmf]\ncontrol_op_prefix =\n", NULL},
    {"dtmf codes can be off", BASE "[dtmf]\ntime_code =\nlink_on_code =\nlink_off_code =\n", NULL},
    {"ct dangling",         BASE "[events]\nct_link_off_message = nope\n", "events.ct_link_off_message: no message named 'nope'"},

    {"old ct_message name", BASE "[events]\nct_message = honk\n", "events.ct_message: renamed to events.ct_link_on_message"},
    {"tail settings",       BASE "[messages]\nm = cw: NET\n[events]\ntail_messages = m\n[timers]\ntail_every = 5\ntail_min_interval = 300\n", NULL},
    {"old tail_after_hang name", BASE "[timers]\ntail_after_hang = 300\n", "timers.tail_after_hang: replaced by timers.tail_min_interval"},
    {"old tail_message name", BASE "[events]\ntail_message = honk\n", "events.tail_message: renamed to events.tail_messages"},
    {"old tail_message in a schedule", BASE "[macros]\na = tail_message=honk\n[schedule]\na = mon 01:00-02:00 a\n", "tail_message: renamed to events.tail_messages"},
    {"tail message list", BASE "[messages]\nm = cw: A\nn = cw: B\n[events]\ntail_messages = m,n\n[macros]\na = tail_messages=n,m\n[schedule]\na = mon 01:00-02:00 a\n", NULL},
    {"tail message dangling", BASE "[events]\ntail_messages = nope\n", "events.tail_messages: no message named 'nope'"},

    {"schedule entry",      BASE "[messages]\nm = cw: NET\n[macros]\nnet = tail_messages=m\n[schedule]\nnet = wed 07:00-19:25 net\n", NULL},
    {"schedule day lists",  BASE "[messages]\nm = cw: NET\n[macros]\na = tail_messages=m\nb = tail_messages=m\nc = tail_messages=\n[schedule]\na = mon,wed,fri 07:00-08:00 a\nb = weekends 07:00-08:00 b\nc = DAILY 07:00-08:00 c\n", NULL},
    {"schedule overnight",  BASE "[messages]\nm = cw: NET\n[macros]\na = ct_link_on_message=m\n[schedule]\na = fri 22:00-02:00 a\n", NULL},
    {"schedule date rules", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\nb = tail_messages=m\n[schedule]\na = 2nd-tue,5th-sun,15th,31st,last-day,dec-8,feb-29,JUL-4 19:00-21:00 a\nb = mon,1st-fri 19:00-21:00 b\n", NULL},
    {"schedule 6th weekday", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 6th-tue 19:00-21:00 a\n", "'6th-tue' is not valid days"},
    {"schedule 32nd", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 32nd 19:00-21:00 a\n", "'32nd' is not valid days"},
    {"schedule wrong suffix", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 2th-tue 19:00-21:00 a\n", "'2th-tue' is not valid days"},
    {"schedule 11st", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 11st 19:00-21:00 a\n", "'11st' is not valid days"},
    {"schedule 0th", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 0th 19:00-21:00 a\n", "'0th' is not valid days"},
    {"schedule bare number", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 15 19:00-21:00 a\n", "'15' is not valid days"},
    {"schedule feb-30", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = feb-30 19:00-21:00 a\n", "'feb-30' is not valid days"},
    {"schedule apr-31", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = apr-31 19:00-21:00 a\n", "'apr-31' is not valid days"},
    {"schedule dec-0", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = dec-0 19:00-21:00 a\n", "'dec-0' is not valid days"},
    {"schedule dec-8x", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = dec-8x 19:00-21:00 a\n", "'dec-8x' is not valid days"},
    {"schedule last-fri", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = last-fri 19:00-21:00 a\n", "'last-fri' is not valid days"},
    {"schedule too many rules", BASE "[messages]\nm = cw: A\n[macros]\na = tail_messages=m\n[schedule]\na = 1st,2nd,3rd,4th,5th,6th,7th,8th,9th 19:00-21:00 a\n", "'1st,2nd,3rd,4th,5th,6th,7th,8th,9th' is not valid days"},
    {"impolite_id empty", BASE "[events]\nimpolite_id =\n", "events.impolite_id is required"},
    {"impolite_id empty in a window", BASE "[events]\nimpolite_id = honk\n[macros]\na = impolite_id=\n[schedule]\na = mon 01:00-02:00 a\n", "impolite_id can't be empty"},
    {"impolite_id changed in a window", BASE "[events]\nimpolite_id = honk\n[macros]\na = impolite_id=beep\n[schedule]\na = mon 01:00-02:00 a\n", NULL},
    {"schedule += and -=", BASE "[messages]\nm = cw: A\nn = cw: B\n[macros]\na = tail_messages+=m,n mandatory_ids-=m\n[schedule]\na = mon 01:00-02:00 a\n", NULL},
    {"schedule += on one message", BASE "[messages]\nm = cw: A\n[macros]\na = ct_link_on_message+=m\n[schedule]\na = mon 01:00-02:00 a\n", "ct_link_on_message takes one value, so it can't use += or -="},
    {"schedule -= on one message", BASE "[messages]\nm = cw: A\n[macros]\na = ct_link_on_message-=m\n[schedule]\na = mon 01:00-02:00 a\n", "ct_link_on_message takes one value, so it can't use += or -="},
    {"schedule += empty", BASE "[macros]\na = tail_messages+=\n[schedule]\na = mon 01:00-02:00 a\n", "tail_messages+= needs at least one message"},
    {"schedule -= empty", BASE "[macros]\na = mandatory_ids-=\n[schedule]\na = mon 01:00-02:00 a\n", "mandatory_ids-= needs at least one message"},
    {"schedule += dangling", BASE "[macros]\na = tail_messages+=nope\n[schedule]\na = mon 01:00-02:00 a\n", "no message named 'nope'"},
    {"schedule list value", BASE "[messages]\nm = cw: A\nn = cw: B\n[macros]\na = mandatory_ids=m,n\n[schedule]\na = mon 01:00-02:00 a\n", NULL},
    {"schedule bad day",    BASE "[macros]\na = ct_link_on_message=\n[schedule]\na = wednsday 07:00-08:00 a\n", "schedule.a: 'wednsday' is not valid days"},
    {"schedule bad time",   BASE "[macros]\na = ct_link_on_message=\n[schedule]\na = wed 25:00-26:00 a\n", "schedule.a: '25:00-26:00' is not a valid time window"},
    {"schedule empty window", BASE "[macros]\na = ct_link_on_message=\n[schedule]\na = wed 07:00-07:00 a\n", "starts and ends at the same time"},
    {"schedule no settings", BASE "[schedule]\na = wed 07:00-08:00\n", "schedule.a: does nothing"},
    {"dtmf part",           BASE "[messages]\na = dtmf: 123*#abcd\nb = dtmf: 12:50/25 _500 34@0.5 56:80/80@1\n", NULL},
    {"dtmf bad key",        BASE "[messages]\na = dtmf: 12E\n", "messages.a: bad dtmf '12E'"},
    {"dtmf bad timing",     BASE "[messages]\na = dtmf: 12:/50\n", "messages.a: bad dtmf '12:/50'"},
    {"dtmf level too high", BASE "[messages]\na = dtmf: 12@3\n", "messages.a: bad dtmf '12@3'"},
    {"dtmf empty",          BASE "[messages]\na = dtmf:\n", "messages.a: dtmf needs at least one key"},
    {"schedule too short",  BASE "[schedule]\na = wed\n", "schedule.a: expected DAYS HH:MM-HH:MM"},
    {"field window",        BASE "[external]\nsite = 60\n[messages]\nalarm = voice: ALARM\n"
                            "[schedule]\na = {site.alarm} announce=alarm\n", NULL},
    {"field and time window", BASE "[external]\nsite = 60\n[macros]\na = hang=1\n[schedule]\na = daily 07:00-22:00 {site.alarm} a\n", NULL},
    {"time window announce", BASE "[messages]\nhi = voice: HELLO\n[schedule]\na = daily 08:00-08:01 announce=hi\n", NULL},
    {"window field undeclared", BASE "[macros]\na = hang=1\n[schedule]\na = {site.alarm} a\n", "schedule.a: '{site.alarm}' names no producer"},
    {"announce no message", BASE "[external]\nsite = 60\n[schedule]\na = {site.alarm} announce=nope\n",
                            "schedule.a: no message named 'nope'"},
    {"announce empty",      BASE "[external]\nsite = 60\n[schedule]\na = {site.alarm} announce=\n",
                            "schedule.a: announce= needs a message name"},
    {"schedule a timer",    BASE "[macros]\na = hang=3 timeout=600 timers.ct_delay=0\n[schedule]\na = wed 07:00-08:00 a\n", NULL},
    {"schedule audio",      BASE "[macros]\na = morse_wpm=15 morse_pitch=600 controller_gain=0.8\n[schedule]\na = wed 07:00-08:00 a\n", NULL},
    {"schedule dtmf",       BASE "[macros]\na = link_on_code= interdigit_ms=6000\n[schedule]\na = wed 07:00-08:00 a\n", NULL},
    {"schedule out of range", BASE "[macros]\na = hang=900\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: hang: 900 is out of range (0 to 600)"},
    {"schedule not a number", BASE "[macros]\na = hang=long\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: hang: 'long' must be a number"},
    {"schedule unknown",    BASE "[macros]\na = hnag=3\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: 'hnag' is not a setting (did you mean hang?)"},
    {"schedule wrong section", BASE "[macros]\na = audio.hang=3\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: 'audio.hang' is not a setting (did you mean timers.hang?)"},
    {"schedule ambiguous",  BASE "[macros]\na = enabled=false\n[schedule]\na = wed 07:00-08:00 a\n", "'enabled' is in more than one section; write it as section.enabled"},
    {"schedule regen",      BASE "[macros]\na = regen_tone_ms=80\n[schedule]\na = wed 07:00-08:00 a\n", "dtmf.regen_tone_ms can't be in a macro: it only takes effect at startup"},
    {"schedule beep",       BASE "[macros]\na = cover_message=beep\n[schedule]\na = wed 07:00-08:00 a\n", "dtmf.cover_message can't be in a macro: it only takes effect at startup"},
    {"link_ct lines",       BASE "[link_ct]\nlawrence = yellow_jacket\nK0USY/2 = bumble_bee\n", NULL},
    {"link_ct off",         BASE "[link]\nct_by_name = false\n[link_ct]\nlawrence = yellow_jacket\n", NULL},
    {"link_ct in a macro",  BASE "[macros]\nnet = ct_by_name=false\n[schedule]\nnet = wed 19:00-20:00 net\n", NULL},
    {"link_ct dangling, with hint", BASE "[link_ct]\nlawrence = yelow_jacket\n",
                            "line 4: link_ct.lawrence: no message named 'yelow_jacket' (did you mean 'yellow_jacket'?)"},
    {"link_ct two messages", BASE "[link_ct]\nlawrence = honk,beep\n", "line 4: link_ct.lawrence: needs one message name"},
    {"link_ct empty",       BASE "[link_ct]\nlawrence =\n", "line 4: link_ct.lawrence: needs one message name"},
    {"link_ct bad name",    BASE "[link_ct]\nlaw.rence = honk\n", "link_ct.law.rence: a repeater name is 1 to 16"},
    {"link_ct name too long", BASE "[link_ct]\nabcdefghijklmnopq = honk\n", "a repeater name is 1 to 16"},
    {"link_ct twice",       BASE "[link_ct]\nlawrence = honk\nlawrence = beep\n", "line 5: lawrence: already set on line 4"},
    {"schedule startup only", BASE "[macros]\na = link.enabled=false\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: link.enabled can't be in a macro: it only takes effect at startup"},
    {"schedule callsign",   BASE "[macros]\na = callsign=N0CALL\n[schedule]\na = wed 07:00-08:00 a\n", "callsign can't be in a macro: it only takes effect at startup"},
    {"schedule startup",    BASE "[macros]\na = startup_message=\n[schedule]\na = wed 07:00-08:00 a\n", "events.startup_message can't be in a macro: it only plays at startup"},
    {"schedule code clash", BASE "[macros]\na = time_code=38\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: dtmf.stats_code: '38' is already used by dtmf.time_code"},
    {"schedule mute vs interdigit", BASE "[macros]\na = interdigit_ms=1000\n[schedule]\na = wed 07:00-08:00 a\n", "macros.a: dtmf.mute_hang_ms (1500) must be less than dtmf.interdigit_ms (1000)"},
    {"schedule no equals",  BASE "[macros]\na = tail_messages\n[schedule]\na = wed 07:00-08:00 a\n", "expected setting=value"},
    {"schedule dangling, with hint", BASE "[macros]\na = ct_link_on_message=yelow_jacket\n[schedule]\na = wed 07:00-08:00 a\n", "no message named 'yelow_jacket' (did you mean 'yellow_jacket'?)"},
    {"schedule single takes one", BASE "[messages]\nm = cw: A\n[macros]\na = ct_link_on_message=m,m\n[schedule]\na = mon 01:00-02:00 a\n", "ct_link_on_message takes at most 1 name"},

    {"misspelled mandatory_ids", BASE "[events]\nmandatory_id = honk\n", "events.mandatory_id: unknown setting (did you mean events.mandatory_ids?)"},
    {"mandatory_ids dangling",   BASE "[events]\nmandatory_ids = nope\n", "line 4: events.mandatory_ids: no message named 'nope'"},
    {"list without commas", BASE "[events]\ninitial_ids = honk honk\n", "events.initial_ids: 'honk honk' needs commas"},
    {"too many ids",        BASE "[events]\ninitial_ids = honk,honk,honk,honk,honk,honk,honk,honk,honk\n", "events.initial_ids: has 9 entries (max 8)"},
    {"event dangling, with hint", BASE "[events]\nct_link_on_message = yelow_jacket\n",
                                  "line 4: events.ct_link_on_message: no message named 'yelow_jacket' (did you mean 'yellow_jacket'?)"},

    {"missing tone frequency", BASE "[messages]\na = tone: :100\n", "bad tone ':100'"},
    {"tone wrong separator", BASE "[messages]\na = tone: 660;50\n", "line 4: messages.a: bad tone '660;50'"},
    {"tone missing ms",     BASE "[messages]\na = tone: 660\n", "bad tone '660'"},
    {"tone trailing junk",  BASE "[messages]\na = tone: 660:50ms\n", "bad tone '660:50ms'"},
    {"tone bare underscore", BASE "[messages]\na = tone: _\n", "bad tone '_'"},
    {"tone level range",    BASE "[messages]\na = tone: 800:100@7\n", "level is out of range"},
    {"tone negative level", BASE "[messages]\na = tone: 800:100@-1\n", "level is out of range"},
    {"tone negative ms",    BASE "[messages]\na = tone: 800:-100\n", "duration is out of range"},
    {"tone above Nyquist",  BASE "[messages]\na = tone: 5000:100\n", "frequency is out of range"},
    {"empty tone",          BASE "[messages]\na = tone:\n", "tone needs at least one note"},
    {"too many tones",      BASE "[messages]\na = tone: 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1 1:1\n",
                            "more than 32 elements"},
    {"unknown part type",   BASE "[messages]\na = tnoe: 800:100\n", "unknown type 'tnoe' (did you mean tone?)"},
    {"type without a colon", BASE "[messages]\na = voice REPEATER\n", "line 4: messages.a: 'voice' needs a colon after it, e.g. voice: ..."},
    {"tone without a colon", BASE "[messages]\na = tone 660:50\n", "'tone' needs a colon after it"},
    {"later part without a colon", BASE "[messages]\na = cw: ID | voice REPEATER\n", "'voice' needs a colon after it"},
    {"no type at all",      BASE "[messages]\na = REPEATER\n", "expected cw:, voice:, tone: or dtmf: before 'REPEATER'"},
    {"space before the colon is fine", BASE "[messages]\na = voice : REPEATER\n", NULL},
    {"message has no content", BASE "[messages]\na =\n", "messages.a: has no content"},
    {"empty segment",       BASE "[messages]\na = cw: ID |\n", "empty segment"},
    {"cw without text",     BASE "[messages]\na = cw:\n", "cw needs text"},
    {"cw too long",         BASE "[messages]\na = cw: AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n", "cw text is too long"},
    {"voice without words", BASE "[messages]\na = voice:\n", "voice needs at least one word"},
    {"long message name",   BASE "[messages]\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = cw: X\n", "is too long (max 31"},
    {"long clip name",      BASE "[messages]\na = voice: AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n", "is too long"},
    {"too many voice words", BASE "[messages]\na = voice: A A A A A A A A A A A A A A A A A A A A A A A A A A A A A A A A A\n", "more than 32 words"},

    {"{call} with no callsign", BASE "[messages]\na = cw: {call}\n", "uses {call} but no callsign is set"},
    {"voice {call} with no callsign", BASE "[messages]\na = voice: {call}\n", "uses {call} but no callsign is set"},
    {"callsign with a suffix", "callsign = W1XYZ/R\n" BASE, "line 1: callsign: 'W1XYZ/R' must be letters and digits only"},
    {"callsign too long",   "callsign = AAAAAAAAAAAAAAAAAAAA\n" BASE, "callsign: is too long"},
    {"unknown cw placeholder", "callsign = W1XYZ\n" BASE "[messages]\na = cw: {cal}\n", "unknown placeholder"},
    {"unknown voice placeholder", "callsign = W1XYZ\n" BASE "[messages]\na = voice: {cal}\n", "unknown placeholder"},
    {"{call} joined to a voice word", "callsign = W1XYZ\n" BASE "[messages]\na = voice: {call}/R\n", "unknown placeholder"},
};

static const char *CONF_TMP = "build/tests/config_test.conf";
static const char *LOG_TMP  = "build/tests/config_test.log";

static config_t s_cfg;   /* too large for the stack */
static char     s_log[8192];

static void write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "w");
    if (!fp) {
        perror(path);
        exit(1);
    }
    fputs(text, fp);
    fclose(fp);
}

/* config_load with stderr captured into s_log. */
static int capture_load(const char *path)
{
    fflush(stderr);
    int saved = dup(STDERR_FILENO);
    if (!freopen(LOG_TMP, "w", stderr))
        exit(1);
    g_log_level = LOG_LEVEL_INFO;
    config_free(&s_cfg);
    int rc = config_load(&s_cfg, path);
    fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);

    FILE *fp = fopen(LOG_TMP, "r");
    size_t n = fp ? fread(s_log, 1, sizeof(s_log) - 1, fp) : 0;
    s_log[n] = '\0';
    if (fp)
        fclose(fp);
    return rc;
}

/* impolite_id is required, so add one unless the test is about it. At the end, to leave
 * the line numbers in expected messages alone. */
static int load_text(const char *text)
{
    static char full[8192];
    const char *extra = strstr(text, "impolite_id") ? "" : "\n[events]\nimpolite_id = honk\n";
    snprintf(full, sizeof(full), "%s%s", text, extra);
    write_file(CONF_TMP, full);
    return capture_load(CONF_TMP);
}


/* A clip's length in samples, at the default clock; 0 = no such clip. */
static size_t clip_n(vocab_cache_t *vc, const char *name)
{
    vocab_clip_t c;
    if (!vocab_find(vc, name, &c))
        return 0;
    return c.word ? lpc_length(lpc_chip_length(c.word->data, c.word->len), 8000) : c.n;
}

/* The samples in a run of clips, back to back. */
static size_t clips_n(vocab_cache_t *vc, const char *words)
{
    char copy[256], *save = NULL;
    size_t total = 0;
    snprintf(copy, sizeof(copy), "%s", words);
    for (char *w = strtok_r(copy, " ", &save); w; w = strtok_r(NULL, " ", &save))
        total += clip_n(vc, w);
    return total;
}

static const config_elem_t *element(const char *message, int i)
{
    const config_message_t *m = config_find_message(&s_cfg, message);
    return m && i < m->nelements ? &m->elements[i] : NULL;
}

/* The settings with the open windows' macros executed in file order. */
static void evaluate(const struct tm *t, const bool *field_on, config_t *run, bool open[CFG_MAX_SCHEDULE])
{
    *run = s_cfg;
    for (int i = 0; i < s_cfg.nschedule; i++) {
        open[i] = schedule_window_open(&s_cfg.schedule[i], t, field_on && field_on[i]);
        if (open[i] && s_cfg.schedule[i].macro >= 0)
            config_execute_macro(run, &s_cfg.macros[s_cfg.schedule[i].macro]);
    }
}

static const char *list(char (*names)[CFG_NAME_STR], int n)
{
    static char out[256];
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        strcat(out, i ? "," : "");
        strcat(out, names[i]);
    }
    return out;
}

int main(void)
{
    printf("[1] each config fails and names the problem, or loads cleanly\n");
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        const test_case_t *c = &CASES[i];
        int rc = load_text(c->conf);
        int ok = c->expect ? (rc != 0 && strstr(s_log, c->expect)) : rc == 0;
        check(ok, "%s", c->name);
        if (!ok)
            printf("         rc=%d log: %s\n", rc, s_log);
    }

    printf("[2] one pass reports every problem, not just the first\n");
    int rc = load_text(BASE "[timers]\nhnag = 1.0\ntimeout = -1\n[events]\nct_link_on_message = nope\n");
    check(rc != 0, "load fails");
    check(strstr(s_log, "line 4: timers.hnag") != NULL, "reports the unknown key");
    check(strstr(s_log, "line 5: timers.timeout") != NULL, "reports the bad range");
    check(strstr(s_log, "line 7: events.ct_link_on_message") != NULL,
          "reports the dangling reference");

    printf("[3] values land where they should\n");
    rc = load_text(BASE "[timers]\nhang = 9\n");
    check(rc == 0 && s_cfg.timers.hang == 9.0, "hang loaded");
    check(strstr(s_log, "mandatory IDs will use events.impolite_id") != NULL,
          "no mandatory IDs warns");
    check(s_cfg.mmdvm.local_port == 4810 && s_cfg.mmdvm.rpt_port == 3810,
          "mmdvm ports default to the MMDVM-Host pairing");

    rc = load_text(BASE "[events]\nmandatory_ids = a, b\n[messages]\na = cw: ID\nb = cw: ID\n");
    check(rc == 0 && s_cfg.events.n_mandatory_ids == 2
          && strcmp(s_cfg.events.mandatory_ids[1], "b") == 0, "name list splits on commas");

    rc = load_text(BASE "[messages]\nm = tone: 500+700:100 _30 1200:60@0.9\n");
    const config_elem_t *e0 = element("m", 0), *e1 = element("m", 1), *e2 = element("m", 2);
    check(rc == 0 && e0 && e0->freq1 == 500 && e0->freq2 == 700 && e0->ms == 100 && e0->amp < 0,
          "dual tone");
    check(e1 && e1->freq1 == 0 && e1->freq2 == 0 && e1->ms == 30 && e1->amp == 0, "silence");
    check(e2 && e2->freq1 == 1200 && e2->amp == 0.9, "per-note level");

    rc = load_text(BASE "[messages]\nm = voice: REPEATER _ _400 | tone: 700:50 900:50 | cw: HI  THERE\n");
    const config_message_t *mixed = config_find_message(&s_cfg, "m");
    check(rc == 0 && mixed && mixed->nelements == 4, "| joins parts, each note is an element");
    e0 = element("m", 0);
    check(e0 && e0->type == ELEM_VOICE && e0->n_voice_words == 3
          && e0->voice_words[1].is_gap && e0->voice_words[1].gap_ms == -1
          && e0->voice_words[2].gap_ms == 400, "voice words and pauses");
    e2 = element("m", 3);
    check(e2 && e2->type == ELEM_CW && strcmp(e2->cw_text, "HI  THERE") == 0,
          "cw keeps its spaces");

    rc = load_text(BASE "[messages]\nm = cw: DE W1XYZ: QSL\n");
    e0 = element("m", 0);
    check(rc == 0 && e0 && strcmp(e0->cw_text, "DE W1XYZ: QSL") == 0,
          "cw text can contain a colon");

    printf("[4] {call} is the bare callsign\n");
    rc = load_text("callsign = w1xyz\n" BASE "[messages]\nc = cw: {call}/R DE {call}\nv = voice: THISIS {call} REPEATER\n");
    check(rc == 0, "loads");
    e0 = element("c", 0);
    check(e0 && strcmp(e0->cw_text, "W1XYZ/R DE W1XYZ") == 0,
          "cw substitutes, suffix comes from the message");
    e1 = element("v", 0);
    static const char *const SPOKEN[] = {"THISIS", "W", "ONE", "X", "Y", "Z", "REPEATER"};
    int spoken = e1 && e1->n_voice_words == 7;
    for (int i = 0; spoken && i < 7; i++)
        spoken = strcmp(e1->voice_words[i].clip, SPOKEN[i]) == 0;
    check(spoken, "voice spells it out, suffix comes from the message");

    printf("[5] tone catalog\n");
    rc = load_text(BASE);
    const config_elem_t *catalog = element("yellow_jacket", 2);
    check(rc == 0 && catalog && catalog->freq1 == 660 && catalog->ms == 50,
          "available without being in the config");
    check(s_cfg.nmessages == 43, "all 30 tones and 13 built-in replies loaded");
    check(element("timeout_warn", 0) && element("timeout_warn", 0)->amp == 0.9,
          "loud warning keeps its own level");

    rc = load_text(BASE "[messages]\nyellow_jacket = tone: 100:10\nmine = tone: 200:20\n");
    const config_message_t *over = config_find_message(&s_cfg, "yellow_jacket");
    check(rc == 0 && over && over->nelements == 1 && over->elements[0].freq1 == 100,
          "same name replaces the catalog tone");
    check(s_cfg.nmessages == 44, "replacing doesn't add a message, a new tone does");

    printf("[6] schedule settings and warnings\n");
    rc = load_text(BASE "[macros]\nnet = timeout=0\n[schedule]\nnet = wed 19:00-20:00 net\n");
    check(rc == 0 && strstr(s_log, "macros.net: timers.timeout is 0") != NULL,
          "a window that turns the time-out off warns, naming it");
    rc = load_text(BASE "[timers]\ntimeout = 0\n[macros]\nnet = hang=1\n[schedule]\nnet = wed 19:00-20:00 net\n");
    check(rc == 0 && strstr(s_log, "timers.timeout is 0") && !strstr(s_log, "macros.net: timers.timeout"),
          "a window doesn't repeat the file's own warning");
    rc = load_text(BASE "[messages]\nm = cw: A\n[events]\ntail_messages = m\n");
    check(rc == 0 && s_cfg.timers.tail_every == 0 && strstr(s_log, "tail_every is 0"),
          "tail_every defaults to 0, which warns when a tail message is set");
    rc = load_text(BASE "[messages]\nm = cw: A\n[events]\ntail_messages = m\n[macros]\nnight = tail_every=5\n[schedule]\nnight = daily 22:00-06:00 night\n");
    check(rc == 0 && !strstr(s_log, "tail_every is 0"), "... but not when a window sets the count");
    {
        static config_t run;
        bool active[CFG_MAX_SCHEDULE];
        struct tm t = {.tm_wday = 3, .tm_hour = 19, .tm_min = 30};
        load_text(BASE "[macros]\nnet = timeout=600 hang=1.5 morse_wpm=15 link_on_code=\n[schedule]\nnet = wed 19:00-20:00 net\n");
        evaluate(&t, NULL, &run, active);
        check(run.timers.timeout == 600.0 && run.timers.hang == 1.5 && run.audio.morse_wpm == 15
              && run.dtmf.link_on_code[0] == 0, "numbers and codes apply while the window is open");
        check(s_cfg.timers.timeout == 180.0 && s_cfg.audio.morse_wpm == 20 && strcmp(s_cfg.dtmf.link_on_code, "72") == 0,
              "the file's own settings are untouched");
        t.tm_hour = 20;
        evaluate(&t, NULL, &run, active);
        check(run.timers.timeout == 180.0 && run.timers.hang == s_cfg.timers.hang,
              "and end with it");
    }

    rc = load_text(BASE "[messages]\nc = cw: W1XYZ\n[events]\nimpolite_id = c\n" "[audio]\nmorse_wpm = 25\n");
    check(rc == 0 && strstr(s_log, "may not exceed 20 wpm") != NULL,
          "a CW ID over 20 wpm warns, citing the US rule, but loads");
    rc = load_text(BASE "[messages]\nv = voice: THISIS\n[events]\ninitial_ids = v\nmandatory_ids = v\nimpolite_id = v\n[audio]\nmorse_wpm = 25\n");
    check(rc == 0 && !strstr(s_log, "20 wpm"), "... but not when no ID uses CW");
    rc = load_text(BASE "[messages]\nc = cw: W1XYZ\n[events]\nimpolite_id = c\n" "[macros]\nfast = morse_wpm=30\n[schedule]\nfast = sat 08:00-09:00 fast\n");
    check(rc == 0 && strstr(s_log, "macros.fast: audio.morse_wpm is 30"),
          "... and from a window, naming it");
    rc = load_text(BASE "[timers]\nid_interval = 900\n");
    check(rc == 0 && strstr(s_log, "97.119(a)"), "an ID interval over 10 minutes warns, but loads");
    rc = load_text(BASE "[messages]\nc = cw: W1XYZ\n[events]\nimpolite_id = c\n" "[audio]\nimpolite_morse_level = 0\n");
    check(rc == 0 && strstr(s_log, "impolite ID is silent"), "a silent impolite ID warns");
    rc = load_text(BASE "[audio]\ncontroller_gain = 0\n");
    check(rc == 0 && strstr(s_log, "controller_gain is 0"), "a controller gain of 0 warns");

    printf("[7] shipped configs load\n");
    check(capture_load("usrp-rc.conf.sample") == 0, "usrp-rc.conf.sample");
    check(capture_load("tests/harness.conf") == 0, "tests/harness.conf");

    printf("[8] message content is checked against the vocabulary\n");
    vocab_cache_t *vocab;
    if (vocab_cache_create(&vocab, NULL, 0) != 0)
        return 1;

    load_text(BASE "[messages]\na = voice: REPEATER _ _400 NOT_A_CLIP | cw: W1XYZ/R\n");
    check(message_validate(&s_cfg, vocab) == 1, "exactly the missing clip is reported");

    load_text(BASE "[messages]\na = cw: W1XYZ~\n");
    check(message_validate(&s_cfg, vocab) == 1, "unsendable CW character is reported");

    /* Every letter and digit a {call} can expand to has to exist as a clip. */
    load_text("callsign = ABCDEFGHIJKLM\n" BASE "[messages]\na = voice: {call}\n");
    check(message_validate(&s_cfg, vocab) == 0, "voice {call} clips exist (A-M)");
    load_text("callsign = NOPQRSTUVWXYZ\n" BASE "[messages]\na = voice: {call}\n");
    check(message_validate(&s_cfg, vocab) == 0, "voice {call} clips exist (N-Z)");
    load_text("callsign = 0123456789\n" BASE "[messages]\na = voice: {call}\n");
    check(message_validate(&s_cfg, vocab) == 0, "voice {call} clips exist (digits)");

    load_text(BASE);
    check(message_validate(&s_cfg, vocab) == 0,
          "the built-in replies' clips and variables all exist");

    {
        message_stats_t stats = {0};
        static const struct { int h, m; const char *want; } TIMES[] = {
            {0, 0,   "F_TWELVE F_OCLOCK"},
            {9, 5,   "F_NINE F_OH F_FIVE"},
            {9, 15,  "F_NINE F_FIFTEEN"},
            {11, 10, "F_ELEVEN F_TEN"},
            {12, 0,  "F_TWELVE F_OCLOCK"},
            {13, 20, "F_ONE F_TWENTY"},
            {14, 42, "F_TWO F_FORTY F_TWO"},
            {23, 59, "F_ELEVEN F_FIFTY F_NINE"},
        };
        int good = 1;
        for (size_t i = 0; i < sizeof(TIMES) / sizeof(TIMES[0]); i++) {
            struct tm when = {.tm_hour = TIMES[i].h, .tm_min = TIMES[i].m};
            const char *clips[MESSAGE_VAR_MAX_CLIPS];
            int n = message_var_clips(VOICE_VAR_TIME, &when, &stats, clips);
            char got[64] = "";
            for (int c = 0; c < n; c++) {
                strcat(got, c ? " " : "");
                strcat(got, clips[c]);
            }
            if (strcmp(got, TIMES[i].want) != 0) {
                printf("  %02d:%02d spoke '%s', wanted '%s'\n", TIMES[i].h, TIMES[i].m, got, TIMES[i].want);
                good = 0;
            }
        }
        check(good, "{time} speaks the right words");

        static const struct { int h; const char *ampm, *greeting; } PARTS[] = {
            {0, "F_A_M", "F_MORNING"}, {11, "F_A_M", "F_MORNING"}, {12, "F_P_M", "F_AFTERNOON"},
            {17, "F_P_M", "F_AFTERNOON"}, {18, "F_P_M", "F_EVENING"}, {23, "F_P_M", "F_EVENING"},
        };
        good = 1;
        for (size_t i = 0; i < sizeof(PARTS) / sizeof(PARTS[0]); i++) {
            struct tm when = {.tm_hour = PARTS[i].h};
            const char *clips[MESSAGE_VAR_MAX_CLIPS];
            message_var_clips(VOICE_VAR_AMPM, &when, &stats, clips);
            good &= strcmp(clips[0], PARTS[i].ampm) == 0;
            message_var_clips(VOICE_VAR_GREETING, &when, &stats, clips);
            good &= strcmp(clips[0], PARTS[i].greeting) == 0;
        }
        check(good, "{ampm} and {greeting} change at the right hours");

        static const struct { long v; const char *want; } NUMS[] = {
            {0, "ZERO"}, {7, "SEVEN"}, {13, "THIRTEEN"}, {20, "TWENTY"}, {42, "FORTY TWO"},
            {100, "ONE HUNDRED"}, {305, "THREE HUNDRED FIVE"}, {1000, "ONE THOUSAND"},
            {1010, "ONE THOUSAND TEN"}, {2345, "TWO THOUSAND THREE HUNDRED FORTY FIVE"},
            {99999, "NINETY NINE THOUSAND NINE HUNDRED NINETY NINE"},
            {250000, "NINETY NINE THOUSAND NINE HUNDRED NINETY NINE"},
        };
        good = 1;
        for (size_t i = 0; i < sizeof(NUMS) / sizeof(NUMS[0]); i++) {
            struct tm when = {0};
            message_stats_t st = {.keyups = NUMS[i].v};
            const char *clips[MESSAGE_VAR_MAX_CLIPS];
            int n = message_var_clips(VOICE_VAR_KEYUPS, &when, &st, clips);
            char got[96] = "";
            for (int c = 0; c < n; c++) {
                strcat(got, c ? " " : "");
                strcat(got, clips[c]);
            }
            if (strcmp(got, NUMS[i].want) != 0) {
                printf("  %ld spoke '%s', wanted '%s'\n", NUMS[i].v, got, NUMS[i].want);
                good = 0;
            }
        }
        check(good, "numbers speak the right words");

        static const struct { double db; int s; const char *want; } LEVELS[] = {
            {-3, 1, "S ONE"}, {5, 1, "S ONE"}, {7.4, 1, "S ONE"}, {7.5, 2, "S TWO"}, {21, 7, "S SEVEN"},
            {25, 9, "S NINE"}, {29.9, 9, "S NINE"}, {30, 10, "S NINE PLUS TWENTY"},
            {58, 10, "S NINE PLUS TWENTY"},
        };
        static const double SCALE[SMETER_MAX] = {5, 7.5, 10, 12.5, 15, 17.5, 20, 22.5, 25, 30};
        good = 1;
        for (size_t i = 0; i < sizeof(LEVELS) / sizeof(LEVELS[0]); i++) {
            struct tm when = {0};
            message_stats_t st = {.smeter = config_smeter(SCALE, LEVELS[i].db)};
            const char *clips[MESSAGE_VAR_MAX_CLIPS];
            int n = message_var_clips(VOICE_VAR_SMETER, &when, &st, clips);
            char got[96] = "";
            for (int c = 0; c < n; c++) {
                strcat(got, c ? " " : "");
                strcat(got, clips[c]);
            }
            good &= st.smeter == LEVELS[i].s && strcmp(got, LEVELS[i].want) == 0;
        }
        check(good, "{smeter} speaks the reading for each level");
        {
            struct tm none = {0};
            const char *c[MESSAGE_VAR_MAX_CLIPS];
            check(message_var_clips(VOICE_VAR_SMETER, &none, &stats, c) == 0, "... and nothing with no reading");
        }

        struct tm when = {.tm_wday = 3, .tm_mon = 10, .tm_mday = 24};
        const char *clips[MESSAGE_VAR_MAX_CLIPS];
        check(message_var_clips(VOICE_VAR_DAY, &when, &stats, clips) == 1
              && strcmp(clips[0], "WEDNESDAY") == 0, "{day}");
        check(message_var_clips(VOICE_VAR_DATE, &when, &stats, clips) == 3
              && strcmp(clips[0], "NOVEMBER") == 0 && strcmp(clips[1], "TWENTY") == 0
              && strcmp(clips[2], "FOUR") == 0, "{date}");
        struct tm year = {.tm_year = 2026 - 1900};
        check(message_var_clips(VOICE_VAR_YEAR, &year, &stats, clips) == 4
              && strcmp(clips[0], "TWO") == 0 && strcmp(clips[1], "THOUSAND") == 0
              && strcmp(clips[2], "TWENTY") == 0 && strcmp(clips[3], "SIX") == 0, "{year}");
    }

    load_text(BASE "[messages]\na = voice: REPEATER | cw: W1XYZ/R\n");
    check(message_validate(&s_cfg, vocab) == 0, "valid content passes");

    vocab_cache_t *site;
    const char *site_dirs[] = {"user_8k"};
    if (vocab_cache_create(&site, site_dirs, 1) != 0)
        return 1;
    load_text(BASE "[messages]\na = voice: CHIME_HIGH A CHIME_LOW | cw: A | voice: CHIME_HIGH\n");
    int site_bad = 0, borrowed = 0, freed = 0;
    for (int i = 0; i < 3; i++) {
        site_bad += message_validate(&s_cfg, site);
        playlist_t l = message_render(&s_cfg, site, "a", false);
        for (int k = 0; k < l.nitems; k++)
            if (l.items[k].type == ITEM_CLIP) {
                borrowed++;
                freed += l.items[k].clip.own != NULL;
            }
        if (!freed)
            playlist_clear(&l);
    }
    check(site_bad == 0 && borrowed == 9 && freed == 0,
          "site clips play in a message, and stay the vocabulary's (%d, %d would be freed)", borrowed, freed);

    int peaks[2][2];
    for (int i = 0; i < 2; i++) {
        load_text(i ? BASE "[messages]\na = voice: CHIME_HIGH\nb = voice: A\n[audio]\nvoice_level = 0.4\nsynth_level = 0.8\n"
                    : BASE "[messages]\na = voice: CHIME_HIGH\nb = voice: A\n[audio]\nvoice_level = 0.8\nsynth_level = 0.4\n");
        for (int m = 0; m < 2; m++) {
            size_t n;
            playlist_t l = message_render(&s_cfg, site, m ? "b" : "a", false);
            int16_t *s = playlist_flatten(&l, &n);
            peaks[i][m] = 0;
            for (size_t k = 0; k < n; k++)
                peaks[i][m] = abs(s[k]) > peaks[i][m] ? abs(s[k]) : peaks[i][m];
            free(s);
        }
    }
    check(abs(peaks[0][0] - 2 * peaks[1][0]) < 4 && abs(2 * peaks[0][1] - peaks[1][1]) < 4 && peaks[1][0] > 1000,
          "voice_level is for site clips, synth_level for stock words");
    vocab_cache_destroy(site);

    vocab_cache_destroy(vocab);

    printf("[9] schedule\n");
    load_text(BASE "[messages]\nm = cw: A\nn = cw: B\nq = cw: C\n[events]\nct_link_on_message = m\nmandatory_ids = m\n"
              "[macros]\n"
              "net = tail_messages=n ct_link_on_message=n\n"
              "night = ct_link_on_message=q mandatory_ids=n,q\n"
              "later = ct_link_on_message=q\n"
              "[schedule]\n"
              "net = wed 07:00-19:25 net\n"
              "night = fri 22:00-02:00 night\n"
              "later = wed 19:00-20:00 later\n");
    {
        enum { SUN, MON, TUE, WED, THU, FRI, SAT };
        struct tm t = {.tm_wday = WED, .tm_hour = 6, .tm_min = 59};
        static config_t run;
        bool active[CFG_MAX_SCHEDULE];

        evaluate(&t, NULL, &run, active);
        check(!active[0] && run.events.n_tail_messages == 0 && strcmp(run.events.ct_link_on_message, "m") == 0,
              "before the window, the config's events apply");

        t.tm_hour = 7; t.tm_min = 0;
        evaluate(&t, NULL, &run, active);
        check(active[0] && strcmp(run.events.tail_messages[0], "n") == 0
              && strcmp(run.events.ct_link_on_message, "n") == 0, "the start minute is inside");

        t.tm_hour = 19; t.tm_min = 10;
        evaluate(&t, NULL, &run, active);
        check(active[0] && active[2] && strcmp(run.events.ct_link_on_message, "q") == 0 && strcmp(run.events.tail_messages[0], "n") == 0,
              "where windows overlap, the later entry wins");

        t.tm_min = 25;
        evaluate(&t, NULL, &run, active);
        check(!active[0] && run.events.n_tail_messages == 0, "the end minute is outside");

        t.tm_wday = THU; t.tm_hour = 12; t.tm_min = 0;
        evaluate(&t, NULL, &run, active);
        check(!active[0] && !active[1] && strcmp(run.events.ct_link_on_message, "m") == 0,
              "other days are untouched");

        t.tm_wday = FRI; t.tm_hour = 23;
        evaluate(&t, NULL, &run, active);
        check(active[1], "overnight: open late on its start day");
        check(run.events.n_mandatory_ids == 2 && strcmp(run.events.mandatory_ids[1], "q") == 0,
              "a list setting replaces the rotation");

        t.tm_wday = SAT; t.tm_hour = 1; t.tm_min = 59;
        evaluate(&t, NULL, &run, active);
        check(active[1], "overnight: still open early the next day");
        t.tm_hour = 2; t.tm_min = 0;
        evaluate(&t, NULL, &run, active);
        check(!active[1] && run.events.n_mandatory_ids == 1, "overnight: closed at the end");

        t.tm_wday = FRI; t.tm_hour = 1;
        evaluate(&t, NULL, &run, active);
        check(!active[1], "overnight: not open early on its own start day");

        t.tm_wday = SUN; t.tm_hour = 1;
        load_text(BASE "[messages]\nm = cw: A\n[macros]\nx = tail_messages=m\n[schedule]\nx = sat 23:00-01:30 x\n");
        evaluate(&t, NULL, &run, active);
        check(active[0], "overnight wraps Saturday into Sunday");
        (void)MON; (void)TUE;
    }

    /* += and -=: every window here opens on Wednesday at 12:00, and they apply in file order. */
    {
        struct tm t = {.tm_wday = 3, .tm_hour = 12, .tm_min = 0};
        static config_t run;
        bool active[CFG_MAX_SCHEDULE];
        #define M "[messages]\na = cw: A\nb = cw: B\nc = cw: C\nd = cw: D\ne = cw: E\nf = cw: F\ng = cw: G\nh = cw: H\ni = cw: I\n"

        load_text(BASE M "[events]\ntail_messages = a\n[macros]\nx = tail_messages+=b\ny = tail_messages+=c\n[schedule]\nx = wed 00:00-23:59 x\ny = wed 00:00-23:59 y\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 3 && strcmp(run.events.tail_messages[0], "a") == 0 && strcmp(run.events.tail_messages[1], "b") == 0 && strcmp(run.events.tail_messages[2], "c") == 0,
              "+= builds on [events] and on earlier windows");
        check(s_cfg.events.n_tail_messages == 1, "the config's own list is untouched");

        load_text(BASE M "[macros]\nx = tail_messages+=b\ny = tail_messages+=c\n[schedule]\nx = wed 00:00-23:59 x\ny = 2nd-wed 00:00-23:59 y\n");
        t.tm_year = 2026 - 1900; t.tm_mon = 10; t.tm_mday = 11;
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 2, "your Wednesday case: the 2nd Wednesday gets both");
        t.tm_mday = 4;
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 1 && strcmp(run.events.tail_messages[0], "b") == 0,
              "any other Wednesday gets the weekly one");

        load_text(BASE M "[events]\ntail_messages = a\n[macros]\nx = tail_messages+=a\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 1, "+= doesn't add a name already there");

        load_text(BASE M "[events]\ntail_messages = a,b,c\n[macros]\nx = tail_messages-=b\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 2 && strcmp(run.events.tail_messages[0], "a") == 0 && strcmp(run.events.tail_messages[1], "c") == 0,
              "-= removes a name and keeps the order");

        load_text(BASE M "[events]\ntail_messages = a,b\n[macros]\nx = tail_messages-=c\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 2, "-= of a name not in the list changes nothing");

        load_text(BASE M "[events]\ntail_messages = a,b\n[macros]\nx = tail_messages-=a,b\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 0, "-= can empty an ordinary list");

        load_text(BASE M "[events]\nmandatory_ids = a,b\n[macros]\nx = mandatory_ids-=a\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_mandatory_ids == 1 && strcmp(run.events.mandatory_ids[0], "b") == 0,
              "-= takes one ID out of the rotation");

        load_text(BASE M "[events]\nmandatory_ids = a,b\n[macros]\nx = mandatory_ids-=a,b\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_mandatory_ids == 1 && strcmp(run.events.mandatory_ids[0], "b") == 0,
              "-= can't remove the last mandatory ID");

        load_text(BASE M "[events]\ntail_messages = a,b,c,d,e,f,g,h\n[macros]\nx = tail_messages+=i\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 8 && strcmp(run.events.tail_messages[7], "h") == 0,
              "+= stops at the list's limit");

        load_text(BASE M "[events]\ntail_messages = a\n[macros]\nx = tail_messages+=b\ny = tail_messages=c\n[schedule]\nx = wed 00:00-23:59 x\ny = wed 00:00-23:59 y\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 1 && strcmp(run.events.tail_messages[0], "c") == 0,
              "a later = replaces what += built");

        t.tm_wday = 4;
        load_text(BASE M "[events]\ntail_messages = a\n[macros]\nx = tail_messages+=b\n[schedule]\nx = wed 00:00-23:59 x\n");
        evaluate(&t, NULL, &run, active);
        check(run.events.n_tail_messages == 1, "a closed window changes nothing");
        #undef M
    }

    {
        struct tm t = {.tm_wday = 1, .tm_hour = 6, .tm_min = 30};
        load_text(BASE "[macros]\nz = hang=1\n[schedule]\nd = once mon 06:30 z\nw = mon 06:30-06:31 z\n");
        check(schedule_once_due(&s_cfg.schedule[0], &t), "a one-shot is due in its minute");
        check(!schedule_window_open(&s_cfg.schedule[0], &t, true), "... and is never open");
        check(schedule_window_open(&s_cfg.schedule[1], &t, false)
              && !schedule_once_due(&s_cfg.schedule[1], &t), "a window is open, never due");
        t.tm_min = 31;
        check(!schedule_once_due(&s_cfg.schedule[0], &t), "a minute later it isn't due");
        t.tm_min = 30;
        t.tm_wday = 2;
        check(!schedule_once_due(&s_cfg.schedule[0], &t), "nor on another day");
        load_text(BASE "[macros]\nz = hang=1\n");
        check(strstr(s_log, "macros.z: no id= and not in [schedule]") != NULL,
              "a macro nothing executes warns");
        load_text(BASE "[macros]\ns = id=01 hang=1\nl = id=02 link=off\nr = id=03 stats=reset\n");
        check(config_macro_reverts(&s_cfg.macros[0])
              && config_macro_reverts(&s_cfg.macros[1]) && !config_macro_reverts(&s_cfg.macros[2]), "settings and link= revert, stats=reset doesn't");
        check(config_find_macro(&s_cfg, 2) == &s_cfg.macros[1] && !config_find_macro(&s_cfg, 9),
              "a macro is found by id");
        load_text(BASE "[link]\nremote_host = 127.0.0.1\n[macros]\na = id=01 link=RX\nb = id=02 link=on\n");
        check(s_cfg.macros[0].link == LINK_MODE_RX && s_cfg.macros[1].link == LINK_MODE_TX,
              "link= takes the start_mode names, any case, and on for tx");
        check(strcmp(config_choice("rb-nano", "tx_ste", TX_STE_REVERSE_180), "reverse_180") == 0
              && strcmp(config_choice("rb-nano", "rx_carrier", -1), "-") == 0
              && strcmp(config_choice("link", "start_mode", LINK_MODE_OFF), "off") == 0, "a choice's name comes from the settings table");
    }

    /* Execute writes, revert writes the file's values back, the last write wins. */
    {
        static config_t run;
        #define M "[messages]\na = cw: A\nb = cw: B\nc = cw: C\n"
        #define EXEC(i) config_execute_macro(&run, &s_cfg.macros[i])
        #define REVERT(i) config_revert_macro(&run, &s_cfg, &s_cfg.macros[i])
        #define TAILS(want) (strcmp(list(run.events.tail_messages, run.events.n_tail_messages), want) == 0)
        #define IDS(want) (strcmp(list(run.events.mandatory_ids, run.events.n_mandatory_ids), want) == 0)

        load_text(BASE "[macros]\nx = timeout=300 hang=1\ny = timeout=600\n");
        run = s_cfg;
        EXEC(0); EXEC(1);
        check(run.timers.timeout == 600.0 && run.timers.hang == 1.0, "the last write wins");
        REVERT(0);
        check(run.timers.timeout == 180.0 && run.timers.hang == s_cfg.timers.hang,
              "a revert writes the file's values, whatever else has written them");
        REVERT(0); REVERT(1);
        check(run.timers.timeout == 180.0, "reverting what is already there changes nothing");

        load_text(BASE M "[events]\ntail_messages = a\n[macros]\nx = tail_messages+=a,b\ny = tail_messages+=c\nz = tail_messages-=a\ns = tail_messages=c\n");
        run = s_cfg;
        EXEC(0); EXEC(1); REVERT(0);
        check(TAILS("a,c"), "+= reverts its own names, but not one the file lists");
        REVERT(1);
        check(TAILS("a"), "... and the list is the file's again");
        EXEC(2);
        check(TAILS(""), "-= takes a name out");
        REVERT(2);
        check(TAILS("a"), "... and reverting puts it back");
        EXEC(3); REVERT(3);
        check(TAILS("a"), "= reverts to the file's list");
        REVERT(2); REVERT(1);
        check(TAILS("a"), "reverting a macro that never executed changes nothing");

        load_text(BASE M "[macros]\nz = tail_messages-=a\n");
        run = s_cfg;
        EXEC(0); REVERT(0);
        check(TAILS(""), "-= of a name the file doesn't list never adds it");

        load_text(BASE M "[events]\nmandatory_ids = a\n[macros]\nx = mandatory_ids+=b\ny = mandatory_ids-=a\n");
        run = s_cfg;
        EXEC(0); EXEC(1); REVERT(0);
        check(IDS("a"), "reverting can't remove the last mandatory ID");
        REVERT(1);
        check(IDS("a"), "... and still ends at the file's list");
        load_text(BASE M "[macros]\nx = mandatory_ids+=b\n");
        run = s_cfg;
        EXEC(0); REVERT(0);
        check(run.events.n_mandatory_ids == s_cfg.events.n_mandatory_ids,
              "a list the file leaves empty goes back to empty");
        #undef M
        #undef EXEC
        #undef REVERT
        #undef TAILS
        #undef IDS
    }

    /* Rules against a real calendar. timegm and gmtime_r supply the dates, so this
     * doesn't share any arithmetic with what it's checking. */
    {
        load_text(BASE "[messages]\nm = cw: A\n[macros]\nx = tail_messages=m\n[schedule]\n"
                  "nth = 2nd-tue 19:00-21:00 x\n"
                  "fifth = 5th-tue 19:00-21:00 x\n"
                  "mid = 15th 19:00-21:00 x\n"
                  "d31 = 31st 19:00-21:00 x\n"
                  "last = last-day 19:00-21:00 x\n"
                  "date = dec-8 19:00-21:00 x\n"
                  "leap = feb-29 19:00-21:00 x\n"
                  "late = last-day 22:00-02:00 x\n");
        enum { NTH, FIFTH, MID, D31, LAST, DATE, LEAP, LATE };
        int hits[8] = {0}, bad_nth = 0, bad_last = 0, bad_late = 0;
        static config_t run;
        bool active[CFG_MAX_SCHEDULE];
        struct tm start = {.tm_year = 2024 - 1900, .tm_mon = 0, .tm_mday = 1};
        time_t t = timegm(&start);
        for (; ; t += 86400) {
            struct tm d, next;
            gmtime_r(&t, &d);
            if (d.tm_year == 2029 - 1900)
                break;
            time_t tn = t + 86400;
            gmtime_r(&tn, &next);
            d.tm_hour = 20;
            d.tm_min = 0;
            evaluate(&d, NULL, &run, active);
            for (int i = NTH; i <= LEAP; i++)
                hits[i] += active[i];
            if (active[NTH] != (d.tm_wday == 2 && d.tm_mday >= 8 && d.tm_mday <= 14))
                bad_nth++;
            if (active[LAST] != (next.tm_mday == 1))
                bad_last++;
            /* 01:00 on the 1st belongs to the night before; 01:00 on any other day doesn't. */
            d.tm_hour = 1;
            evaluate(&d, NULL, &run, active);
            if (active[LATE] != (d.tm_mday == 1))
                bad_late++;
            d.tm_hour = 2;
            evaluate(&d, NULL, &run, active);
            if (active[LATE])
                bad_late++;
        }
        check(bad_nth == 0 && hits[NTH] == 60, "2nd-tue: only those days, 60 in 5 years");
        check(hits[FIFTH] == 21, "5th-tue: only in months that have one");
        check(hits[MID] == 60, "15th: every month");
        check(hits[D31] == 35, "31st: 7 months a year");
        check(bad_last == 0 && hits[LAST] == 60, "last-day: every month, on the right day");
        check(hits[DATE] == 5, "dec-8: once a year");
        check(hits[LEAP] == 2, "feb-29: 2024 and 2028 only");
        check(bad_late == 0, "last-day overnight carries into the 1st");
    }

    printf("[10] only messages that can play are kept\n");
    {
        static const char *const KEYS[] = {
            "startup_message", "initial_ids", "mandatory_ids", "anxious_ids", "kerchunk_ids", "impolite_id",
            "ct_link_on_message", "ct_link_message", "ct_link_off_message", "tail_messages", "kerchunk_messages",
            "time_message", "stats_message", "smeter_message", "link_on_message", "link_off_message", "link_rx_message",
            "link_none_message", "ct_link_rx_message", "user_commands_on_message", "user_commands_off_message",
            "repeater_up_message", "repeater_down_message",
            "timeout_message", "timeout_cancel_message",
        };
        #define MSGS BASE "[messages]\nkeep = cw: A\ndrop = cw: B\n"
        char conf[1024], what[128];
        for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
            snprintf(conf, sizeof(conf), MSGS "[events]\n%s = keep\n", KEYS[i]);
            int rc = load_text(conf);
            config_prune_messages(&s_cfg);
            snprintf(what, sizeof(what), "[events] %s", KEYS[i]);
            check(rc == 0 && config_find_message(&s_cfg, "keep") && !config_find_message(&s_cfg, "drop"),
                  "%s", what);

            if (strcmp(KEYS[i], "startup_message") == 0)
                continue;   /* can't be scheduled */
            snprintf(conf, sizeof(conf), MSGS "[events]\nimpolite_id = honk\n"
                     "[macros]\nw = %s=keep\n[schedule]\nw = daily 00:00-01:00 w\n", KEYS[i]);
            rc = load_text(conf);
            config_prune_messages(&s_cfg);
            snprintf(what, sizeof(what), "[schedule] %s=", KEYS[i]);
            check(rc == 0 && config_find_message(&s_cfg, "keep") && !config_find_message(&s_cfg, "drop"),
                  "%s", what);
        }

        int rc = load_text(MSGS "[link_ct]\nlawrence = keep\n");
        config_prune_messages(&s_cfg);
        check(rc == 0 && config_find_message(&s_cfg, "keep") && !config_find_message(&s_cfg, "drop"),
              "a [link_ct] message");
        check(config_link_ct(&s_cfg, "lawrence")
              && strcmp(config_link_ct(&s_cfg, "lawrence"), "keep") == 0
              && !config_link_ct(&s_cfg, "Lawrence") && !config_link_ct(&s_cfg, ""), "... is found by its exact name");
        s_cfg.link.ct_by_name = false;
        check(!config_link_ct(&s_cfg, "lawrence"), "... and not with link.ct_by_name off");

        rc = load_text(MSGS "[messages]\nkeep2 = cw: C\n[events]\nimpolite_id = honk\n"
                           "[macros]\nw = tail_messages+=keep,keep2\n[schedule]\nw = daily 00:00-01:00 w\n");
        config_prune_messages(&s_cfg);
        check(rc == 0 && config_find_message(&s_cfg, "keep")
              && config_find_message(&s_cfg, "keep2") && !config_find_message(&s_cfg, "drop"), "every name in a += list");

        rc = load_text(BASE "[events]\nimpolite_id = yellow_jacket\n");
        config_prune_messages(&s_cfg);
        check(rc == 0 && config_find_message(&s_cfg, "yellow_jacket")
              && !config_find_message(&s_cfg, "bumble_bee"), "a catalog tone is kept only if assigned");
        check(config_find_message(&s_cfg, "time_readback") != NULL,
              "a default event's built-in reply is kept");
        check(message_render(&s_cfg, vocab, "yellow_jacket", false).n == 1200,
              "and the rendered message still works");

        char many[4096] = BASE "[messages]\n";
        for (int i = 0; i < 70; i++)
            snprintf(many + strlen(many), sizeof(many) - strlen(many), "m%d = cw: A\n", i);
        check(load_text(many) == 0 && s_cfg.nmessages == 113, "no limit on how many are defined");
    }

    printf("[11] clips and messages over 3 minutes\n");
    {
        char dir[] = "/tmp/usrp_rc_clip_test_XXXXXX";
        if (!mkdtemp(dir))
            return 1;
        static const struct { const char *name; uint32_t secs; } CLIPS[] = {{"just_fits", 180}, {"too_long", 181}};
        char path[128];
        for (int i = 0; i < 2; i++) {
            snprintf(path, sizeof(path), "%s/%s.wav", dir, CLIPS[i].name);
            uint32_t bytes = CLIPS[i].secs * 16000, riff = bytes + 36, fmt = 16, rate = 8000, byte_rate = 16000;
            uint16_t pcm = 1, mono = 1, align = 2, bits = 16;
            FILE *fp = fopen(path, "wb");
            fwrite("RIFF", 1, 4, fp); fwrite(&riff, 4, 1, fp); fwrite("WAVEfmt ", 1, 8, fp);
            fwrite(&fmt, 4, 1, fp); fwrite(&pcm, 2, 1, fp); fwrite(&mono, 2, 1, fp);
            fwrite(&rate, 4, 1, fp); fwrite(&byte_rate, 4, 1, fp); fwrite(&align, 2, 1, fp); fwrite(&bits, 2, 1, fp);
            fwrite("data", 1, 4, fp); fwrite(&bytes, 4, 1, fp);
            fseek(fp, bytes - 1, SEEK_CUR);
            fputc(0, fp);
            fclose(fp);
        }
        vocab_cache_t *vc;
        const char *clip_dirs[] = { dir };
        vocab_cache_create(&vc, clip_dirs, 1);
        check(clip_n(vc, "just_fits") == 1440000, "a clip at the limit loads");
        check(clip_n(vc, "too_long") == 0, "a clip over it doesn't");

        load_text(BASE "[messages]\nlong = voice: too_long\n");
        check(message_validate(&s_cfg, vc) == 1, "a message using that clip fails the clip check");
        load_text(BASE "[messages]\nlong = voice: just_fits _1\n");
        check(message_validate(&s_cfg, vc) == 1, "clips that add up past the limit are an error");

        load_text(BASE "[messages]\nlong = tone: 440:60000 440:60000 440:60000 440:1\n");
        check(message_validate(&s_cfg, vc) == 1, "tones past the limit are an error, even unused");
        load_text(BASE "[messages]\nfits = tone: 440:60000 440:60000 440:60000\n");
        check(message_validate(&s_cfg, vc) == 0, "exactly 3 minutes is fine");

        load_text(BASE "[audio]\nvoice_gap_ms = 0\n[messages]\nlong = voice: just_fits _\n"
                  "[macros]\nslow = voice_gap_ms=150\nother = hang=1\n[schedule]\nslow = wed 19:00-20:00 slow\nother = wed 19:00-20:00 other\n");
        check(message_validate(&s_cfg, vc) == 0, "a message that fits as configured...");
        check(message_check_macros(&s_cfg, vc) == 1,
              "... is over during a window that lengthens it");

        vocab_cache_destroy(vc);
        for (int i = 0; i < 2; i++) {
            snprintf(path, sizeof(path), "%s/%s.wav", dir, CLIPS[i].name);
            unlink(path);
        }
        rmdir(dir);
    }

    printf("[12] producer variables\n");
    {
        char dir[] = "/tmp/usrp_rc_ext_test_XXXXXX";
        if (!mkdtemp(dir))
            return 1;
        char sub[128], fa[160], fb[160], conf[1024];
        snprintf(sub, sizeof(sub), "%s/wx", dir);
        mkdir(sub, 0755);
        snprintf(fa, sizeof(fa), "%s/a", sub);
        snprintf(fb, sizeof(fb), "%s/b", sub);

        vocab_cache_t *vc;
        vocab_cache_create(&vc, NULL, 0);
        size_t temp_n = clip_n(vc, "TEMPERATURE"), neg_n = clip_n(vc, "NEGATIVE");

        snprintf(conf, sizeof(conf), BASE "[external]\ndir = %s\nwx = 60 wxna\nquiet = 60\n"
                 "[dtmf]\nread_17 = both\nread_18 = framed\nread_19 = id\nread_20 = none\n"
                 "[messages]\nwxna = voice: NEGATIVE\nboth = voice: {wx.a} {wx.b}\n"
                 "framed = voice: TEMPERATURE {wx.a} _100\nnone = voice: {quiet.a}\n"
                 "temp = voice: {wx.a}\nid = voice: TEMPERATURE {msg:temp}\n"
                 "unused = cw: A\n", dir);
        int rc = load_text(conf);
        check(rc == 0 && message_validate(&s_cfg, vc) == 0, "loads");
        config_prune_messages(&s_cfg);
        check(config_find_message(&s_cfg, "both")
              && config_find_message(&s_cfg, "wxna") && config_find_message(&s_cfg, "temp")
              && !config_find_message(&s_cfg, "unused"), "a read slot, a fallback and a referenced message are kept");

        #define LEN(name) message_render(&s_cfg, vc, name, false).n
        struct timeval old[2] = {{.tv_sec = time(NULL) - 120}, {.tv_sec = time(NULL) - 120}};

        write_file(fa, "TEMPERATURE\n");
        write_file(fb, "TEMPERATURE\n");
        check(LEN("both") == 2 * temp_n, "fresh words play");
        check(LEN("framed") == 2 * temp_n + 800, "the message's own words play around them");
        check(LEN("id") == 2 * temp_n, "{msg:} plays the message it names in place");

        write_file(fa, "TEMPERATURE _100\n");
        check(LEN("temp") == temp_n + 800, "_NNN in a file is a gap");

        write_file(fa, "-3.05\n");
        check(LEN("temp") == clips_n(vc, "MINUS THREE POINT ZERO FIVE"),
              "a number is said: MINUS THREE POINT ZERO FIVE");
        write_file(fa, "+1230\n");
        check(LEN("temp") == clips_n(vc, "ONE THOUSAND TWO HUNDRED THIRTY"),
              "... ONE THOUSAND TWO HUNDRED THIRTY");
        write_file(fa, "TEMPERATURE 007 DEGREES\n");
        check(LEN("temp") == clips_n(vc, "TEMPERATURE SEVEN DEGREES"),
              "... among words, with leading zeros dropped");
        write_file(fa, "100000\n");
        check(LEN("temp") == neg_n, "over 99,999 drops the variable to its fallback");
        write_file(fa, "3.\n");
        check(LEN("temp") == neg_n, "'3.' isn't a number, or a clip: the fallback");

        write_file(fa, "TEMPERATURE NOSUCHCLIP\n");
        check(LEN("temp") == neg_n, "a word that isn't a clip plays the fallback");
        check(LEN("both") == neg_n + temp_n && LEN("framed") == temp_n + neg_n + 800,
              "... in place, each time, around the message's own words");
        write_file(fa, "");
        check(LEN("temp") == 0, "a fresh empty file is silent: nothing to report");

        write_file(fa, "TEMPERATURE\n");
        utimes(fb, old);
        check(LEN("both") == temp_n + neg_n, "a stale file plays the fallback");
        utimes(fa, old);
        check(LEN("both") == 2 * neg_n, "... for every variable that is stale");

        unlink(fa);
        unlink(fb);
        check(LEN("both") == 2 * neg_n, "a missing file plays the fallback");
        check(LEN("none") == 0, "no fallback: silent");
        check(message_render(&s_cfg, vc, "id", false).n == temp_n + neg_n,
              "a referenced message with nothing to say leaves the rest");

        snprintf(conf, sizeof(conf), BASE "[external]\ndir = %s\nwx = 60\n"
                 "[macros]\nalert = hang=2\nday = hang=3\n[schedule]\nalert = {wx.a} alert\nday = daily 07:00-22:00 {wx.a} day\n", dir);
        check(load_text(conf) == 0, "a window with a field loads");
        {
            static config_t run;
            bool on[CFG_MAX_SCHEDULE], active[CFG_MAX_SCHEDULE];
            struct tm noon = {.tm_hour = 12, .tm_mday = 14, .tm_mon = 10, .tm_year = 126, .tm_wday = 6};
            struct tm night = noon;
            night.tm_hour = 23;

            write_file(fa, "TORNADO WARNING\n");
            on[0] = message_field_current(&s_cfg, vc, "wx.a");
            on[1] = on[0];
            check(on[0], "a field with current words is on");
            evaluate(&noon, on, &run, active);
            check(active[0] && active[1] && run.timers.hang == 3, "... and opens its windows");
            evaluate(&night, on, &run, active);
            check(active[0] && !active[1] && run.timers.hang == 2,
                  "a field and a time: both must be true");

            write_file(fa, "");
            check(!message_field_current(&s_cfg, vc, "wx.a"), "an empty field is off");
            utimes(fa, old);
            check(!message_field_current(&s_cfg, vc, "wx.a"), "a stale field is off");
            evaluate(&noon, NULL, &run, active);
            check(!active[0] && !active[1], "with the field off, both are closed");
        }

        char big[1100];
        memset(big, 'A', sizeof(big) - 1);
        big[sizeof(big) - 1] = 0;
        write_file(fa, big);
        check(!message_field_current(&s_cfg, vc, "wx.a"), "a file over 1024 bytes is dropped");
        unlink(fa);

        vocab_cache_destroy(vc);
        rmdir(sub);
        rmdir(dir);
    }

    printf("[13] dtmf parts\n");
    {
        load_text(BASE "[dtmf]\nregen_tone_ms = 100\nregen_gap_ms = 60\n[messages]\n"
                  "a = dtmf: 12\nb = dtmf: 12:50/25\nc = dtmf: 1 _500 2\nd = dtmf: 1:50/0 2:50/0\n");
        const config_elem_t *e = element("a", 0);
        check(e && e->type == ELEM_DTMF && strcmp(e->keys, "12") == 0, "keys are one part");
        #define DLEN(name) message_render(&s_cfg, NULL, name, false).n
        check(DLEN("a") == 2 * (100 + 60) * 8,
              "the regen timing by default, each key with its off time");
        check(DLEN("b") == 2 * (50 + 25) * 8, ":ON/OFF sets the timing");
        check(DLEN("c") == (2 * (100 + 60) + 500) * 8, "_MS is a pause between groups");
        check(DLEN("d") == 2 * 50 * 8, "groups in a row keep their spacing");
        check(load_text(BASE "[messages]\na = dtmf: abcd\n") == 0 && strcmp(element("a", 0)->keys, "ABCD") == 0,
              "lowercase keys are read as uppercase");
    }

    return test_done("config_test");
}
