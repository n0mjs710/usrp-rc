#include "opus_codec.h"

#include <opus/opus.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

struct opus_codec {
    OpusEncoder *enc;
    OpusDecoder *dec;
    int          frame_samples;   /* 20, 40 or 60 ms */
};

int opus_codec_create(opus_codec_t **out, int bitrate_bps, int frame_ms)
{
    opus_codec_t *c = calloc(1, sizeof(*c));
    if (!c) return -1;

    c->frame_samples = AUDIO_MS(frame_ms);

    int err;
    c->enc = opus_encoder_create(AUDIO_RATE, 1, OPUS_APPLICATION_VOIP, &err);
    if (err != OPUS_OK) {
        LOGE("opus: encoder create: %s\n", opus_strerror(err));
        free(c);
        return -1;
    }

    opus_encoder_ctl(c->enc, OPUS_SET_BITRATE(bitrate_bps));
    opus_encoder_ctl(c->enc, OPUS_SET_VBR(1));
    opus_encoder_ctl(c->enc, OPUS_SET_VBR_CONSTRAINT(0));
    opus_encoder_ctl(c->enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    /* Force narrowband — matches the analog channel's 300–3000 Hz passband. */
    opus_encoder_ctl(c->enc, OPUS_SET_BANDWIDTH(OPUS_BANDWIDTH_NARROWBAND));
    opus_encoder_ctl(c->enc, OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_NARROWBAND));

    c->dec = opus_decoder_create(AUDIO_RATE, 1, &err);
    if (err != OPUS_OK) {
        LOGE("opus: decoder create: %s\n", opus_strerror(err));
        opus_encoder_destroy(c->enc);
        free(c);
        return -1;
    }

    LOGI("opus: %d ms frames, %d bps VBR narrowband SILK\n",
         frame_ms, bitrate_bps);
    *out = c;
    return 0;
}

void opus_codec_destroy(opus_codec_t *c)
{
    if (!c) return;
    opus_encoder_destroy(c->enc);
    opus_decoder_destroy(c->dec);
    free(c);
}

int opus_codec_encode(opus_codec_t *c, const int16_t *in_pcm, uint8_t *out_opus)
{
    int n = opus_encode(c->enc, in_pcm, c->frame_samples,
                        out_opus, (opus_int32)USRP_OPUS_MAX_BYTES);
    if (n < 0)
        LOGE("opus: encode: %s\n", opus_strerror(n));
    return n;
}

int opus_codec_encode_key(opus_codec_t *c, uint8_t *out_opus)
{
    static const int16_t silence[AUDIO_FRAME];
    int n = opus_encode(c->enc, silence, AUDIO_FRAME, out_opus, (opus_int32)USRP_OPUS_MAX_BYTES);
    if (n < 0)
        LOGE("opus: encode: %s\n", opus_strerror(n));
    return n;
}

int opus_codec_decode(opus_codec_t *c, const uint8_t *in_opus, int in_len,
                      int16_t *out_pcm)
{
    int n = opus_decode(c->dec, in_opus, in_len, out_pcm, OPUS_MAX_DECODE_SAMPLES, 0);
    if (n < 0)
        LOGE("opus: decode: %s\n", opus_strerror(n));
    return n;
}

int opus_codec_frame_samples(const opus_codec_t *c)
{
    return c->frame_samples;
}

int opus_codec_conceal(opus_codec_t *c, int16_t *out_pcm, int samples)
{
    int n = opus_decode(c->dec, NULL, 0, out_pcm, samples, 0);
    if (n < 0)
        LOGE("opus: conceal: %s\n", opus_strerror(n));
    return n;
}

void opus_codec_reset(opus_codec_t *c)
{
    opus_encoder_ctl(c->enc, OPUS_RESET_STATE);
    opus_decoder_ctl(c->dec, OPUS_RESET_STATE);
}

void opus_framer_init(opus_framer_t *f, opus_codec_t *c)
{
    f->codec = c;
    f->n = 0;
}

void opus_framer_reset(opus_framer_t *f)
{
    f->n = 0;
}

int opus_framer_push(opus_framer_t *f, const int16_t *frame, uint32_t seq,
                     uint8_t *out, uint32_t *first)
{
    if (f->n == 0)
        f->first = seq;
    if (frame)
        memcpy(f->pcm + f->n, frame, AUDIO_FRAME * sizeof(int16_t));
    else
        memset(f->pcm + f->n, 0, AUDIO_FRAME * sizeof(int16_t));
    f->n += AUDIO_FRAME;
    if (f->n < f->codec->frame_samples)
        return 0;
    f->n = 0;
    *first = f->first;
    return opus_codec_encode(f->codec, f->pcm, out);
}

int opus_framer_flush(opus_framer_t *f, uint32_t *seq, uint8_t *out, uint32_t *first)
{
    int len = 0;
    while (f->n > 0 && len == 0)
        len = opus_framer_push(f, NULL, (*seq)++, out, first);
    return len;
}
