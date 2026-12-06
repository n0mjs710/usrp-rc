#pragma once

/* GPIO lines through the kernel character device (uAPI v2), no library. The kernel
 * applies the polarity and the input debounce, so values here are logical: true is
 * active. An input is pulled to its inactive level, so an open input is inactive. */

#include <stdbool.h>

/* pin: an Allwinner H3 pin name in banks A to G, such as PA6.
 * Returns the line fd, or -1 on error, logged. */
int  gpio_open(const char *pin, bool output, bool active_low, int debounce_ms,
               const char *what);
int  gpio_get(int fd);              /* 1, 0, or -1 on error */
int  gpio_set(int fd, bool active);
void gpio_close(int fd);
