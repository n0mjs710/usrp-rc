/* The frame plumbing between the radio and the repeater: the STE delay line (ste.c),
 * the MMDVM-Host reframer (fm_reframe.h), the FM Network packets (fm_protocol.c), and
 * the Opus framer that usrp-rc and the reflector share (opus_codec.c). */
#include "../src/ste.h"
#include "../src/fm_reframe.h"
#include "../src/fm_protocol.h"
#include "../src/opus_codec.h"
#include "../src/log.h"

#include <stdio.h>
#include <string.h>

static int s_fail;

static void check(const char *what, int ok)
{
    printf("  %s - %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        s_fail++;
}

static void fill(int16_t *f, int n, int16_t base)
{
    for (int i = 0; i < n; i++)
        f[i] = (int16_t)(base + i);
}

static int all(const int16_t *f, int from, int to, int16_t v)
{
    for (int i = from; i < to; i++)
        if (f[i] != v)
            return 0;
    return 1;
}

static int ramp(const int16_t *f, int from, int to, int16_t base)
{
    for (int i = from; i < to; i++)
        if (f[i] != (int16_t)(base + i))
            return 0;
    return 1;
}

static void test_ste(void)
{
    printf("ste\n");
    int16_t in[160], out[160];
    ste_t *s;

    ste_create(&s, 0, 0);
    fill(in, 160, 1);
    check("off: each frame passes at once, untouched", ste_push(s, in, out) && ramp(out, 0, 160, 1));
    ste_destroy(s);

    ste_create(&s, 50, 0);   /* 50 ms is three frames, rounded up */
    int got = 0;
    for (int k = 0; k < 3; k++) {
        fill(in, 160, (int16_t)(1000 * (k + 1)));
        got += ste_push(s, in, out);
    }
    check("50 ms: the first three frames fill the delay", got == 0);
    fill(in, 160, 4000);
    check("... the fourth gives the first back", ste_push(s, in, out) && ramp(out, 0, 160, 1000));
    ste_reset(s);
    got = 0;
    for (int k = 0; k < 3; k++)
        got += ste_push(s, in, out);
    check("a reset drops the queue: it fills again, with nothing stale out of it", got == 0);
    ste_destroy(s);

    ste_create(&s, 0, 30);   /* 30 ms is 240 samples */
    fill(in, 160, 1);
    ste_push(s, in, out);
    check("lead trim: the first frame is muted", all(out, 0, 160, 0));
    ste_push(s, in, out);
    check("... and the first 80 samples of the second", all(out, 0, 80, 0) && ramp(out, 80, 160, 1));
    ste_push(s, in, out);
    check("... then the audio passes", ramp(out, 0, 160, 1));
    ste_reset(s);
    ste_push(s, in, out);
    check("a reset mutes the start of the next transmission again", all(out, 0, 160, 0));
    ste_destroy(s);
}

static void test_reframe(void)
{
    printf("fm_reframe\n");
    fm_reframe_t r;
    fm_reframe_reset(&r);
    int16_t in[400], out[160];
    fill(in, 400, 1);

    fm_reframe_push(&r, in, 100);
    check("100 samples: no frame yet", !fm_reframe_pop(&r, out));
    fm_reframe_push(&r, in + 100, 100);
    check("200 samples: one frame, in order", fm_reframe_pop(&r, out) && ramp(out, 0, 160, 1));
    check("... and no second", !fm_reframe_pop(&r, out) && r.len == 40);
    check("a flush pads the rest with silence",
          fm_reframe_flush(&r, out) && ramp(out, 0, 40, 161) && all(out, 40, 160, 0));
    check("... and leaves it empty", r.len == 0 && !fm_reframe_flush(&r, out));

    for (int k = 0; k < 10; k++)
        fm_reframe_push(&r, in, 160);
    check("a backlog stops at the buffer size", r.len == FM_REFRAME_CAP);
    fm_reframe_reset(&r);
    check("a reset empties it", r.len == 0 && !fm_reframe_pop(&r, out));
}

static void test_fm_protocol(void)
{
    printf("fm_protocol\n");
    fm_packet_t p;
    uint8_t buf[FM_MAX_PKT_LEN + 16];

    int16_t audio[200];
    for (int i = 0; i < 200; i++)
        audio[i] = (int16_t)(i % 2 ? -300 * i : 300 * i);
    size_t n = fm_build_data(buf, audio, 160);
    check("FMD: a 160-sample packet is the tag and 320 bytes", n == FM_MAX_PKT_LEN && !memcmp(buf, "FMD", 3));
    check("... little-endian on the wire", buf[3] == 0 && buf[4] == 0 && buf[5] == (uint8_t)(-300 & 0xFF)
          && buf[6] == (uint8_t)((-300 >> 8) & 0xFF));
    check("... and parses back the same",
          fm_parse(buf, n, &p) == 0 && p.type == FM_PKT_DATA && p.nsamples == 160
          && !memcmp(p.audio, audio, 160 * sizeof(int16_t)));
    check("more than 160 samples are capped at 160", fm_build_data(buf, audio, 200) == FM_MAX_PKT_LEN);
    check("an odd byte at the end is not a sample", fm_parse(buf, 3 + 7, &p) == 0 && p.nsamples == 3);

    memcpy(buf, "FMSW1XYZ", 9);   /* with its NUL */
    check("FMS: the callsign", fm_parse(buf, 9, &p) == 0 && p.type == FM_PKT_START
          && strcmp(p.callsign, "W1XYZ") == 0);
    memcpy(buf, "FMS", 3);
    memset(buf + 3, 'A', 60);
    check("... with no NUL, cut to fit", fm_parse(buf, 63, &p) == 0
          && strlen(p.callsign) == FM_CALLSIGN_MAX - 1);
    check("... with none at all, empty", fm_parse(buf, 3, &p) == 0 && p.callsign[0] == '\0');

    check("FME", fm_parse((const uint8_t *)"FME", 3, &p) == 0 && p.type == FM_PKT_END);
    check("FMP", fm_parse((const uint8_t *)"FMP", 3, &p) == 0 && p.type == FM_PKT_PING);
    check("an unknown FM tag is nothing, not an error",
          fm_parse((const uint8_t *)"FMX", 3, &p) == 0 && p.type == FM_PKT_NONE);
    check("not FM at all is an error", fm_parse((const uint8_t *)"USRP", 4, &p) == -1);
    check("shorter than a tag is an error", fm_parse((const uint8_t *)"FM", 2, &p) == -1);
}

static void test_opus_framer(void)
{
    printf("opus framer\n");
    opus_codec_t *c;
    opus_codec_create(&c, 8000, 60);
    opus_framer_t f;
    opus_framer_init(&f, c);
    int16_t in[AUDIO_FRAME];
    uint8_t out[USRP_OPUS_MAX_BYTES];
    uint32_t first = 0;
    fill(in, AUDIO_FRAME, 1);

    int a = opus_framer_push(&f, in, 100, out, &first);
    int b = opus_framer_push(&f, in, 101, out, &first);
    int k = opus_framer_push(&f, in, 102, out, &first);
    check("60 ms: two frames make nothing, the third a packet", a == 0 && b == 0 && k > 0);
    check("... numbered as its first frame", first == 100);

    uint32_t seq = 103;
    opus_framer_push(&f, in, seq++, out, &first);
    k = opus_framer_flush(&f, &seq, out, &first);
    check("a flush pads one frame out to a packet", k > 0 && first == 103);
    check("... and the padding takes its numbers", seq == 106);
    k = opus_framer_flush(&f, &seq, out, &first);
    check("nothing held: nothing to flush, no numbers taken", k == 0 && seq == 106);

    opus_framer_push(&f, in, 200, out, &first);
    opus_framer_reset(&f);
    a = opus_framer_push(&f, in, 300, out, &first);
    b = opus_framer_push(&f, in, 301, out, &first);
    k = opus_framer_push(&f, in, 302, out, &first);
    check("a reset drops what was held", a == 0 && b == 0 && k > 0 && first == 300);
    opus_codec_destroy(c);
}

int main(void)
{
    log_set_level("error");
    test_ste();
    test_reframe();
    test_fm_protocol();
    test_opus_framer();
    printf(s_fail ? "frame_test: FAIL (%d)\n" : "frame_test: PASS\n", s_fail);
    return s_fail != 0;
}
