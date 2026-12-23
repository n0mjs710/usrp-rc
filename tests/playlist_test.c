/* The playlist: the samples must not depend on how many are taken at a time. */

#include "test.h"
#include "../src/playlist.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int16_t s_clip[1000];

static playlist_t sample_list(void)
{
    playlist_t l = {0};
    playlist_silence(&l, 37);
    playlist_clip(&l, s_clip, 1000, 0.7);
    playlist_tone(&l, 440.0, 660.0, 805, 0.5);
    playlist_dtmf(&l, "1?D", 10, 50, 40, 20, 0.4);
    playlist_tone(&l, 1000.0, 0.0, 30, 0.9);   /* shorter than its own ramps */
    int16_t *own = malloc(200 * sizeof(*own));
    for (int i = 0; i < 200; i++)
        own[i] = (int16_t)(i * 100);
    playlist_own(&l, own, 200);
    playlist_gain(&l, 0.8);
    return l;
}

int main(void)
{
    for (int i = 0; i < 1000; i++)
        s_clip[i] = (int16_t)(20000.0 * sin(i * 0.3));

    printf("[1] taken in any size, the same samples\n");
    size_t n;
    playlist_t l = sample_list();
    size_t want = 37 + 1000 + 805 + 8 * (10 + 50 + 40 + 50 + 20) + 30 + 200;
    check(l.n == want, "the length is known before it plays (%zu)", l.n);
    int16_t *all = playlist_flatten(&l, &n);
    check(n == want && !l.items && !l.n, "flatten gives it all, and leaves an empty list");
    static const size_t SIZES[] = {1, 7, 160, 999};
    for (size_t s = 0; s < sizeof(SIZES) / sizeof(SIZES[0]); s++) {
        l = sample_list();
        int16_t *got = calloc(n + 1000, sizeof(*got));
        size_t done = 0, k;
        while ((k = playlist_take(&l, got + done, SIZES[s])) > 0)
            done += k;
        check(done == n && memcmp(got, all, n * sizeof(*got)) == 0, "%zu at a time", SIZES[s]);
        free(got);
        playlist_clear(&l);
    }

    printf("[2] rewind, append, empty\n");
    l = sample_list();
    int16_t *got = calloc(2 * n, sizeof(*got));
    playlist_take(&l, got, 1500);   /* into the tone */
    playlist_rewind(&l);
    check(playlist_left(&l) == n && playlist_take(&l, got, n) == n
          && memcmp(got, all, n * sizeof(*got)) == 0, "a rewound list plays again the same");
    playlist_rewind(&l);
    playlist_take(&l, got, 100);
    playlist_t more = sample_list();
    playlist_append(&l, &more);
    check(more.n == 0 && !more.items && playlist_left(&l) == 2 * n - 100, "append moves the items");
    playlist_take(&l, got + 100, 2 * n - 100);
    check(memcmp(got, all, n * sizeof(*got)) == 0 && memcmp(got + n, all, n * sizeof(*got)) == 0,
          "... and does not disturb the one playing");
    check(playlist_take(&l, got, 10) == 0, "nothing left");
    playlist_clear(&l);
    playlist_own(&l, NULL, 0);
    playlist_tone(&l, 440.0, 0.0, 0, 0.5);
    playlist_silence(&l, 0);
    check(l.nitems == 0 && !playlist_flatten(&l, &n), "nothing added, nothing to play");

    printf("[3] ducking\n");
    static int16_t d[4000];
    playlist_ducking_tone(&l, 700.0, 4000, 0.9, 0.3);
    playlist_duck(&l, false);
    playlist_take(&l, d, 1003);
    playlist_duck(&l, true);
    playlist_take(&l, d + 1003, 997);
    playlist_duck(&l, false);
    playlist_take(&l, d + 2000, 2000);
    int before = 0, during = 0, after = 0, step = 0, most = 0;
    for (int i = 100; i < 3900; i++) {
        int *w = i < 1003 ? &before : i >= 1043 && i < 2000 ? &during : i >= 2040 ? &after : &most;
        *w = abs(d[i]) > *w ? abs(d[i]) : *w;
        step = abs(d[i] - d[i - 1]) > step ? abs(d[i] - d[i - 1]) : step;
    }
    check(abs(before - 29490) < 300 && abs(after - 29490) < 300 && abs(during - 9830) < 100,
          "0.9, 0.3 while ducked, 0.9 again (%d %d %d)", before, during, after);
    check(step < 29490 * 0.56, "no jump at either change (steepest step %d)", step);   /* the sine's own: 0.55 */
    playlist_clear(&l);

    free(got);
    free(all);
    return test_done("playlist test");
}
