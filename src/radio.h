#pragma once

/* The radio port: where the repeater's receiver audio comes from and its transmitter
 * audio goes. Two interfaces, chosen by [radio] interface:
 *
 *   mmdvm  MMDVM-Host's FM Network protocol over UDP (radio_mmdvm.c)
 *   rb-nano the rb-nano board on a NanoPi NEO: its codec and GPIO lines (radio_rbnano.c)
 *
 * Both deliver 160-sample 8 kHz frames and key edges, and take 160-sample frames.
 * The repeater logic in main.c does not know which one it has. */

#include "audio.h"
#include "config.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* The receiver keyed (true) or unkeyed (false). Only on a change. */
    void (*rx_key)(void *arg, bool keyed, uint64_t now);
    /* One frame of receiver audio, between rx_key(true) and rx_key(false). */
    void (*rx_frame)(void *arg, const int16_t frame[AUDIO_FRAME], uint64_t now);
    /* The transmitter is on: called once each 20 ms while set_ptt() is on. Answer with
     * send(), or not at all when the repeat path already sends each received frame. */
    void (*tx_tick)(void *arg, uint64_t now);
    void *arg;
} radio_events_t;

typedef struct radio radio_t;

typedef struct {
    int      (*create)(radio_t **r, const config_t *cfg, int epfd, const radio_events_t *ev);
    bool     (*handle)(radio_t *r, int fd);   /* false: not this radio's fd */
    void     (*send)(radio_t *r, const int16_t frame[AUDIO_FRAME]);
    void     (*set_ptt)(radio_t *r, bool on, uint64_t now);
    uint64_t (*next_deadline)(const radio_t *r);   /* 0 = none */
    void     (*tick)(radio_t *r, uint64_t now);
    void     (*describe)(const radio_t *r, char *buf, size_t len);
    /* Transmit samples clipped at the DAC since the last call, then 0 again. NULL: the
     * interface has no DAC of its own. */
    unsigned (*tx_clipped)(radio_t *r);
    /* The S meter reading of the last received signal, 1 to SMETER_MAX, kept until the next
     * one; 0 = none. NULL: the interface measures no signal level. */
    int      (*smeter)(const radio_t *r);
    void     (*destroy)(radio_t *r);
} radio_ops_t;

extern const radio_ops_t radio_mmdvm_ops;
extern const radio_ops_t radio_rbnano_ops;

/* The rb-nano's codec, found by name: a USB card may come first. */
#define RBNANO_CARD "H3 Audio Codec"

/* The rb-nano PTT line off, for a stop after a crash; -1 on error, logged. */
int radio_rbnano_ptt_off(void);
/* --rx-level: prints rx_boost_db, the codec input peak, clipped samples and the noise
 * level each 1 s until Ctrl-C; + and - step rx_boost_db. Uses no config and no GPIO.
 * 0 at Ctrl-C, -1 on an error, logged. */
int radio_rbnano_rx_level(void);
/* --tx-level: keys the transmitter and sends, with the CTCSS tone of `c`: the CTCSS tone
 * alone, a clean 1 kHz at the highest voice level, or a loud 1 kHz that the clipper clips.
 * Keys step the levels. Runs until Ctrl-C or 3 minutes with no key. 0 at the stop, -1 on
 * an error, logged. */
int radio_rbnano_tx_level(const config_rbnano_t *c);
