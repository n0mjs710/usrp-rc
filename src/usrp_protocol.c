#include "usrp_protocol.h"
#include <string.h>
#include <arpa/inet.h>

/* Safe big-endian word accessors — avoids strict aliasing UB from casting
 * uint8_t* to uint32_t*.  Compilers reduce these to single load/store insns. */
static inline uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return ntohl(v);
}

static inline void wr32(uint8_t *p, uint32_t v)
{
    v = htonl(v);
    memcpy(p, &v, 4);
}

int usrp_parse(const uint8_t *buf, size_t len, usrp_packet_t *out)
{
    if (len < USRP_HEADER_LEN)
        return -1;
    if (memcmp(buf, USRP_MAGIC, 4) != 0)
        return -1;

    out->seq      = rd32(buf + 4);
    out->memory   = rd32(buf + 8);
    out->keyup    = rd32(buf + 12);
    out->talker   = rd32(buf + 16);
    out->type     = (usrp_type_t)rd32(buf + 20);
    out->mpxid    = rd32(buf + 24);
    out->reserved = rd32(buf + 28);

    out->has_audio = false;
    out->opus_len = 0;

    if (out->type == USRP_TYPE_VOICE) {
        if (len >= USRP_PKT_LEN) {
            memcpy(out->audio, buf + USRP_HEADER_LEN, USRP_AUDIO_BYTES);
            out->has_audio = true;
        } else if (len != USRP_HEADER_LEN) {
            return -1;   /* truncated */
        }
    } else if (out->type == USRP_TYPE_OPUS) {
        if (len <= USRP_HEADER_LEN)
            return 0;
        out->opus_len = len - USRP_HEADER_LEN;
        if (out->opus_len > USRP_OPUS_MAX_BYTES)
            out->opus_len = USRP_OPUS_MAX_BYTES;
        memcpy(out->opus, buf + USRP_HEADER_LEN, out->opus_len);
    } else {
        return -1;
    }
    return 0;
}

void usrp_build_voice(uint8_t *buf, uint32_t seq, uint32_t keyup,
                      const int16_t *audio)
{
    memset(buf, 0, USRP_PKT_LEN);
    memcpy(buf, USRP_MAGIC, 4);
    wr32(buf + 4,  seq);
    wr32(buf + 12, keyup);
    wr32(buf + 20, (uint32_t)USRP_TYPE_VOICE);
    memcpy(buf + USRP_HEADER_LEN, audio, USRP_AUDIO_BYTES);
}

void usrp_build_key(uint8_t *buf, uint32_t seq, uint32_t keyup)
{
    memset(buf, 0, USRP_PKT_LEN);
    memcpy(buf, USRP_MAGIC, 4);
    wr32(buf + 4,  seq);
    wr32(buf + 12, keyup);
    wr32(buf + 20, (uint32_t)USRP_TYPE_VOICE);
    /* audio payload remains zero (silence) */
}

size_t usrp_build_opus_voice(uint8_t *buf, uint32_t seq, uint32_t keyup,
                             const uint8_t *opus, size_t opus_len)
{
    size_t pkt_len = USRP_HEADER_LEN + opus_len;
    memset(buf, 0, pkt_len);
    memcpy(buf, USRP_MAGIC, 4);
    wr32(buf + 4,  seq);
    wr32(buf + 12, keyup);
    wr32(buf + 20, (uint32_t)USRP_TYPE_OPUS);
    memcpy(buf + USRP_HEADER_LEN, opus, opus_len);
    return pkt_len;
}

size_t usrp_build_ping(uint8_t *buf, const char *a, const char *b)
{
    memset(buf, 0, USRP_HEADER_LEN);
    memcpy(buf, USRP_MAGIC, 4);
    wr32(buf + 20, (uint32_t)USRP_TYPE_PING);
    size_t n = USRP_HEADER_LEN;
    const char *s[2] = { a, b };
    for (int i = 0; i < 2 && s[i]; i++) {
        size_t len = strnlen(s[i], USRP_PASS_MAX);
        memcpy(buf + n, s[i], len);
        buf[n + len] = '\0';
        n += len + 1;
    }
    return n;
}

int usrp_ping_strings(const uint8_t *buf, size_t len, const char **out, int max)
{
    if (len < USRP_HEADER_LEN || memcmp(buf, USRP_MAGIC, 4) != 0
        || rd32(buf + 20) != (uint32_t)USRP_TYPE_PING)
        return -1;
    int n = 0;
    for (size_t p = USRP_HEADER_LEN; p < len && n < max; ) {
        const uint8_t *end = memchr(buf + p, '\0', len - p);
        if (!end)
            break;
        out[n++] = (const char *)buf + p;
        p = (size_t)(end - buf) + 1;
    }
    return n;
}

#define SOURCE_TAG "SRC "

size_t usrp_build_source(uint8_t *buf, const char *name)
{
    memset(buf, 0, USRP_HEADER_LEN);
    memcpy(buf, USRP_MAGIC, 4);
    wr32(buf + 20, (uint32_t)USRP_TYPE_TEXT);
    size_t len = strnlen(name, USRP_NAME_MAX);
    memcpy(buf + USRP_HEADER_LEN, SOURCE_TAG, 4);
    memcpy(buf + USRP_HEADER_LEN + 4, name, len);
    buf[USRP_HEADER_LEN + 4 + len] = '\0';
    return USRP_HEADER_LEN + 4 + len + 1;
}

bool usrp_source(const uint8_t *buf, size_t len, char *name)
{
    if (len < USRP_HEADER_LEN + 4 || len > USRP_SOURCE_MAX || memcmp(buf, USRP_MAGIC, 4) != 0
        || rd32(buf + 20) != (uint32_t)USRP_TYPE_TEXT
        || memcmp(buf + USRP_HEADER_LEN, SOURCE_TAG, 4) != 0)
        return false;
    size_t n = len - USRP_HEADER_LEN - 4;
    const uint8_t *s = buf + USRP_HEADER_LEN + 4;
    const uint8_t *end = memchr(s, '\0', n);
    if (end)
        n = (size_t)(end - s);
    if (n > USRP_NAME_MAX)
        return false;
    memcpy(name, s, n);
    name[n] = '\0';
    return usrp_valid_name(name);
}

bool usrp_valid_name(const char *s)
{
    size_t n = strlen(s);
    return n > 0 && n <= USRP_NAME_MAX
        && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_/") == n;
}
