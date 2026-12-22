/* The link module (link.c) on localhost sockets: keying and sending, PCM and Opus;
 * receiving, the source name, the watchdog and the jitter buffer; registration. */
#include "test.h"
#include "../src/link.h"
#include "../src/usrp_protocol.h"
#include "../src/util.h"
#include "../src/log.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#define PEER_PORT 39981   /* the test's socket: the reflector */
#define LINK_PORT 39982   /* the link's own */

static struct {
    int  starts, ends;
    char why[96];
    char source[USRP_NAME_MAX + 1];
    int  traffic;
    bool listening, wanted;
} ev;

static void rx_start(void *arg, uint64_t now) { (void)arg; (void)now; ev.starts++; }
static void rx_end(void *arg, uint64_t now, const char *why)
{
    (void)arg; (void)now;
    ev.ends++;
    snprintf(ev.why, sizeof(ev.why), "%s", why ? why : "");
}
static void rx_source(void *arg, const char *name) { (void)arg; snprintf(ev.source, sizeof(ev.source), "%s", name); }
static void traffic(void *arg) { (void)arg; ev.traffic++; }
static bool listening(void *arg) { (void)arg; return ev.listening; }
static bool wanted(void *arg) { (void)arg; return ev.wanted; }

static int peer;   /* the test's socket */

static void to_link(const uint8_t *buf, size_t n)
{
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(LINK_PORT)};
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    sendto(peer, buf, n, 0, (struct sockaddr *)&a, sizeof(a));
}

/* What the link sent the peer, in order: up to max packets. */
static int from_link(uint8_t pkts[][USRP_PKT_LEN + 64], size_t *len, int max)
{
    int n = 0;
    usleep(20000);
    for (;;) {
        ssize_t r = recv(peer, pkts[n], sizeof(pkts[n]), MSG_DONTWAIT);
        if (r < 0 || n == max)
            return n;
        len[n++] = (size_t)r;
    }
}

static uint32_t seq_of(const uint8_t *p)   { uint32_t v; memcpy(&v, p + 4, 4); return ntohl(v); }
static uint32_t key_of(const uint8_t *p)   { uint32_t v; memcpy(&v, p + 12, 4); return ntohl(v); }
static uint32_t type_of(const uint8_t *p)  { uint32_t v; memcpy(&v, p + 20, 4); return ntohl(v); }

static int g_epfd;   /* holds the link's socket alone */

/* What has come to the link, handled. */
static void handle(link_t *l)
{
    usleep(20000);
    struct epoll_event e[4];
    int n = epoll_wait(g_epfd, e, 4, 100);
    for (int i = 0; i < n; i++)
        link_handle(l, e[i].data.fd);
}

static char s_log[4096];
static void sink(void *arg, const char *text)
{
    (void)arg;
    strncat(s_log, text, sizeof(s_log) - strlen(s_log) - 1);
}

static int count(const char *needle)
{
    int n = 0;
    for (const char *p = s_log; (p = strstr(p, needle)); p++)
        n++;
    return n;
}

static config_t s_cfg;

static link_t *make(link_codec_t codec, const char *name)
{
    config_defaults(&s_cfg);
    snprintf(s_cfg.link.remote_host, sizeof(s_cfg.link.remote_host), "127.0.0.1");
    snprintf(s_cfg.link.bind_address, sizeof(s_cfg.link.bind_address), "127.0.0.1");
    s_cfg.link.remote_port = PEER_PORT;
    s_cfg.link.local_port = LINK_PORT;
    s_cfg.link.codec = codec;
    s_cfg.link.jitter_prefill_ms = 0;
    snprintf(s_cfg.link.name, sizeof(s_cfg.link.name), "%s", name);
    snprintf(s_cfg.link.passphrase, sizeof(s_cfg.link.passphrase), "%s", name[0] ? "secret" : "");
    memset(&ev, 0, sizeof(ev));
    ev.listening = ev.wanted = true;
    g_epfd = epoll_create1(0);
    link_events_t le = {rx_start, rx_end, rx_source, traffic, listening, wanted, NULL};
    link_t *l;
    if (link_create(&l, &s_cfg, g_epfd, &le) != 0)
        return NULL;
    return l;
}

static void destroy(link_t *l)
{
    link_destroy(l);
    close(g_epfd);
    uint8_t junk[USRP_PKT_LEN + 64];
    while (recv(peer, junk, sizeof(junk), MSG_DONTWAIT) > 0)
        ;
}

static void test_send(void)
{
    printf("\nsending\n");
    static uint8_t p[16][USRP_PKT_LEN + 64];
    size_t len[16];
    int16_t frame[AUDIO_FRAME];
    for (int i = 0; i < AUDIO_FRAME; i++)
        frame[i] = (int16_t)(i * 50);

    link_t *l = make(LINK_CODEC_PCM, "");
    check(l != NULL, "a PCM link is made");
    check(link_key(l, true) && link_keyed(l) && !link_key(l, true), "keying changes it once");
    link_send(l, frame);
    link_send(l, frame);
    check(link_key(l, false) && !link_keyed(l), "unkeying changes it");
    int n = from_link(p, len, 16);
    check(n == 4 && len[0] == USRP_PKT_LEN && key_of(p[0]) == 1 && seq_of(p[0]) == 0,
          "PCM: a key packet, numbered 0");
    check(n == 4 && type_of(p[1]) == USRP_TYPE_VOICE && seq_of(p[1]) == 1 && seq_of(p[2]) == 2
          && !memcmp(p[1] + USRP_HEADER_LEN, frame, sizeof(frame)), "... the frames as sent, numbered on");
    check(n == 4 && key_of(p[3]) == 0 && seq_of(p[3]) == 3, "... and the unkey");
    check(ev.traffic == 2, "each frame sent is traffic (%d)", ev.traffic);
    destroy(l);

    l = make(LINK_CODEC_OPUS, "");
    link_key(l, true);
    for (int k = 0; k < 4; k++)
        link_send(l, frame);
    link_key(l, false);
    n = from_link(p, len, 16);
    check(n == 4 && type_of(p[0]) == USRP_TYPE_OPUS && key_of(p[0]) == 1 && len[0] > USRP_HEADER_LEN,
          "Opus: the key is 20 ms of encoded silence");
    check(n == 4 && seq_of(p[1]) == 1 && seq_of(p[2]) == 4,
          "... a packet for each 60 ms, the last padded, numbered by the first frame (%u %u)",
          seq_of(p[1]), seq_of(p[2]));
    check(n == 4 && key_of(p[3]) == 0 && len[3] == USRP_HEADER_LEN && seq_of(p[3]) == 7,
          "... and the unkey is a bare header, after the padding's numbers");
    destroy(l);
}

static void test_receive(void)
{
    printf("\nreceiving\n");
    link_t *l = make(LINK_CODEC_PCM, "");
    uint8_t buf[USRP_PKT_LEN];
    int16_t audio[AUDIO_FRAME], out[AUDIO_FRAME];
    for (int i = 0; i < AUDIO_FRAME; i++)
        audio[i] = 1000;

    uint8_t src[USRP_SOURCE_MAX];
    to_link(src, usrp_build_source(src, "lawrence"));
    handle(l);
    check(strcmp(ev.source, "lawrence") == 0 && ev.starts == 0, "the source name, with no key-up");

    usrp_build_voice(buf, 0, 1, audio);
    to_link(buf, USRP_PKT_LEN);
    usrp_build_voice(buf, 1, 1, audio);
    to_link(buf, USRP_PKT_LEN);
    handle(l);
    check(ev.starts == 1 && ev.traffic == 2, "a transmission starts once; each frame is traffic");
    check(link_pull(l, out) && out[0] == 1000 && link_pull(l, out), "its audio plays out");
    check(!link_pull(l, out), "... then silence");
    usrp_build_key(buf, 2, 0);
    to_link(buf, USRP_PKT_LEN);
    handle(l);
    check(ev.ends == 1 && ev.why[0] == '\0', "the unkey ends it, not as a warning");
    const char *codec;
    uint64_t of, si;
    link_rx_report(l, &codec, &of, &si);
    check(strcmp(codec, "pcm") == 0, "... a PCM transmission");

    usrp_build_voice(buf, 3, 1, audio);
    to_link(buf, USRP_PKT_LEN);
    handle(l);
    link_tick(l, monotonic_ms() + 1000);
    check(ev.starts == 2 && ev.ends == 2 && strstr(ev.why, "watchdog"), "no unkey: the watchdog ends it");

    ev.wanted = false;
    to_link(buf, USRP_PKT_LEN);
    handle(l);
    check(ev.starts == 3 && !link_pull(l, out), "audio that isn't wanted is not kept");
    link_rx_end(l, monotonic_ms(), NULL);
    check(ev.ends == 3, "link_rx_end() ends it");
    link_rx_end(l, monotonic_ms(), NULL);
    check(ev.ends == 3, "... once");

    ev.listening = false;
    ev.wanted = true;
    to_link(buf, USRP_PKT_LEN);
    to_link(src, usrp_build_source(src, "eudora"));
    handle(l);
    check(ev.starts == 3 && strcmp(ev.source, "lawrence") == 0, "not listening: nothing is acted on");
    destroy(l);

    l = make(LINK_CODEC_PCM, "");
    s_cfg.link.receive_gain = 0.5;
    usrp_build_voice(buf, 0, 1, audio);
    to_link(buf, USRP_PKT_LEN);
    handle(l);
    check(link_pull(l, out) && out[0] == 500, "link.receive_gain scales what is received");
    destroy(l);
}

static void test_register(void)
{
    printf("\nregistration\n");
    static uint8_t p[8][USRP_PKT_LEN + 64];
    size_t len[8];
    link_t *l = make(LINK_CODEC_PCM, "test-rpt");
    uint64_t t = link_next_deadline(l);
    check(t != 0, "with link.name, a registration PING is due at once");
    link_tick(l, t);
    int n = from_link(p, len, 8);
    const char *s[2];
    check(n == 1 && usrp_ping_strings(p[0], len[0], s, 2) == 2 && strcmp(s[0], "test-rpt") == 0
          && strcmp(s[1], "secret") == 0, "the PING carries the name and the passphrase");
    check(link_next_deadline(l) == t + 15000, "the next is due 15 s on");

    uint8_t reply[USRP_PING_MAX];
    s_log[0] = '\0';
    log_set_level("info");
    log_set_sink(sink, NULL);
    to_link(reply, usrp_build_ping(reply, "REGISTERED", NULL));
    handle(l);
    to_link(reply, usrp_build_ping(reply, "REGISTERED", NULL));
    handle(l);
    check(count("link: REGISTERED as test-rpt") == 1, "REGISTERED is logged once, not at each reply");
    link_key(l, true);
    from_link(p, len, 8);
    link_tick(l, t + 15000);
    check(from_link(p, len, 8) == 0, "no PING while the link is keyed");
    link_key(l, false);
    from_link(p, len, 8);
    link_tick(l, t + 30000);
    link_tick(l, t + 45000);
    check(from_link(p, len, 8) == 2, "PINGs again once it unkeys");
    link_tick(l, t + 60000);
    check(count("NOT RESPONDING") == 1, "45 s with no reply: NOT RESPONDING");
    to_link(reply, usrp_build_ping(reply, "REJECTED", NULL));
    handle(l);
    check(count("link: REJECTED as test-rpt") == 1, "a REJECTED reply is logged");
    log_set_sink(NULL, NULL);
    log_set_level("error");
    destroy(l);

    l = make(LINK_CODEC_PCM, "");
    check(link_next_deadline(l) == 0, "without link.name, no registration");
    destroy(l);
}

int main(void)
{
    log_set_level("error");
    peer = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(PEER_PORT)};
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (bind(peer, (struct sockaddr *)&a, sizeof(a)) != 0) {
        perror("link_test: bind");
        return 1;
    }
    test_send();
    test_receive();
    test_register();
    return test_done("link_test");
}
