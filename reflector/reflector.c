/*
 * usrp-reflector -- USRP conference bridge for usrp-rc repeaters
 *
 * One UDP port carries everything. A repeater in a group registers: it sends a PING
 * with its name and the group's passphrase, the reflector sends its audio to the
 * address the PING came from, and further PINGs keep the binding and the repeater's
 * NAT mapping open. A static repeater (ASL, other USRP devices) has a fixed address
 * in [repeaters], and must send from exactly that address.
 *
 * Half-duplex floor: the first repeater to key holds it until it unkeys or goes
 * quiet for floor_timeout_ms; everyone else's traffic is dropped meanwhile.
 *
 * Each repeater is pcm or opus (always sent that codec, converted if need be) or
 * multi (sent whatever the talker sends). Audio is converted at most once per
 * transmission, the result shared by every repeater that needs it.
 *
 * Usage: usrp-reflector [-c config] [-v] [--check]
 */

#include "../src/ini.h"
#include "../src/log.h"
#include "../src/net.h"
#include "../src/opus_codec.h"
#include "../src/usrp_protocol.h"
#include "../src/util.h"

#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#define DEFAULT_CONFIG  SYSCONFDIR "/usrp-rc/usrp-reflector.conf"
#define MAX_REPEATERS   64
#define MAX_GROUPS      16
#define MAX_PKT         (USRP_PKT_LEN + 64)
#define NAME_LEN        (USRP_NAME_MAX + 1)
#define PASS_LEN        (USRP_PASS_MAX + 1)
#define UNKNOWN_LOG_MS  30000
#define LOST_MS         60000   /* a registered repeater silent this long is dropped */

typedef enum { CODEC_PCM, CODEC_OPUS, CODEC_MULTI } codec_t;
static const char *const CODECS[] = { "pcm", "opus", "multi", NULL };
#define TO(c) (1u << (c))

typedef struct {
    char    name[NAME_LEN];
    char    pass[PASS_LEN];
    codec_t codec;
} group_t;

/* A static repeater, or a registered one while it is bound. */
typedef struct {
    bool               used;
    char               name[NAME_LEN];
    codec_t            codec;
    int                group;      /* -1 = static */
    struct sockaddr_in addr;
    uint64_t           last_rx_ms;
} repeater_t;

typedef struct {
    char     bind_address[64];
    uint16_t port;
    unsigned floor_timeout_ms;
    int      opus_bitrate;
    int      opus_frame_ms;
    unsigned status_interval_min;
} refl_cfg_t;

static repeater_t rpt[MAX_REPEATERS];
static int        n_rpt;           /* slots ever used; registered slots are reused */
static group_t    grp[MAX_GROUPS];
static int        n_grp;
static refl_cfg_t cfg;
static int        sock = -1;

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

static const char *addr_str(const struct sockaddr_in *a)
{
    static char buf[2][INET_ADDRSTRLEN + 8];
    static int which;
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &a->sin_addr, ip, sizeof(ip));
    which ^= 1;
    snprintf(buf[which], sizeof(buf[which]), "%s:%u", ip, ntohs(a->sin_port));
    return buf[which];
}

static bool same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

/* ── config ──────────────────────────────────────────────────────────────── */

static const char *const SECTIONS[] = { "reflector", "groups", "repeaters", NULL };
static const char *const KEYS[] = {
    "bind_address", "port", "floor_timeout_ms", "opus_bitrate", "opus_frame_ms", "log_level",
    "status_interval_min", NULL
};

static bool parse_num(const char *s, long lo, long hi, long *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno || end == s || *end || v < lo || v > hi)
        return false;
    *out = v;
    return true;
}

static int codec_index(const char *s)
{
    for (int i = 0; CODECS[i]; i++)
        if (strcmp(CODECS[i], s) == 0)
            return i;
    return -1;
}

static void read_setting(const ini_entry_t *e)
{
    long v;
    if (strcmp(e->key, "bind_address") == 0) {
        snprintf(cfg.bind_address, sizeof(cfg.bind_address), "%s", e->value);
    } else if (strcmp(e->key, "port") == 0) {
        if (parse_num(e->value, 1, 65535, &v))
            cfg.port = (uint16_t)v;
        else
            ini_err("port: '%s' is not a port (1 to 65535)\n", e->value);
    } else if (strcmp(e->key, "floor_timeout_ms") == 0) {
        if (parse_num(e->value, 100, 60000, &v))
            cfg.floor_timeout_ms = (unsigned)v;
        else
            ini_err("floor_timeout_ms: '%s' is out of range (100 to 60000)\n", e->value);
    } else if (strcmp(e->key, "opus_bitrate") == 0) {
        if (parse_num(e->value, 4000, 64000, &v))
            cfg.opus_bitrate = (int)v;
        else
            ini_err("opus_bitrate: '%s' is out of range (4000 to 64000)\n", e->value);
    } else if (strcmp(e->key, "opus_frame_ms") == 0) {
        if (parse_num(e->value, 20, 60, &v) && v % 20 == 0)
            cfg.opus_frame_ms = (int)v;
        else
            ini_err("opus_frame_ms: '%s' must be 20, 40 or 60\n", e->value);
    } else if (strcmp(e->key, "status_interval_min") == 0) {
        if (parse_num(e->value, 0, 1440, &v))
            cfg.status_interval_min = (unsigned)v;
        else
            ini_err("status_interval_min: '%s' is out of range (0 to 1440)\n", e->value);
    } else if (strcmp(e->key, "log_level") == 0) {
        if (!log_set_level(e->value))
            ini_err("log_level: '%s' is not error, warn, info or debug\n", e->value);
    } else {
        const char *hint = ini_closest(e->key, KEYS);
        if (hint)
            ini_err("%s: unknown setting (did you mean %s?)\n", e->key, hint);
        else
            ini_err("%s: unknown setting\n", e->key);
    }
}

/* name = passphrase [pcm|opus|multi] */
static void read_group(const ini_entry_t *e)
{
    char pass[128], codec[16] = "multi", extra[2];
    int nf = sscanf(e->value, "%127s %15s %1s", pass, codec, extra);
    int ci = codec_index(codec);
    if (n_grp >= MAX_GROUPS)
        ini_err("more than %d groups\n", MAX_GROUPS);
    else if (!usrp_valid_name(e->key))
        ini_err("%s: a group name is letters, digits, '-', '_' or '/', up to %u\n", e->key, USRP_NAME_MAX);
    else if (nf < 1 || nf > 2)
        ini_err("%s: expected 'passphrase [pcm|opus|multi]', got '%s'\n", e->key, e->value);
    else if (strlen(pass) > USRP_PASS_MAX)
        ini_err("%s: the passphrase is longer than %u characters\n", e->key, USRP_PASS_MAX);
    else if (ci < 0)
        ini_err("%s: codec '%s' is not pcm, opus or multi\n", e->key, codec);
    else {
        for (int i = 0; i < n_grp; i++)
            if (strcmp(grp[i].pass, pass) == 0) {
                ini_err("%s: same passphrase as group %s\n", e->key, grp[i].name);
                return;
            }
        group_t *g = &grp[n_grp++];
        strcpy(g->name, e->key);
        strcpy(g->pass, pass);
        g->codec = (codec_t)ci;
    }
}

static bool resolve(const char *host, const char *port, struct sockaddr_in *out)
{
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_DGRAM };
    struct addrinfo *res;
    if (getaddrinfo(host, port, &hints, &res) != 0)
        return false;
    memcpy(out, res->ai_addr, sizeof(*out));
    freeaddrinfo(res);
    return true;
}

/* name = address:port [pcm|opus|multi] */
static void read_repeater(const ini_entry_t *e)
{
    char host[256], codec[16] = "pcm", extra[2], *colon;
    int nf = sscanf(e->value, "%255s %15s %1s", host, codec, extra);
    long port;
    if (nf >= 1 && strspn(host, "0123456789") == strlen(host)) {
        ini_err("%s: old format: the reflector's port is now [reflector] port; "
                "write '%s = address:port [codec]'\n", e->key, e->key);
        return;
    }
    if (n_rpt >= MAX_REPEATERS) {
        ini_err("more than %d repeaters\n", MAX_REPEATERS);
        return;
    }
    if (!usrp_valid_name(e->key)) {
        ini_err("%s: a name is letters, digits, '-', '_' or '/', up to %u\n", e->key, USRP_NAME_MAX);
        return;
    }
    if (nf < 1 || nf > 2 || !(colon = strrchr(host, ':'))) {
        ini_err("%s: expected 'address:port [pcm|opus|multi]', got '%s'\n", e->key, e->value);
        return;
    }
    *colon = '\0';
    int ci = codec_index(codec);
    repeater_t *r = &rpt[n_rpt];
    if (!parse_num(colon + 1, 1, 65535, &port))
        ini_err("%s: '%s' is not a port (1 to 65535)\n", e->key, colon + 1);
    else if (ci < 0)
        ini_err("%s: codec '%s' is not pcm, opus or multi\n", e->key, codec);
    else if (!resolve(host, colon + 1, &r->addr))
        ini_err("%s: cannot resolve '%s'\n", e->key, host);
    else {
        for (int i = 0; i < n_rpt; i++)
            if (same_addr(&rpt[i].addr, &r->addr)) {
                ini_err("%s: same address as %s\n", e->key, rpt[i].name);
                return;
            }
        r->used = true;
        strcpy(r->name, e->key);
        r->codec = (codec_t)ci;
        r->group = -1;
        n_rpt++;
    }
}

static int load_config(const char *path)
{
    memset(&cfg, 0, sizeof(cfg));
    strcpy(cfg.bind_address, "0.0.0.0");
    cfg.port = 34001;   /* usrp-rc's default link.remote_port */
    cfg.floor_timeout_ms = 1000;
    cfg.opus_bitrate = 8000;
    cfg.opus_frame_ms = 60;
    cfg.status_interval_min = 60;

    ini_t ini = {0};
    if (ini_read(path, SECTIONS, &ini) != 0) {
        LOGE("usrp-reflector: cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }
    for (int i = 0; i < ini.n; i++) {
        const ini_entry_t *e = &ini.v[i];
        ini_line = e->line;
        if (strcmp(e->section, "reflector") == 0)
            read_setting(e);
        else if (strcmp(e->section, "groups") == 0)
            read_group(e);
        else if (strcmp(e->section, "repeaters") == 0)
            read_repeater(e);
        else
            ini_err("%s: not in a section\n", e->key);
    }
    ini_line = 0;
    for (int i = 0; i < n_rpt; i++)
        for (int j = 0; j < n_grp; j++)
            if (strcmp(rpt[i].name, grp[j].name) == 0)
                ini_err("%s: is both a group and a repeater\n", rpt[i].name);
    if (!ini_errors && n_grp == 0 && n_rpt < 2)
        ini_err("nothing to link: set [groups], or at least two [repeaters]\n");
    ini_free(&ini);
    return ini_errors ? -1 : 0;
}

/* ── sending ─────────────────────────────────────────────────────────────── */

static void send_to(int i, const uint8_t *buf, size_t n)
{
    if (sendto(sock, buf, n, 0, (const struct sockaddr *)&rpt[i].addr, sizeof(rpt[i].addr)) < 0)
        LOGD("%s: send failed: %s\n", rpt[i].name, strerror(errno));
}

/* to: a set of TO(codec) bits */
static void send_codec(int from, unsigned to, const uint8_t *buf, size_t n)
{
    for (int i = 0; i < n_rpt; i++)
        if (rpt[i].used && i != from && (to & TO(rpt[i].codec)))
            send_to(i, buf, n);
}

/* Names the talker to every registered repeater, with its key and its unkey. A
 * static repeater may not expect TEXT, so it gets none. */
static void send_source(int from)
{
    uint8_t buf[USRP_SOURCE_MAX];
    size_t n = usrp_build_source(buf, rpt[from].name);
    for (int i = 0; i < n_rpt; i++)
        if (rpt[i].used && i != from && rpt[i].group >= 0)
            send_to(i, buf, n);
}

static bool has_target(int from, codec_t codec)
{
    for (int i = 0; i < n_rpt; i++)
        if (rpt[i].used && i != from && rpt[i].codec == codec)
            return true;
    return false;
}

/* ── codec conversion ────────────────────────────────────────────────────── */

/* One stream at a time (half-duplex), so one encoder and one decoder. Sequence
 * numbers count 20 ms frames, as usrp-rc does for Opus. */

#define FRAME       USRP_AUDIO_FRAMES
/* The codec works in usrp-rc's frames, the packets carry USRP frames: the same size. */
_Static_assert(USRP_AUDIO_FRAMES == AUDIO_FRAME, "a USRP voice packet is one audio frame");
#define MAX_GAP     6                    /* frames of loss filled in; more resyncs */

static opus_codec_t *g_opus;
static int16_t  enc_pcm[OPUS_MAX_DECODE_SAMPLES];
static int      enc_n;                   /* samples accumulated */
static uint32_t enc_seq;                 /* seq of the first accumulated frame */
static uint32_t pcm_next;                /* next PCM seq expected */
static bool     pcm_synced;
static uint32_t opus_next;               /* next Opus seq expected */
static bool     opus_synced;
static bool     stream_opus;             /* the talker has sent Opus audio */

static void codec_reset(void)
{
    opus_codec_reset(g_opus);
    enc_n = 0;
    pcm_synced = opus_synced = stream_opus = false;
}

static void enc_send(int from)
{
    uint8_t opus[USRP_OPUS_MAX_BYTES];
    int len = opus_codec_encode(g_opus, enc_pcm, opus);
    enc_n = 0;
    if (len <= 0)
        return;
    uint8_t buf[USRP_HEADER_LEN + USRP_OPUS_MAX_BYTES];
    size_t n = usrp_build_opus_voice(buf, enc_seq, 1, opus, (size_t)len);
    send_codec(from, TO(CODEC_OPUS), buf, n);
}

static void enc_add(int from, const int16_t *frame, uint32_t seq)
{
    if (enc_n == 0)
        enc_seq = seq;
    if (frame)
        memcpy(enc_pcm + enc_n, frame, FRAME * sizeof(int16_t));
    else
        memset(enc_pcm + enc_n, 0, FRAME * sizeof(int16_t));
    enc_n += FRAME;
    if (enc_n >= opus_codec_frame_samples(g_opus))
        enc_send(from);
}

/* Pads out and sends a partial frame. */
static void enc_flush(int from)
{
    if (enc_n == 0)
        return;
    int fs = opus_codec_frame_samples(g_opus);
    memset(enc_pcm + enc_n, 0, (size_t)(fs - enc_n) * sizeof(int16_t));
    enc_send(from);
}

/* PCM in, Opus out. Lost frames are filled with silence so timing holds. */
static void enc_push(int from, const int16_t *frame, uint32_t seq)
{
    if (pcm_synced) {
        int32_t gap = (int32_t)(seq - pcm_next);
        if (gap < 0) {
            LOGD("%s: late PCM frame %u, not encoded\n", rpt[from].name, seq);
            return;
        }
        if (gap > MAX_GAP) {
            enc_flush(from);
        } else {
            for (int32_t k = 0; k < gap; k++)
                enc_add(from, NULL, pcm_next + (uint32_t)k);
        }
    }
    enc_add(from, frame, seq);
    pcm_next = seq + 1;
    pcm_synced = true;
}

static void send_pcm_frames(int from, const int16_t *pcm, int samples, uint32_t seq)
{
    uint8_t buf[USRP_PKT_LEN];
    for (int k = 0; k < samples / (int)FRAME; k++) {
        usrp_build_voice(buf, seq + (uint32_t)k, 1, pcm + k * FRAME);
        send_codec(from, TO(CODEC_PCM), buf, sizeof(buf));
    }
}

/* Opus in, PCM out. A lost packet is covered by Opus loss concealment. */
static void dec_push(int from, const usrp_packet_t *p)
{
    int16_t pcm[OPUS_MAX_DECODE_SAMPLES];
    if (opus_synced) {
        int32_t gap = (int32_t)(p->seq - opus_next);
        if (gap < 0) {
            LOGD("%s: late Opus packet %u, not decoded\n", rpt[from].name, p->seq);
            return;
        }
        int fs = opus_codec_frame_samples(g_opus);
        for (int32_t done = 0; gap > 0 && gap <= MAX_GAP && done < gap; ) {
            int want = (int)(gap - done) * (int)FRAME;
            if (want > fs)
                want = fs;
            int n = opus_codec_conceal(g_opus, pcm, want);
            if (n <= 0)
                break;
            send_pcm_frames(from, pcm, n, opus_next + (uint32_t)done);
            done += n / (int)FRAME;
        }
    }
    int n = opus_codec_decode(g_opus, p->opus, (int)p->opus_len, pcm);
    if (n <= 0) {
        LOGD("%s: Opus packet %u did not decode\n", rpt[from].name, p->seq);
        return;
    }
    send_pcm_frames(from, pcm, n, p->seq);
    opus_next = p->seq + (uint32_t)(n / (int)FRAME);
    opus_synced = true;
}

/* Each target gets the unkey of its own codec: a PCM silence frame or a bare
 * Opus header; multi gets the talker's. */
static void send_unkey(int from, uint32_t seq)
{
    static const uint8_t none[1];
    uint8_t pcm[USRP_PKT_LEN], opus[USRP_HEADER_LEN];
    usrp_build_key(pcm, seq, 0);
    usrp_build_opus_voice(opus, seq, 0, none, 0);
    unsigned to_opus = TO(CODEC_OPUS) | (stream_opus ? TO(CODEC_MULTI) : 0);
    send_source(from);
    send_codec(from, ~to_opus, pcm, sizeof(pcm));
    send_codec(from, to_opus, opus, sizeof(opus));
}

/* Sends the holder's packet on: as is to repeaters taking that codec, converted
 * once for the rest. A stream is Opus from its first Opus packet; PCM still
 * waiting to be encoded is dropped then (older senders key with a PCM frame). */
static void relay(int from, const usrp_packet_t *p, const uint8_t *buf, size_t n)
{
    if (!p->keyup) {
        if (!stream_opus)
            enc_flush(from);
        send_unkey(from, p->seq);
    } else if (p->type == USRP_TYPE_OPUS && p->opus_len > 0) {
        if (!stream_opus) {
            stream_opus = true;
            enc_n = 0;
        }
        send_codec(from, TO(CODEC_OPUS) | TO(CODEC_MULTI), buf, n);
        if (has_target(from, CODEC_PCM))
            dec_push(from, p);
    } else if (p->has_audio && !stream_opus) {
        send_codec(from, TO(CODEC_PCM) | TO(CODEC_MULTI), buf, n);
        if (has_target(from, CODEC_OPUS))
            enc_push(from, p->audio, p->seq);
    } else if (!p->has_audio && p->type == USRP_TYPE_VOICE) {
        send_codec(from, ~0u, buf, n);   /* a bare key header, as it came */
    }
}

/* ── floor ───────────────────────────────────────────────────────────────── */

static int      holder = -1;
static uint64_t floor_start_ms;
static unsigned floor_pkts;
static uint32_t holder_seq;

static void floor_release(const char *why)
{
    LOGI("UNKEY %s %s (%s, %.1f s, %u packets)\n", rpt[holder].name,
         stream_opus ? "opus" : "pcm", why,
         (double)(monotonic_ms() - floor_start_ms) / 1000.0, floor_pkts);
    holder = -1;
}

/* The holder's stream ends for everyone else, as an unkey would end it. */
static void floor_end(const char *why)
{
    if (!stream_opus)
        enc_flush(holder);
    send_unkey(holder, holder_seq + 1);
    floor_release(why);
}

static void check_floor_timeout(uint64_t now)
{
    if (holder >= 0 && now - rpt[holder].last_rx_ms >= cfg.floor_timeout_ms)
        floor_end("timeout");
}

/* ── registration ────────────────────────────────────────────────────────── */

static void unbind(int i, const char *why)
{
    if (i == holder)
        floor_end(why);
    LOGI("%s %s (%s)\n", why, rpt[i].name, grp[rpt[i].group].name);
    rpt[i].used = false;
}

static void reply(const struct sockaddr_in *to, const char *word)
{
    uint8_t buf[USRP_PING_MAX];
    size_t n = usrp_build_ping(buf, word, NULL);
    if (sendto(sock, buf, n, 0, (const struct sockaddr *)to, sizeof(*to)) < 0)
        LOGD("reply to %s: %s\n", addr_str(to), strerror(errno));
}

static void reject(const struct sockaddr_in *src, const char *name, const char *why)
{
    static struct sockaddr_in last;
    static uint64_t last_ms;
    uint64_t now = monotonic_ms();
    if (!same_addr(&last, src) || now - last_ms > UNKNOWN_LOG_MS) {
        LOGI("REJECTED '%s' from %s: %s\n", name, addr_str(src), why);
        last = *src;
        last_ms = now;
    }
    reply(src, "REJECTED");
}

static int find_addr(const struct sockaddr_in *src)
{
    for (int i = 0; i < n_rpt; i++)
        if (rpt[i].used && same_addr(&rpt[i].addr, src))
            return i;
    return -1;
}

/* A registration PING: it binds the name to the address it came from. A PING with
 * no name is a keepalive, from a static repeater or anyone else. */
static void handle_ping(const char *const *s, int ns, const struct sockaddr_in *src, uint64_t now)
{
    int at = find_addr(src);
    if (ns < 2) {
        if (at >= 0)
            rpt[at].last_rx_ms = now;
        return;
    }
    const char *name = s[0], *pass = s[1];
    int g = 0;
    while (g < n_grp && strcmp(grp[g].pass, pass) != 0)
        g++;
    if (g == n_grp) {
        reject(src, name, "unknown passphrase");
        return;
    }
    if (!usrp_valid_name(name)) {
        reject(src, name, "not a valid name");
        return;
    }
    int i = 0, free_slot = -1;
    for (; i < n_rpt && !(rpt[i].used && strcmp(rpt[i].name, name) == 0); i++)
        if (!rpt[i].used && free_slot < 0)
            free_slot = i;
    if (i < n_rpt && rpt[i].group < 0) {
        reject(src, name, "a static repeater has that name");
        return;
    }
    if (at >= 0 && at != i) {
        if (rpt[at].group < 0) {
            reject(src, name, "a static repeater has that address");
            return;
        }
        unbind(at, "REPLACED");   /* the repeater at this address changed its name */
        if (free_slot < 0 || at < free_slot)
            free_slot = at;
    }

    if (i == n_rpt) {
        if (free_slot < 0 && n_rpt == MAX_REPEATERS) {
            reject(src, name, "the reflector is full");
            return;
        }
        i = free_slot >= 0 ? free_slot : n_rpt++;
        rpt[i] = (repeater_t){ .used = true, .group = g, .addr = *src };
        strcpy(rpt[i].name, name);
        LOGI("REGISTERED %s (%s) %s\n", name, grp[g].name, addr_str(src));
    } else if (!same_addr(&rpt[i].addr, src)) {
        LOGI("MOVED %s (%s) %s -> %s\n", name, grp[g].name, addr_str(&rpt[i].addr), addr_str(src));
        rpt[i].addr = *src;
    }
    rpt[i].group = g;
    rpt[i].codec = grp[g].codec;
    rpt[i].last_rx_ms = now;
    reply(src, "REGISTERED");
}

static void check_lost(uint64_t now)
{
    for (int i = 0; i < n_rpt; i++)
        if (rpt[i].used && rpt[i].group >= 0 && now - rpt[i].last_rx_ms >= LOST_MS)
            unbind(i, "LOST");
}

/* One line: who is connected, by group, then the static repeaters. A static
 * repeater with no packet for LOST_MS is listed as quiet and not counted. */
static void log_status(uint64_t now)
{
    char line[2048];
    size_t len = 0;
    int n = 0;
    for (int k = 0; k <= n_grp; k++) {
        int g = k < n_grp ? k : -1;
        bool any = false;
        for (int i = 0; i < n_rpt; i++) {
            if (!rpt[i].used || rpt[i].group != g)
                continue;
            bool quiet = g < 0 && now - rpt[i].last_rx_ms >= LOST_MS;
            n += !quiet;
            len += snprintf(line + len, sizeof(line) - len, "%s%s%s",
                            len ? (any && g >= 0 ? " " : ", ") : ": ", rpt[i].name,
                            g < 0 ? (quiet ? " (static, quiet)" : " (static)") : "");
            any = true;
            if (len >= sizeof(line))
                len = sizeof(line) - 1;
        }
        if (any && g >= 0)
            len += snprintf(line + len, sizeof(line) - len, " (%s)", grp[g].name);
        if (len >= sizeof(line))
            len = sizeof(line) - 1;
    }
    line[len] = '\0';
    LOGI("CONNECTED %d%s\n", n, line);
}

/* ── packets ─────────────────────────────────────────────────────────────── */

static void handle_packet(const uint8_t *buf, size_t n, const struct sockaddr_in *src)
{
    static struct sockaddr_in last_unknown;
    static uint64_t last_unknown_ms;
    uint64_t now = monotonic_ms();

    const char *s[2];
    int ns = usrp_ping_strings(buf, n, s, 2);
    if (ns >= 0) {
        handle_ping(s, ns, src, now);
        return;
    }
    int i = find_addr(src);
    if (i < 0) {
        if (!same_addr(&last_unknown, src) || now - last_unknown_ms > UNKNOWN_LOG_MS) {
            LOGI("ignoring packets from %s: not registered or configured\n", addr_str(src));
            last_unknown = *src;
            last_unknown_ms = now;
        }
        return;
    }
    repeater_t *r = &rpt[i];
    r->last_rx_ms = now;

    /* TEXT, DTMF and the rest carry no audio or key state: never relayed. */
    usrp_packet_t pkt;
    if (usrp_parse(buf, n, &pkt) != 0) {
        LOGD("%s: %zu-byte packet that isn't audio, dropped\n", r->name, n);
        return;
    }
    bool keyed = pkt.keyup != 0;

    if (holder < 0 && keyed) {
        holder = i;
        floor_start_ms = now;
        floor_pkts = 0;
        codec_reset();
        LOGI("KEY %s %s\n", r->name, pkt.type == USRP_TYPE_OPUS ? "opus" : "pcm");
        send_source(i);
    }
    if (holder != i) {
        if (keyed && holder >= 0)
            LOGD("%s: keyed while %s holds the floor, dropped\n", r->name, rpt[holder].name);
        return;
    }

    floor_pkts++;
    holder_seq = pkt.seq;
    relay(i, &pkt, buf, n);
    if (!keyed)
        floor_release("unkey");
}

/* ── main ────────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    const char *path = DEFAULT_CONFIG;
    bool verbose = false, check_only = false;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
            path = argv[++i];
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "--check") == 0) {
            check_only = true;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [-c config] [-v] [--check]\n  default config: %s\n", argv[0], DEFAULT_CONFIG);
            return 0;
        } else {
            LOGE("Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    if (load_config(path) != 0)
        return 1;
    if (check_only) {
        printf("usrp-reflector: %s OK (%d groups, %d static repeaters)\n", path, n_grp, n_rpt);
        return 0;
    }
    if (verbose)
        log_set_level("debug");
    sock = make_udp_socket(cfg.bind_address, cfg.port, NULL, 0);
    if (sock < 0)
        return 1;
    if (opus_codec_create(&g_opus, cfg.opus_bitrate, cfg.opus_frame_ms) != 0) {
        LOGE("usrp-reflector: cannot create Opus codec\n");
        return 1;
    }

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    LOGI("usrp-reflector: %s:%u, %d groups, %d static repeaters, floor timeout %u ms, "
         "opus %d ms %d bps, status every %u min\n", cfg.bind_address, cfg.port, n_grp, n_rpt,
         cfg.floor_timeout_ms, cfg.opus_frame_ms, cfg.opus_bitrate, cfg.status_interval_min);
    for (int g = 0; g < n_grp; g++)
        LOGI("  group  %-16s %s\n", grp[g].name, CODECS[grp[g].codec]);
    for (int i = 0; i < n_rpt; i++)
        LOGI("  static %-16s %-21s %s\n", rpt[i].name, addr_str(&rpt[i].addr), CODECS[rpt[i].codec]);

    uint64_t status_ms = (uint64_t)cfg.status_interval_min * 60000;
    uint64_t status_due = monotonic_ms() + status_ms;
    struct pollfd pfd = { .fd = sock, .events = POLLIN };
    while (!g_stop) {
        int rc = poll(&pfd, 1, 100);
        if (rc < 0 && errno != EINTR) {
            perror("poll");
            break;
        }
        while (rc > 0 && (pfd.revents & POLLIN)) {
            uint8_t buf[MAX_PKT];
            struct sockaddr_in src;
            socklen_t len = sizeof(src);
            ssize_t n = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)&src, &len);
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                    LOGD("recv: %s\n", strerror(errno));
                break;
            }
            handle_packet(buf, (size_t)n, &src);
        }
        uint64_t now = monotonic_ms();
        check_floor_timeout(now);
        check_lost(now);
        if (status_ms && now >= status_due) {
            log_status(now);
            status_due += status_ms;
        }
    }

    opus_codec_destroy(g_opus);
    close(sock);
    LOGI("usrp-reflector: stopped\n");
    return 0;
}
