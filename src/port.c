/*
 * Repeater controller state machine.
 *
 * Work that has to wait for controller audio to finish is a continuation,
 * ctrl.on_drain, run when the buffer empties. All controller audio goes through
 * the one buffer, so there is one continuation at a time.
 *
 * PTT is never set directly: update_ptt() works it out from the state after each
 * event. A timed-out or downed source isn't repeated, so neither needs a PTT rule
 * of its own.
 *
 * Two rules keep the rest simple:
 * - An ID counts as sent once it starts, and always finishes: a keyup over a
 *   voice ID gives way to the impolite ID, and a CW ID carries on under the
 *   repeated audio.
 * - A tail timer never cuts controller audio: one that expires while audio plays
 *   waits for it, then does its job.
 */

#include "port.h"
#include "message.h"
#include "sbuf.h"
#include "log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*port_cont_fn)(port_t *p, uint64_t now);

typedef enum {
    ID_NONE,    /* no ID in the buffer */
    ID_CW,      /* an ID with no voice: it carries on under a keyup */
    ID_VOICE,   /* an ID with voice: a keyup swaps it for the impolite ID */
} id_kind_t;

typedef struct {
    sbuf_t       buf;
    size_t       pos;
    port_cont_fn on_drain;
    id_kind_t    id;   /* what kind of ID is in the buffer, until it drains */
} ctrl_buf_t;

struct port {
    const config_t *cfg;
    const config_events_t *ev;   /* what plays for each event, right now */
    vocab_cache_t  *vocab;

    port_state_t  state;

    bool          mmdvm_active;
    bool          link_active;
    uint64_t      cos_up_ms;
    bool          keyup_ptt;     /* the transmitter was up at the keyup (not for a test tone): never a kerchunk */
    port_source_t last_source;

    /* Time-out timers, one for each source. The local timer resets at the courtesy
     * tone and when a local station takes over from the link. The link timer resets
     * each time the link unkeys, as link stations can't hear the courtesy tone. */
    double        local_tot_used_s;
    uint64_t      local_tot_start_ms;
    bool          local_timed_out;
    bool          link_timed_out;

    /* Repeater down: no path through the repeater. The receiver is still decoded
     * for commands. */
    bool          down;

    int  id_rot_initial;
    int  id_rot_mandatory;
    int  id_rot_anxious;
    int  id_rot_kerchunk;
    int  kerchunk_rot;
    bool id_owed;

    /* timers — absolute monotonic ms deadlines; 0 = not armed */
    uint64_t hang_deadline;
    uint64_t ct_delay_deadline;
    uint64_t local_timeout_deadline;
    uint64_t link_timeout_deadline;
    uint64_t id_deadline;

    bool ptt;

    /* What last went out, for the silences between items: repeat audio, controller
     * audio, or nothing since a timer's own silence (ct_delay, hang) or the drop. */
    enum { LAST_NONE, LAST_REPEAT, LAST_CTRL } last_audio;

    ctrl_buf_t ctrl;

    /* An ID under the repeated audio: the impolite ID, or a CW ID keyed over. It is
     * mixed into every frame sent, and impolite_id_after_mix() runs when it ends. */
    int16_t     *mix_buf;
    size_t       mix_len;
    size_t       mix_pos;

    /* The time-out warning, one cycle of timeout_warning_message, mixed again and again
     * while a repeated source is near its time-out. Rendered when it starts, freed when
     * it ends. An ID in mix_buf plays first. */
    bool         warning;
    int16_t     *warn_buf;
    size_t       warn_len;
    size_t       warn_pos;

    int          link_mode;   /* link_mode_t */

    /* The repeater the reflector says keyed the link, until a courtesy tone plays. */
    char         link_source[USRP_NAME_MAX + 1];

    int          tails_since_message;
    uint64_t     tail_last_ms;
    int          tail_rot;

    /* command reply waiting for the tail; malloc'd, NULL = none */
    int16_t     *reply;
    size_t       reply_len;
    id_kind_t    reply_id;   /* a forced ID: it counts as sent once it starts */
    bool         reply_test; /* the reply is the first second of the test tone */

    /* The test tone: made one second at a time as the ctrl buffer drains, so a long
     * tone takes no memory. A keyup stops it, as any controller audio. */
    struct {
        bool   on;
        double amp, rc, rs, pc, ps;   /* level, and the phasor's step and state */
        size_t done, total;           /* samples */
    } test;

    /* The keyup stopped the test tone, so it is never answered as a kerchunk. */
    bool         keyup_stopped_test;

    /* The echo test is waiting for a local keyup to record, until the tail ends. */
    bool         echo_armed;

    void (*activity_cb)(void *arg, bool link, double seconds);
    void  *activity_arg;

    void (*set_ptt_cb)(void *arg, bool active, const char *reason);
    void  *set_ptt_arg;
};

/* ── ctrl buffer ────────────────────────────────────────────────────────── */

static void pad(port_t *p, int ms)
{
    sbuf_append_silence(&p->ctrl.buf, (size_t)ms * 8u);
}

/* Every item of controller audio comes through here. keyup_delay_ms goes ahead of one
 * that keys the transmitter, and message_gap_ms ahead of one that follows other audio.
 * A timer's silence already is that gap. */
static void ctrl_buf_queue(port_t *p, const int16_t *samples, size_t n)
{
    if (!p->ptt)
        pad(p, p->cfg->audio.keyup_delay_ms);
    else if (p->last_audio != LAST_NONE)
        pad(p, p->cfg->audio.message_gap_ms);
    sbuf_append(&p->ctrl.buf, samples, n);
    p->last_audio = LAST_CTRL;
}

static bool ctrl_buf_playing(const port_t *p)
{
    return p->ctrl.pos < p->ctrl.buf.len;
}

static bool mix_playing(const port_t *p)
{
    return p->mix_pos < p->mix_len;
}

#define TEST_CHUNK 8000   /* one second */
#define TEST_RAMP  40     /* 5 ms on and off, as tone_render() */

static void test_fill(port_t *p, int16_t *out, size_t n)
{
    for (size_t i = 0; i < n; i++, p->test.done++) {
        size_t k = p->test.done, left = p->test.total - k;
        double env = 1.0;
        if (k < TEST_RAMP)
            env = 0.5 - 0.5 * cos(M_PI * (double)k / TEST_RAMP);
        else if (left <= TEST_RAMP)
            env = 0.5 - 0.5 * cos(M_PI * (double)(left - 1) / TEST_RAMP);
        out[i] = (int16_t)lround(p->test.ps * p->test.amp * env * 32767.0);
        double c = p->test.pc * p->test.rc - p->test.ps * p->test.rs;
        p->test.ps = p->test.ps * p->test.rc + p->test.pc * p->test.rs;
        p->test.pc = c;
    }
}

static void test_stop(port_t *p, const char *why)
{
    if (p->test.on)
        LOGI("test: tone %s after %zu s\n", why, p->test.done / TEST_CHUNK);
    p->test.on = false;
}

static void ctrl_buf_clear(port_t *p)
{
    test_stop(p, "STOPPED");
    p->ctrl.buf.len  = 0;
    p->ctrl.pos      = 0;
    p->ctrl.on_drain = NULL;
    p->ctrl.id       = ID_NONE;
}

static void ctrl_buf_pull_frame(port_t *p, int16_t out[160], uint64_t now)
{
    ctrl_buf_t *c = &p->ctrl;
    size_t filled = 0;

    /* Loop rather than single-shot: on_drain (fired below) can queue the
     * next message synchronously (e.g. startup message -> initial ID), and
     * that new audio needs to fill out the *rest of this same frame*, not
     * wait for the next 20 ms tick -- otherwise the tail of every frame
     * that ends mid-buffer gets silence-padded and the first samples of
     * whatever chains on next are silently lost, producing an audible
     * dropout at every message handoff. */
    while (filled < 160) {
        size_t avail = c->buf.len - c->pos;
        size_t n     = avail < (160 - filled) ? avail : (160 - filled);
        if (n > 0) {
            memcpy(out + filled, c->buf.data + c->pos, n * sizeof(int16_t));
            c->pos += n;
            filled += n;
        }

        if (c->pos < c->buf.len)
            break;   /* frame full; remaining buffer carries to the next tick */

        /* The test tone goes on before anything that waits for the buffer to drain. */
        if (p->test.on && p->test.done < p->test.total) {
            int16_t chunk[TEST_CHUNK];
            size_t left = p->test.total - p->test.done;
            size_t m = left < TEST_CHUNK ? left : TEST_CHUNK;
            test_fill(p, chunk, m);
            c->buf.len = 0;
            c->pos     = 0;
            sbuf_append(&c->buf, chunk, m);
            continue;
        }
        test_stop(p, "DONE");

        /* Fires on_drain once pos catches up to len -- including
         * immediately, when a message rendered to nothing (missing/failed
         * clip) and len was already 0. A `len > 0` guard here would
         * silently swallow that case: on_drain would never fire, and a
         * standalone ID job's PTT would never release, keying the
         * transmitter on silence indefinitely. */
        c->buf.len = 0;
        c->pos     = 0;
        c->id      = ID_NONE;
        port_cont_fn cb = c->on_drain;
        c->on_drain = NULL;
        if (!cb)
            break;
        cb(p, now);
        if (c->buf.len == 0)
            break;   /* nothing new queued */
    }

    if (filled < 160)
        memset(out + filled, 0, (160 - filled) * sizeof(int16_t));
}

/* ── misc helpers ───────────────────────────────────────────────────────── */

/* A timed-out source no longer counts as active: it's neither repeated nor holds the
 * repeater up. */
static bool local_active(const port_t *p) { return !p->down && p->mmdvm_active && !p->local_timed_out; }
static bool link_active(const port_t *p)  { return !p->down && p->link_active && !p->link_timed_out; }
static bool cos_active(const port_t *p)   { return local_active(p) || link_active(p); }

/* Where the repeater rests when nothing is being repeated. */
static port_state_t rest_state(const port_t *p)
{
    return p->local_timed_out || p->link_timed_out ? PORT_TIMEOUT : PORT_IDLE;
}

/* The one place PTT changes. It is up while a source is repeated, controller audio
 * plays or has a continuation waiting, an ID plays in the mix, or the tail runs. */
static void update_ptt(port_t *p)
{
    const char *why;
    bool want = true;
    if (cos_active(p)) {
        why = local_active(p) ? "repeat" : "link-fwd";
    } else if (ctrl_buf_playing(p) || p->ctrl.on_drain || mix_playing(p)) {
        why = "controller";
    } else if (p->state == PORT_TAIL) {
        why = "tail";
    } else {
        want = false;
        why = p->down ? "repeater-down" : p->state == PORT_TIMEOUT ? "timed-out" : "idle";
    }
    /* Controller audio is followed by a gap before the drop. */
    if (!want && p->ptt && p->last_audio == LAST_CTRL && p->cfg->audio.message_gap_ms > 0) {
        pad(p, p->cfg->audio.message_gap_ms);
        p->last_audio = LAST_NONE;
        return;
    }
    if (want == p->ptt)
        return;
    p->ptt = want;
    if (!want)
        p->last_audio = LAST_NONE;
    /* Keying the transmitter owes an ID, unless it keys for the ID itself. Each repeated
     * keyup owes one too: port_transition(). */
    else if (p->ctrl.id == ID_NONE)
        p->id_owed = true;
    if (p->set_ptt_cb)
        p->set_ptt_cb(p->set_ptt_arg, want, why);
}

/* The next index of a rotating list of n, advancing the rotation. */
static int rotate(int *rot, int n)
{
    int idx = *rot % n;
    *rot = (idx + 1) % n;
    return idx;
}

/* False if there was nothing to play. */
static bool queue_message(port_t *p, const char *name, double morse_level_override)
{
    if (!name || !name[0])
        return false;
    rendered_audio_t r = message_render(p->cfg, p->vocab, name, morse_level_override);
    if (!r.samples)
        return false;
    ctrl_buf_queue(p, r.samples, r.n);
    free(r.samples);
    return true;
}

static void reply_discard(port_t *p)
{
    free(p->reply);
    p->reply     = NULL;
    p->reply_len = 0;
    p->reply_id  = ID_NONE;
    p->reply_test = false;
}

/* ct_delay and the hang are silences of their own: they serve as the gap. */
static void schedule_hang(port_t *p, uint64_t now)
{
    p->last_audio = LAST_NONE;
    p->hang_deadline = now + (uint64_t)(p->cfg->timers.hang * 1000.0);
    LOGI("hang: armed  %.1fs\n", p->cfg->timers.hang);
}

static void schedule_ct_delay(port_t *p, uint64_t now)
{
    p->last_audio = LAST_NONE;
    p->ct_delay_deadline = now + (uint64_t)(p->cfg->timers.ct_delay * 1000.0);
}

static void schedule_id(port_t *p, uint64_t now)
{
    p->id_deadline = now + (uint64_t)(p->cfg->timers.id_interval * 1000.0);
}

/* An ID counts as sent once it starts: nothing is owed, and the timer restarts. It
 * stays an ID in the buffer until it drains, should anyone key over it. */
static void id_sent(port_t *p, id_kind_t kind, uint64_t now)
{
    p->id_owed = false;
    schedule_id(p, now);
    p->ctrl.id = kind;
}

static id_kind_t id_kind(const port_t *p, const char *name)
{
    return message_has_voice(p->cfg, name) ? ID_VOICE : ID_CW;
}

static void queue_id(port_t *p, const char *name, uint64_t now)
{
    id_sent(p, id_kind(p, name), now);
    queue_message(p, name, -1.0);
}

/* The waiting reply starts now. */
static void reply_play(port_t *p, uint64_t now)
{
    ctrl_buf_queue(p, p->reply, p->reply_len);
    if (p->reply_id != ID_NONE)
        id_sent(p, p->reply_id, now);
    if (p->reply_test) {
        p->test.on = true;
        LOGI("test: tone STARTED\n");
    }
    reply_discard(p);
}

/* ── transitions ────────────────────────────────────────────────────────── */

static void do_impolite_id(port_t *p, uint64_t now);
static void impolite_id_after_mix(port_t *p, uint64_t now);
static void ct_after_drain(port_t *p, uint64_t now);
static void message_then_ct(port_t *p, uint64_t now);

/* A keyup over any ID: voice gives way to the impolite ID, and CW carries on under the
 * repeated audio. Either way it finishes as the impolite ID does. */
static void id_keyed_over(port_t *p, uint64_t now)
{
    if (p->ctrl.id == ID_VOICE) {
        do_impolite_id(p, now);
        return;
    }
    if (mix_playing(p))
        return;   /* already identifying under the audio */
    size_t n = p->ctrl.buf.len - p->ctrl.pos;
    int16_t *rest = malloc(n * sizeof(int16_t));
    if (!rest)
        return;
    memcpy(rest, p->ctrl.buf.data + p->ctrl.pos, n * sizeof(int16_t));
    LOGI("id: keyed over, CW carries on underneath\n");
    free(p->mix_buf);
    p->mix_buf = rest;
    p->mix_len = n;
    p->mix_pos = 0;
}

static void port_transition(port_t *p, port_state_t new_state, uint64_t now)
{
    p->state = new_state;

    if (new_state == PORT_IDLE)
        p->local_tot_used_s = 0.0;

    if (new_state == PORT_ACTIVE) {
        p->id_owed = true;
        p->last_audio = LAST_REPEAT;
        if (ctrl_buf_playing(p)) {
            if (p->ctrl.id != ID_NONE)
                id_keyed_over(p, now);
            ctrl_buf_clear(p);
        }
    }
}

/* ── timeout announce / recovery ───────────────────────────────────────── */

static void do_timeout_announce(port_t *p)
{
    queue_message(p, p->ev->timeout_message, -1.0);
}

static void do_timeout_recovery(port_t *p)
{
    queue_message(p, p->ev->timeout_cancel_message, -1.0);
    p->ctrl.on_drain = ct_after_drain;
}

/* ── courtesy tone ─────────────────────────────────────────────────────── */

/* Each case has its own setting, and an empty one plays no tone. A [link_ct] line for
 * the link source comes before ct_link_message, empty or not. */
static const char *courtesy_tone(const port_t *p)
{
    const config_events_t *ev = p->ev;
    if (p->last_source == SRC_LINK) {
        const char *by_name = config_link_ct(p->cfg, p->link_source);
        return by_name ? by_name : ev->ct_link_message;
    }
    return p->link_mode == LINK_MODE_TX ? ev->ct_link_on_message
         : p->link_mode == LINK_MODE_RX ? ev->ct_link_rx_message
         :                                ev->ct_link_off_message;
}

/* The local time-out timer resets here, whether or not a tone is set. */
static void play_courtesy_tone(port_t *p, uint64_t now)
{
    p->local_tot_used_s = 0.0;
    queue_message(p, courtesy_tone(p), -1.0);
    p->link_source[0] = '\0';
    if (ctrl_buf_playing(p))
        p->ctrl.on_drain = ct_after_drain;
    else
        schedule_hang(p, now);
}

/* ── impolite ID (mix buffer, not ctrl buffer — see port.h) ──────────────── */

/* Controller audio still playing finishes first, as in on_ct_delay(). */
static void impolite_id_after_mix(port_t *p, uint64_t now)
{
    if (cos_active(p))
        return;
    if (ctrl_buf_playing(p)) {
        if (p->state == PORT_TAIL && !p->ctrl.on_drain)
            p->ctrl.on_drain = message_then_ct;
        return;
    }
    if (p->state == PORT_TAIL) {
        if (p->reply) {
            schedule_ct_delay(p, now);   /* the reply goes first, as on any other tail */
            return;
        }
        play_courtesy_tone(p, now);
    }
}

static void do_impolite_id(port_t *p, uint64_t now)
{
    const char *name = p->ev->impolite_id;   /* required, so never empty */
    LOGI("id: impolite  '%s'\n", name);
    p->id_owed = false;   /* sent once it starts, like any ID */
    schedule_id(p, now);
    rendered_audio_t r = message_render(p->cfg, p->vocab, name,
                                        p->cfg->audio.impolite_morse_level);
    free(p->mix_buf);
    p->mix_buf = r.samples;
    p->mix_len = r.n;
    p->mix_pos = 0;
    if (!r.samples)
        impolite_id_after_mix(p, now);
}

/* ── IDs in the ctrl buffer ─────────────────────────────────────────────── */

/* Same pause before the CT as follows any other message in the tail. */
static void message_then_ct(port_t *p, uint64_t now)
{
    if (p->state == PORT_TAIL && !cos_active(p))
        schedule_ct_delay(p, now);
}

/* What the ID timer plays with nobody talking. With no mandatory ID, impolite_id
 * (which is required) stands in, because the station still has to identify. */
static const char *mandatory_id_next(port_t *p)
{
    int n = p->ev->n_mandatory_ids;
    if (n == 0)
        return p->ev->impolite_id;
    return p->ev->mandatory_ids[rotate(&p->id_rot_mandatory, n)];
}

/* Keyed already, the ID joins whatever is playing. Otherwise it is a transmission of
 * its own. */
static void do_mandatory_id(port_t *p, uint64_t now)
{
    const char *name = mandatory_id_next(p);
    LOGI("id: mandatory  '%s'%s\n", name,
         p->ev->n_mandatory_ids ? "" : "  (impolite_id, as there's no mandatory ID)");
    queue_id(p, name, now);
}

/* The next initial ID, or NULL if none are set. */
static const char *initial_id_next(port_t *p)
{
    int n = p->ev->n_initial_ids;
    if (n == 0)
        return NULL;
    int idx = rotate(&p->id_rot_initial, n);
    LOGI("id: initial  '%s'  (%d/%d)\n", p->ev->initial_ids[idx], idx + 1, n);
    return p->ev->initial_ids[idx];
}

/* At the end of the first transmission when no ID timer runs. Without an initial ID,
 * the station hasn't identified, so the timer starts with the ID still owed. */
static void do_initial_id(port_t *p, uint64_t now)
{
    const char *name = initial_id_next(p);
    if (!name) {
        schedule_id(p, now);
        schedule_ct_delay(p, now);
        return;
    }
    queue_id(p, name, now);
    p->ctrl.on_drain = message_then_ct;
}

/* In a tail when the ID timer is within id_anxious of running out, so the ID doesn't
 * have to key the transmitter later. */
static bool anxious_id_due(const port_t *p, uint64_t now)
{
    double lead = p->cfg->timers.id_anxious;
    return p->ev->n_anxious_ids && p->id_owed && p->id_deadline && lead > 0.0
        && now + (uint64_t)(lead * 1000.0) >= p->id_deadline;
}

/* The next anxious ID, or NULL if none are set. */
static const char *anxious_id_next(port_t *p)
{
    int n = p->ev->n_anxious_ids;
    if (n == 0)
        return NULL;
    const char *name = p->ev->anxious_ids[rotate(&p->id_rot_anxious, n)];
    LOGI("id: anxious  '%s'\n", name);
    return name;
}

static void do_anxious_id(port_t *p, uint64_t now)
{
    queue_id(p, anxious_id_next(p), now);
    p->ctrl.on_drain = message_then_ct;
}

/* With kerchunk IDs or kerchunk messages set, a local kerchunk gets a tail. A keyup
 * that stopped the test tone had a purpose, as a valid command has. */
static bool kerchunk_answered(const port_t *p, port_source_t source)
{
    return source == SRC_LOCAL && !p->keyup_stopped_test
        && (p->ev->n_kerchunk_ids || p->ev->n_kerchunk_messages);
}

static const char *kerchunk_id_next(port_t *p)
{
    int n = p->ev->n_kerchunk_ids;
    if (n == 0)
        return NULL;
    const char *name = p->ev->kerchunk_ids[rotate(&p->id_rot_kerchunk, n)];
    LOGI("id: kerchunk  '%s'\n", name);
    return name;
}

/* With no ID timer running, the kerchunk ID takes the place of the initial ID. Else the
 * kerchunk message plays, and the timer starts with the ID still pending if it wasn't
 * running. With neither, the tail is that of any transmission. */
static void do_kerchunk_answer(port_t *p, uint64_t now)
{
    const config_events_t *ev = p->ev;
    if (p->id_deadline == 0 && ev->n_kerchunk_ids) {
        queue_id(p, kerchunk_id_next(p), now);
    } else if (!ev->n_kerchunk_messages) {
        schedule_ct_delay(p, now);
        return;
    } else {
        const char *name = ev->kerchunk_messages[rotate(&p->kerchunk_rot, ev->n_kerchunk_messages)];
        LOGI("kerchunk: '%s'\n", name);
        if (p->id_deadline == 0)
            schedule_id(p, now);
        queue_message(p, name, -1.0);
    }
    p->ctrl.on_drain = message_then_ct;
}

/* ── startup sequence ──────────────────────────────────────────────────── */

/* The startup message transmitted, so it identifies after it: with no initial ID,
 * the timer starts with the ID owed. */
static void startup_id(port_t *p, uint64_t now)
{
    const char *name = initial_id_next(p);
    if (name)
        queue_id(p, name, now);
    else
        schedule_id(p, now);
}

void port_start(port_t *p, uint64_t now)
{
    if (p->down) {
        LOGI("port: repeater down — no startup message\n");
        return;
    }
    if (!p->ev->startup_message[0]) {
        LOGI("port: no startup_message configured — starting quietly in IDLE\n");
        return;
    }
    if (queue_message(p, p->ev->startup_message, -1.0))
        p->ctrl.on_drain = startup_id;
    else
        startup_id(p, now);
    update_ptt(p);
}

/* ── courtesy tone / hang timer callbacks ─────────────────────────────────── */

/* Deferred continuation for the CT audio queued in on_ct_delay() and
 * impolite_id_after_mix() -- hang must not start counting until the CT
 * has actually finished playing, or it can overlap/cut off the CT. */
static void ct_after_drain(port_t *p, uint64_t now)
{
    if (p->state == PORT_TAIL)
        schedule_hang(p, now);
}

static void on_ct_delay(port_t *p, uint64_t now)
{
    p->ct_delay_deadline = 0;
    if (p->state != PORT_TAIL)
        return;
    /* An ID that came due in the delay finishes first, then the same pause as after
     * any other message. */
    if (ctrl_buf_playing(p)) {
        if (!p->ctrl.on_drain)
            p->ctrl.on_drain = message_then_ct;
        return;
    }

    if (p->reply) {
        reply_play(p, now);
        p->ctrl.on_drain = message_then_ct;
        return;
    }

    if (anxious_id_due(p, now)) {
        do_anxious_id(p, now);
        return;
    }

    play_courtesy_tone(p, now);
}

/* ── tail message ────────────────────────────────────────────────────────── */

static void tail_finish(port_t *p, uint64_t now)
{
    if (cos_active(p))
        return;
    if (p->state == PORT_TAIL) {
        port_state_t rest = rest_state(p);
        LOGI("state: TAIL -> %s  (tail message done)\n", rest == PORT_TIMEOUT ? "TIMEOUT" : "IDLE");
        port_transition(p, rest, now);
    }
}

/* A message uses its slot when it comes due, also if it has nothing to say: the
 * rotation, the count and the interval go on as if it played. Returns false if
 * there was nothing to play. */
static bool tail_play(port_t *p, uint64_t now)
{
    const char *name = p->ev->tail_messages[rotate(&p->tail_rot, p->ev->n_tail_messages)];
    p->tails_since_message = 0;
    p->tail_last_ms = now;
    if (!queue_message(p, name, -1.0)) {
        LOGI("tail: '%s' SILENT, nothing to say\n", name);
        return false;
    }
    LOGI("tail: '%s'\n", name);
    p->ctrl.on_drain = tail_finish;
    return true;
}

static void on_hang(port_t *p, uint64_t now)
{
    p->hang_deadline = 0;
    if (cos_active(p))
        return;
    /* Never drop PTT over audio: an ID that came due in the hang finishes first. */
    if (ctrl_buf_playing(p)) {
        if (!p->ctrl.on_drain)
            p->ctrl.on_drain = on_hang;
        return;
    }
    reply_discard(p);

    if (p->echo_armed) {
        p->echo_armed = false;
        LOGI("echo: cancelled, no keyup before the tail ended\n");
        if (queue_message(p, p->ev->echo_cancel_message, -1.0)) {
            p->ctrl.on_drain = on_hang;
            return;
        }
    }

    /* Checked once, as each hang ends: enough tails and enough time since a message
     * last started. A keyup over one doesn't undo that it played. */
    if (p->ev->n_tail_messages > 0 && p->cfg->timers.tail_every > 0) {
        uint64_t min_ms = (uint64_t)(p->cfg->timers.tail_min_interval * 1000.0);
        bool too_soon = p->tail_last_ms && now - p->tail_last_ms < min_ms;
        if (++p->tails_since_message >= p->cfg->timers.tail_every && !too_soon && tail_play(p, now))
            return;
    }

    port_state_t rest = rest_state(p);
    LOGI("state: TAIL -> %s  (hang expired)\n", rest == PORT_TIMEOUT ? "TIMEOUT" : "IDLE");
    port_transition(p, rest, now);
}

static void on_timeout(port_t *p, port_source_t source, uint64_t now)
{
    if (source == SRC_LOCAL) {
        p->local_timeout_deadline = 0;
        p->local_timed_out        = true;
        p->local_tot_used_s       = 0.0;
    } else {
        p->link_timeout_deadline = 0;
        p->link_timed_out        = true;
    }
    const char *src = source == SRC_LOCAL ? "local" : "link";

    /* The other source carries on being repeated. */
    if (cos_active(p)) {
        LOGW("timeout: %s timed out; repeating %s only until it unkeys\n",
             src, source == SRC_LOCAL ? "link" : "local");
        return;
    }
    LOGW("state: -> TIMEOUT  (%s tx time exceeded)\n", src);
    port_transition(p, PORT_TIMEOUT, now);
    ctrl_buf_clear(p);
    reply_discard(p);
    do_timeout_announce(p);
}

static void on_id(port_t *p, uint64_t now)
{
    p->id_deadline = 0;

    if (p->state == PORT_ACTIVE)
        p->id_owed = true;
    if (!p->id_owed)
        return;
    /* The ID would spoil a measurement: it waits for the test tone to end. */
    if (p->test.on) {
        p->id_deadline = now + 1000;
        return;
    }

    if (p->state == PORT_ACTIVE)
        do_impolite_id(p, now);
    else
        do_mandatory_id(p, now);
}

/* ── COS edge handling ─────────────────────────────────────────────────── */

static void cos_active_edge(port_t *p, port_source_t source, uint64_t now)
{
    p->cos_up_ms         = now;
    p->keyup_ptt         = p->ptt && !p->test.on;
    p->hang_deadline     = 0;
    p->ct_delay_deadline = 0;

    /* A keyup interrupts a reply that hasn't started; one already playing is
     * cut when the transition to ACTIVE clears the ctrl buffer. */
    reply_discard(p);
    p->keyup_stopped_test = p->test.on;

    const char *src = source == SRC_LOCAL ? "local" : "link";
    const char *action = source == SRC_LOCAL
        ? (p->cfg->link.enabled && p->link_mode == LINK_MODE_TX ? "repeat + link-fwd" : "repeat")
        : "rf-fwd";
    LOGI("cos: ACTIVE  source=%s  -> %s\n", src, action);

    if (p->state != PORT_ACTIVE)
        port_transition(p, PORT_ACTIVE, now);
}

static void cos_idle_edge(port_t *p, port_source_t source, uint64_t now)
{
    double duration_s = (double)(now - p->cos_up_ms) / 1000.0;
    const char *src = source == SRC_LOCAL ? "local" : "link";
    LOGI("cos: IDLE  source=%s  held=%.1fs\n", src, duration_s);

    if (p->state == PORT_ACTIVE || p->state == PORT_TAIL) {
        /* A valid command is never a kerchunk, however quickly it was entered, and an ID
         * under the keyup finishes in a tail like any other. Only a keyup with the
         * transmitter down can be a kerchunk. */
        bool kerchunk = p->state == PORT_ACTIVE && duration_s < p->cfg->timers.kerchunk
                     && !p->keyup_ptt && !p->reply && !mix_playing(p);
        if (kerchunk && !kerchunk_answered(p, source)) {
            LOGD("cos: kerchunk (%.1fs < %.1fs)  — ignored\n",
                    duration_s, p->cfg->timers.kerchunk);
            p->local_tot_used_s    = 0.0;
            if (p->id_deadline == 0)
                schedule_id(p, now);
            port_transition(p, rest_state(p), now);
        } else {
            if (kerchunk)
                LOGD("cos: kerchunk (%.1fs < %.1fs)  — answered\n",
                        duration_s, p->cfg->timers.kerchunk);
            else if (p->activity_cb)
                p->activity_cb(p->activity_arg, source == SRC_LINK, duration_s);
            port_transition(p, PORT_TAIL, now);
            if (mix_playing(p))
                ;   /* the CT follows the ID */
            else if (kerchunk)
                do_kerchunk_answer(p, now);
            else if (p->id_deadline == 0)
                do_initial_id(p, now);
            else
                schedule_ct_delay(p, now);
        }
    }
}

/* A timed-out source has unkeyed. Recovery plays once nothing is timed out and nothing
 * else is being repeated. */
static void timeout_released(port_t *p, port_source_t source, uint64_t now)
{
    LOGI("timeout: %s released\n", source == SRC_LOCAL ? "local" : "link");
    if (p->state != PORT_TIMEOUT || p->local_timed_out || p->link_timed_out)
        return;
    LOGI("state: TIMEOUT -> TAIL  (recovered)\n");
    port_transition(p, PORT_TAIL, now);
    do_timeout_recovery(p);
}

static void start_local_timer(port_t *p, uint64_t now)
{
    double limit = p->cfg->timers.timeout;
    p->local_tot_start_ms = now;
    if (limit <= 0.0) {
        p->local_timeout_deadline = 0;
        return;
    }
    double left = limit - p->local_tot_used_s;
    p->local_timeout_deadline = now + (uint64_t)((left > 0.0 ? left : 0.0) * 1000.0);
}

static void start_link_timer(port_t *p, uint64_t now)
{
    double limit = p->cfg->timers.link_timeout;
    p->link_timeout_deadline = limit > 0.0 && !p->down ? now + (uint64_t)(limit * 1000.0) : 0;
}

/* After either source keys or unkeys: an edge of the two together, a time-out
 * released, and PTT. */
static void cos_changed(port_t *p, port_source_t source, bool was_active, bool released, uint64_t now)
{
    bool active = cos_active(p);
    if (active != was_active) {
        if (active) cos_active_edge(p, source, now);
        else        cos_idle_edge(p, source, now);
    }
    if (released)
        timeout_released(p, source, now);
    update_ptt(p);
}

void port_on_mmdvm_keyup(port_t *p, bool active, uint64_t now)
{
    bool old_combined = cos_active(p);
    bool released = !active && p->local_timed_out;

    if (active && p->down) {
        p->local_timeout_deadline = 0;
    } else if (active) {
        /* A local station taking over from the link starts with a full timer. */
        if (p->link_active || p->last_source == SRC_LINK)
            p->local_tot_used_s = 0.0;
        start_local_timer(p, now);
    } else {
        if (!p->local_timed_out && p->mmdvm_active && !p->down)
            p->local_tot_used_s += (double)(now - p->local_tot_start_ms) / 1000.0;
        p->local_timeout_deadline = 0;
        p->local_timed_out = false;
    }
    p->mmdvm_active = active;

    /* The courtesy tone goes with whichever source was active last. */
    if (active)
        p->last_source = SRC_LOCAL;
    else if (link_active(p))
        p->last_source = SRC_LINK;
    cos_changed(p, SRC_LOCAL, old_combined, released, now);
}

void port_on_link_keyup(port_t *p, bool active, uint64_t now)
{
    bool old_combined = cos_active(p);
    bool released = !active && p->link_timed_out;

    if (active) {
        start_link_timer(p, now);
    } else {
        p->link_timeout_deadline = 0;
        p->link_timed_out = false;
    }
    p->link_active = active;

    if (active)
        p->last_source = SRC_LINK;
    else if (local_active(p))
        p->last_source = SRC_LOCAL;
    cos_changed(p, SRC_LINK, old_combined, released, now);
}

void port_arm_echo(port_t *p)
{
    p->echo_armed = true;
}

bool port_take_echo(port_t *p)
{
    bool armed = p->echo_armed;
    p->echo_armed = false;
    return armed;
}

static void queue_reply(port_t *p, int16_t *samples, size_t n, id_kind_t id, bool test, uint64_t now)
{
    reply_discard(p);
    if (!samples || n == 0) {
        free(samples);
        return;
    }
    p->reply      = samples;
    p->reply_len  = n;
    p->reply_id   = id;
    p->reply_test = test;
    if (p->state != PORT_IDLE)
        return;
    /* No tail to wait for: it is a transmission of its own. */
    if (p->id_deadline == 0)
        schedule_id(p, now);
    reply_play(p, now);
    update_ptt(p);
}

void port_queue_reply(port_t *p, int16_t *samples, size_t n, uint64_t now)
{
    queue_reply(p, samples, n, ID_NONE, false, now);
}

void port_test_tone(port_t *p, int hz, double amp, int seconds, uint64_t now)
{
    double w = 2.0 * M_PI * hz / 8000.0;
    p->test.on    = false;
    p->test.amp   = amp;
    p->test.rc    = cos(w);
    p->test.rs    = sin(w);
    p->test.pc    = 1.0;
    p->test.ps    = 0.0;
    p->test.done  = 0;
    p->test.total = (size_t)seconds * TEST_CHUNK;
    size_t n = p->test.total < TEST_CHUNK ? p->test.total : TEST_CHUNK;
    int16_t *first = malloc(n * sizeof(int16_t));
    if (first)
        test_fill(p, first, n);
    queue_reply(p, first, n, ID_NONE, true, now);
}

void port_force_id(port_t *p, char type, uint64_t now)
{
    const config_events_t *ev = p->ev;
    const char *name = NULL;
    double level = -1.0;
    switch (type) {
    case '0': name = initial_id_next(p); break;
    case '1': name = ev->impolite_id; level = p->cfg->audio.impolite_morse_level; break;
    case '2': name = anxious_id_next(p); break;
    case '3': name = mandatory_id_next(p); break;
    case '4': name = kerchunk_id_next(p); break;
    }
    if (!name || !name[0])
        return;
    LOGI("id: FORCED  '%s'\n", name);
    rendered_audio_t r = message_render(p->cfg, p->vocab, name, level);
    queue_reply(p, r.samples, r.n, id_kind(p, name), false, now);
}

/* The next message of a list, on command. It takes its turn in the rotation; the tail
 * count and interval are not changed. command.c only accepts a list that is set. */
const char *port_next_message(port_t *p, char list)
{
    const config_events_t *ev = p->ev;
    const char *name = list == '0'
        ? ev->tail_messages[rotate(&p->tail_rot, ev->n_tail_messages)]
        : ev->kerchunk_messages[rotate(&p->kerchunk_rot, ev->n_kerchunk_messages)];
    LOGI("%s: FORCED  '%s'\n", list == '0' ? "tail" : "kerchunk", name);
    return name;
}

/* ── repeater down / up ────────────────────────────────────────────────── */

/* Stop everything in progress: down supersedes any transmission, tail or time-out. */
static void quiesce(port_t *p, uint64_t now)
{
    p->hang_deadline = p->ct_delay_deadline = 0;
    p->local_timeout_deadline = p->link_timeout_deadline = 0;
    p->local_timed_out = p->link_timed_out = false;
    p->local_tot_used_s = 0.0;
    p->id_deadline = 0;
    p->mix_len = p->mix_pos = 0;
    p->echo_armed = false;
    reply_discard(p);
    ctrl_buf_clear(p);
    port_transition(p, PORT_IDLE, now);
}

void port_set_repeater_down(port_t *p, bool down, int16_t *reply, size_t n, uint64_t now)
{
    if (down) {
        bool was_down = p->down;
        p->down = true;
        quiesce(p, now);
        LOGW("port: repeater DOWN%s\n", was_down ? " (already down)" : "");

        /* The reply is a transmission, so the station identifies on its way down,
         * and then nothing more is owed. */
        if ((reply && n) || p->id_owed) {
            if (reply && n)
                ctrl_buf_queue(p, reply, n);
            const char *id = mandatory_id_next(p);
            LOGI("id: mandatory  '%s'  (repeater going down)\n", id);
            queue_id(p, id, now);
        }
        free(reply);
        update_ptt(p);
        return;
    }

    if (!p->down) {
        LOGI("port: repeater UP (already up)\n");
        port_queue_reply(p, reply, n, now);
        return;
    }
    p->down = false;
    LOGW("port: repeater UP\n");
    quiesce(p, now);

    /* A station still keyed (a command ended with D) is repeated at once, and the
     * reply waits for its tail like any other. */
    if (cos_active(p)) {
        if (p->mmdvm_active)
            start_local_timer(p, now);
        if (p->link_active)
            start_link_timer(p, now);
        cos_active_edge(p, p->mmdvm_active ? SRC_LOCAL : SRC_LINK, now);
    }
    port_queue_reply(p, reply, n, now);
    update_ptt(p);
}

void port_restore_repeater_down(port_t *p)
{
    p->down = true;
    LOGW("port: repeater is DOWN, as it was before the restart\n");
}

bool port_repeater_down(const port_t *p)
{
    return p->down;
}

void port_set_link_mode(port_t *p, int mode)
{
    p->link_mode = mode;
}

void port_set_link_source(port_t *p, const char *name)
{
    snprintf(p->link_source, sizeof(p->link_source), "%s", name);
}

const char *port_link_source(const port_t *p)
{
    return p->link_source;
}

/* ── timer aggregation ─────────────────────────────────────────────────── */

uint64_t port_next_deadline_ms(const port_t *p)
{
    uint64_t candidates[] = {
        p->ct_delay_deadline, p->hang_deadline, p->local_timeout_deadline, p->link_timeout_deadline,
        p->id_deadline,
    };
    uint64_t min = 0;
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        if (candidates[i] != 0 && (min == 0 || candidates[i] < min))
            min = candidates[i];
    }
    return min;
}

/* PTT is brought up to date after each, so the ID timer sees whether the hang just
 * ended. */
void port_check_timers(port_t *p, uint64_t now)
{
    if (p->ct_delay_deadline && now >= p->ct_delay_deadline)
        on_ct_delay(p, now);
    if (p->hang_deadline && now >= p->hang_deadline)
        on_hang(p, now);
    if (p->local_timeout_deadline && now >= p->local_timeout_deadline)
        on_timeout(p, SRC_LOCAL, now);
    if (p->link_timeout_deadline && now >= p->link_timeout_deadline)
        on_timeout(p, SRC_LINK, now);
    update_ptt(p);
    if (p->id_deadline && now >= p->id_deadline)
        on_id(p, now);
    update_ptt(p);
}

/* ── public accessors ─────────────────────────────────────────────────── */

bool port_ptt(const port_t *p) { return p->ptt; }

bool port_mmdvm_gate_open(const port_t *p)
{
    return local_active(p);
}

bool port_link_gate_open(const port_t *p)
{
    return link_active(p) && !local_active(p);
}

bool port_local_timed_out(const port_t *p)
{
    return p->local_timed_out;
}

bool port_rx_local(const port_t *p) { return p->mmdvm_active; }
bool port_rx_link(const port_t *p)  { return p->link_active; }

bool port_id_pending(const port_t *p, uint64_t *due)
{
    *due = p->id_deadline;
    return p->id_owed;
}

void port_ctrl_pull(port_t *p, int16_t out[160], uint64_t now)
{
    ctrl_buf_pull_frame(p, out, now);
    update_ptt(p);
}

static void mix_into(int16_t *payload, const int16_t *src, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int32_t s = (int32_t)payload[i] + (int32_t)src[i];
        if (s > 32767)  s = 32767;
        if (s < -32768) s = -32768;
        payload[i] = (int16_t)s;
    }
}

/* The source near its time-out, if one is: repeated, its timer running, and no more than
 * timers.timeout_warning left. NULL if none. */
static const char *warning_source(const port_t *p, uint64_t now)
{
    uint64_t w = (uint64_t)(p->cfg->timers.timeout_warning * 1000.0);
    if (!w || !p->ev->timeout_warning_message[0])
        return NULL;
    if (local_active(p) && p->local_timeout_deadline && now + w >= p->local_timeout_deadline)
        return "local";
    if (link_active(p) && p->link_timeout_deadline && now + w >= p->link_timeout_deadline)
        return "link";
    return NULL;
}

static void warning_stop(port_t *p)
{
    free(p->warn_buf);
    p->warn_buf = NULL;
    p->warn_len = p->warn_pos = 0;
    p->warning = false;
}

static void warning_apply(port_t *p, int16_t *payload, uint64_t now)
{
    const char *src = warning_source(p, now);
    if (!src) {
        if (p->warning)
            warning_stop(p);
        return;
    }
    if (!p->warning) {
        p->warning = true;
        LOGI("timeout: WARNING  source=%s\n", src);
        rendered_audio_t r = message_render(p->cfg, p->vocab, p->ev->timeout_warning_message, -1.0);
        p->warn_buf = r.samples;
        p->warn_len = r.samples ? r.n : 0;
        p->warn_pos = 0;
    }
    for (size_t done = 0; done < 160 && p->warn_len; ) {
        size_t n = p->warn_len - p->warn_pos;
        if (n > 160 - done)
            n = 160 - done;
        mix_into(payload + done, p->warn_buf + p->warn_pos, n);
        done += n;
        p->warn_pos += n;
        if (p->warn_pos >= p->warn_len)
            p->warn_pos = 0;
    }
}

void port_mix_apply(port_t *p, int16_t *payload, uint64_t now)
{
    if (p->mix_pos >= p->mix_len) {
        warning_apply(p, payload, now);
        return;
    }
    size_t n = p->mix_len - p->mix_pos;
    if (n > 160)
        n = 160;
    mix_into(payload, p->mix_buf + p->mix_pos, n);
    p->mix_pos += n;
    if (p->mix_pos >= p->mix_len) {
        p->mix_len = 0;
        p->mix_pos = 0;
        impolite_id_after_mix(p, now);
        update_ptt(p);
    }
}

/* ── lifecycle ─────────────────────────────────────────────────────────── */

int port_create(port_t **out, const config_t *cfg, vocab_cache_t *vocab)
{
    port_t *p = calloc(1, sizeof(*p));
    if (!p)
        return -1;
    p->cfg   = cfg;
    p->ev    = &cfg->events;
    p->vocab = vocab;
    p->state = PORT_IDLE;
    p->last_source = SRC_LOCAL;
    p->link_mode = LINK_MODE_TX;
    *out = p;
    return 0;
}

void port_set_activity_callback(port_t *p, void (*cb)(void *arg, bool link, double seconds),
                                void *arg)
{
    p->activity_cb  = cb;
    p->activity_arg = arg;
}

void port_set_ptt_callback(port_t *p, void (*cb)(void *arg, bool active, const char *reason), void *arg)
{
    p->set_ptt_cb  = cb;
    p->set_ptt_arg = arg;
}

void port_destroy(port_t *p)
{
    if (!p)
        return;
    free(p->ctrl.buf.data);
    free(p->warn_buf);
    free(p->mix_buf);
    free(p->reply);
    free(p);
}
