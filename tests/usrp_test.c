/* The USRP packets: voice and Opus parsing, the source TEXT and the registration PING. */

#include "test.h"
#include "../src/usrp_protocol.h"

#include <stdio.h>
#include <string.h>

static void test_usrp_parse(void)
{
    printf("\nusrp_parse\n");
    uint8_t buf[USRP_PKT_LEN];
    usrp_packet_t pkt;
    int16_t audio[USRP_AUDIO_FRAMES] = {1, 2, 3};

    usrp_build_voice(buf, 1, 1, audio);
    check(usrp_parse(buf, USRP_PKT_LEN, &pkt) == 0 && pkt.keyup && pkt.has_audio && pkt.audio[2] == 3,
          "a full voice packet parses, with its audio");
    usrp_build_key(buf, 2, 0);
    check(usrp_parse(buf, USRP_HEADER_LEN, &pkt) == 0 && !pkt.keyup && !pkt.has_audio,
          "a bare header is a key/unkey with no audio");
    check(usrp_parse(buf, USRP_HEADER_LEN + 100, &pkt) != 0, "a truncated voice packet is refused");
    buf[23] = (uint8_t)USRP_TYPE_TEXT;
    check(usrp_parse(buf, USRP_PKT_LEN, &pkt) != 0, "a TEXT packet is ignored: it can't key or unkey the link");
}

static void test_usrp_source(void)
{
    printf("\nsource TEXT\n");
    uint8_t buf[USRP_SOURCE_MAX + 8];
    usrp_packet_t pkt;
    char name[USRP_NAME_MAX + 1];

    size_t n = usrp_build_source(buf, "lawrence");
    check(n == USRP_HEADER_LEN + 4 + 8 + 1 && memcmp(buf + USRP_HEADER_LEN, "SRC lawrence", 13) == 0,
          "\"SRC name\" and a NUL follow the header");
    check(usrp_source(buf, n, name) && strcmp(name, "lawrence") == 0, "the name comes back");
    check(usrp_parse(buf, n, &pkt) != 0, "it is not audio: it can't key or unkey the link");
    check(usrp_source(buf, n - 1, name) && strcmp(name, "lawrence") == 0, "a NUL is not required");
    n = usrp_build_source(buf, "abcdefghijklmnop");
    check(usrp_source(buf, n, name) && strcmp(name, "abcdefghijklmnop") == 0, "a 16-character name");
    memcpy(buf + USRP_HEADER_LEN, "SRC bad name", 13);
    check(!usrp_source(buf, USRP_HEADER_LEN + 13, name), "a name that isn't valid is refused");
    memcpy(buf + USRP_HEADER_LEN, "CALL lawrence", 14);
    check(!usrp_source(buf, USRP_HEADER_LEN + 14, name), "other TEXT is not a source");
    usrp_build_ping(buf, "SRC lawrence", NULL);
    check(!usrp_source(buf, USRP_HEADER_LEN + 13, name), "a PING is not a source");
}

static void test_usrp_ping(void)
{
    printf("\nregistration PING\n");
    uint8_t buf[USRP_PING_MAX];
    usrp_packet_t pkt;
    const char *s[3];

    size_t n = usrp_build_ping(buf, "k0usy-lawrence", "sunflower");
    check(n == USRP_HEADER_LEN + 15 + 10, "name and passphrase follow the header, each with its NUL");
    check(usrp_ping_strings(buf, n, s, 3) == 2 && strcmp(s[0], "k0usy-lawrence") == 0
          && strcmp(s[1], "sunflower") == 0, "both strings come back");
    check(usrp_parse(buf, n, &pkt) != 0, "it is not audio: it can't key or unkey the link");
    n = usrp_build_ping(buf, "REGISTERED", NULL);
    check(usrp_ping_strings(buf, n, s, 3) == 1 && strcmp(s[0], "REGISTERED") == 0, "a one-word reply");
    check(usrp_ping_strings(buf, USRP_HEADER_LEN, s, 3) == 0, "a bare PING has no strings");
    check(usrp_ping_strings(buf, n - 1, s, 3) == 0, "a string with no NUL in the packet is not read");
    usrp_build_key(buf, 0, 1);
    check(usrp_ping_strings(buf, USRP_HEADER_LEN, s, 3) < 0, "a voice packet is not a PING");

    check(usrp_valid_name("k0usy-lawrence") && usrp_valid_name("W1ABC/R") && usrp_valid_name("a_b"),
          "names: letters, digits, '-', '_' and '/'");
    check(!usrp_valid_name("") && !usrp_valid_name("bad name") && !usrp_valid_name("seventeen-chars-x"),
          "not empty, no spaces, at most 16 characters");
}

int main(void)
{
    test_usrp_parse();
    test_usrp_source();
    test_usrp_ping();
    return test_done("usrp_test");
}
