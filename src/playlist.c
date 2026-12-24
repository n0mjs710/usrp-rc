#include "playlist.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

static play_item_t *add(playlist_t *l, item_type_t type, size_t n)
{
    if (l->nitems >= l->cap) {
        l->cap   = l->cap ? l->cap * 2 : 16;
        l->items = xrealloc(l->items, (size_t)l->cap * sizeof(*l->items));
    }
    play_item_t *it = &l->items[l->nitems++];
    *it = (play_item_t){.type = type, .n = n, .gain = 1.0};
    l->n += n;
    return it;
}

void playlist_silence(playlist_t *l, size_t n)
{
    if (n)
        add(l, ITEM_SILENCE, n);
}

void playlist_clip(playlist_t *l, const int16_t *samples, size_t n, double level)
{
    if (!n)
        return;
    play_item_t *it = add(l, ITEM_CLIP, n);
    it->clip.samples = samples;
    it->clip.level   = level;
}

void playlist_word(playlist_t *l, const word_t *w, int clock, double level)
{
    size_t n = lpc_length(lpc_chip_length(w->data, w->len), clock);
    play_item_t *it = add(l, ITEM_WORD, n);
    it->word.word  = w;
    it->word.clock = clock;
    it->word.level = w->peak ? level * WORD_PEAK / (w->peak / 10000.0) : 0.0;
}

void playlist_own(playlist_t *l, int16_t *samples, size_t n)
{
    if (!samples || !n) {
        free(samples);
        return;
    }
    playlist_clip(l, samples, n, 1.0);
    l->items[l->nitems - 1].clip.own = samples;
}

void playlist_tone(playlist_t *l, double freq1, double freq2, size_t n, double amp)
{
    if (freq1 <= 0 && freq2 <= 0)
        playlist_silence(l, n);
    else if (n)
        add(l, ITEM_TONE, n)->tone = (tone_t){.freq1 = freq1, .freq2 = freq2, .amp = amp, .ducked = amp};
}

void playlist_ducking_tone(playlist_t *l, double freq, size_t n, double amp, double ducked)
{
    if (n)
        add(l, ITEM_TONE, n)->tone = (tone_t){.freq1 = freq, .amp = amp, .ducked = ducked};
}

void playlist_dtmf(playlist_t *l, const char *keys, int lead_ms, int tone_ms, int gap_ms,
                   int trail_ms, double amp)
{
    playlist_silence(l, (size_t)AUDIO_MS(lead_ms));
    for (const char *k = keys; *k; k++) {
        double row, col;
        if (!tone_dtmf_freqs(*k, &row, &col))
            continue;
        playlist_tone(l, row, col, (size_t)AUDIO_MS(tone_ms), amp);
        if (k[1])
            playlist_silence(l, (size_t)AUDIO_MS(gap_ms));
    }
    playlist_silence(l, (size_t)AUDIO_MS(trail_ms));
}

void playlist_append(playlist_t *dst, playlist_t *src)
{
    for (int i = 0; i < src->nitems; i++)
        *add(dst, src->items[i].type, src->items[i].n) = src->items[i];
    free(src->items);
    *src = (playlist_t){0};
}

void playlist_gain(playlist_t *l, double gain)
{
    for (int i = 0; i < l->nitems; i++)
        l->items[i].gain *= gain;
}

void playlist_duck(playlist_t *l, bool on)
{
    l->duck.on = on;
    /* With no tone sounding there is nothing to ramp. */
    if (l->at >= l->nitems || l->items[l->at].type != ITEM_TONE || l->at_pos == 0)
        l->duck.at = on;
}

size_t playlist_take(playlist_t *l, int16_t *out, size_t n)
{
    size_t done = 0;
    while (done < n && l->at < l->nitems) {
        const play_item_t *it = &l->items[l->at];
        size_t take = it->n - l->at_pos;
        if (take > n - done)
            take = n - done;
        int16_t *o = out + done;

        switch (it->type) {
        case ITEM_SILENCE:
            memset(o, 0, take * sizeof(*o));
            break;
        case ITEM_CLIP:
            memcpy(o, it->clip.samples + l->at_pos, take * sizeof(*o));
            pcm_scale(o, take, it->clip.level);
            break;
        case ITEM_WORD:
            if (l->at_pos == 0)
                lpc_start(&l->voice, it->word.word->data, it->word.word->len, it->word.clock);
            lpc_next(&l->voice, o, take, it->word.level);
            break;
        case ITEM_TONE:
            if (l->at_pos == 0)
                tone_start(&l->tone, &it->tone, it->n);
            tone_next(&l->tone, &l->duck, o, take);
            break;
        }
        pcm_scale(o, take, it->gain);

        done      += take;
        l->at_pos += take;
        if (l->at_pos == it->n) {
            l->at++;
            l->at_pos = 0;
        }
    }
    l->pos += done;
    return done;
}

void playlist_rewind(playlist_t *l)
{
    l->pos = l->at_pos = 0;
    l->at  = 0;
}

void playlist_clear(playlist_t *l)
{
    for (int i = 0; i < l->nitems; i++)
        if (l->items[i].type == ITEM_CLIP)
            free(l->items[i].clip.own);
    free(l->items);
    *l = (playlist_t){0};
}

int16_t *playlist_flatten(playlist_t *l, size_t *n)
{
    *n = playlist_left(l);
    int16_t *out = *n ? xrealloc(NULL, *n * sizeof(*out)) : NULL;
    playlist_take(l, out, *n);
    playlist_clear(l);
    return out;
}
