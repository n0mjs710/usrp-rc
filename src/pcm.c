/* ALSA PCM through the kernel interface. See pcm.h.
 *
 * The parameter setup is what libasound and tinyalsa do: fill every mask and interval
 * wide open, narrow the ones we need to one value, and let SNDRV_PCM_IOCTL_HW_PARAMS
 * refuse what the hardware cannot do. */

#include "pcm.h"
#include "log.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static struct snd_mask *mask(struct snd_pcm_hw_params *hp, int n)
{
    return &hp->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *interval(struct snd_pcm_hw_params *hp, int n)
{
    return &hp->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void set_mask(struct snd_pcm_hw_params *hp, int n, unsigned bit)
{
    struct snd_mask *m = mask(hp, n);
    memset(m->bits, 0, sizeof(m->bits));
    m->bits[bit >> 5] |= 1u << (bit & 31);
}

static void set_int(struct snd_pcm_hw_params *hp, int n, unsigned v)
{
    struct snd_interval *i = interval(hp, n);
    i->min = i->max = v;
    i->integer = 1;
}

static int set_params(pcm_t *p, int rate)
{
    struct snd_pcm_hw_params hp;
    memset(&hp, 0, sizeof(hp));
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; n++)
        memset(mask(&hp, n)->bits, 0xff, sizeof(mask(&hp, n)->bits));
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; n++) {
        interval(&hp, n)->min = 0;
        interval(&hp, n)->max = UINT_MAX;
    }
    hp.rmask = ~0u;
    hp.info  = ~0u;
    set_mask(&hp, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    set_mask(&hp, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    set_mask(&hp, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    set_int(&hp, SNDRV_PCM_HW_PARAM_CHANNELS, (unsigned)p->channels);
    set_int(&hp, SNDRV_PCM_HW_PARAM_RATE, (unsigned)rate);
    set_int(&hp, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, (unsigned)p->period);
    set_int(&hp, SNDRV_PCM_HW_PARAM_PERIODS, (unsigned)p->periods);
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hp) < 0)
        return -1;

    unsigned buffer = (unsigned)(p->period * p->periods);
    struct snd_pcm_sw_params sp;
    memset(&sp, 0, sizeof(sp));
    sp.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sp.period_step = 1;
    sp.avail_min   = (snd_pcm_uframes_t)p->period;
    sp.start_threshold = p->capture ? 1 : (snd_pcm_uframes_t)p->prefill;
    sp.stop_threshold  = buffer;   /* stop on an xrun, so that it is seen */
    snd_pcm_uframes_t boundary = buffer;
    while (boundary * 2 <= (snd_pcm_uframes_t)LONG_MAX - buffer)
        boundary *= 2;
    sp.boundary = boundary;
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sp) < 0)
        return -1;
    return 0;
}

/* Capture starts at once. Playback starts with its first write, which pcm_write()
 * puts after `prefill` frames of silence; that sets the queue. */
static int start(pcm_t *p)
{
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_PREPARE) < 0)
        return -1;
    p->primed = false;
    return p->capture ? ioctl(p->fd, SNDRV_PCM_IOCTL_START) : 0;
}

static int prime(pcm_t *p)
{
    int16_t silence[p->prefill * p->channels];
    memset(silence, 0, sizeof(silence));
    struct snd_xferi x = {.buf = silence, .frames = (snd_pcm_uframes_t)p->prefill};
    p->primed = true;
    return ioctl(p->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x);
}

int pcm_open(pcm_t *p, const char *device, bool capture, int rate, int channels,
             int period, int periods, int prefill)
{
    memset(p, 0, sizeof(*p));
    p->fd = -1;
    unsigned card, dev;
    if (sscanf(device, "hw:%u,%u", &card, &dev) != 2) {
        LOGE("pcm: device '%s' must be hw:CARD,DEVICE\n", device);
        return -1;
    }
    char path[64];
    snprintf(path, sizeof(path), "/dev/snd/pcmC%uD%u%c", card, dev, capture ? 'c' : 'p');
    p->fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (p->fd < 0) {
        LOGE("pcm: %s: %s\n", path, strerror(errno));
        return -1;
    }
    p->card     = card;
    p->dev      = dev;
    p->rate     = rate;
    p->capture  = capture;
    p->channels = channels;
    p->period   = period;
    p->periods  = periods;
    p->prefill  = prefill;
    if (set_params(p, rate) < 0) {
        LOGE("pcm: %s: %d Hz, %d channel, %d x %d frames: %s\n", path, rate, channels,
             periods, period, strerror(errno));
        pcm_close(p);
        return -1;
    }
    if (start(p) < 0) {
        LOGE("pcm: %s: start: %s\n", path, strerror(errno));
        pcm_close(p);
        return -1;
    }
    return 0;
}

int pcm_restart(pcm_t *p)
{
    if (p->fd >= 0 && start(p) == 0)
        return 0;
    pcm_t q = *p;
    pcm_close(p);
    char device[32];
    snprintf(device, sizeof(device), "hw:%u,%u", q.card, q.dev);
    if (pcm_open(p, device, q.capture, q.rate, q.channels, q.period, q.periods, q.prefill) < 0) {
        *p = q;   /* keep the parameters for the next try */
        p->fd = -1;
        return -1;
    }
    p->xruns = q.xruns;
    return 0;
}

static int recover(pcm_t *p)
{
    p->xruns++;
    return start(p) < 0 ? -1 : 0;
}

int pcm_read(pcm_t *p, int16_t *buf, int frames)
{
    struct snd_xferi x = {.buf = buf, .frames = (snd_pcm_uframes_t)frames};
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_READI_FRAMES, &x) == 0)
        return (int)x.result;
    if (errno == EAGAIN)
        return 0;
    if (errno == EPIPE)
        return recover(p);
    return -1;
}

int pcm_write(pcm_t *p, const int16_t *buf, int frames)
{
    if (!p->primed && prime(p) < 0)
        return errno == EPIPE ? recover(p) : -1;
    struct snd_xferi x = {.buf = (void *)buf, .frames = (snd_pcm_uframes_t)frames};
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) == 0)
        return (int)x.result;
    if (errno == EAGAIN)
        return 0;
    if (errno == EPIPE)
        return recover(p);
    return -1;
}

int pcm_delay(pcm_t *p)
{
    snd_pcm_sframes_t d = 0;
    if (ioctl(p->fd, SNDRV_PCM_IOCTL_DELAY, &d) < 0)
        return -1;
    return (int)d;
}

void pcm_close(pcm_t *p)
{
    if (p->fd >= 0) {
        ioctl(p->fd, SNDRV_PCM_IOCTL_DROP);
        close(p->fd);
    }
    p->fd = -1;
}
