/* Hardware loop test for the codec interface, not part of `make check`.
 *
 * Plays a 1 kHz tone and a generated 100 Hz CTCSS tone through the transmit chain to
 * the codec, and reads the codec input back through the receive chain with CTCSS
 * decode. Set the codec's input to its own output first (H3: amixer sset Mixer cap,
 * Mic1 nocap), or connect output to input with a cable. Then a reverse burst, and the
 * 100 Hz phase of the raw input block by block, to see the -120 degree step.
 *
 *   build/tests/codec_loop [hw:0,0] */

#include "../src/fm_dsp.h"
#include "../src/pcm.h"
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>

static double tone_phase(const int16_t *x, int n, double hz, long start, double *amp)
{
    double re = 0, im = 0;
    for (int i = 0; i < n; i++) {
        double w = 2 * M_PI * hz * (double)(start + i) / FM_RATE;
        re += x[i] * cos(w);
        im -= x[i] * sin(w);
    }
    *amp = 2.0 * sqrt(re * re + im * im) / n / 32767.0;
    return atan2(im, re) * 180.0 / M_PI;
}

int main(int argc, char **argv)
{
    const char *dev = argc > 1 ? argv[1] : "hw:0,0";
    pcm_t cap, play;
    if (pcm_open(&cap, dev, true, FM_RATE, 1, FM_BLOCK, 4, 0) < 0 ||
        pcm_open(&play, dev, false, FM_RATE, 1, FM_BLOCK, 4, 2 * FM_BLOCK) < 0)
        return 1;

    fm_tx_config_t tc = {.flat = true, .preemphasis = false, .tone_hz = 100.0,
                         .tone_level = 0.1, .reverse_deg = -120.0, .gain = 1.0};
    fm_rx_config_t rc = {.discriminator = true, .tone_hz = 100.0, .tone_open = 0.3,
                         .tone_close = 0.15, .gain = 1.0};
    fm_tx_t tx;
    fm_rx_t rx;
    fm_tx_init(&tx, &tc);
    fm_rx_init(&rx, &rc);

    int16_t in[FM_BLOCK], out[FM_BLOCK], frame[FM_FRAME], voice[FM_FRAME];
    double ph = 0, prev = 0;
    long t = 0;
    int fill = 0, block = 0, detected = -1;
    double vsum = 0;
    int vn = 0;
    const int REVERSE_AT = 100, END = 130;

    while (block < END) {
        struct pollfd p = {.fd = cap.fd, .events = POLLIN};
        poll(&p, 1, 100);
        int n = pcm_read(&cap, in + fill, FM_BLOCK - fill);
        if (n <= 0)
            continue;
        fill += n;
        if (fill < FM_BLOCK)
            continue;
        fill = 0;

        fm_rx_status_t st;
        fm_rx_process(&rx, in, frame, &st);
        if (st.tone && detected < 0)
            detected = block * 20;
        if (block >= 50 && block < REVERSE_AT)
            for (int j = 0; j < FM_FRAME; j++, vn++)
                vsum += (double)frame[j] * frame[j];

        double amp, phase = tone_phase(in, FM_BLOCK, 100.0, t, &amp);
        double step = fmod(phase - prev + 540.0, 360.0) - 180.0;
        if (block >= REVERSE_AT - 3 && block <= REVERSE_AT + 6)
            printf("block %3d  100 Hz in: level %.4f  phase step %+6.1f deg\n",
                   block, amp, step);
        prev = phase;
        t += FM_BLOCK;

        for (int j = 0; j < FM_FRAME; j++, ph += 2 * M_PI * 1000.0 / 8000.0)
            voice[j] = (int16_t)lrint(0.3 * 32767.0 * sin(ph));
        fm_tx_process(&tx, voice, block >= REVERSE_AT ? FM_TONE_REVERSE : FM_TONE_ON, out);
        pcm_write(&play, out, FM_BLOCK);
        block++;
    }
    double voice_db = 20 * log10(sqrt(vsum / vn) / (0.3 * 32767.0 / sqrt(2.0)));
    printf("CTCSS 100.0 Hz decoded at %d ms, fraction %.2f\n", detected, rx.tone_frac);
    printf("1 kHz through the loop: %.1f dB\n", voice_db);
    printf("xruns: capture %u, playback %u\n", cap.xruns, play.xruns);
    pcm_close(&cap);
    pcm_close(&play);
    return 0;
}
