#include "log.h"

#include <stdarg.h>
#include <strings.h>

log_level_t g_log_level = LOG_LEVEL_INFO;

static void (*s_sink)(void *arg, const char *text);
static void *s_sink_arg;

void log_set_sink(void (*sink)(void *arg, const char *text), void *arg)
{
    s_sink = sink;
    s_sink_arg = arg;
}

static _Thread_local void (*t_capture)(void *arg, log_level_t level, const char *text);
static _Thread_local void *t_capture_arg;

void log_capture(void (*fn)(void *arg, log_level_t level, const char *text), void *arg)
{
    t_capture = fn;
    t_capture_arg = arg;
}

void log_print(log_level_t level, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (t_capture) {
        char text[1024];
        vsnprintf(text, sizeof(text), fmt, ap);
        va_end(ap);
        t_capture(t_capture_arg, level, text);
        return;
    }
    if (s_sink && level <= LOG_LEVEL_INFO) {
        char text[512];
        va_list copy;
        va_copy(copy, ap);
        int n = vsnprintf(text, sizeof(text), fmt, copy);
        va_end(copy);
        if (n >= (int)sizeof(text))
            text[sizeof(text) - 2] = '\n';   /* cut short, still one line */
        s_sink(s_sink_arg, text);
    }
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static bool s_fixed;

void log_fix_level(log_level_t level)
{
    g_log_level = level;
    s_fixed = true;
}

bool log_set_level(const char *name)
{
    static const char *const NAMES[] = {"error", "warn", "info", "debug"};
    for (int i = 0; i < 4; i++) {
        if (strcasecmp(name, NAMES[i]) == 0) {
            if (!s_fixed)
                g_log_level = (log_level_t)i;
            return true;
        }
    }
    return false;
}
