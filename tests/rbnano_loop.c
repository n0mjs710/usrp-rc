/* Hardware loop test for the rb-nano interface, not part of `make check`. Stop usrp-rc
 * first.
 *
 * Connects the H3 codec's output to its own input inside the codec, plays a 1 kHz tone
 * and a generated 100 Hz CTCSS tone on main through the transmit chain, and reads them
 * back through the receive chain with CTCSS decode. Then a reverse burst, and the
 * 100 Hz phase of the raw input block by block, to see the -120 degree step. At the end,
 * the input is MIC1 again.
 *
 *   build/tests/rbnano_loop */

#include "../src/fm_dsp.h"
#include "../src/pcm.h"
#include "../src/mixer.h"
#include "../src/radio.h"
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

static const mixer_setting_t LOOP[] = {
    {"Mic1 Capture Switch", 0}, {"Mixer Capture Switch", 1},
    {"DAC Playback Switch", 1}, {"DAC Playback Volume", 63},
    {"Line Out Playback Volume", 17}, {"ADC Gain Capture Volume", 3},
};
static const mixer_setting_t MIC1[] = {
    {"Mixer Capture Switch", 0}, {"Mic1 Capture Switch", 1},
};

int main(void)
{
    int card = mixer_find_card(RBNANO_CARD);
    char device[16];
    snprintf(device, sizeof(device), "hw:%d,0", card);
    if (card < 0 || mixer_apply(card, LOOP, (int)(sizeof(LOOP) / sizeof(LOOP[0]))) < 0)
        return 1;
    pcm_t cap, play;
    if (pcm_open(&cap, device, true, FM_RATE, 1, FM_BLOCK, 4, 0) < 0 ||
        pcm_open(&play, device, false, FM_RATE, 2, FM_BLOCK, 4, 2 * FM_BLOCK) < 0)
        return 1;

    fm_tx_config_t tc = {.preemphasis = true, .tone_hz = 100.0,
                         .tone_level = 0.1, .reverse_deg = -120.0};
    fm_rx_config_t rc = {.discriminator = true, .tone_hz = 100.0, .gain = 1.0};
    fm_tx_t tx;
    fm_rx_t rx;
    fm_tx_init(&tx, &tc);
    fm_rx_init(&rx, &rc);

    int16_t in[FM_BLOCK], out[2 * FM_BLOCK], frame[AUDIO_FRAME], voice[AUDIO_FRAME];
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
            for (int j = 0; j < AUDIO_FRAME; j++, vn++)
                vsum += (double)frame[j] * frame[j];

        double amp, phase = tone_phase(in, FM_BLOCK, 100.0, t, &amp);
        double step = fmod(phase - prev + 540.0, 360.0) - 180.0;
        if (block >= REVERSE_AT - 3 && block <= REVERSE_AT + 6)
            printf("block %3d  100 Hz in: level %.4f  phase step %+6.1f deg\n",
                   block, amp, step);
        prev = phase;
        t += FM_BLOCK;

        for (int j = 0; j < AUDIO_FRAME; j++, ph += 2 * M_PI * 1000.0 / 8000.0)
            voice[j] = (int16_t)lrint(0.3 * 32767.0 * sin(ph));
        fm_tx_process(&tx, voice, block >= REVERSE_AT ? FM_TONE_REVERSE : FM_TONE_ON, out);
        pcm_write(&play, out, FM_BLOCK);
        block++;
    }
    double voice_db = 20 * log10(sqrt(vsum / vn) / (0.3 * 32767.0 / sqrt(2.0)));
    printf("CTCSS 100.0 Hz decoded at %d ms, fraction %.2f\n", detected, rx.tone_frac);
    printf("1 kHz through the loop: %.1f dB (line out at -21 dB, receive de-emphasis -9 dB)\n",
           voice_db);
    printf("xruns: capture %u, playback %u\n", cap.xruns, play.xruns);
    pcm_close(&cap);
    pcm_close(&play);
    mixer_apply(card, MIC1, (int)(sizeof(MIC1) / sizeof(MIC1[0])));
    return 0;
}
