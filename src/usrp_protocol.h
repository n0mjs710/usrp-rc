#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define USRP_MAGIC          "USRP"
#define USRP_HEADER_LEN     32u
#define USRP_AUDIO_FRAMES   160u
#define USRP_AUDIO_BYTES    (USRP_AUDIO_FRAMES * sizeof(int16_t))
#define USRP_PKT_LEN        (USRP_HEADER_LEN + USRP_AUDIO_BYTES)  /* 352 bytes, PCM */

/* Maximum Opus payload bytes in a single USRP packet.
 * 60 ms at any sane bitrate fits well under this ceiling. */
#define USRP_OPUS_MAX_BYTES 256u

typedef enum {
    USRP_TYPE_VOICE      = 0,
    USRP_TYPE_DTMF       = 1,
    USRP_TYPE_TEXT       = 2,
    USRP_TYPE_PING       = 3,
    USRP_TYPE_TLV        = 4, /* DVSwitch: generic TLV/AMBE carrier — do not use */
    USRP_TYPE_VOICE_ADPCM = 5, /* DVSwitch: ADPCM compressed audio — do not use   */
    USRP_TYPE_VOICE_ULAW  = 6, /* DVSwitch: μ-law compressed audio — do not use   */
    USRP_TYPE_OPUS       = 7, /* rusrp extension: Opus-encoded audio, var length  */
} usrp_type_t;

typedef struct {
    uint32_t    seq;
    uint32_t    memory;
    uint32_t    keyup;       /* 0 = unkeyed, non-zero = keyed */
    uint32_t    talker;
    usrp_type_t type;
    uint32_t    mpxid;
    uint32_t    reserved;
    bool        has_audio;                  /* a VOICE packet with its 320 bytes  */
    int16_t     audio[USRP_AUDIO_FRAMES];   /* valid when has_audio               */
    uint8_t     opus[USRP_OPUS_MAX_BYTES];  /* valid when type == USRP_TYPE_OPUS  */
    size_t      opus_len;                   /* encoded byte count                 */
} usrp_packet_t;

/* Parse a raw UDP payload into *out. Returns 0 for a VOICE or OPUS packet, -1 for
 * anything else: other types (TEXT, DTMF, PING ...) carry no key state of their own,
 * and a VOICE packet must be the bare header or the full 352 bytes. */
int usrp_parse(const uint8_t *buf, size_t len, usrp_packet_t *out);

/* Build a 352-byte voice packet into buf (must be >= USRP_PKT_LEN). */
void usrp_build_voice(uint8_t *buf, uint32_t seq, uint32_t keyup,
                      const int16_t *audio);

/* Build a 352-byte key/unkey frame with silence audio. */
void usrp_build_key(uint8_t *buf, uint32_t seq, uint32_t keyup);

/* The registration PING: a PING header, then NUL-terminated strings. A repeater
 * sends its name and passphrase; the reflector replies with one word, REGISTERED or
 * REJECTED. A PING with no strings is a plain keepalive. */
#define USRP_NAME_MAX       16u   /* link.name, without its NUL */
#define USRP_PASS_MAX       32u   /* link.passphrase, without its NUL */
#define USRP_PING_MAX       (USRP_HEADER_LEN + 2u * (USRP_PASS_MAX + 1u))

/* A name is 1 to USRP_NAME_MAX letters, digits, '-', '_' or '/'. */
bool usrp_valid_name(const char *s);

/* Builds a PING carrying a, then b if not NULL. Returns its length; buf must hold
 * USRP_PING_MAX. */
size_t usrp_build_ping(uint8_t *buf, const char *a, const char *b);

/* The strings of a PING, as pointers into buf: up to max of them, each ending with a
 * NUL inside the packet. Returns how many, or -1 if it isn't a PING. */
int usrp_ping_strings(const uint8_t *buf, size_t len, const char **out, int max);

/* The source TEXT packet: a TEXT header, then "SRC <name>" and a NUL. The reflector
 * sends it with the key and the unkey it relays, naming the repeater that keyed. */
#define USRP_SOURCE_MAX     (USRP_HEADER_LEN + 4u + USRP_NAME_MAX + 1u)

/* Builds it into buf, which must hold USRP_SOURCE_MAX. Returns its length. */
size_t usrp_build_source(uint8_t *buf, const char *name);

/* The name in a source TEXT packet, copied into name (USRP_NAME_MAX + 1 bytes).
 * Returns false if it isn't one, or the name isn't valid. */
bool usrp_source(const uint8_t *buf, size_t len, char *name);

/* Build an Opus voice packet.  Total length = USRP_HEADER_LEN + opus_len.
 * Returns the packet length written into buf; buf must be >= that size. */
size_t usrp_build_opus_voice(uint8_t *buf, uint32_t seq, uint32_t keyup,
                             const uint8_t *opus, size_t opus_len);
