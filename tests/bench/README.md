# Bench tests: rb-nano receive

Methods, tools and results for the noise squelch and CTCSS decode of the rb-nano
interface. The aim: design for a reference-grade receiver (Motorola MTR2000), and work as
well as possible with single-chip radios (SA818S, RDA1846S) where that costs the reference
nothing and needs few resources.

## Captures

Raw codec audio, 24000 Hz, mono, 16-bit, with `usrp-rc` stopped. One folder per radio,
the same file names in each. The level control on the board is set first: full noise
only just clips.

```bash
sudo systemctl stop usrp-rc
for f in no_signal 0.1uv 0.15uv 0.2uv 0.3uv 0.4uv strong_cw strong_1k strong_voice strong_3k; do
  read -p "Set: $f, then Enter" _
  arecord -D hw:0,0 -r 24000 -c 1 -f S16_LE -d 15 /tmp/bench_$f.wav
done
read -p "Set: scan 0 to 0.25 uV over about 25 s, then Enter" _
arecord -D hw:0,0 -r 24000 -c 1 -f S16_LE -d 30 /tmp/bench_scan.wav
sudo systemctl start usrp-rc
```

| File | Signal |
| --- | --- |
| `no_signal` | No carrier |
| `0.1uv` to `0.4uv` | Carrier at that level, no modulation |
| `strong_cw` | 1 µV or more, no modulation |
| `strong_1k` | Strong, 1 kHz at normal deviation |
| `strong_voice` | Strong, loud speech with s and sh sounds, through a real transmitter |
| `strong_3k` | Strong, 3 kHz at full system deviation (worst-case voice spill) |
| `scan` | 0 to 0.25 µV, slowly, during the 30 s |

Copy them to `~/usrp-rc-bench/RADIO/` without the `bench_` prefix. The SA818 captures of
2026-12-05 are in `~/usrp-rc-bench/sa818/` (its `scan_missed` holds no signal: the scan
was outside the recording).

## Tools

Build from the top folder with `make bench`. The tools are then in `build/bench/`.
`make check` builds them too, so a change to `fm_dsp.h` that breaks one shows there.

| Tool | Use |
| --- | --- |
| `spectrum FILE...` | Level, clipping, band levels, 500 Hz spectrum, quieting at three envelope times, level each 100 ms |
| `squelch_cmp DIR` | Each noise squelch method: highest quieting with no signal, quieting at 0.2/0.3/0.4 µV, voice spill, voice on a weak signal (spill added to the noise of that level), 3 kHz worst case |
| `ctcss_replay HZ FILE...` | CTCSS decode on captures: each change of the shipped decode (time, fraction, offset), the share decoded, and the MMDVM method's tone level each 250 ms |
| `ctcss_cmp [N]` | CTCSS decoder variants on synthetic signals: time to detect (normal, weak SNR, low level), all adjacent pairs, off-frequency tones, received reverse burst, false decodes |

Quieting is the no-signal level minus the reading, in dB. The no-signal level is the mean
of the `no_signal` readings for the same method.

## Methods

**Noise squelch.** Compare methods on the same captures. Sensitivity: quieting at 0.2 µV
against the highest no-signal quieting (the false-open margin). Voice: the spill reading
of `strong_voice` in the noise band, added to the weak-signal noise. Wobble: the spread
of readings with no signal and with a steady carrier.

**CTCSS decode.** Synthetic signals in `ctcss_cmp`; on the radio, a weak signal with tone
and voice, against the MMDVM method (Goertzel over 250 ms) as the reference.

## Results: SA818S (RDA1846S), 2026-12-05

The RDA1846S demodulates in its DSP and drives its audio output from a DAC, after
filters that `AT+SETFILTER` sets (emphasis, high-pass, low-pass). For these captures all
three were bypassed, so the noise shape below is that of the DSP and its DAC.

- The noise falls off above about 8 kHz: −25 dBFS per 500 Hz to 4 kHz, −41 at 11 kHz.
- Near threshold the noise quiets from the bottom up and moves up in frequency. At
  0.1 µV, 5–9 kHz holds more noise than with no signal (−1 dB quieting).
- Modulation (1 kHz) does not reach the noise band. A strong carrier gives about 27 dB
  of quieting in all bands.
- Voice through a real transmitter falls to the noise floor by 4 kHz.
- 3 kHz at ±5 kHz fills 3.5 to 9 kHz with a flat floor near −33 dBFS per 500 Hz: all
  bands lose most of their quieting. Probably the module (IF or DSP), not the method.

| Method | Highest no-signal quieting | 0.2 / 0.3 / 0.4 µV | Voice spill p99 | With voice |
| --- | --- | --- | --- | --- |
| Envelope 3–4 kHz | +1.7 | 5.0 / 8.1 / 10.1 | −5.6 | 2.3 / 3.7 / 4.3 |
| **Envelope 4–5 kHz (chosen)** | +1.6 | 2.4 / 5.1 / 7.1 | −15.7 | 2.2 / 4.8 / 6.5 |
| Envelope 4.5–6 kHz | +1.4 | 0.9 / 3.5 / 5.4 | −18.0 | 0.8 / 3.3 / 5.2 |
| Envelope 5–9 kHz | +1.1 | 0.2 / 2.8 / 4.9 | −18.9 | 0.1 / 2.7 / 4.7 |
| MMDVM 4.5 kHz bin | +9.5 | 2.7 / 5.1 / 7.0 | −11.6 | 1.9 / 4.0 / 5.5 |

MMDVM's bin (Goertzel, 400 Hz, 2.5 ms blocks, 10 in a row) has its band in the right
place, but its readings move ±4 dB on noise, so its open threshold must be near 7 dB.

The envelope time: 3 ms moved ±2 dB near threshold (chatter); 20 ms holds ±1 dB.

## To do with the MTR2000

1. All captures above, with the scan inside the 30 s.
2. `squelch_cmp`: does 4–5 kHz stay best, or does a higher band now win (more noise up
   high, a cleaner demodulator)? Pick the band that is best on the MTR2000 and still
   usable on the SA818.
3. `strong_3k`: is the broadband floor there too? If not, it is the SA818.
4. The envelope time (20 ms) and the hysteresis, by ear and against the scan.
5. The strong/weak tail: the strong test (average 100 to 30 ms before the close) on real
   carrier drops. Done: a strong signal now closes when the quieting falls below the open
   point. The MICOR one attack and two decays was closed on 2026-12-06: the strong/weak
   switch gives the fast close and the weak tail.
6. CTCSS: weak signal with tone and voice, ours against MMDVM's method. If ours fails, fall
   back to the MMDVM method.
7. Noise character: kurtosis and spectrum of `no_signal`. SA818: kurtosis 1.88 (Gaussian
   3.0, uniform 1.8), bounded with no clicks: the DSP limits its output. It sounds "thin"
   to the ear. Expect the MTR2000 to be nearer Gaussian or impulsive.
8. Re-measure `rx_noise_ref` after any change to the noise band: on the SA818 the 4–5 kHz
   band reads −22.0 dBFS against −20.0 for 5–9 kHz, and the old value made the close so
   late (81 ms) that the fast close often failed.
9. Real unkeys (handheld and service monitor) for the strong test on real decays, not
   splices.
10. Levels: the MIC1 full-scale voltage, the receive pot procedure, the transmit tone
   level (SA818: `tx_tone_level = 0.07` gave about ±0.7 kHz).
