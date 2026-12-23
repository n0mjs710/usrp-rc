#include "vocab.h"
#include "log.h"
#include "util.h"
#include "audio.h"
#include "playlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>

struct vocab_cache {
    vocab_clip_t *clips;
    int           n;
    int           cap;
};

static uint32_t rd_u32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd_u16le(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

/* Parse a canonical PCM WAV file. Returns malloc'd int16 samples (mono) via
 * *out, sample count via *out_n. Returns 0 on success, -1 on error. */
static int load_wav(const char *path, int16_t **out, size_t *out_n)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return -1;

    uint8_t hdr[12];
    if (fread(hdr, 1, 12, fp) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        fclose(fp);
        return -1;
    }

    uint16_t channels = 0, bits = 0;
    uint32_t rate = 0;
    int16_t *samples = NULL;
    size_t   nsamples = 0;
    int      have_fmt = 0, have_data = 0;

    for (;;) {
        uint8_t chdr[8];
        if (fread(chdr, 1, 8, fp) != 8)
            break;
        uint32_t csize = rd_u32le(chdr + 4);

        if (memcmp(chdr, "fmt ", 4) == 0) {
            uint8_t fmt[16];
            if (csize < 16 || fread(fmt, 1, 16, fp) != 16) { fclose(fp); free(samples); return -1; }
            channels = rd_u16le(fmt + 2);
            rate     = rd_u32le(fmt + 4);
            bits     = rd_u16le(fmt + 14);
            have_fmt = 1;
            if (csize > 16)
                fseek(fp, (long)(csize - 16), SEEK_CUR);
            if (csize & 1) fseek(fp, 1, SEEK_CUR);
        } else if (memcmp(chdr, "data", 4) == 0) {
            if (!have_fmt || channels != 1 || bits != 16 || have_data) {
                fseek(fp, (long)csize + (long)(csize & 1), SEEK_CUR);
                continue;
            }
            if (csize / 2 > (uint32_t)MESSAGE_MAX_SECONDS * AUDIO_RATE) {
                LOGE("vocab: %s: %u s long, the limit is %d s\n",
                     path, csize / 2 / AUDIO_RATE, MESSAGE_MAX_SECONDS);
                fclose(fp);
                free(samples);
                return -1;
            }
            nsamples = csize / 2;
            samples = malloc(nsamples * sizeof(int16_t));
            if (!samples) { fclose(fp); return -1; }
            uint8_t *raw = malloc(csize);
            if (!raw || fread(raw, 1, csize, fp) != csize) {
                free(raw); free(samples); fclose(fp); return -1;
            }
            for (size_t i = 0; i < nsamples; i++)
                samples[i] = (int16_t)rd_u16le(raw + i * 2);
            free(raw);
            have_data = 1;
            if (csize & 1) fseek(fp, 1, SEEK_CUR);
        } else {
            fseek(fp, (long)csize + (long)(csize & 1), SEEK_CUR);
        }
    }
    fclose(fp);

    if (!have_fmt || !have_data) {
        free(samples);
        return -1;
    }
    if (rate != AUDIO_RATE) {
        LOGW("vocab: %s: sample rate %u Hz != %d Hz — load anyway (unresampled)\n",
                path, rate, AUDIO_RATE);
    }

    *out    = samples;
    *out_n  = nsamples;
    return 0;
}

/* The clips are kept sorted by name, so a lookup is a binary search. */
static int by_name(const void *a, const void *b)
{
    return strcmp(((const vocab_clip_t *)a)->name, ((const vocab_clip_t *)b)->name);
}

/* The clip named `name` (upper case) among the first n, or NULL. */
static vocab_clip_t *find(const struct vocab_cache *vc, int n, const char *name)
{
    vocab_clip_t key;
    snprintf(key.name, sizeof(key.name), "%s", name);
    return n == 0 ? NULL : bsearch(&key, vc->clips, (size_t)n, sizeof(vocab_clip_t), by_name);
}

static void load_dir(struct vocab_cache *vc, const char *dir)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    int earlier = vc->n;   /* the clips of earlier directories, sorted */

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (len < 5 || strcasecmp(ent->d_name + len - 4, ".wav") != 0)
            continue;

        char name[64] = {0};
        size_t namelen = len - 4;
        if (namelen >= sizeof(name))
            namelen = sizeof(name) - 1;
        for (size_t i = 0; i < namelen; i++)
            name[i] = (char)toupper((unsigned char)ent->d_name[i]);

        if (find(vc, earlier, name))
            continue;   /* earlier directory already provided this clip */

        char path[768];
        int w = snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
        if (w < 0 || (size_t)w >= sizeof(path)) {
            LOGE("vocab: path too long: %s/%s\n", dir, ent->d_name);
            continue;
        }

        int16_t *samples;
        size_t   n;
        if (load_wav(path, &samples, &n) != 0) {
            LOGE("vocab: failed to load %s\n", path);
            continue;
        }

        if (vc->n >= vc->cap) {
            int new_cap = vc->cap ? vc->cap * 2 : 256;
            vc->clips = xrealloc(vc->clips, (size_t)new_cap * sizeof(vocab_clip_t));
            vc->cap   = new_cap;
        }
        vocab_clip_t *c = &vc->clips[vc->n++];
        memcpy(c->name, name, sizeof(c->name));   /* name[] is already NUL-padded */
        c->samples = samples;
        c->n       = n;
        c->word    = NULL;
    }
    closedir(d);

    /* Two files of one name in one directory differ only in case: one is kept. */
    qsort(vc->clips, (size_t)vc->n, sizeof(vocab_clip_t), by_name);
    int kept = 0;
    for (int i = 0; i < vc->n; i++) {
        if (kept && strcmp(vc->clips[kept - 1].name, vc->clips[i].name) == 0) {
            LOGW("vocab: %s: two clips named %s, one kept\n", dir, vc->clips[i].name);
            free(vc->clips[i].samples);
            continue;
        }
        vc->clips[kept++] = vc->clips[i];
    }
    vc->n = kept;
}

int vocab_cache_create(vocab_cache_t **out, const char *const *dirs, int ndirs)
{
    struct vocab_cache *vc = calloc(1, sizeof(*vc));
    if (!vc)
        return -1;

    for (int i = 0; i < ndirs; i++)
        load_dir(vc, dirs[i]);

    LOGI("vocab: %d stock words, %d site clips\n", WORDS_N, vc->n);
    *out = vc;
    return 0;
}

static int word_by_name(const void *key, const void *w)
{
    return strcmp(key, ((const word_t *)w)->name);
}

bool vocab_find(const vocab_cache_t *vc, const char *name, vocab_clip_t *out)
{
    if (!name)
        return false;
    vocab_clip_t c = {0};
    for (size_t i = 0; name[i] && i < sizeof(c.name) - 1; i++)
        c.name[i] = (char)toupper((unsigned char)name[i]);

    const vocab_clip_t *site = vc && vc->n ? find(vc, vc->n, c.name) : NULL;
    if (site)
        c = *site;
    else
        c.word = bsearch(c.name, WORDS, (size_t)WORDS_N, sizeof(word_t), word_by_name);
    if (!site && !c.word)
        return false;
    *out = c;
    return true;
}

const char *vocab_site_name(const vocab_cache_t *vc, int i)
{
    return vc && i < vc->n ? vc->clips[i].name : NULL;
}

static void wr_le(uint8_t *p, uint32_t v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

int vocab_export(const char *dir, int clock)
{
    for (int i = 0; i < WORDS_N; i++) {
        playlist_t l = {0};
        size_t n;
        playlist_word(&l, &WORDS[i], clock, 1.0);
        int16_t *samples = playlist_flatten(&l, &n);

        uint8_t h[44] = "RIFF....WAVEfmt ";
        uint32_t bytes = (uint32_t)(n * 2);
        wr_le(h + 4, bytes + 36, 4);
        wr_le(h + 16, 16, 4);
        wr_le(h + 20, 1, 2);                /* PCM */
        wr_le(h + 22, 1, 2);                /* mono */
        wr_le(h + 24, AUDIO_RATE, 4);
        wr_le(h + 28, AUDIO_RATE * 2, 4);
        wr_le(h + 32, 2, 2);
        wr_le(h + 34, 16, 2);
        memcpy(h + 36, "data", 4);
        wr_le(h + 40, bytes, 4);

        char path[768];
        int w = snprintf(path, sizeof(path), "%s/%s.wav", dir, WORDS[i].name);
        FILE *fp = w > 0 && (size_t)w < sizeof(path) ? fopen(path, "wb") : NULL;
        bool ok = fp && fwrite(h, 1, sizeof(h), fp) == sizeof(h);
        for (size_t k = 0; ok && k < n; k++) {
            uint8_t s[2];
            wr_le(s, (uint16_t)samples[k], 2);
            ok = fwrite(s, 1, 2, fp) == 2;
        }
        free(samples);
        if (fp && fclose(fp) != 0)
            ok = false;
        if (!ok) {
            LOGE("vocab: cannot write %s: %s\n", path, strerror(errno));
            return -1;
        }
    }
    LOGI("vocab: %d stock words written to %s\n", WORDS_N, dir);
    return 0;
}

void vocab_cache_destroy(vocab_cache_t *vc)
{
    if (!vc)
        return;
    for (int i = 0; i < vc->n; i++)
        free(vc->clips[i].samples);
    free(vc->clips);
    free(vc);
}
