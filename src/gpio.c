/* GPIO lines through the kernel character device. See gpio.h.
 *
 * Allwinner H3 pin names: banks A to G are on the main pin controller (1c20800), 32
 * lines a bank, so PG11 is line 6 * 32 + 11. Bank L is on the R_PIO controller
 * (1f02c00), from line 0. */

#include "gpio.h"
#include "log.h"
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>

/* The chip whose label starts with `label`, as an open fd; -1 if none. */
static int open_chip_by_label(const char *label)
{
    int err = ENOENT;
    for (int n = 0; n < 16; n++) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/gpiochip%d", n);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            if (errno != ENOENT)
                err = errno;   /* report "Permission denied", not the last missing chip */
            continue;
        }
        struct gpiochip_info ci;
        if (ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &ci) == 0
            && strncmp(ci.label, label, strlen(label)) == 0)
            return fd;
        close(fd);
    }
    errno = err;
    return -1;
}

static int resolve(const char *spec, int *chip_fd, unsigned *line)
{
    char bank;
    unsigned pin, chip;
    int used = 0;
    if (sscanf(spec, "gpiochip%u:%u%n", &chip, line, &used) == 2 && !spec[used]) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/gpiochip%u", chip);
        *chip_fd = open(path, O_RDWR | O_CLOEXEC);
        return *chip_fd < 0 ? -1 : 0;
    }
    if (sscanf(spec, "P%c%u%n", &bank, &pin, &used) == 2 && !spec[used] && pin < 32) {
        if (bank >= 'A' && bank <= 'G') {
            *line = (unsigned)(bank - 'A') * 32u + pin;
            *chip_fd = open_chip_by_label("1c20800");
        } else if (bank == 'L') {
            *line = pin;
            *chip_fd = open_chip_by_label("1f02c00");
        } else {
            errno = EINVAL;
            return -1;
        }
        return *chip_fd < 0 ? -1 : 0;
    }
    errno = EINVAL;
    return -1;
}

int gpio_open(const char *spec, bool output, bool active_low, int debounce_ms,
              const char *what)
{
    int chip;
    unsigned line;
    if (resolve(spec, &chip, &line) < 0) {
        if (errno == EINVAL)
            LOGE("gpio: %s GPIO '%s': not a pin name such as PA6, or gpiochipN:LINE\n",
                 what, spec);
        else
            LOGE("gpio: %s GPIO '%s': %s\n", what, spec, strerror(errno));
        return -1;
    }

    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = line;
    req.num_lines  = 1;
    snprintf(req.consumer, sizeof(req.consumer), "usrp-rc %s", what);
    req.config.flags = output ? GPIO_V2_LINE_FLAG_OUTPUT : GPIO_V2_LINE_FLAG_INPUT;
    if (active_low)
        req.config.flags |= GPIO_V2_LINE_FLAG_ACTIVE_LOW;
    /* An input with nothing connected reads inactive: no carrier keys the transmitter. */
    if (!output)
        req.config.flags |= active_low ? GPIO_V2_LINE_FLAG_BIAS_PULL_UP
                                       : GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
    if (output) {
        /* Inactive from the start: the transmitter stays off. */
        req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        req.config.attrs[0].attr.values = 0;
        req.config.attrs[0].mask = 1;
        req.config.num_attrs = 1;
    } else if (debounce_ms > 0) {
        req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_DEBOUNCE;
        req.config.attrs[0].attr.debounce_period_us = (uint32_t)debounce_ms * 1000u;
        req.config.attrs[0].mask = 1;
        req.config.num_attrs = 1;
    }
    int rc = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req);
    int err = errno;
    close(chip);
    if (rc < 0) {
        LOGE("gpio: %s GPIO '%s' (line %u): %s\n", what, spec, line, strerror(err));
        return -1;
    }
    return req.fd;
}

int gpio_get(int fd)
{
    struct gpio_v2_line_values v = {.mask = 1};
    if (ioctl(fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) < 0)
        return -1;
    return (int)(v.bits & 1);
}

int gpio_set(int fd, bool active)
{
    struct gpio_v2_line_values v = {.bits = active ? 1 : 0, .mask = 1};
    return ioctl(fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &v);
}

void gpio_close(int fd)
{
    if (fd >= 0) {
        gpio_set(fd, false);
        close(fd);
    }
}
