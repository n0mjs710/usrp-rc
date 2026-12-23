#pragma once

#include <stdint.h>

#include "audio.h"
#include "usrp_protocol.h"   /* USRP_OPUS_MAX_BYTES: the encoder makes nothing the link can't carry */

/* Largest frame decoded: 60 ms at 8 kHz, whatever this side sends. */
#define OPUS_MAX_DECODE_SAMPLES AUDIO_MS(60)

typedef struct opus_codec opus_codec_t;

/*
 * Create an Opus codec for narrowband speech (8 kHz mono SILK).
 *
 * bitrate_bps  — VBR target (e.g. 8000). Soft target; actual sizes vary.
 * frame_ms     — frame duration: 20, 40, or 60 ms.
 */
int  opus_codec_create(opus_codec_t **out, int bitrate_bps, int frame_ms);

void opus_codec_destroy(opus_codec_t *c);

/*
 * Encode one complete frame of 16-bit mono PCM at 8 kHz.
 * in_pcm must contain exactly frame_samples() samples.
 * out_opus must be at least USRP_OPUS_MAX_BYTES.
 * Returns bytes written, or negative on error.
 */
int opus_codec_encode(opus_codec_t *c, const int16_t *in_pcm, uint8_t *out_opus);

/* Encode 20 ms of silence, the frame that keys an Opus stream.
 * out_opus must be at least USRP_OPUS_MAX_BYTES. */
int opus_codec_encode_key(opus_codec_t *c, uint8_t *out_opus);

/*
 * Decode one Opus packet of any frame size up to 60 ms.
 * out_pcm must hold OPUS_MAX_DECODE_SAMPLES samples.
 * Returns samples decoded, or negative on error.
 */
int opus_codec_decode(opus_codec_t *c, const uint8_t *in_opus, int in_len,
                      int16_t *out_pcm);

/* PCM samples per Opus frame. */
int opus_codec_frame_samples(const opus_codec_t *c);

/* Fill out_pcm with `samples` of loss concealment (a multiple of AUDIO_FRAME, up to
 * frame_samples()). Returns samples written, or negative on error. */
int opus_codec_conceal(opus_codec_t *c, int16_t *out_pcm, int samples);

/* Clear encoder and decoder history, e.g. between talkers. */
void opus_codec_reset(opus_codec_t *c);

/* Opus packets built from audio frames: each 20 ms frame has a sequence number, and a
 * packet carries the number of its first frame. */
typedef struct {
    opus_codec_t *codec;
    int16_t       pcm[OPUS_MAX_DECODE_SAMPLES];
    int           n;       /* samples held */
    uint32_t      first;   /* the sequence number of the first frame held */
} opus_framer_t;

void opus_framer_init(opus_framer_t *f, opus_codec_t *c);
/* Drops what is held. */
void opus_framer_reset(opus_framer_t *f);
/* Adds one frame, numbered seq; NULL is silence. When that makes a whole Opus frame,
 * encodes it into out (USRP_OPUS_MAX_BYTES) and returns its length, with its first
 * frame's number in *first. Else returns 0, or < 0 on an encoder error. */
int  opus_framer_push(opus_framer_t *f, const int16_t *frame, uint32_t seq,
                      uint8_t *out, uint32_t *first);
/* Pads what is held with silence frames, numbered on from *seq, and encodes it as
 * opus_framer_push() does. 0 if nothing is held. */
int  opus_framer_flush(opus_framer_t *f, uint32_t *seq, uint8_t *out, uint32_t *first);
