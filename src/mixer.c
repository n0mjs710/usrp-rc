/* ALSA mixer controls through the kernel control interface. See mixer.h. */

#include "mixer.h"
#include "log.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static int set_one(int fd, const mixer_setting_t *s)
{
    struct snd_ctl_elem_info info;
    memset(&info, 0, sizeof(info));
    info.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    snprintf((char *)info.id.name, sizeof(info.id.name), "%s", s->name);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0)
        return -1;

    struct snd_ctl_elem_value v;
    memset(&v, 0, sizeof(v));
    v.id = info.id;
    for (unsigned i = 0; i < info.count && i < 128; i++) {
        switch (info.type) {
        case SNDRV_CTL_ELEM_TYPE_BOOLEAN:
        case SNDRV_CTL_ELEM_TYPE_INTEGER:
            if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER
                && (s->value < info.value.integer.min || s->value > info.value.integer.max)) {
                errno = ERANGE;
                return -1;
            }
            v.value.integer.value[i] = s->value;
            break;
        case SNDRV_CTL_ELEM_TYPE_ENUMERATED:
            v.value.enumerated.item[i] = (unsigned)s->value;
            break;
        default:
            errno = EINVAL;
            return -1;
        }
    }
    return ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v);
}

int mixer_apply(int card, const mixer_setting_t *settings, int n)
{
    char path[32];
    snprintf(path, sizeof(path), "/dev/snd/controlC%d", card);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        LOGE("mixer: %s: %s\n", path, strerror(errno));
        return -1;
    }
    int rc = 0;
    for (int i = 0; i < n; i++) {
        if (set_one(fd, &settings[i]) < 0) {
            LOGE("mixer: '%s' = %ld: %s\n", settings[i].name, settings[i].value, strerror(errno));
            rc = -1;
        }
    }
    close(fd);
    return rc;
}

int mixer_find_card(const char *name)
{
    for (int card = 0; card < 32; card++) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/snd/controlC%d", card);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            continue;
        struct snd_ctl_card_info info;
        memset(&info, 0, sizeof(info));
        int rc = ioctl(fd, SNDRV_CTL_IOCTL_CARD_INFO, &info);
        close(fd);
        if (rc == 0 && strcmp((const char *)info.name, name) == 0)
            return card;
    }
    LOGE("mixer: no sound card named '%s'\n", name);
    return -1;
}
