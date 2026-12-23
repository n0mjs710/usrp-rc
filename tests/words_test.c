/* The stock voice: the table's order, lengths and peaks, and the engine under it.
 * --peaks prints the peak of each word instead, for tools/words.py. */

#include "test.h"
#include "../src/lpc.h"
#include "../src/words.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The wave between x[k] and x[k + 1], at q eighths of the way: a windowed sinc. */
static double between(const int16_t *x, size_t n, size_t k, int q)
{
    static double h[8][16];
    if (h[1][0] == 0.0)
        for (int f = 1; f < 8; f++)
            for (int i = 0; i < 16; i++) {
                double t = f / 8.0 - (i - 7);
                h[f][i] = sin(M_PI * t) / (M_PI * t) * (0.5 + 0.5 * cos(M_PI * t / 9.0));
            }
    double sum = 0.0;
    for (size_t i = 0; i < 16; i++)
        if (k + i >= 7 && k + i - 7 < n)
            sum += x[k + i - 7] * h[q][i];
    return fabs(sum);
}

/* A word's peak in 1/10000 of the DAC's full scale. It is the peak of the wave, not of its
 * samples: where the samples fall changes with voice_clock. */
static int peak(const word_t *w)
{
    static int16_t x[40000];
    size_t n = lpc_length(lpc_chip_length(w->data, w->len), 8000);
    lpc_voice_t v;
    lpc_start(&v, w->data, w->len, 8000);
    lpc_next(&v, x, n, 0.25);
    int top = 0;
    for (size_t k = 0; k < n; k++)
        top = abs(x[k]) > top ? abs(x[k]) : top;
    double most = top;
    for (size_t k = 0; k + 1 < n; k++) {
        if (abs(x[k]) < top / 2 && abs(x[k + 1]) < top / 2)
            continue;
        for (int q = 1; q < 8; q++)
            most = fmax(most, between(x, n, k, q));
    }
    return (int)lround(most / 32767.0 / 0.25 * 10000.0);
}

int main(int argc, char *argv[])
{
    if (argc > 1 && strcmp(argv[1], "--peaks") == 0) {
        for (int i = 0; i < WORDS_N; i++)
            printf("%s %d\n", WORDS[i].name, peak(&WORDS[i]));
        return 0;
    }

    printf("[1] the table\n");
    int unsorted = 0, lengths = 0, peaks = 0;
    for (int i = 0; i < WORDS_N; i++) {
        const word_t *w = &WORDS[i];
        unsorted += i > 0 && strcmp(WORDS[i - 1].name, w->name) >= 0;
        peaks    += peak(w) != w->peak;
        lengths  += lpc_chip_length(w->data, w->len) != lpc_chip_run(w->data, w->len);
    }
    check(WORDS_N > 1000 && unsorted == 0, "%d words, sorted, no name twice", WORDS_N);
    check(peaks == 0, "every peak is the word's own (%d are not: run tools/words.py)", peaks);
    check(lengths == 0, "the length from the frames is what the chip makes (%d are not)", lengths);

    printf("[2] the engine\n");
    static const int CLOCKS[] = {LPC_CLOCK_MIN, 8240, LPC_CLOCK_MAX};
    const word_t *w = &WORDS[WORDS_N / 2];
    static int16_t a[40000], b[40000];
    for (int c = 0; c < 3; c++) {
        size_t n = lpc_length(lpc_chip_length(w->data, w->len), CLOCKS[c]);
        lpc_voice_t v;
        lpc_start(&v, w->data, w->len, CLOCKS[c]);
        lpc_next(&v, a, n, 0.5);
        lpc_start(&v, w->data, w->len, CLOCKS[c]);
        for (size_t k = 0; k < n; k += 7)
            lpc_next(&v, b + k, n - k < 7 ? n - k : 7, 0.5);
        double end = 0.0;
        for (size_t i = n - 40; i < n; i++)
            end = fmax(end, abs(a[i]));
        check(memcmp(a, b, n * sizeof(*a)) == 0 && end < 1000, "%s at %d Hz: %zu samples, the same in any size taken, "
              "and it ends quietly", w->name, CLOCKS[c], n);
    }
    return test_done("words test");
}
