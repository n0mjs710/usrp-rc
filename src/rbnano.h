#pragma once

/* The rb-nano board, as the interface (radio_rbnano.c) and the level tools
 * (rbnano_level.c) both use it: its pins, the codec's steps and buffers, and the
 * setup they share. */

#include "config.h"
#include "fm_dsp.h"
#include "pcm.h"

/* Fixed by the board, not settings:
 *   PTT            PA6,  active high
 *   COS            PG11, active low
 *   CTCSS detect   PG6,  active low (the uart1 overlay must be off)
 *   RX active LED  PG7,  active low,  on while the receiver is qualified (uart1 off)
 *   Receive audio  MIC1, the codec's one input
 *   Main TX audio  line out left
 *   AUX TX audio   line out right, through the board's 14 kHz low-pass filter
 * Voice and CTCSS can go to either, tx_output and tx_tone. */
#define PIN_PTT          "PA6"
#define PIN_COS          "PG11"
#define PIN_CTCSS        "PG6"
#define PIN_RX_LED       "PG7"
#define DEBOUNCE_MS      20
#define CAP_PERIODS      8    /* capture buffer, 160 ms: rides out a late loop, adds no delay */
#define PLAY_PERIODS     4    /* playback buffer, 80 ms */
#define PREFILL_BLOCKS   2    /* playback queue, 40 ms */
/* The two reverse burst standards, fixed: a receiver mutes only on the one it expects. */
#define REVERSE_BLOCKS     9    /* Motorola: -120 degrees, 180 ms */
#define REVERSE_DEG        -120.0
#define REVERSE_180_BLOCKS 8    /* 180 degrees, 150 ms: 7.5 blocks, so 160 ms; never short */
#define REVERSE_180_DEG    180.0
#define LEVEL_BLOCKS     50   /* --rx-level: one line each 1 s */
#define STALL_MS         1000
#define LINE_OUT_MAX     31   /* 0 dB; 1.5 dB a step */
#define ADC_GAIN_0DB     3    /* ADC gain step for 0 dB; 1.5 dB a step, up to 7 (+6 dB) */
#define ADC_GAIN_MAX     7

#define IN_USE "rb-nano: the codec is in use: stop the service first (sudo systemctl stop usrp-rc)\n"

/* The codec's analog path, as at start: MIC1 in, line out, rx_boost_db and tx_level_db. */
int rbnano_setup_codec(int card, const config_rbnano_t *c);
/* The codec found and set up: its card, and the device in `device`, or -1. */
int rbnano_open_codec(const config_rbnano_t *c, char device[16]);
/* The two streams, as the interface and the tools all run them. */
int rbnano_open_capture(pcm_t *p, const char *device);
int rbnano_open_playback(pcm_t *p, const char *device);
/* The clipper's level as a fraction of full scale; 0 = no clipper. */
double rbnano_tx_limit(const config_rbnano_t *c);
fm_tx_config_t rbnano_tx_config(const config_rbnano_t *c);
