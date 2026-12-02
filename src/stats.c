#include "stats.h"
#include "log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    long   keyups;
    double seconds;
} count_t;

static const char *const NAMES[2] = {"local", "link"};

struct stats {
    count_t count[2];   /* by source: local, link */
    char   *path;
    bool    dirty;
};

static void load(stats_t *s)
{
    FILE *fp = fopen(s->path, "r");
    if (!fp) {
        if (errno != ENOENT)
            LOGW("stats: can't read %s: %s\n", s->path, strerror(errno));
        return;
    }
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        char name[16];
        count_t c;
        if (sscanf(line, "%15s %ld %lf", name, &c.keyups, &c.seconds) != 3
            || c.keyups < 0 || !(c.seconds >= 0.0))
            continue;
        for (int i = 0; i < 2; i++)
            if (strcmp(name, NAMES[i]) == 0)
                s->count[i] = c;
    }
    fclose(fp);
}

int stats_create(stats_t **out, const char *path)
{
    stats_t *s = calloc(1, sizeof(*s));
    if (!s)
        return -1;
    if (path && path[0]) {
        s->path = strdup(path);
        load(s);
    }
    *out = s;
    return 0;
}

void stats_destroy(stats_t *s)
{
    if (!s)
        return;
    free(s->path);
    free(s);
}

void stats_record(stats_t *s, bool link, double seconds)
{
    s->count[link].keyups++;
    s->count[link].seconds += seconds;
    s->dirty = true;
}

void stats_reset(stats_t *s)
{
    memset(s->count, 0, sizeof(s->count));
    s->dirty = true;
    stats_save(s);
}

long stats_keyups(const stats_t *s, bool link)
{
    return s->count[link].keyups;
}

double stats_seconds(const stats_t *s, bool link)
{
    return s->count[link].seconds;
}

int stats_save(stats_t *s)
{
    if (!s->path || !s->dirty)
        return 0;

    /* Temp file and rename, so a power failure leaves the old file or the new one. */
    char tmp[4096];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", s->path) >= (int)sizeof(tmp))
        return -1;
    FILE *fp = fopen(tmp, "w");
    if (!fp) {
        LOGW("stats: can't write %s: %s\n", tmp, strerror(errno));
        return -1;
    }
    fprintf(fp, "# usrp-rc usage since the last reset: source keyups seconds\n");
    for (int i = 0; i < 2; i++)
        fprintf(fp, "%s %ld %.1f\n", NAMES[i], s->count[i].keyups, s->count[i].seconds);
    bool ok = fflush(fp) == 0 && fsync(fileno(fp)) == 0;
    ok = fclose(fp) == 0 && ok;
    if (!ok || rename(tmp, s->path) != 0) {
        LOGW("stats: can't save %s: %s\n", s->path, strerror(errno));
        unlink(tmp);
        return -1;
    }
    s->dirty = false;
    return 0;
}
