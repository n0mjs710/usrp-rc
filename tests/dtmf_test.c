/* DTMF decoder and command sequencing, on synthesized audio. Runs without sockets
 * or a clock: both modules are driven only by the frames passed in.
 *
 * Run from the repo root. */
#include "../src/dtmf.h"
#include "../src/command.h"
#include "../src/tone.h"
#include "../src/config.h"
#include "../src/vocab.h"
#include "../src/log.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_fail;

static void check(const char *what, int ok)
{
    printf("  %s - %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        s_fail++;
}

/* ── audio synthesis ───────────────────────────────────────────────────── */

static const double LOW[4]  = {697, 770, 852, 941};
static const double HIGH[4] = {1209, 1336, 1477, 1633};
static const char   KEYS[] = "123A456B789C*0#D";

static double s_phase;   /* running sample count, so tones don't restart on a frame */

typedef struct {
    double low, high;      /* Hz; 0 = silent */
    double low_amp, high_amp;
    double noise;          /* peak amplitude of added white noise */
} sound_t;

static sound_t key_sound(char key, double amp)
{
    int i = (int)(strchr(KEYS, key) - KEYS);
    sound_t s = {LOW[i / 4], HIGH[i % 4], amp, amp, 0};
    return s;
}

static const sound_t SILENCE = {0, 0, 0, 0, 0};

static int16_t sample(const sound_t *s)
{
    double t = s_phase++ / 8000.0;
    double v = 0.0;
    if (s->low > 0)  v += s->low_amp * sin(2 * M_PI * s->low * t);
    if (s->high > 0) v += s->high_amp * sin(2 * M_PI * s->high * t);
    if (s->noise > 0) v += s->noise * (2.0 * rand() / RAND_MAX - 1.0);
    if (v > 1.0) v = 1.0;
    if (v < -1.0) v = -1.0;
    return (int16_t)(v * 32767.0);
}

/* ── decoder driving: arbitrary-length sounds across fixed 160-sample frames ── */

static int16_t s_frame[160];
static int     s_fill;

typedef void (*frame_fn)(const int16_t frame[160], void *arg);

static void play(const sound_t *s, int ms, frame_fn fn, void *arg)
{
    for (int i = 0; i < ms * 8; i++) {
        s_frame[s_fill++] = sample(s);
        if (s_fill == 160) {
            fn(s_frame, arg);
            s_fill = 0;
        }
    }
}

typedef struct {
    dtmf_decoder_t *d;
    char on[64];
    int  non;
    int  noff;
    int  last_off_ms;
} decode_run_t;

static void decode_frame(const int16_t frame[160], void *arg)
{
    decode_run_t *r = arg;
    dtmf_event_t ev[DTMF_MAX_EVENTS];
    int n = dtmf_decoder_push(r->d, frame, ev);
    for (int i = 0; i < n; i++) {
        if (ev[i].type == DTMF_TONE_ON) {
            if (r->non < 63)
                r->on[r->non++] = ev[i].digit;
        } else {
            r->noff++;
            r->last_off_ms = ev[i].ms;
        }
    }
}

static decode_run_t new_run(void)
{
    decode_run_t r;
    memset(&r, 0, sizeof(r));
    dtmf_decoder_create(&r.d, 40);
    s_fill = 0;
    return r;
}

/* Does one tone, between silences, decode as exactly `want` (0 = nothing)? */
static int single(const sound_t *s, int ms, char want)
{
    decode_run_t r = new_run();
    play(&SILENCE, 37, decode_frame, &r);
    play(s, ms, decode_frame, &r);
    play(&SILENCE, 200, decode_frame, &r);
    int ok = want ? (r.non == 1 && r.on[0] == want && r.noff == 1) : r.non == 0;
    dtmf_decoder_destroy(r.d);
    return ok;
}

static void test_decoder(void)
{
    printf("\ndecoder\n");

    int all = 1;
    for (const char *k = KEYS; *k; k++) {
        sound_t s = key_sound(*k, 0.2);
        all &= single(&s, 80, *k);
    }
    check("all 16 keys decode", all);

    sound_t five = key_sound('5', 0.2);
    check("50 ms tone is valid", single(&five, 50, '5'));
    check("20 ms burst is rejected", single(&five, 20, 0));
    check("10 ms burst is rejected", single(&five, 10, 0));

    /* Across every alignment with the analysis hop. */
    all = 1;
    for (int pad = 0; pad < 25; pad++) {
        decode_run_t r = new_run();
        play(&SILENCE, 37 + pad, decode_frame, &r);
        play(&five, 60, decode_frame, &r);
        play(&SILENCE, 200, decode_frame, &r);
        all &= r.non == 1 && r.on[0] == '5';
        dtmf_decoder_destroy(r.d);
    }
    check("60 ms tone decodes once at every alignment", all);

    check("quiet tone (-30 dBFS each) decodes", ({ sound_t s = key_sound('8', 0.032); single(&s, 80, '8'); }));
    check("very quiet tone (-46 dBFS each) is ignored", ({ sound_t s = key_sound('8', 0.005); single(&s, 80, 0); }));
    check("6 dB twist decodes, high tone low", ({ sound_t s = key_sound('1', 0.2); s.high_amp = 0.1; single(&s, 80, '1'); }));
    check("6 dB twist decodes, low tone low", ({ sound_t s = key_sound('1', 0.2); s.low_amp = 0.1; single(&s, 80, '1'); }));
    check("14 dB twist is rejected", ({ sound_t s = key_sound('1', 0.2); s.high_amp = 0.04; single(&s, 80, 0); }));
    check("1.5% high decodes", ({ sound_t s = key_sound('D', 0.2); s.low *= 1.015; s.high *= 1.015; single(&s, 80, 'D'); }));
    check("1.5% low decodes", ({ sound_t s = key_sound('1', 0.2); s.low *= 0.985; s.high *= 0.985; single(&s, 80, '1'); }));
    check("3.5% high is rejected", ({ sound_t s = key_sound('D', 0.2); s.low *= 1.035; s.high *= 1.035; single(&s, 80, 0); }));
    check("3.5% low is rejected", ({ sound_t s = key_sound('1', 0.2); s.low *= 0.965; s.high *= 0.965; single(&s, 80, 0); }));
    check("a lone tone is rejected", ({ sound_t s = key_sound('5', 0.2); s.high = 0; single(&s, 200, 0); }));
    check("tone with noise 12 dB below decodes", ({ sound_t s = key_sound('9', 0.2); s.noise = 0.1; single(&s, 100, '9'); }));

    check("30 ms tone is under the 40 ms minimum", single(&five, 30, 0));

    /* Sequences. */
    {
        decode_run_t r = new_run();
        const char *seq = "5123";
        for (const char *k = seq; *k; k++) {
            sound_t s = key_sound(*k, 0.2);
            play(&s, 60, decode_frame, &r);
            play(&SILENCE, 60, decode_frame, &r);
        }
        r.on[r.non] = 0;
        check("digit sequence decodes in order", strcmp(r.on, seq) == 0);
        dtmf_decoder_destroy(r.d);
    }
    {
        decode_run_t r = new_run();
        for (int i = 0; i < 3; i++) {
            play(&five, 60, decode_frame, &r);
            play(&SILENCE, 60, decode_frame, &r);
        }
        check("a repeated key counts each press", r.non == 3 && r.noff == 3);
        dtmf_decoder_destroy(r.d);
    }
    {
        decode_run_t r = new_run();
        play(&five, 500, decode_frame, &r);
        play(&SILENCE, 100, decode_frame, &r);
        check("a long press is one digit, timed", r.non == 1 && r.noff == 1
              && r.last_off_ms > 450 && r.last_off_ms < 560);
        dtmf_decoder_destroy(r.d);
    }
}

/* ── command session ───────────────────────────────────────────────────── */

typedef struct {
    command_session_t *s;
    int        got;         /* commands completed mid-transmission */
    command_t  cmd;
    int        muted_frames;
    int        cover_frames;
} session_run_t;

static void session_frame(const int16_t frame[160], void *arg)
{
    session_run_t *r = arg;
    if (command_session_frame(r->s, frame, &r->cmd))
        r->got++;
    if (command_session_muted(r->s)) {
        r->muted_frames++;
        int16_t out[160];
        command_session_fill_mute(r->s, out);
        for (int i = 0; i < 160; i++) {
            if (out[i] != 0) {
                r->cover_frames++;
                break;
            }
        }
    }
}

static config_t s_cfg;

static session_run_t new_session(void)
{
    session_run_t r;
    memset(&r, 0, sizeof(r));
    command_session_create(&r.s, &s_cfg);
    s_fill = 0;
    return r;
}

static void press(session_run_t *r, char key)
{
    sound_t s = key_sound(key, 0.2);
    play(&s, 80, session_frame, r);
    play(&SILENCE, 80, session_frame, r);
}

static void press_all(session_run_t *r, const char *keys)
{
    for (const char *k = keys; *k; k++)
        press(r, *k);
}

/* The pad-test digits an entry produces at unkey; "" = no command. */
static const char *end(session_run_t *r)
{
    static char out[COMMAND_MAX_DIGITS + 1];
    command_t c;
    out[0] = 0;
    if (command_session_end_of_tx(r->s, &c) && c.type == COMMAND_PAD_TEST)
        strcpy(out, c.digits);
    return out;
}

/* Regen tones, fed straight to the decoder: every key comes back, in order. */
static void test_generator(void)
{
    printf("\ngenerator\n");

    const char *keys = "123A456B789C*0#D";
    size_t n;
    int16_t *t = tone_render_dtmf(keys, 200, 100, 100, 200, 0.5, &n);
    check("length is lead + tones + gaps between + trail", n == 8 * (200 + 16 * 100 + 15 * 100 + 200));

    decode_run_t r = new_run();
    int16_t frame[160] = {0};
    for (size_t i = 0; i < n + 160 * 10; i += 160) {
        for (size_t j = 0; j < 160; j++)
            frame[j] = i + j < n ? t[i + j] : 0;
        decode_frame(frame, &r);
    }
    r.on[r.non] = 0;
    check("every key decodes, in order", strcmp(r.on, keys) == 0);
    check("the lead is silent", t[0] == 0 && t[8 * 200 - 1] == 0);
    int quiet = 1;
    for (size_t i = n - 8 * 200; i < n; i++)
        quiet &= t[i] == 0;
    check("so is the trail", quiet);
    dtmf_decoder_destroy(r.d);
    free(t);
}

static void test_commands(void)
{
    printf("\ncommands\n");

    session_run_t r = new_session();
    play(&SILENCE, 200, session_frame, &r);
    press_all(&r, "5123");
    check("pad test reads back everything after the prefix", strcmp(end(&r), "123") == 0);

    press_all(&r, "5*0A");
    check("... including star and letters", strcmp(end(&r), "*0A") == 0);
    check("each transmission starts clean", strcmp(end(&r), "") == 0);

    press(&r, '5');
    check("prefix alone does nothing", strcmp(end(&r), "") == 0);
    press_all(&r, "7123");
    check("a sequence that matches nothing does nothing", strcmp(end(&r), "") == 0);

    /* The whole-code commands. */
    {
        command_t c;
        press_all(&r, "39");
        check("time code", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_TIME);
        press_all(&r, "38");
        check("usage code", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_STATS);
        press_all(&r, "72");
        check("link on code", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_LINK_ON);
        press_all(&r, "73");
        check("link off code", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_LINK_OFF);
        press_all(&r, "70");
        check("link status code", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_LINK_STATUS);
        press_all(&r, "391");
        check("a code plus extra digits doesn't match", !command_session_end_of_tx(r.s, &c));

        s_cfg.link.enabled = false;
        press_all(&r, "73");
        check("link codes reply no link service with no link", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_NO_LINK);
        press_all(&r, "70");
        check("... link status too", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_NO_LINK);
        press_all(&r, "39");
        check("... but time still works", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_TIME);
        s_cfg.link.enabled = true;

        press_all(&r, "30");
        check("echo test is 30 by default", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_ECHO);

        strcpy(s_cfg.dtmf.time_code, "");
        press_all(&r, "39");
        check("an empty code turns its command off", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.time_code, "39");

        strcpy(s_cfg.dtmf.control_op_prefix, "123");
        press_all(&r, "12300");
        check("control op 00 is repeater up", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_REPEATER_UP && c.control_op);
        press_all(&r, "12301");
        check("control op 01 is repeater down", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_REPEATER_DOWN && c.control_op);
        press_all(&r, "39");
        check("a user command isn't control op", command_session_end_of_tx(r.s, &c) && !c.control_op);
        press_all(&r, "123");
        check("the prefix alone does nothing", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "1230");
        check("half a control op code does nothing", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.control_op_prefix, "8642");
        press_all(&r, "864201");
        check("the prefix can be changed", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_REPEATER_DOWN);
        press_all(&r, "12301");
        check("... and the old one stops working", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.control_op_prefix, "");
        press_all(&r, "01");
        check("an empty prefix turns the tier off", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.control_op_prefix, "123");

        strcpy(s_cfg.events.impolite_id, "imp");
        press_all(&r, "123331");
        check("force ID 33 + 1 is the impolite ID", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_FORCE_ID && c.control_op && strcmp(c.digits, "1") == 0);
        press_all(&r, "123333");
        check("... + 3 mandatory, which impolite_id covers", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_FORCE_ID && strcmp(c.digits, "3") == 0);
        press_all(&r, "123330");
        check("no initial ID set: + 0 does nothing", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "123332");
        check("no anxious ID set: + 2 does nothing", !command_session_end_of_tx(r.s, &c));
        s_cfg.events.n_initial_ids = 1;
        strcpy(s_cfg.events.anxious_ids[0], "anx");
        s_cfg.events.n_anxious_ids = 1;
        press_all(&r, "123330");
        check("+ 0 is the initial ID", command_session_end_of_tx(r.s, &c) && c.digits[0] == '0');
        press_all(&r, "123332");
        check("+ 2 is the anxious ID", command_session_end_of_tx(r.s, &c) && c.digits[0] == '2');
        s_cfg.events.n_initial_ids = 0;
        s_cfg.events.n_anxious_ids = 0;
        press_all(&r, "123334");
        check("no kerchunk ID set: + 4 does nothing", !command_session_end_of_tx(r.s, &c));
        s_cfg.events.n_kerchunk_ids = 1;
        press_all(&r, "123334");
        check("+ 4 is the kerchunk ID", command_session_end_of_tx(r.s, &c) && c.digits[0] == '4');
        s_cfg.events.n_kerchunk_ids = 0;
        press_all(&r, "123335");
        check("+ 5 is no ID type", !command_session_end_of_tx(r.s, &c));

        press_all(&r, "123340");
        check("no tail messages: 34 + 0 does nothing", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "123341");
        check("no kerchunk messages: 34 + 1 does nothing", !command_session_end_of_tx(r.s, &c));
        s_cfg.events.n_tail_messages = 1;
        s_cfg.events.n_kerchunk_messages = 1;
        press_all(&r, "123340");
        check("34 + 0 is the next tail message", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_NEXT_MESSAGE && c.control_op && c.digits[0] == '0');
        press_all(&r, "123341");
        check("34 + 1 is the next kerchunk message", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_NEXT_MESSAGE && c.digits[0] == '1');
        press_all(&r, "123342");
        check("34 + 2 is no message list", !command_session_end_of_tx(r.s, &c));
        s_cfg.events.n_tail_messages = 0;
        s_cfg.events.n_kerchunk_messages = 0;

        press_all(&r, "1238010000660");
        check("80 + Hz + dB + seconds is the test tone", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_TEST_TONE && c.control_op && strcmp(c.digits, "10000660") == 0);
        press_all(&r, "123803000060");
        check("... the seconds can be 1 key, and 3000 Hz is the top", command_session_end_of_tx(r.s, &c)
              && strcmp(c.digits, "3000060") == 0);
        press_all(&r, "123800030123456");
        check("... or 4 keys, and 30 Hz is the bottom", command_session_end_of_tx(r.s, &c)
              && strcmp(c.digits, "0030123456") == 0);
        press_all(&r, "123800029060");
        check("29 Hz is too low", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "123803001060");
        check("3001 Hz is too high", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "12380100006");
        check("the seconds are needed", !command_session_end_of_tx(r.s, &c));

        s_cfg.nmacros = 2;
        s_cfg.macros[0].id = 7;
        s_cfg.macros[0].link = 0;
        s_cfg.macros[1].id = 8;
        s_cfg.macros[1].link = -1;
        s_cfg.macros[1].stats_reset = true;
        press_all(&r, "12319071");
        check("19 + id 07 + 1 executes macro 07", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_MACRO && c.control_op && strcmp(c.digits, "071") == 0);
        press_all(&r, "12319070");
        check("... + 0 reverts it", command_session_end_of_tx(r.s, &c) && strcmp(c.digits, "070") == 0);
        press_all(&r, "12319072");
        check("the last key is 1 or 0", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "1231907");
        check("a macro that reverts needs it", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "1231908");
        check("one with nothing to revert runs by id alone", command_session_end_of_tx(r.s, &c)
              && c.type == COMMAND_MACRO && strcmp(c.digits, "08") == 0);
        press_all(&r, "12319081");
        check("... and takes no 1 or 0", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "12319091");
        check("no macro has id 09", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "123190");
        check("one key of the id does nothing", !command_session_end_of_tx(r.s, &c));
        s_cfg.nmacros = 0;
        press_all(&r, "12333");
        check("33 alone does nothing", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "1233311");
        check("33 takes one key only", !command_session_end_of_tx(r.s, &c));

        press_all(&r, "31*1234");
        check("regen is 31 by default",
              command_session_end_of_tx(r.s, &c) && c.type == COMMAND_REGEN && strcmp(c.digits, "*1234") == 0);
        press_all(&r, "417");
        check("read prefix + a number with no message does nothing", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.read_messages[17], "metar");
        strcpy(s_cfg.dtmf.read_messages[5], "five");
        press_all(&r, "417");
        check("read prefix 4 + 17 reads message 17",
              command_session_end_of_tx(r.s, &c) && c.type == COMMAND_READ && strcmp(c.digits, "17") == 0);
        press_all(&r, "405");
        check("... always two keys: 05", command_session_end_of_tx(r.s, &c) && c.type == COMMAND_READ
              && strcmp(c.digits, "05") == 0);
        press_all(&r, "45");
        check("one key isn't enough", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "4170");
        check("three keys don't match", !command_session_end_of_tx(r.s, &c));
        press_all(&r, "41*");
        check("star isn't a number", !command_session_end_of_tx(r.s, &c));
        r.got = 0;
        press_all(&r, "417D");
        check("D enters it", r.got == 1 && r.cmd.type == COMMAND_READ && strcmp(r.cmd.digits, "17") == 0);
        memset(s_cfg.dtmf.read_messages, 0, sizeof(s_cfg.dtmf.read_messages));

        strcpy(s_cfg.dtmf.regen_code, "69");
        press_all(&r, "69*31234");
        check("regen sends everything after its code",
              command_session_end_of_tx(r.s, &c) && c.type == COMMAND_REGEN && strcmp(c.digits, "*31234") == 0);
        r.got = 0;
        press_all(&r, "69#1D");
        check("... # and D included, with no early entry", r.got == 0
              && command_session_end_of_tx(r.s, &c) && c.type == COMMAND_REGEN && strcmp(c.digits, "#1D") == 0);
        press_all(&r, "69");
        check("the regen code alone does nothing", !command_session_end_of_tx(r.s, &c));
        strcpy(s_cfg.dtmf.regen_code, "");
    }

    press_all(&r, "39#5123");
    check("# cancels, and a command can follow", strcmp(end(&r), "123") == 0);
    press_all(&r, "39#");
    check("# at the end leaves nothing", strcmp(end(&r), "") == 0);

    {
        command_t c;
        r.got = 0;
        press_all(&r, "39D");
        check("D forces evaluation mid-transmission", r.got == 1 && r.cmd.type == COMMAND_TIME);
        check("... and nothing is left for the unkey", !command_session_end_of_tx(r.s, &c));
    }

    press_all(&r, "51#2D");
    check("after the pad test prefix, # and D are read back", strcmp(end(&r), "1#2D") == 0);
    r.got = 0;
    press_all(&r, "512");
    play(&SILENCE, 4500, session_frame, &r);
    press_all(&r, "39D");
    check("a pause over the interdigit time abandons a pad test", r.got == 1 && r.cmd.type == COMMAND_TIME);
    end(&r);

    press(&r, '5');
    play(&SILENCE, 2500, session_frame, &r);
    press_all(&r, "5456");
    check("over the interdigit time, earlier digits are dropped", strcmp(end(&r), "456") == 0);

    press_all(&r, "512");
    play(&SILENCE, 1500, session_frame, &r);
    press(&r, '3');
    check("under the interdigit time, the sequence survives", strcmp(end(&r), "123") == 0);

    press_all(&r, "5123");
    play(&SILENCE, 4500, session_frame, &r);
    check("a long gap before the unkey discards the command", strcmp(end(&r), "") == 0);
    press_all(&r, "5123");
    play(&SILENCE, 3500, session_frame, &r);
    check("a shorter one doesn't", strcmp(end(&r), "123") == 0);

    {
        press_all(&r, "51");
        sound_t two = key_sound('2', 0.2);
        play(&two, 3200, session_frame, &r);
        play(&SILENCE, 100, session_frame, &r);
        check("a tone over max_tone_ms discards the sequence", strcmp(end(&r), "") == 0);
    }
    {
        press(&r, '5');
        sound_t two = key_sound('2', 0.2);
        play(&two, 2500, session_frame, &r);
        play(&SILENCE, 100, session_frame, &r);
        check("a long tone under it is kept", strcmp(end(&r), "2") == 0);
    }

    for (int i = 0; i < 40; i++)
        press(&r, '1');
    check("an overlong sequence is ignored", strcmp(end(&r), "") == 0);
    command_session_destroy(r.s);

    printf("\nmuting\n");

    r = new_session();
    play(&SILENCE, 500, session_frame, &r);
    check("nothing muted before a tone", r.muted_frames == 0);
    press(&r, '9');
    check("a digit no command starts with still mutes", command_session_muted(r.s));
    end(&r);
    press_all(&r, "79");
    check("an entry no command can complete is dropped", strcmp(end(&r), "") == 0);
    press_all(&r, "79");
    press_all(&r, "512");
    check("a fresh entry after a dead one works", strcmp(end(&r), "12") == 0);

    press(&r, '5');
    check("first digit mutes", command_session_muted(r.s));

    play(&SILENCE, 1300, session_frame, &r);
    check("still muted inside the hang", command_session_muted(r.s));
    press(&r, '1');
    play(&SILENCE, 1300, session_frame, &r);
    check("another digit extends the hang", command_session_muted(r.s));
    play(&SILENCE, 400, session_frame, &r);
    check("unmuted once the hang expires", !command_session_muted(r.s));

    press(&r, '5');
    check("a later digit mutes again", command_session_muted(r.s));
    end(&r);
    check("the unkey clears the mute", !command_session_muted(r.s));
    command_session_destroy(r.s);

    /* Beep cadence: 100 ms on of every 1000, as the catalog's dtmf_cover: the session
     * plays the one cycle it is given again and again. */
    r = new_session();
    {
        size_t n;
        int16_t *beep = tone_render(440.0, 0.0, 100, 0.5, &n);
        int16_t *cycle = calloc(8000, sizeof(int16_t));
        memcpy(cycle, beep, n * sizeof(int16_t));
        free(beep);
        command_session_set_cover(r.s, cycle, 8000);
    }
    int16_t out[160];
    int on = 0, starts = 0, prev = 0;
    for (int f = 0; f < 500; f++) {
        command_session_fill_mute(r.s, out);
        int loud = 0;
        for (int i = 0; i < 160; i++)
            if (out[i] != 0)
                loud = 1;
        if (loud && !prev)
            starts++;
        prev = loud;
        on += loud;
    }
    check("the cover tone repeats once a second", starts == 10);
    check("for about 100 ms", on >= 50 && on <= 60);
    command_session_set_cover(r.s, NULL, 0);
    command_session_fill_mute(r.s, out);
    bool quiet = true;
    for (int i = 0; i < 160; i++)
        quiet = quiet && out[i] == 0;
    check("no cover message: the mute is silence", quiet);
    command_session_destroy(r.s);

    /* The link unkeys at the second tone of one entry, never at a single false digit. */
    r = new_session();
    press(&r, '9');
    check("a digit no code starts with mutes", command_session_muted(r.s));
    check("... but is no entry", !command_session_entry(r.s));
    press(&r, '9');
    check("two false digits, each discarded, are no entry", !command_session_entry(r.s));
    end(&r);
    press(&r, '7');
    check("one digit of a code is no entry yet", !command_session_entry(r.s));
    press(&r, '2');
    check("the second digit of an entry is", command_session_entry(r.s));
    end(&r);
    check("the unkey clears it", !command_session_entry(r.s));
    press(&r, '7');
    play(&SILENCE, s_cfg.dtmf.interdigit_ms + 200, session_frame, &r);
    press(&r, '7');
    check("a digit after interdigit_ms starts a new entry: no entry", !command_session_entry(r.s));
    press(&r, 'D');
    check("D after a digit is the entry's second tone", command_session_entry(r.s));
    command_session_destroy(r.s);

    /* A leading * unmutes the rest of the transmission: its tones pass, no command. */
    printf("\nstar unmute\n");
    s_cfg.dtmf.star_unmute = true;
    r = new_session();
    press(&r, '*');
    check("the * itself mutes", r.muted_frames > 0);
    check("... and the mute ends with it, not after the hang", !command_session_muted(r.s));
    r.muted_frames = 0;
    press_all(&r, "512");
    check("the tones after it are not muted", r.muted_frames == 0);
    check("... do not unkey the link", !command_session_entry(r.s));
    check("... and are no command", strcmp(end(&r), "") == 0);
    press_all(&r, "512");
    check("the next transmission parses again", strcmp(end(&r), "12") == 0);
    press_all(&r, "5*");
    check("a * that is not first is a normal key", strcmp(end(&r), "*") == 0);
    s_cfg.dtmf.user_commands = false;
    press(&r, '*');
    play(&SILENCE, 200, session_frame, &r);
    check("user commands off: the * does not unmute", command_session_muted(r.s));
    end(&r);
    s_cfg.dtmf.user_commands = true;
    s_cfg.dtmf.star_unmute = false;
    press(&r, '*');
    play(&SILENCE, 200, session_frame, &r);
    check("star_unmute off: a leading * mutes as any tone", command_session_muted(r.s));
    end(&r);
    command_session_destroy(r.s);

    /* Reset between uses of the same session must leave the decoder clean: a tone
     * cut off by the unkey can't leak into the next transmission. */
    r = new_session();
    {
        sound_t two = key_sound('2', 0.2);
        play(&two, 30, session_frame, &r);
        end(&r);
        s_fill = 0;
        play(&two, 20, session_frame, &r);
        check("a partial tone doesn't carry across transmissions", !command_session_muted(r.s));
    }
    command_session_destroy(r.s);
}

/* Real speech: every clip in the stock vocabulary, one long "transmission". */
static void test_speech_false_detects(void)
{
    printf("\nfalse detection on speech\n");
    vocab_cache_t *vocab;
    const char *dirs[] = {"vocab_8k"};
    DIR *dir = opendir("vocab_8k");
    if (!dir || vocab_cache_create(&vocab, dirs, 1) != 0) {
        check("vocab_8k/ is readable (run from the repo root)", 0);
        return;
    }

    decode_run_t r = new_run();
    long samples = 0;
    int clips = 0;
    struct dirent *e;
    while ((e = readdir(dir))) {
        char name[256];
        snprintf(name, sizeof(name), "%s", e->d_name);
        char *dot = strstr(name, ".wav");
        if (!dot)
            continue;
        *dot = 0;
        size_t n;
        const int16_t *pcm = vocab_get(vocab, name, &n);
        if (!pcm)
            continue;
        clips++;
        samples += (long)n;
        for (size_t i = 0; i + 160 <= n; i += 160)
            decode_frame(pcm + i, &r);
    }
    closedir(dir);

    printf("  %d clips, %ld s of speech, %d false digit(s)\n", clips, samples / 8000, r.non);
    check("speech doesn't produce digits", clips > 100 && r.non == 0);
    dtmf_decoder_destroy(r.d);
    vocab_cache_destroy(vocab);
}

static void test_clips(void)
{
    printf("\nspeech\n");
    check("digits", strcmp(command_digit_clip('0'), "ZERO") == 0 && strcmp(command_digit_clip('9'), "NINE") == 0);
    check("letters", strcmp(command_digit_clip('A'), "A") == 0);
    check("star is STAR", strcmp(command_digit_clip('*'), "STAR") == 0);
    check("pound is POUND", strcmp(command_digit_clip('#'), "POUND") == 0);
}

int main(void)
{
    log_set_level("error");   /* keep the digit-by-digit log out of the results */
    srand(1);
    config_defaults(&s_cfg);

    test_decoder();
    test_generator();
    test_commands();
    test_speech_false_detects();
    test_clips();

    if (s_fail) {
        printf("\n==== %d check(s) FAILED ====\n", s_fail);
        return 1;
    }
    printf("\n==== all checks passed ====\n");
    return 0;
}
