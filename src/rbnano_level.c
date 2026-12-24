/* The rb-nano level tools, usrp-rc --rx-level and --tx-level: the receive level and the
 * transmit levels, set at the bench with keys. See radio.h and MANUAL.md 5.8 and 5.9. */

#include "radio.h"
#include "rbnano.h"
#include "fm_dsp.h"
#include "gpio.h"
#include "mixer.h"
#include "pcm.h"
#include "util.h"
#include "log.h"
#include <math.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static volatile sig_atomic_t level_stop;
static struct termios term_saved;

static void level_signal(int sig)
{
    (void)sig;
    level_stop = 1;
}

/* Keys without Enter, Ctrl-C and SIGTERM to a clean stop. false: stdin is not a
 * terminal, no keys. */
static bool level_begin(void)
{
    level_stop = 0;
    struct sigaction sa = {.sa_handler = level_signal};
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (tcgetattr(STDIN_FILENO, &term_saved) != 0)
        return false;
    struct termios raw = term_saved;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    return true;
}

static void level_end(bool keys)
{
    if (keys)
        tcsetattr(STDIN_FILENO, TCSANOW, &term_saved);
}

int radio_rbnano_rx_level(void)
{
    /* No config: the level is set before the config is done. The codec is set as at
     * start, with rx_boost_db stepped by the + and - keys; the line output level does
     * not matter, nothing plays. No GPIO: PTT stays as it is. The noise level is
     * measured as the squelch measures it, with a reference of 0 dBFS, so it reads
     * straight as rx_noise_ref. */
    config_rbnano_t c = {.tx_level_db = -30.0, .rx_boost_db = 0};
    fm_rx_config_t rc = {.discriminator = true, .noise_squelch = true, .noise_ref_db = 0,
                         .open_db = 1000, .close_db = 1000, .strong_db = 1000, .gain = 1.0};
    fm_rx_t rx;
    pcm_t cap = {.fd = -1};
    char device[16];
    int card = rbnano_open_codec(&c, device);
    if (card < 0)
        return -1;
    if (rbnano_open_capture(&cap, device) < 0) {
        LOGE(IN_USE);
        return -1;
    }
    fm_rx_init(&rx, &rc);

    bool keys = level_begin();
    printf("rb-nano receive level, one line each second. %sCtrl-C to stop.\n",
           keys ? "+ and - step rx_boost_db. " : "");

    int16_t buf[FM_BLOCK], frame[AUDIO_FRAME];
    int fill = 0, blocks = 0, peak = 0;
    int settle = LEVEL_BLOCKS;   /* the first second is not shown: the codec's start
                                  * transient and the noise envelope settling */
    unsigned clipped = 0;
    double noise_sum = 0;
    int rc_out = 0;
    while (!level_stop) {
        struct pollfd pfd[2] = {{.fd = cap.fd, .events = POLLIN},
                                {.fd = keys ? STDIN_FILENO : -1, .events = POLLIN}};
        int pr = poll(pfd, 2, STALL_MS);
        if (pr < 0 && errno == EINTR)
            continue;
        if (pr <= 0) {
            LOGE("rb-nano: no capture audio\n");
            rc_out = -1;
            break;
        }
        if (pfd[1].revents & POLLIN) {
            char k;
            while (read(STDIN_FILENO, &k, 1) == 1) {
                long step = lround(c.rx_boost_db / 1.5);
                if ((k == '+' || k == '=') && ADC_GAIN_0DB + step < ADC_GAIN_MAX)
                    step++;
                else if ((k == '-' || k == '_') && step > 0)
                    step--;
                else
                    continue;
                c.rx_boost_db = step * 1.5;
                mixer_setting_t s = {"ADC Gain Capture Volume", ADC_GAIN_0DB + step};
                mixer_apply(card, &s, 1);
                /* A new second from here, after the change settles. */
                blocks = peak = 0;
                clipped = 0;
                noise_sum = 0;
                settle = 5;
            }
        }
        if (!(pfd[0].revents & POLLIN))
            continue;
        int n = pcm_read(&cap, buf + fill, FM_BLOCK - fill);
        if (n < 0) {
            rc_out = -1;
            break;
        }
        fill += n;
        if (fill < FM_BLOCK)
            continue;
        fill = 0;
        fm_rx_status_t st;
        fm_rx_process(&rx, buf, frame, &st);
        if (settle > 0) {
            settle--;
            continue;
        }
        noise_sum += -rx.quieting_db;
        for (int i = 0; i < FM_BLOCK; i++) {
            int a = abs(buf[i]);
            if (a > peak)
                peak = a;
            if (buf[i] == INT16_MAX || buf[i] == INT16_MIN)
                clipped++;
        }
        if (++blocks < LEVEL_BLOCKS)
            continue;
        double peak_db = peak > 0 ? 20.0 * log10(peak / 32768.0) : -99.9;
        printf("rx_boost_db = %.1f   peak %5.1f dBFS  clipped %-4u  rx_noise_ref = %.1f\n",
               c.rx_boost_db, peak_db, clipped, noise_sum / blocks);
        blocks = peak = 0;
        clipped = 0;
        noise_sum = 0;
    }
    level_end(keys);
    pcm_close(&cap);
    return rc_out;
}

#define TX_LEVEL_IDLE_MS (3 * 60 * 1000)   /* --tx-level unkeys after this with no key */

int radio_rbnano_tx_level(const config_rbnano_t *cfg)
{
    /* The transmit chain as in operation, from the config, with the levels stepped by
     * keys. CTCSS mode: the CTCSS tone alone. Clean mode: a 1 kHz sine at the highest
     * voice level, past the clipper, with the CTCSS tone: together full scale. Loud
     * mode: a 1 kHz tone at full scale into the chain, which the clipper always clips,
     * with the CTCSS tone. */
    enum { MODE_CTCSS, MODE_CLEAN, MODE_LOUD } mode;
    static const char *const MODE_NAME[] = {"CTCSS only", "clean 1 kHz", "loud 1 kHz"};
    config_rbnano_t c = *cfg;
    bool tone = c.tx_tone != TX_TONE_NONE;
    char device[16];
    int card = rbnano_open_codec(&c, device);
    if (card < 0)
        return -1;
    pcm_t play = {.fd = -1};
    if (rbnano_open_playback(&play, device) < 0) {
        LOGE(IN_USE);
        return -1;
    }
    int ptt = gpio_open(PIN_PTT, true, false, 0, "ptt");
    if (ptt < 0) {
        pcm_close(&play);
        return -1;
    }
    fm_tx_config_t tc = rbnano_tx_config(&c);
    fm_tx_t tx;
    fm_tx_init(&tx, &tc);

    bool keys = level_begin();
    mode = tone ? MODE_CTCSS : MODE_CLEAN;
    printf("rb-nano transmit level. TRANSMITTING: use a dummy load or the service monitor.\n"
           "c = CTCSS only%s, s = clean 1 kHz, l = loud 1 kHz, clipped on purpose%s.\n"
           "+ and - step tx_tone_level (CTCSS only) or tx_limit (loud 1 kHz).\n"
           "< and > step tx_level_db. The transmitter stops after 3 minutes with no key.\n"
           "Ctrl-C to stop.\n",
           tone ? "" : " (none: tx_tone = none)",
           c.tx_limit_off ? " (none: tx_limit = 0)" : "");
    gpio_set(ptt, true);

    int16_t frame[AUDIO_FRAME], out[2 * FM_BLOCK];
    long n = 0, m = 0;
    bool show = true;
    int rc_out = 0;
    uint64_t last_key = monotonic_ms();
    while (!level_stop) {
        if (show) {
            char lim[24];
            if (c.tx_limit_off)
                snprintf(lim, sizeof(lim), "0 (off)");
            else
                snprintf(lim, sizeof(lim), "%.2f", c.tx_limit_db);
            printf("%-12s tx_level_db = %.1f   tx_tone_level = %.3f   tx_limit = %s\n",
                   MODE_NAME[mode], c.tx_level_db, c.tx_tone_level, lim);
            show = false;
        }
        if (monotonic_ms() - last_key > TX_LEVEL_IDLE_MS) {
            printf("No key for 3 minutes: transmitter OFF.\n");
            break;
        }
        struct pollfd pfd[2] = {{.fd = play.fd, .events = POLLOUT},
                                {.fd = keys ? STDIN_FILENO : -1, .events = POLLIN}};
        int pr = poll(pfd, 2, STALL_MS);
        if (pr < 0 && errno == EINTR)
            continue;
        if (pr < 0) {
            rc_out = -1;
            break;
        }
        if (pfd[1].revents & POLLIN) {
            char k;
            while (read(STDIN_FILENO, &k, 1) == 1) {
                last_key = monotonic_ms();
                double max_db;
                switch (k) {
                case 'c': if (tone) mode = MODE_CTCSS; break;
                case 's': mode = MODE_CLEAN; break;
                case 'l': if (!c.tx_limit_off) mode = MODE_LOUD; break;
                case '+': case '=': case '-': case '_': {
                    double d = (k == '+' || k == '=') ? 1.0 : -1.0;
                    if (mode == MODE_CTCSS) {
                        c.tx_tone_level = fmin(0.3, fmax(0.03, c.tx_tone_level + d * 0.005));
                        tx.c.tone_level = c.tx_tone_level;
                    } else if (mode == MODE_LOUD) {
                        c.tx_limit_db += d * 0.25;
                    } else {
                        continue;
                    }
                    /* The tone's share moves the highest tx_limit. */
                    max_db = config_tx_limit_max_db(&c);
                    c.tx_limit_db = fmax(-30.0, fmin(max_db, c.tx_limit_db));
                    tx.c.limit = rbnano_tx_limit(&c);
                    break;
                }
                case '<': case ',': case '>': case '.': {
                    double v = c.tx_level_db + ((k == '>' || k == '.') ? 1.5 : -1.5);
                    if (v <= 0.0 && v >= -30.0) {
                        c.tx_level_db = v;
                        mixer_setting_t s = {"Line Out Playback Volume",
                                             LINE_OUT_MAX + lround(v / 1.5)};
                        mixer_apply(card, &s, 1);
                    }
                    break;
                }
                default:
                    continue;
                }
                show = true;
            }
        }
        if (!(pfd[0].revents & POLLOUT))
            continue;
        const int16_t *in = NULL;
        if (mode == MODE_LOUD) {
            for (int i = 0; i < AUDIO_FRAME; i++, n++)
                frame[i] = (int16_t)lrint(32000.0 * sin(2.0 * M_PI * 1000.0 * (double)n / AUDIO_RATE));
            in = frame;
        }
        fm_tx_process(&tx, in, FM_TONE_ON, out);
        if (mode == MODE_CLEAN) {
            /* With the voice, and room left for a CTCSS tone there: the sum peaks at full scale. */
            double amp = 32767.0 * (config_tx_mixed(&c) ? 1.0 - c.tx_tone_level : 1.0);
            for (int i = tx.c.voice_aux; i < 2 * FM_BLOCK; i += 2, m++) {
                double v = out[i] + amp * sin(2.0 * M_PI * 1000.0 * (double)m / FM_RATE);
                out[i] = sat16(v);
            }
        }
        if (pcm_write(&play, out, FM_BLOCK) < 0) {
            rc_out = -1;
            break;
        }
    }
    gpio_set(ptt, false);
    gpio_close(ptt);
    level_end(keys);
    pcm_close(&play);
    printf("Transmitter OFF.\n");
    return rc_out;
}

