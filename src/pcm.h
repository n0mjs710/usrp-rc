#pragma once

/* ALSA PCM through the kernel interface directly (no libasound): one hardware device,
 * S16_LE, interleaved read and write, a fixed rate, period and period count. The
 * hardware device does not resample: a rate it cannot do is an error at open. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int  fd;
    unsigned card, dev;
    int  rate;
    bool capture;
    int  channels;
    int  period;        /* frames */
    int  periods;
    int  prefill;       /* playback: silence ahead of the first write */
    bool primed;
    unsigned xruns;
} pcm_t;

/* device: "hw:CARD,DEVICE". Opens, sets the parameters and starts capture; playback
 * starts at the first write. -1 on error, logged. */
int  pcm_open(pcm_t *p, const char *device, bool capture, int rate, int channels,
              int period, int periods, int prefill);
/* Frames read or written, 0 if none can be now, -1 on error. An xrun is recovered here
 * and counted; the call then returns 0. */
int  pcm_read(pcm_t *p, int16_t *buf, int frames);
int  pcm_write(pcm_t *p, const int16_t *buf, int frames);
/* Starts the stream again from nothing, as at open; reopens the device if it has to.
 * The xrun count carries on. -1 on error, logged. */
int  pcm_restart(pcm_t *p);
/* Frames waiting to play (playback) or to be read (capture). */
int  pcm_delay(pcm_t *p);
void pcm_close(pcm_t *p);
