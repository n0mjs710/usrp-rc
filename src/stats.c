#include "stats.h"
#include "log.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    long   keyups;
    double seconds;
} count_t;

static const char *const NAMES[2] = {"local", "link"};

/* The file is written on a thread of its own: an fsync on an SD card can take longer
 * than the audio can wait. The thread does no logging (the log also feeds the control
 * terminal); it hands back an errno, and the main thread logs it. */
struct stats {
    count_t count[2];   /* by source: local, link */
    char   *path;
    bool    dirty;

    pthread_t       writer;
    bool            writer_up;
    pthread_mutex_t mu;           /* guards everything below */
    pthread_cond_t  cv;
    char            text[256];    /* the next file, waiting for the writer */
    bool            pending;
    bool            quit;
    unsigned        posted, done; /* saves handed over, saves finished */
    int             err;          /* errno of the last finished save, 0 = saved */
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
    pthread_mutex_init(&s->mu, NULL);
    pthread_cond_init(&s->cv, NULL);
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
    if (s->writer_up) {
        /* A save handed over still finishes. */
        pthread_mutex_lock(&s->mu);
        s->quit = true;
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->mu);
        pthread_join(s->writer, NULL);
    }
    pthread_cond_destroy(&s->cv);
    pthread_mutex_destroy(&s->mu);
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
    stats_save_async(s);
}

long stats_keyups(const stats_t *s, bool link)
{
    return s->count[link].keyups;
}

double stats_seconds(const stats_t *s, bool link)
{
    return s->count[link].seconds;
}

/* Temp file and rename, so a power failure leaves the old file or the new one.
 * Returns 0 or an errno. */
static int write_file(const char *path, const char *text)
{
    char tmp[4096];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
        return ENAMETOOLONG;
    FILE *fp = fopen(tmp, "w");
    if (!fp)
        return errno;
    bool ok = fputs(text, fp) >= 0 && fflush(fp) == 0 && fsync(fileno(fp)) == 0;
    int err = ok ? 0 : errno;
    if (fclose(fp) != 0 && !err)
        err = errno;
    if (!err && rename(tmp, path) != 0)
        err = errno;
    if (err)
        unlink(tmp);
    return err;
}

static void *writer_main(void *arg)
{
    stats_t *s = arg;
    pthread_mutex_lock(&s->mu);
    for (;;) {
        while (!s->pending && !s->quit)
            pthread_cond_wait(&s->cv, &s->mu);
        if (!s->pending)
            break;
        char text[sizeof(s->text)];
        memcpy(text, s->text, sizeof(text));
        unsigned seq = s->posted;
        s->pending = false;
        pthread_mutex_unlock(&s->mu);
        int err = write_file(s->path, text);
        pthread_mutex_lock(&s->mu);
        s->err = err;
        s->done = seq;
        pthread_cond_broadcast(&s->cv);
    }
    pthread_mutex_unlock(&s->mu);
    return NULL;
}

/* The result of the last save the writer finished, logged here; a failed one is tried
 * again at the next save. Called with the lock held. */
static int take_result(stats_t *s)
{
    int err = s->err;
    s->err = 0;
    if (err) {
        LOGW("stats: can't save %s: %s\n", s->path, strerror(err));
        s->dirty = true;
    }
    return err;
}

/* Hands the figures to the writer; returns the save's number, 0 if nothing to save. */
static unsigned post(stats_t *s)
{
    if (!s->path)
        return 0;
    pthread_mutex_lock(&s->mu);
    take_result(s);
    if (!s->dirty) {
        pthread_mutex_unlock(&s->mu);
        return 0;
    }
    int n = snprintf(s->text, sizeof(s->text),
                     "# usrp-rc usage since the last reset: source keyups seconds\n");
    for (int i = 0; i < 2; i++)
        n += snprintf(s->text + n, sizeof(s->text) - (size_t)n, "%s %ld %.1f\n",
                      NAMES[i], s->count[i].keyups, s->count[i].seconds);
    if (!s->writer_up)
        s->writer_up = pthread_create(&s->writer, NULL, writer_main, s) == 0;
    if (!s->writer_up) {
        /* No thread: write it here, late audio and all. */
        s->err = write_file(s->path, s->text);
        s->done = ++s->posted;
    } else {
        s->pending = true;
        ++s->posted;
        pthread_cond_signal(&s->cv);
    }
    s->dirty = false;
    unsigned seq = s->posted;
    pthread_mutex_unlock(&s->mu);
    return seq;
}

void stats_save_async(stats_t *s)
{
    post(s);
}

int stats_save(stats_t *s)
{
    /* A save already on the writer finishes first: its result decides what is left. */
    pthread_mutex_lock(&s->mu);
    while (s->done != s->posted)
        pthread_cond_wait(&s->cv, &s->mu);
    pthread_mutex_unlock(&s->mu);
    unsigned seq = post(s);
    if (!seq)
        return 0;
    pthread_mutex_lock(&s->mu);
    while (s->done != seq)
        pthread_cond_wait(&s->cv, &s->mu);
    int err = take_result(s);
    pthread_mutex_unlock(&s->mu);
    return err ? -1 : 0;
}
