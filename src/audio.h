#pragma once

/* The controller's audio, the same on every path: 8 kHz mono, signed 16-bit, in 20 ms
 * frames. The rb-nano codec runs at 24 kHz; fm_dsp.c converts at the interface. */

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define AUDIO_RATE      8000
#define AUDIO_FRAME_MS  20
#define AUDIO_FRAME     (AUDIO_RATE * AUDIO_FRAME_MS / 1000)   /* samples in a frame: 160 */
#define AUDIO_MS(ms)    ((ms) * (AUDIO_RATE / 1000))            /* samples in `ms` */

/* To the nearest sample value, held at full scale. */
static inline int16_t sat16(double x)
{
    if (x > 32767.0)  return 32767;
    if (x < -32768.0) return -32768;
    return (int16_t)lrint(x);
}

static inline int16_t clamp16(long v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* Scales n samples in place. A gain of 1.0 leaves them untouched and costs nothing. */
static inline void pcm_scale(int16_t *s, size_t n, double gain)
{
    if (gain == 1.0)
        return;
    for (size_t i = 0; i < n; i++)
        s[i] = sat16(s[i] * gain);
}
