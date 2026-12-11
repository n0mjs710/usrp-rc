# usrp-rc Operation and Reference Manual

This manual applies to `usrp-rc` version 1.2. To see the installed version, enter
`usrp-rc --version`. For installation and the setup of each radio interface, see
[README.md](README.md).

## Contents

1. [Introduction](#1-introduction)
2. [Over-the-air operation](#2-over-the-air-operation)
3. [Configuration file](#3-configuration-file)
4. [MMDVM interface](#4-mmdvm-interface)
5. [rb-nano interface](#5-rb-nano-interface)
6. [Transmission cycle](#6-transmission-cycle)
7. [Messages](#7-messages)
8. [Events](#8-events)
9. [Macros and schedule](#9-macros-and-schedule)
10. [Link](#10-link)
11. [DTMF control](#11-dtmf-control)
12. [Usage statistics](#12-usage-statistics)
13. [Settings reference](#13-settings-reference)
14. [Configuration examples](#14-configuration-examples)
15. [Log and troubleshooting](#15-log-and-troubleshooting)

- [Appendix A: Tone catalog](#appendix-a-tone-catalog)
- [Appendix B: Voice clips](#appendix-b-voice-clips)
- [Appendix C: Producer interface](#appendix-c-producer-interface)

---

## 1. Introduction

### 1.1 Scope

`usrp-rc` is a repeater controller for an FM repeater with one network link. It controls
IDs, courtesy tones, the time-out timer, messages, macros, a schedule and DTMF commands.

`usrp-rc` connects to the repeater radio through one of these interfaces:

| Interface | Installation | Radio connection | Description |
| --- | --- | --- | --- |
| MMDVM | Integrated with MMDVM-Host, on the same computer. `usrp-rc` replaces FMGateway and the controller functions of MMDVM-Host. | The MMDVM modem | [Section 4](#4-mmdvm-interface) |
| rb-nano | Standalone, on a NanoPi NEO. No MMDVM. | The Repeater-Builder NanoPi NEO interface board (rb-nano) | [Section 5](#5-rb-nano-interface) |

The repeater functions are the same with each interface. `[radio] interface` selects the
interface.

The operator programs `usrp-rc` with a text configuration file. DTMF programming is not
used. Speech and sound effects are WAV clips and text definitions.

### 1.2 Structure of this manual

| Section | Contents | Reader |
| --- | --- | --- |
| 2 | DTMF commands and repeater sounds | Radio users. This section can be printed separately. |
| 3 | The configuration file | Repeater operators |
| 4 and 5 | The radio interfaces. Read only the section for the interface in use. | Repeater builders |
| 6 to 12 | Functions and their configuration | Repeater operators |
| 13 | All settings, with defaults and ranges | Repeater operators |
| 14 and 15 | Examples, log messages and fault isolation | Repeater operators |
| Appendix C | The producer interface | Producer authors, and operators who use a producer |

### 1.3 Terms

| Term | Meaning |
| --- | --- |
| COS | Carrier operated switch. The signal that a station transmits. `usrp-rc` gets it from the radio interface and from the link. |
| Key-up | The start of a transmission into the repeater |
| Kerchunk | A key-up shorter than `timers.kerchunk` |
| Courtesy tone | The sound after a transmission. It shows that the next station can transmit. |
| Hang | The time that the transmitter stays on after the courtesy tone |
| Tail | The period from the end of a transmission to the end of the hang |
| Message | A named sequence of voice, CW and tone audio |
| Event | A setting that names the message for one occasion |
| Configuration file | The file that `usrp-rc` reads at startup, and that a macro does not change |
| Macro | A named set of changes to the operation of the repeater. See [section 9](#9-macros-and-schedule). |
| Window | A schedule entry with a start and an end. It executes a macro, then reverts it. |
| One-shot | A schedule entry with one time. It executes a macro one time. |
| Producer | A separate program, a third-party extension, that writes words for messages, for example a weather report. See [Appendix C](#appendix-c-producer-interface). |

### 1.4 Units

- Settings in `[timers]` are in seconds unless otherwise specified.
- Settings with names that end in `_ms` are in milliseconds.
- Levels use four units:

  | Unit | Meaning | Settings |
  | --- | --- | --- |
  | Fraction of full scale | Level of audio that `usrp-rc` generates. 1.0 is full scale. | `morse_level`, `impolite_morse_level`, `tone_level`, `tx_tone_level`, `regen_level`, `@LEVEL` |
  | Multiplier | Gain on audio that exists. 1.0 is no change. | `rx_gain`, `master_gain`, `voice_level` |
  | dB | Change of level. Names end in `_db`, or the setting is a quieting. | `rx_boost_db`, `tx_level_db`, `rx_noise_open`, `rx_noise_close`, `rx_noise_strong` |
  | dBFS | Level relative to codec full scale | `rx_noise_ref`, `tx_limit` |

---

## 2. Over-the-air operation

The codes, times and limits in this section are the defaults. The repeater operator can
change them, so the numbers on a given repeater can be different. The procedures and the
functions do not change. Ask the repeater operator for the values on that repeater.

### 2.1 DTMF commands

These are the default codes. The repeater operator can change or disable each code. DTMF
commands operate only if the operator sets `[dtmf] enabled = true`.

| Code | Command | Reply |
| --- | --- | --- |
| `39` | Time | "Good morning, the time is seven thirty A M" |
| `38` | Usage | "*n* key ups, *n* minutes": key-ups and minutes of traffic since the last reset |
| `30` | Echo test | "Echo test ready". Then your next transmission plays back. See [2.7](#27-echo-test). |
| `72` | Link on | "Link on" |
| `73` | Link off | "Link off" |
| `70` | Link status | "Link on" or "Link off". The link state does not change. |
| `4` + 2 digits | Read | The message for that number, for example a weather report. See [2.9](#29-read-a-message). |
| `5` + keys | Pad test | The keys. Use this command to test the DTMF tones of a radio. |
| `31` + keys | DTMF regen | The keys, as new DTMF tones. See [2.6](#26-dtmf-regen). |

### 2.2 Special keys

| Key | Function |
| --- | --- |
| `#` | Cancels the digits entered. A new command can then be entered. |
| `D` | Executes the command immediately. The repeater does not wait for the unkey. Use this key if a carrier does not drop. |

After the pad test prefix or the regen code, `#` and `D` are keys like the others. They
do not cancel or execute. Only the unkey ends the entry. To stop the entry, pause for
longer than the limit between two digits (see [2.4](#24-discarded-entries)). The repeater
discards the keys before the pause, and a new command can then be entered. Or stay keyed
for longer than the limit after the last digit, then unkey.

### 2.3 Command entry

Enter one command in each transmission.

1. Key the radio.
2. Enter the digits.
3. Unkey the radio.

The reply plays after the unkey, before the courtesy tone. A key-up stops the reply.

During digit entry:

- The repeater transmits a cover tone in place of the DTMF tones: a beep approximately
  one time each second. The operator can replace it with another message, or with
  silence.
- The link gets silence. At the second digit, the link unkeys for the rest of the
  transmission. A single false digit does not unkey the link.
- The start of the first digit can go out as a short blip.
- The cover tone stops a short time after the last digit. Then the repeater gets the
  transmission again, and the link too if it did not unkey.
- Every DTMF tone is muted, also tones that are not a command. To send DTMF to the
  system at the other end of the link, use DTMF regen ([2.6](#26-dtmf-regen)).
- If the digits cannot be the start of a command, the repeater discards them at once.
  The next digit starts a new entry.

### 2.4 Discarded entries

The repeater discards an entry for these conditions:

| Condition | Default limit |
| --- | --- |
| One tone is too long | 5 seconds |
| The pause between two digits is too long | 4 seconds. Only the digits before the pause are discarded. |
| The transmission continues too long after the last digit | 8 seconds |
| The entry has too many digits | 32 |
| No command can start with the digits | None. The repeater discards them at once. |

If the repeater has no link, `70`, `72` and `73` reply "No link service".

An entry that does not agree with a command has no effect. No error sound plays.

When the repeater has timed out a local transmission, or is down, it accepts only control
operator commands. Timed out, the command must end with `D`: an unkey does not enter it.
See [8.3](#83-time-out) and [11.7](#117-control-operator-commands).

### 2.5 Pad test

Enter `5` and then the keys to test, then unkey. The repeater says the keys.

| Key | Reply |
| --- | --- |
| `0` to `9` | The digit |
| `*` | "Star" |
| `#` | "Pound" |
| `A`, `B`, `C`, `D` | The letter |

### 2.6 DTMF regen

Enter the regen code and then the keys to send, then unkey. The repeater transmits the
keys as new, clean DTMF tones. All 16 keys are available, also `#` and `D`.

| Link | The tones go to |
| --- | --- |
| On | The repeater transmitter and the link |
| Off, or no link | The repeater transmitter only |

Use this command to send DTMF commands to the system at the other end of the link, for
example an AllStarLink node. The repeater does not send the tones that the station
enters. It sends only the new tones.

- The repeater sends only the sequence of keys. Each tone has the same length and the
  same gap, as set by the operator. The length of the entered tones has no effect.
- On the repeater, the tones play after the unkey, before the courtesy tone, as a
  command reply.
- A local transmission that starts while the tones go to the link is not sent to the
  link.

### 2.7 Echo test

Use this command to hear how your signal sounds through the repeater.

1. Key the radio, enter `30` and unkey. The repeater says "Echo test ready".
2. Before the courtesy tone and the hang end, key the radio and talk. Then unkey.
3. The repeater plays back the first 10 seconds of the transmission.

- If no station keys up before the tail ends, the repeater says "Echo test cancel".
- The repeater repeats the recorded transmission as usual, but does not send it to the
  link. The prompt and the playback also do not go to the link. Stations on the link
  would hear only one part of the test, and could think that you call them.
- The playback is what the repeater transmitted. A DTMF tone plays back as the cover
  tone.
- A key-up stops the playback.
- The repeater ignores DTMF commands in the recorded transmission, including repeater
  up and down. The tones are still muted.

### 2.8 Repeater sounds

| Sound | Meaning |
| --- | --- |
| Courtesy tone | The transmission has ended. The next station can transmit. Different tones can show local traffic, link traffic and link off. |
| Cover tone: a beep, one time each second | A station enters a DTMF command. |
| A double beep, one time each second, over the repeated audio | The time-out timer stops this transmission soon. |
| "Time out" | The time-out timer stopped a long transmission. Unkey to reset the timer. |
| "Time out end" | The timed-out station unkeyed. The repeater operates again. |
| "Repeater down" or "Repeater up" with no repeated audio | The repeater is timed out or down, and a control operator entered repeater down or up. |

### 2.9 Read a message

Enter `4` and a number of two digits, then unkey. The repeater plays the message that the
operator assigns to that number. For example, `417` can play a weather report.

- The number always has two digits. For number 1, enter `401`.
- If the number has no message, nothing plays.
- If the information is not available, the repeater can play a notice in its place, for
  example "Weather not available". The operator selects the notice.

---

## 3. Configuration file

### 3.1 Location

| File | Function |
| --- | --- |
| `/etc/usrp-rc/usrp-rc.conf` | Configuration |
| `/etc/usrp-rc/usrp-rc.conf.sample` | All settings, with defaults and comments |

### 3.2 Format

```ini
# A comment
callsign = W1XYZ

[section]
key = value   # a comment after a value
```

| Rule | Example |
| --- | --- |
| Values have no quotation marks. | `callsign = W1XYZ` |
| Sections can be in any sequence. | |
| A setting that is not in the file has its default value. | |
| An empty value means "none" or "off". | `tail_messages =` |
| Commas separate a list of choices. | `mandatory_ids = id1,id2` |
| Spaces separate the items of a sequence. | `voice: THISIS {call} REPEATER` |
| Settings before the first section are top-level settings. | `callsign` |

### 3.3 Apply a change

1. Edit the configuration:

   ```bash
   sudo nano /etc/usrp-rc/usrp-rc.conf
   ```

2. Examine the configuration for errors:

   ```bash
   cd / && /usr/local/bin/usrp-rc --check /etc/usrp-rc/usrp-rc.conf
   ```

3. Correct all errors. Then do step 2 again.
4. Restart the service:

   ```bash
   sudo systemctl restart usrp-rc
   ```

5. Monitor the log:

   ```bash
   journalctl -u usrp-rc -f
   ```

> **Note:** `usrp-rc` looks for `tones.conf`, `user_8k/` and `vocab_8k/` in the current
> directory first. The service operates from `/`. Thus, do the check from `/`. A check from
> a source directory examines the files in that directory, not the installed files.

> **Note:** A change has effect only after a restart.

### 3.4 Configuration errors

`usrp-rc` does not start if the configuration has errors. `--check` shows all errors
together, with line numbers. For many typing errors, it also shows the probable correct
value:

```text
config: line 12: timers.hnag: unknown setting (did you mean timers.hang?)
config: line 20: events.impolite_id: no message named 'idd' (did you mean 'id'?)
config: line 31: messages.my_voice: no voice clip named 'THSIS'
```

### 3.5 Example

This configuration is complete for a linked repeater with DTMF commands:

```ini
callsign = W1XYZ

[link]
remote_host = 127.0.0.1
remote_port = 41001

[dtmf]
enabled = true

[events]
initial_ids         = my_voice
mandatory_ids       = my_cw
impolite_id         = my_cw
ct_link_on_message  = yellow_jacket
ct_link_off_message = comet
ct_link_message     = bumble_bee
timeout_message     = timeout_warn

[messages]
my_voice = voice: THISIS {call} REPEATER
my_cw    = cw: {call}/R
```

---

## 4. MMDVM interface

**This section is for the MMDVM interface. It applies only when `usrp-rc` is integrated
with MMDVM-Host (`[radio] interface = mmdvm`).**

### 4.1 Function

MMDVM-Host and the MMDVM modem control the radio. `usrp-rc` takes the place of FMGateway.
It connects to MMDVM-Host on the same computer with the FM Network protocol.

| Function | Done by |
| --- | --- |
| Receiver and transmitter audio processing | The MMDVM modem |
| COS | MMDVM-Host sends a start marker and an end marker for each received transmission. `usrp-rc` uses these markers as COS. |
| CTCSS encode and decode | MMDVM-Host and the modem |
| Controller functions | `usrp-rc`. `LinkMode=1` in `MMDVM-Host.ini` turns off the controller functions of MMDVM-Host and the modem. |

### 4.2 Versions

MMDVM firmware and MMDVM-Host from before 13 November 2026 have defects that decrease
the audio quality of FM mode: crackles, distortion and an incorrect frequency response.
For the full audio quality, use these versions or later:

| Program | First commit with the fix |
| --- | --- |
| MMDVM firmware | `1a3b2ec`, 14 November 2026 |
| MMDVM-Host | `10a6c78`, 13 November 2026 |

### 4.3 Setup

For the procedure and the audio levels, see
[README.md](README.md#mmdvm-host-integration). For the settings, see
[13.4](#134-mmdvm).

---

## 5. rb-nano interface

**This section is for the rb-nano interface. It applies only when `usrp-rc` operates
standalone on the Repeater-Builder NanoPi NEO interface board
(`[radio] interface = rb-nano`).**

### 5.1 Function

`usrp-rc` controls the radio directly, with no MMDVM. It also does the receiver and
transmitter audio processing that the MMDVM modem does with the MMDVM interface.

The rb-nano interface supports one radio port.

### 5.2 rb-nano hardware

| Item | Requirement |
| --- | --- |
| Computer | NanoPi NEO (Allwinner H3) with Armbian. `analog-codec` overlay on, `uart1` overlay off. For the setup, see [README.md](README.md#rb-nano-setup). |
| Codec | The H3 internal codec at 24000 Hz. `usrp-rc` sets this rate on the hardware device. It does not resample. |
| Interface board | rb-nano |

The interface board sets the connections. They have no settings.

| Signal | Codec or GPIO | Direction | Active |
| --- | --- | --- | --- |
| Receive audio | MIC1, single-ended, through the level control on the interface board | Input | |
| MAIN TX audio | Line Out, left | Output | |
| AUX TX audio | Line Out, right, through the CTCSS low-pass filter on the interface board | Output | |
| PTT | `PA6` | Output | High |
| ~COS | `PG11` | Input | Low |
| ~CTCSS (tone detect) | `PG6` | Input | Low |

The kernel debounces the inputs: an input must be stable for 20 ms before a change is
accepted. `usrp-rc` turns on the internal pull-up of each input, so an input with
nothing connected is inactive. PTT is inactive at start and at stop. The service also
sets PTT inactive after `usrp-rc` stops for any reason, a crash included
(`usrp-rc --ptt-off`, the service's `ExecStopPost`).

The codec's capture clock paces the receiver and the transmitter. If no capture audio
comes for 1 s, `usrp-rc` sets PTT inactive at once, logs `no capture audio`, and starts
the codec again each second until the audio comes back. If the controller still keys
the transmitter then, PTT comes back on with the audio.

The `uart1` overlay also uses `PG6`. With `uart1` on, `usrp-rc` cannot get the
~CTCSS line and does not start.

`usrp-rc` sets the codec controls at start, and overwrites the values set with `amixer`:

| Control | Value |
| --- | --- |
| Capture source | MIC1 only |
| `Mic1 Boost` | 0 (0 dB) |
| `ADC Gain` | `rx_boost_db`, 0 to 6 dB. See [5.8](#58-levels-and-timing). |
| `DAC` | 0 dB. The DAC output goes to Line Out only. |
| `Line Out` | On, at `tx_level_db`. See [5.8](#58-levels-and-timing). |

### 5.3 Receiver connection

`rx_audio` and `tx_audio` use the same two values:

| Value | Audio path of the radio | Emphasis and filters |
| --- | --- | --- |
| `flat` | Bypassed: discriminator output, modulator input | `usrp-rc` |
| `processed` | Used: speaker or line output, microphone or line input | The radio |

Four settings describe the receiver: what the radio supplies, and what `usrp-rc` must
do.

| Setting | Value | Meaning |
| --- | --- | --- |
| `rx_audio` | `flat` | Unfiltered audio from the discriminator. It contains the CTCSS tone, the noise above the voice band, and pre-emphasized voice. |
| | `processed` | Speaker or line audio. The radio has removed the CTCSS tone and applied de-emphasis. The audio can be squelch-gated. |
| `rx_access` | `cos` | The receiver is active with COS. This is the default. |
| | `ctcss` | The receiver is active with the CTCSS tone, with or without COS |
| | `or` | The receiver is active with COS, with the CTCSS tone, or with both |
| | `and` | The receiver is active only with COS and the CTCSS tone together |
| `rx_carrier` | `cos` | The ~COS input supplies COS. This is the default. |
| | `noise` | `usrp-rc` detects carrier from the noise in the audio (noise squelch). See [5.4](#54-noise-squelch). |
| `rx_tone` | `input` | The ~CTCSS input shows the correct CTCSS tone |
| | `decode` | `usrp-rc` decodes the CTCSS tone from the audio. See [5.5](#55-ctcss-decode). |

| `rx_access` | `rx_carrier` | `rx_tone` |
| --- | --- | --- |
| `cos` | Used | Not used |
| `ctcss` | Not used | Necessary |
| `or` | Used | Necessary |
| `and` | Used | Necessary |

A setting that `rx_access` does not use gives a warning. It does not stop the start.

Noise squelch and CTCSS decode need `flat` audio. Processed audio does not contain the
noise or the CTCSS tone.

| `rx_audio` | `rx_carrier` | `rx_tone` | Result |
| --- | --- | --- | --- |
| `processed` | `cos` | `input` | Valid. This also applies to a radio with one COS line that includes the CTCSS: use `rx_access = cos`. |
| `processed` | any | `decode` | **Error** |
| `processed` | `noise` | any | **Error** |
| `flat` | `cos`, `noise` | `input`, `decode` | Valid |

`usrp-rc --check` shows an error for each invalid combination, and `usrp-rc` does not
start.

The active receiver is the carrier for all timers and events. See
[6](#6-transmission-cycle).

With `ctcss` and `or`, the CTCSS tone can make the receiver active without COS:

- `or` gives a CTCSS user more range. The CTCSS decoder detects a CTCSS tone at a lower signal
  level than the noise squelch opens.
- When a user radio without a reverse burst unkeys, the decode ends approximately 240 ms
  after the carrier: the loss of the CTCSS tone, then the tail (`rx_tone_tail_ms`). Noise
  passes in this time. A reverse burst from the user radio ends the decode with no tail.
  All receivers with CTCSS access and no COS have this limit.
- With `or` and `rx_carrier = noise`, the noise squelch does not mute the audio while the
  CTCSS tone is present.

#### Receive processing

| Step | `flat` | `processed` |
| --- | --- | --- |
| Boost, `rx_boost_db` (analog, before the ADC) | Yes | Yes |
| Noise squelch, from the audio before the filters | When `rx_carrier = noise` | No |
| CTCSS decode, from the audio before the filters | When `rx_tone = decode` | No |
| CTCSS high-pass filter, 300 Hz | Yes | No |
| De-emphasis, 6 dB per octave (750 µs), 0 dB at 300 Hz | Yes | No |
| Low-pass filter 3000 Hz, and conversion to 8000 Hz | Yes | Yes |
| `rx_gain` (digital): the level to the rest of `usrp-rc` | Yes | Yes |

No filter has gain: each one is 0 dB at its highest point. Thus the processing cannot
clip audio that the codec did not clip. De-emphasis is always on with `flat`
audio. Because it is 0 dB at 300 Hz, a 1 kHz tone comes out approximately 9 dB below
its level at the codec input.

With `cos`, the frame in which COS goes inactive passes in full: up to 20 ms of squelch
tail. With `noise`, approximately 17 ms of noise passes before the envelope closes the
squelch on a strong signal. To remove either tail, set `[audio] ste_delay_ms` to 20 or more.

### 5.4 Noise squelch

The noise squelch measures the noise from 4 to 5 kHz in the discriminator audio. A
signal decreases this noise ("quieting"). The settings are in dB of quieting, relative to
the noise with no signal, `rx_noise_ref`.

The squelch operates as an analog noise squelch does:

| Stage | Function |
| --- | --- |
| Band-pass filter, 4 to 5 kHz | Keeps the noise above the voice band. Near the threshold of the receiver, the noise quiets first at low frequencies, so a low band detects a weak signal sooner. Above 4 kHz, the 3 kHz audio filter of the transmitter keeps voice out. |
| Rectifier | Full-wave, ideal |
| Envelope, 20 ms | Smooths the rectified noise, as an RC filter does |
| Comparator | Opens at `rx_noise_open`. Closes as the next table shows. |

The comparator makes a decision each 1 ms. The envelope sets the speed: with a strong
signal, the squelch opens in approximately 20 ms and closes approximately 17 ms after
the carrier stops.

The squelch closes as a Motorola MICOR squelch does:

| Signal | Close | Function |
| --- | --- | --- |
| Strong: average quieting at the strong point or more from 100 ms to 30 ms before now | When the quieting falls below `rx_noise_open`, at once, with no tail | No squelch tail on a strong signal. A carrier drop closes the squelch before the noise reaches the close point. |
| Weak: below the strong point | When the quieting falls below the close point, after `rx_noise_tail_ms`. If the quieting goes above `rx_noise_open` again in this time, the squelch stays open. | A weak or fluttering signal is not chopped |

`rx_noise_open` is the squelch setting. The close point and the strong point are
relative to it. Usually, do not change the advanced settings.

| Setting | Default | Function |
| --- | --- | --- |
| `rx_noise_ref` | Not set | Noise level with no signal, in dBFS. Necessary. |
| `rx_noise_open` | 5 | Quieting that opens the squelch, dB |
| `rx_noise_close` | -3 | Advanced. The close point, dB relative to `rx_noise_open`. The default gives 2 dB of quieting. The difference is the hysteresis. |
| `rx_noise_strong` | 3 | Advanced. The strong point, dB relative to `rx_noise_open`. The default gives 8 dB of quieting. |
| `rx_noise_tail_ms` | 250 | Advanced. The tail after a weak signal, ms |

Measure `rx_noise_ref` with the receive level procedure, after the level is set. See
[Receive level](#receive-level). The log line `rb-nano: RX started  quieting=N dB` shows
the quieting of each signal.

### 5.5 CTCSS decode

The decoder does two tests on the audio below 300 Hz:

| Test | Function |
| --- | --- |
| Level | The CTCSS tone at `rx_tone_hz` as a fraction of all the audio below 300 Hz. The fraction does not change with the receive level. It is near 1 with only the CTCSS tone, and near 0.02 with no CTCSS tone. The CTCSS tone is detected at 0.3, with the frequency in the gate for 60 ms, and lost below 0.15. These levels are fixed. |
| Frequency | The frequency of that tone. It must be nearer to `rx_tone_hz` than to the adjacent tones in the table: in 80 % of half the distance, on each side. |

The frequency test rejects an adjacent CTCSS tone. A frequency is measured much faster
than two adjacent CTCSS tones can be separated by a filter.

| Setting | Default | Function |
| --- | --- | --- |
| `rx_tone_hz` | None | One of the 50 EIA CTCSS tones, or 150.0, for example `100.0` |
| `rx_tone_tail_ms` | 200 | Advanced. The decode holds for this time after the CTCSS tone is lost. If the CTCSS tone comes back in this time, the decode continues. 0 = no tail. |

The tail does for the CTCSS decode what the squelch tail does for a weak signal. Through a
short fade the audio fades into noise and back, which a listener follows more easily than
a cut to silence. It also prevents the time to detect the CTCSS tone again, which removes more
audio than the fade. A reverse burst ends the decode at once, with no tail.

| Item | Value |
| --- | --- |
| Time to detect, normal level | Approximately 120 ms. Longer with a weak CTCSS tone or much noise. |
| Adjacent CTCSS tones | Rejected, also the closest pair, 150.0 and 151.4 Hz. At a key-up on an adjacent CTCSS tone, a short false detection is possible but rare: 2 in 80 key-ups on the bench. |
| CTCSS frequency error | Accepted up to 0.5 % on all CTCSS tones. Up to approximately 0.37 % toward the closest CTCSS tone of the 150.0 and 151.4 Hz pair. |
| CTCSS lost | Approximately 100 ms after the CTCSS tone stops, then `rx_tone_tail_ms` |
| Fade | Bridged by the tail. On the bench, 200 ms of noise in the CTCSS tone did not end the decode. |
| Reverse burst from the user radio | The decode ends in approximately 60 ms, with no tail: the phase step fails the frequency test. Then no detection for 260 ms, because the burst continues at the new phase. |

### 5.6 Transmitter connection

The MAIN output carries the voice. The AUX output carries only the CTCSS tone, through
the low-pass filter on the interface board.

| Setting | Value | Meaning |
| --- | --- | --- |
| `tx_tone` | `none` | `usrp-rc` sends no CTCSS tone. The radio can have a CTCSS encoder that is always on. |
| | `main` | `usrp-rc` adds the CTCSS tone to the voice on MAIN. MAIN must go to a modulator input. |
| | `aux` | `usrp-rc` sends the CTCSS tone on AUX. Connect AUX to the tone input of the radio. |
| `tx_audio` | `flat` | MAIN goes to a modulator input. `usrp-rc` applies pre-emphasis. |
| | `processed` | MAIN goes to a microphone or line input. The radio applies its own pre-emphasis. |
| `tx_ste` | `none`, `chicken`, `reverse` | Squelch tail elimination. See [5.7](#57-squelch-tail-elimination). |

A microphone input removes low frequencies, so a CTCSS tone on MAIN needs
`tx_audio = flat`. Squelch tail elimination changes the CTCSS tone, so it needs a CTCSS
tone from `usrp-rc`.

| `tx_tone` | `tx_audio` | `tx_ste` | Result |
| --- | --- | --- | --- |
| `none` | `flat`, `processed` | `none` | Valid |
| `none` | any | `chicken`, `reverse` | **Error**. There is no CTCSS tone to change. |
| `main` | `flat` | any | Valid |
| `main` | `processed` | any | **Error** |
| `aux` | `flat`, `processed` | any | Valid |

#### Transmit processing

| Step | When |
| --- | --- |
| Conversion to 24000 Hz, low-pass filter 3000 Hz | Always |
| Voice high-pass filter, 300 Hz | When `tx_tone` is `main` or `aux` |
| Pre-emphasis, 6 dB per octave (750 µs), 0 dB at 1 kHz | When `tx_audio = flat` |
| Clipper at `tx_limit`, then low-pass filter 3000 Hz | When `tx_limit` is not 0 |
| CTCSS tone at `tx_tone_level`, added to MAIN | When `tx_tone = main` |
| CTCSS tone at `tx_tone_level`, on AUX | When `tx_tone = aux` |
| Line Out gain, `tx_level_db` (analog) | Always |

The voice high-pass filter keeps voice out of the CTCSS band. The tone is added after
the clipper, so the clipper does not change the CTCSS level.

The clipper clips at `tx_limit`, in dBFS. The low-pass filter after it removes the
harmonics of the clipping, so no squared-off audio goes to the transmitter. The filter
needs 2 dB of headroom, and a CTCSS tone on MAIN needs its share of full scale. Thus the
highest `tx_limit` is −2 dBFS, less the share of the CTCSS tone when `tx_tone = main`. This is also
the default: the clipper then only keeps the audio inside the DAC. `usrp-rc --check`
shows an error, with the highest value, if `tx_limit` is above it.

A lower `tx_limit` is a deviation limiter: set it with the transmit level procedure.
See [Transmit level](#transmit-level).

`tx_limit = 0` turns the clipper off. No clip level can be 0, so 0 means off. Use it
only when the radio limits its own modulator input, for example the Motorola MTR2000.
`usrp-rc --check` shows a warning.

Loud, low-pitched audio can pass the clipper with more than 2 dB of overshoot. If the DAC
clips, the `ptt: OFF` line in the log shows `DAC CLIPPED` and the number of samples. Each
clipped sample is distortion that goes to the transmitter.

### 5.7 Squelch tail elimination

Squelch tail elimination (STE) closes the squelch of receivers that use CTCSS before the
carrier stops. Users then do not hear a noise burst at the end of each transmission.

| `tx_ste` | After the controller releases the transmitter | Added time |
| --- | --- | --- |
| `none` | The transmitter stops. | 0 ms |
| `chicken` | The CTCSS tone stops. The transmitter stays on with no CTCSS tone, then stops. | 200 ms |
| `reverse` | The phase of the CTCSS tone shifts −120°. The transmitter stays on, then stops. | 180 ms |

The reverse burst follows the Motorola convention. Other manufacturers use 180° for
150 ms.

The controller releases the transmitter at the end of the hang. See
[6](#6-transmission-cycle). The burst starts when the last audio has left the codec.
During the burst, the transmitter sends no audio. The burst time is not included in
`ptt: OFF ... duration` in the log.

A key-up during the burst stops the burst. The CTCSS tone returns to normal and the repeater
operates as for a key-up during the hang.

### 5.8 Levels and timing

#### Receive level

Set the receive level with the level control on the interface board. `usrp-rc --rx-level` shows
the level at the codec input.

Procedure:

1. Stop the service. The repeater is off the air until step 7.

   ```bash
   sudo systemctl stop usrp-rc
   ```

2. If the receive audio is squelch-gated, open the squelch of the receiver.
3. Start the measurement:

   ```bash
   sudo usrp-rc --rx-level
   ```

   One line comes each second:

   ```text
   rx_boost_db = 0.0   peak  -1.6 dBFS  clipped 0     rx_noise_ref = -32.5
   ```

4. Adjust the level control on the interface board:

   | `rx_audio` | Signal | Level |
   | --- | --- | --- |
   | `flat` | Receiver noise, no signal | Increase until `clipped` is more than 0. Then decrease to a peak of −1 to −2 dBFS. |
   | `processed` | Best: a 1 kHz tone at the maximum deviation of the system. Good: receiver noise, no signal. | A peak of −3 dBFS |

   > **Note:** With `flat` audio, do not use a 1 kHz tone. The receiver noise is louder
   > than the 1 kHz tone, so a level set with the 1 kHz tone makes the noise clip.

   If the receiver cannot supply this level, a lower level should also operate well. The
   codec has much more dynamic range than an FM channel. Down to a peak of approximately
   −15 dBFS, the codec noise should stay well below the noise of a good receiver at full
   quieting. The noise squelch operates at much lower levels.

5. If the peak stays below −15 dBFS with the level control at maximum, push `+` to
   increase `rx_boost_db` until the peak is −15 dBFS or more. `-` decreases it. Each step
   is 1.5 dB, to a maximum of 6 dB.
6. Set `rx_boost_db` in `[rb-nano]` to the value shown, if it is not 0. If
   `rx_carrier = noise`, set `rx_noise_ref` to the value shown with no signal.
7. Stop the measurement with Ctrl-C, and start the service:

   ```bash
   sudo systemctl start usrp-rc
   ```

`--rx-level` does not read the configuration file and does not operate PTT.

| Setting | Default | Function |
| --- | --- | --- |
| `rx_boost_db` | 0 | Analog boost before the ADC, 0 to 6 dB in steps of 1.5 dB. Only for a receiver that cannot supply the level. It changes the level that `--rx-level` shows. |
| `rx_gain` | 1.0 | Digital multiplier after the ADC and the receive filters. It sets the level of the received audio that goes to the rest of `usrp-rc`: the repeat path, the link and the DTMF decoder. |

#### Transmit level

Set the transmit levels in this order. The CTCSS tone is first: the other levels go on
top of it.

| Step | Sets | Signal |
| --- | --- | --- |
| 1. CTCSS | `tx_tone_level`, and `tx_level_db` if necessary | `--tx-level`, CTCSS only |
| 2. Maximum deviation | `tx_limit` (clipper on), or `tx_level_db` (clipper off) | `--tx-level`, loud or clean 1 kHz |
| 3. Repeat level | `rx_gain` | A test tone into the receiver |
| 4. Controller audio | `[audio]` levels | IDs and courtesy tones |

`usrp-rc --tx-level` keys the transmitter and sends one of three test signals, each with
the CTCSS tone. It uses the settings of the configuration file. Keys change the signal
and the levels, and each change shows a line with the values:

```text
CTCSS only   tx_level_db = 0.0   tx_tone_level = 0.070   tx_limit = -2.63
```

| Key | Function |
| --- | --- |
| `c` | CTCSS only |
| `s` | Clean 1 kHz: a sine at the highest voice level, with the CTCSS tone. The two together are full scale. The clipper does not change it. |
| `l` | Loud 1 kHz: a 1 kHz tone at full scale into the clipper, with the CTCSS tone. Only when the clipper is on. |
| `+`, `-` | `tx_tone_level` in steps of 0.005 (CTCSS only), or `tx_limit` in steps of 0.25 dB (loud 1 kHz) |
| `<`, `>` | `tx_level_db` in steps of 1.5 dB |

The transmitter stops after 3 minutes with no key, and at Ctrl-C.

> **Note:** The loud 1 kHz tone is always clipped. This is intentional: the clipper
> operates, so its level can be set. On an oscilloscope the wave is distorted, with
> skewed, almost saw-tooth sides. This is correct. Use the clean 1 kHz tone to see an
> undistorted sine.

> **CAUTION:** `--tx-level` transmits with no ID. Use a dummy load, or a service monitor
> with an attenuator.

Procedure:

1. Stop the service. The repeater is off the air until step 5.

   ```bash
   sudo systemctl stop usrp-rc
   sudo usrp-rc --tx-level /etc/usrp-rc/usrp-rc.conf
   ```

2. CTCSS, with `tx_level_db = 0`: push `+` or `-` until the CTCSS deviation is
   500 to 750 Hz. If the deviation is too high with `tx_tone_level` at its minimum,
   0.03, push `<` to decrease `tx_level_db`, then adjust the CTCSS level again.
3. Maximum deviation, for example 5 kHz, CTCSS included:

   | Clipper | Push | Then |
   | --- | --- | --- |
   | On (`tx_limit` is not 0) | `l` | Push `-` until the deviation is the maximum. If the transmitter does not reach the maximum, keep `tx_limit` at its highest value. To use the clipper only to keep the audio inside the DAC, skip this step. |
   | Off (`tx_limit = 0`) | `s` | Push `<` until the deviation is the maximum, or for a radio that limits its own input, until it just starts to limit. Then do step 2 again, because `tx_level_db` also changes the CTCSS level. |
4. Stop with Ctrl-C. Set `tx_level_db`, `tx_tone_level` and `tx_limit` in `[rb-nano]` to
   the values in the last line. If `tx_limit` is at its highest value, leave it out: it
   then follows `tx_tone_level`. Then do `usrp-rc --check`.
5. Repeat level. Set `[dtmf] enabled = false`, because the DTMF mute stops a DTMF test
   tone. Start the service. Put a 1 kHz tone at 3 kHz deviation (wideband) into the
   receiver. Adjust `rx_gain` until the transmitter deviation is also 3 kHz. Subtract the
   CTCSS deviation at the input and at the output.

   Without a signal generator: measure the deviation of a portable radio with DTMF `3`
   held, less its CTCSS deviation. Then transmit DTMF `3` through the repeater, and
   adjust `rx_gain` until the repeater deviation, less its CTCSS deviation, is the same.
6. Controller audio: set `[audio] master_gain`, then `morse_level`, `voice_level` and
   `tone_level`, usually a little below the repeat level. Then set `[dtmf] enabled` back
   if necessary.

At `tx_level_db = 0`, full scale on MAIN is approximately 3.2 V p-p (measured). If the
transmitter cannot reach its maximum deviation with `tx_level_db = 0` and `tx_limit` at
its highest value, the transmitter needs more audio than the codec supplies: use an
external amplifier.

| Setting | Default | Function |
| --- | --- | --- |
| `tx_level_db` | 0 | Analog attenuator after the DAC, −30 to 0 dB in steps of 1.5 dB. Both outputs. |
| `tx_tone_level` | 0.1 | Level of the CTCSS tone, 0.03 to 0.3 of full scale |
| `tx_limit` | The highest value | Clip level of the clipper, dBFS. 0 = off. |

#### Timing

| Timing | Value |
| --- | --- |
| Audio block | 20 ms |
| PTT on | At once. The transmitter is on approximately 40 ms before its first audio. |
| PTT off | When the last audio has left the codec, plus the burst |
| Receiver to transmitter, repeated audio | Approximately 60 ms |
| CTCSS decode | Approximately 120 ms; longer with a weak CTCSS tone |

---

## 6. Transmission cycle

Most timers and events start at one point in this cycle:

```text
 Carrier starts
   |  The repeater repeats the audio.
   |  Shorter than timers.kerchunk: kerchunk. No courtesy tone, no tail.
   |  Over an ID, it is a full transmission, and the ID finishes.
   |  Longer than timers.timeout (local) or timers.link_timeout (link):
   |  time-out (see 8.3).
 Carrier stops
   |  timers.ct_delay
 Replies and the anxious ID play, if they are pending.
   |
 Courtesy tone, if one is set. The local time-out timer resets here,
 also with no tone.
   |  timers.hang
 Tail message plays, if it is due.
   |
 Transmitter stops
```

A local key-up during the delay or the hang starts repetition again. The local time-out
timer then continues from its last value. A link key-up always starts the link time-out
timer from zero.

With no courtesy tone, the local time-out timer still resets at the end of `ct_delay`.
For a short tail with no tone, use `ct_delay` as the hang: set `ct_delay` to the tail
length and `hang` to 0. The transmitter stays on for `ct_delay`, then stops. See
[14.8](#148-no-courtesy-tone-short-tail).

| Timer | Default | Function |
| --- | --- | --- |
| `kerchunk` | 0.5 s | Minimum carrier time for a full transmission |
| `ct_delay` | 0.5 s | Time from carrier stop to the courtesy tone. 0 is no delay. |
| `hang` | 2.5 s | Time from the end of the courtesy tone to transmitter stop. 0 is no hang. |
| `timeout` | 180 s | Maximum local transmission time |
| `link_timeout` | 180 s | Maximum link transmission time |
| `timeout_warning` | 20 s | Time before either time-out when the warning starts |

> **Note:** The log value `ptt: OFF ... duration` includes the carrier time, `ct_delay`,
> the courtesy tone and `hang`.

### 6.1 No tail

For no tail ("true zero hang time"), set all three:

```ini
[timers]
ct_delay = 0
hang     = 0

[events]
ct_link_off_message =
ct_link_on_message  =
ct_link_message     =
```

The transmitter stops in the next 20 ms audio frame after the carrier stops. An ID or a
command reply that is due still plays before the transmitter stops.

---

## 7. Messages

### 7.1 Definition

A message is a named sequence of audio in `[messages]`. It contains `voice:`, `cw:`,
`tone:` and `dtmf:` parts. `|` joins the parts:

```ini
[messages]
my_voice = voice: THISIS {call} REPEATER
my_cw    = cw: {call}/R
my_tone  = tone: 330:50 495:50 660:50
my_page  = dtmf: 123#
my_mix   = voice: THISIS {call} | tone: 880:100 | cw: {call}/R
```

### 7.2 Voice parts

A voice part is a list of clip names. The clips play in sequence. For the stock clips, see
[Appendix B](#appendix-b-voice-clips).

| Item | Result |
| --- | --- |
| `REPEATER` | The clip `REPEATER` |
| `_` | A pause of `audio.voice_gap_ms` (150 ms by default) |
| `_400` | A pause of 400 ms |
| `{call}` | The callsign, spelled: `W1XYZ` plays `W ONE X Y Z` |
| `{time}` and other variables | See [7.5](#75-variables) |
| `{msg:name}` | The message `name`. See [7.6](#76-message-references). |

### 7.3 CW parts

A CW part is the text to send. A space is a Morse word gap. `{call}` sends the callsign.
Add other text in the message, for example `{call}/R`.

`--check` shows each character that has no Morse code. The speed, pitch and level are in
`[audio]`.

### 7.4 Tone parts

The notes play from left to right:

| Item | Result |
| --- | --- |
| `660:50` | 660 Hz for 50 ms |
| `500+700:100` | 500 Hz and 700 Hz together for 100 ms |
| `_30` | 30 ms of silence |
| `1200:60@0.9` | This note at level 0.9, in place of `audio.tone_level` |

| Value | Range |
| --- | --- |
| Frequency | 0 to 4000 Hz |
| Duration of one note | 1 to 60000 ms |
| Level | 0 to 2 |

#### DTMF parts

A `dtmf:` part sends DTMF keys, for example to page a radio. The groups play from left
to right:

| Item | Result |
| --- | --- |
| `123#` | The keys `1`, `2`, `3` and `#` |
| `123#:80/50` | Each key on for 80 ms, then 50 ms of silence |
| `_500` | 500 ms of silence |
| `123#@0.6` | These keys at level 0.6, in place of `audio.tone_level` |

```ini
[messages]
page = dtmf: 123 _1500 456#:80/80
```

- The keys are `0` to `9`, `A` to `D`, `*` and `#`.
- Silence follows each key, also the last key of a group.
- With no `:ON/OFF`, the timing is `dtmf.regen_tone_ms` and `dtmf.regen_gap_ms`,
  100 ms and 100 ms by default.
- The durations are 1 to 60000 ms. The silence can be 0.

For the tone catalog, see [Appendix A](#appendix-a-tone-catalog).

### 7.5 Variables

`usrp-rc` calculates each variable when the message plays. Each variable must be a
separate word in a `voice:` part.

| Variable | Speaks |
| --- | --- |
| `{time}` | The time, 12-hour format, for example "seven thirty" |
| `{ampm}` | "A M" or "P M" |
| `{greeting}` | "morning" before 12:00, "afternoon" before 18:00, then "evening" |
| `{day}` | The day of the week |
| `{date}` | The month and day |
| `{year}` | The year, as a whole number: "two thousand twenty six" |
| `{keyups}` | Key-ups since the last reset, local and link |
| `{keyups_local}` | Key-ups of local traffic |
| `{keyups_link}` | Key-ups of link traffic |
| `{minutes}` | Minutes of traffic since the last reset, local and link |
| `{minutes_local}` | Minutes of local traffic |
| `{minutes_link}` | Minutes of link traffic |

- `{time}`, `{ampm}` and `{greeting}` use the female `F_` clips. The other variables use
  the standard voice.
- `{call}` is the only variable that also operates in `cw:` parts.
- For words from a producer, for example `{wx.temp}`, see [7.7](#77-producer-variables).
- The time and date come from the system clock and time zone of the computer. If the
  computer uses UTC, the repeater also uses UTC.

### 7.6 Message references

`{msg:name}` in a `voice:` part plays the message `name` in that location. The message
can contain voice, CW and tone parts.

```ini
[messages]
temp = voice: {wx.temp}
id   = voice: {call} REPEATER _ {msg:temp}
```

- A reference has one level only. A message that another message references cannot
  contain `{msg:}`. Thus a message cannot reference itself.
- If the referenced message plays nothing, the rest of the message plays.

### 7.7 Producer variables

A producer is a separate program that writes words for messages, for example a weather
report. Declare each producer in `[external]`. Then use its fields in `voice:` parts as
`{producer.field}`:

```ini
[external]
wx = 5400 wx_unavailable

[messages]
temp           = voice: {wx.temp}
wx_unavailable = voice: WEATHER NOT AVAILABLE
```

- `5400` is the lifetime of the data in seconds.
- `wx_unavailable` is the fallback. It is optional. It plays in place of each variable
  that has no current data. With no fallback, nothing plays for that variable.
- If a message plays nothing, the transmitter does not key for it.
- The producer selects the words in each field. Write the messages to agree with them.

For the producer interface, and for how to write messages for a producer, see
[Appendix C](#appendix-c-producer-interface). For the settings, see
[13.14](#1314-external).

### 7.8 Site voice clips

To add a clip, or to replace a stock clip:

1. Prepare an 8 kHz, mono, 16-bit WAV file. Its maximum length is 3 minutes.
2. Put the file in `/usr/local/share/usrp-rc/user_8k/`. The file name without `.wav` is
   the clip name.
3. Restart the service.

A clip in `user_8k/` replaces a stock clip with the same name. Clip names are not
case-sensitive.

`usrp-rc` applies no equalization to clips. It changes only their level, with
`audio.voice_level` and `audio.master_gain`.

> **Note:** Do not normalize clips to full scale. A clip with peaks near 0 dBFS is
> louder than repeat audio. MMDVM-Host pre-emphasis also increases high frequencies to the
> transmitter. Start with peaks near -10 dBFS. Then adjust by ear or with a deviation meter.

### 7.9 Limits

| Item | Limit |
| --- | --- |
| Length of one message or one clip | 3 minutes |
| Parts in one message | 32. Each note, each DTMF key group and each pause is one part. Each `voice:` or `cw:` part is one part. |
| Words and pauses in one `voice:` part | 32 |
| Message names and clip names | 31 characters |
| Number of messages | No limit |

### 7.10 Validation

At each start and at each `--check`, `usrp-rc` makes sure that each clip for each message
exists. This includes the built-in replies.

- For a variable, `usrp-rc` examines all values that the variable can speak. Thus,
  `{keyups}` needs the clip `THOUSAND`, also at 12 key-ups.
- A missing clip is an error. `usrp-rc` shows the clip name and does not start.
- A message longer than 3 minutes is an error.
- A clip longer than 3 minutes is not loaded. `usrp-rc` records this in the log. This is
  an error only if a message uses the clip.
- Messages that no event uses get the same validation. An error in such a message also
  stops the start.

> **Note:** The validation cannot hear the audio. Listen to each new message on the air.

### 7.11 Unused messages

After validation, `usrp-rc` keeps only the messages that an `[events]` setting, a
macro, a schedule entry, a `read_NN` setting, a producer fallback or a `{msg:}` reference
names. Unused messages and unused catalog tones use no memory. At start and at `--check`,
`usrp-rc` shows the two quantities:

```text
usrp-rc: 34 messages defined, 9 in use
```

---

## 8. Events

Each `[events]` setting names the message for one occasion. An empty setting plays
nothing.

### 8.1 Identification

| Setting | Plays | Lists |
| --- | --- | --- |
| `initial_ids` | At the end of the first transmission when no ID timer operates | Yes |
| `mandatory_ids` | When the ID timer (`timers.id_interval`) expires and no station transmits. In a tail, the ID plays in full. The courtesy tone and the end of the hang wait for it. | Yes |
| `anxious_id` | In a tail during the last `timers.id_anxious` seconds before the ID timer expires. Thus, the ID does not have to key the transmitter later. | No |
| `impolite_id` | When the ID timer expires during a transmission. The ID mixes with the conversation. CW plays at `audio.impolite_morse_level`. **Necessary.** | No |

A setting with a list rotates through the list. Each ID is the next name in the list.

A control operator can also send an ID of each type by DTMF. See
[11.7](#117-control-operator-commands).

#### ID rules

1. A transmission makes an ID necessary.
2. An ID of any type satisfies this requirement.
3. When the ID timer expires, the repeater sends an ID only if one is necessary. If no ID
   is necessary, the timer expires and nothing plays.
4. If no transmission occurs after an ID, no new ID plays until the next transmission.

Thus, a single key-up with an initial ID needs no other ID.

If `initial_ids` is empty, the ID remains necessary after the first transmission. When
the ID timer expires, the repeater sends one of these IDs, in this sequence of priority:

1. The anxious ID, if a tail occurs in the anxious period
2. The mandatory ID
3. The impolite ID

#### ID protection

`impolite_id` is necessary. `usrp-rc` does not start without it.

If `mandatory_ids` is empty when an ID is necessary, `impolite_id` plays in its place. The
repeater keys the transmitter for this ID if necessary. `--check` shows a warning for an
empty `mandatory_ids`.

This protects ID integrity against configuration mistakes.

> **CAUTION:** Do not use this protection as the ID configuration. Always set
> `mandatory_ids`.

`anxious_id` has no protection. If it is empty, the repeater waits for the mandatory ID.

#### US rules

In the US, FCC §97.119 applies to the ID. `--check` shows a warning for each of these
items. It does not stop the start, because the rules of other countries are different.

| Rule | Warning |
| --- | --- |
| An ID at least each 10 minutes (§97.119(a)) | `id_interval` is more than 600 |
| An automatic CW ID at 20 words per minute or less (§97.119(b)(1)) | `morse_wpm` is more than 20 and an ID uses CW |
| The ID must be heard | An ID level is 0: `master_gain`, `morse_level`, `voice_level` or `impolite_morse_level` |

- Each ID must contain the call sign. Use `{call}`, or a site voice clip that speaks the
  call sign. `--check` does not examine this.
- The ID timer starts when an ID starts. Thus, the time from the start of one ID to the
  start of the next is `id_interval`, plus `keyup_delay_ms` if the ID keys the
  transmitter.
- The rule asks for an ID at the end of each communication. Without an initial ID, the
  ID after a short communication comes when the ID timer expires. This is the usual
  practice of repeater controllers. For an ID nearer to the end of each communication,
  set `initial_ids` and `anxious_id`.

#### Key-up during an ID

| ID type | Result of a key-up |
| --- | --- |
| Voice | The ID stops. The impolite ID plays in its place. |
| CW | The ID continues under the repeated audio. |

This applies to each ID type. In both cases, the ID counts as sent, and the ID timer
starts again when it ends.

### 8.2 Courtesy tones

| Setting | Plays after |
| --- | --- |
| `ct_link_off_message` | Local traffic with the link off, or with no link (`[link]` `enabled = false`) |
| `ct_link_on_message` | Local traffic with the link on |
| `ct_link_message` | Link traffic |

- Each setting is independent. An empty setting plays no tone. It does not use one of
  the other tones.
- To play one tone for all traffic, set the same message in all three settings.
- A courtesy tone can be any message, also a voice message.
- A different tone for link off shows the link state to listeners.
- The local time-out timer resets at the end of `ct_delay`, also when no tone is set.
  See [8.3](#83-time-out).

### 8.3 Time-out

Local traffic and link traffic have separate time-out timers. A value of 0 disables a
timer.

| Timer | Setting | Resets |
| --- | --- | --- |
| Local | `timers.timeout` | At the courtesy tone, which is the end of `ct_delay`, also with no tone set. Also when a local station keys up during link traffic, or immediately after it. |
| Link | `timers.link_timeout` | Each time the link unkeys. Link stations cannot hear the courtesy tone. |

A local station that keys up before the courtesy tone does not reset the local timer.
Thus, local stations must wait for the courtesy tone. With no courtesy tone, they must
wait for the end of `ct_delay`.

When a timer expires, the repeater stops the audio from that source until the source
unkeys:

| Source timed out | Other source |
| --- | --- |
| Local | Link traffic is repeated. Local audio does not go to the link. |
| Link | Local traffic is repeated as usual. |

If neither source is repeated, the repeater plays `timeout_message` and the transmitter
stops. When the timed-out source unkeys, the repeater plays `timeout_cancel_message` and
operates again.

During a local time-out, the repeater continues to decode DTMF from the receiver:

- A command must end with `D`. The carrier of a timed-out station does not drop, thus
  an unkey cannot enter the command. An entry without `D` is discarded at the unkey.
- Only control operator commands are available. See [11.7](#117-control-operator-commands).
- The repeater keys the transmitter for the reply. It does not repeat the receiver audio.

> **CAUTION:** With `link_timeout = 0`, a link that stays keyed holds the transmitter on
> with no limit. Use this value only for a link with a continuous stream, for example a
> remote base. `--check` shows a warning for each timer set to 0.

| Setting | Plays |
| --- | --- |
| `timeout_warning_message` | Near a time-out, again and again. See [8.3.1](#831-time-out-warning). |
| `timeout_message` | When a time-out stops the transmission |
| `timeout_cancel_message` | When the timed-out source unkeys, and the repeater operates again |

The sample configuration sets `timeout_message` to `timeout_voice` ("time out") and
`timeout_cancel_message` to `timeout_end_voice` ("time out end"), two messages in its
`[messages]` section.

#### 8.3.1 Time-out warning

`timers.timeout_warning` seconds before a time-out, `timeout_warning_message` plays on the
repeater, mixed with the repeated audio. It plays one time after the other, with no gap
between them. The default is `timeout_beeps` from the tone catalog: a double beep at
880 Hz, one time each second.

| Source near its time-out | The warning plays |
| --- | --- |
| Local | While the local station is repeated |
| Link | While the link is repeated. Link stations do not hear it. |
| Both | One time, not two times |

- The warning stops at the unkey, at the time-out, and when the timer resets.
- A key-up before the courtesy tone does not reset the local timer. If less than
  `timeout_warning` is left, the warning starts again at once.
- An ID that plays over the repeated audio has priority. The warning continues after it.
- 0 turns the warning off. A value that is not shorter than `timeout` gives a `--check`
  warning: the warning then plays from the key-up.
- The log shows `timeout: WARNING  source=local` or `source=link` when the warning starts.

### 8.4 Command replies

| Setting | Plays | Default |
| --- | --- | --- |
| `time_message` | Reply to the time command | `time_readback` |
| `stats_message` | Reply to the usage command | `stats_readback` |
| `echo_message` | Prompt for the echo test | `echo_reply`: "Echo test ready" |
| `echo_cancel_message` | Echo test with no key-up before the tail ends | `echo_cancel_reply`: "Echo test cancel" |
| `link_on_message` | Reply to the link-on command | `link_on_reply` |
| `link_off_message` | Reply to the link-off command | `link_off_reply` |
| `link_none_message` | Reply to a link command when the repeater has no link | `link_none_reply` |
| `repeater_up_message` | Reply to repeater up | `repeater_up_reply` |
| `repeater_down_message` | Reply to repeater down. An ID follows it. | `repeater_down_reply` |

The link-status command replies with `link_on_message` or `link_off_message`.

If a reply setting is empty, the command operates without a reply.

To change the words of a reply, define a message with the built-in name:

```ini
[messages]
stats_readback = voice: {keyups_local} KEY UP _S _ {minutes_local} MINUTES
```

### 8.5 Startup message

`startup_message` plays one time when `usrp-rc` starts.

### 8.6 Tail messages

`tail_messages` is a list of messages. Commas separate the names. Each tail message is the
next name in the list.

A tail message plays at the end of a hang, immediately before the transmitter stops. A
tail message never keys the transmitter.

| Setting | Condition |
| --- | --- |
| `timers.tail_every` | Minimum number of tails since the last tail message. `1` is each tail. `0` disables tail messages. Default: 0. |
| `timers.tail_min_interval` | Minimum number of seconds since the last tail message started. `0` is no limit. Default: 0. |

At the end of each hang, the message plays if both conditions are true. If not, the tail
ends as usual. Tail messages are off by default: to use them, set `tail_messages` and
`tail_every`. If `tail_messages` is set and `tail_every` is 0, `--check` shows a warning.

- A tail message does not wait in a queue. It plays a maximum of one time in each tail.
- If a key-up interrupts a tail message, the message counts as played.
- A message with nothing to say also counts as played, for example a producer variable
  with no current data and no fallback. The tail ends as usual, and the next tail message is the next name
  in the list. The log shows `tail: 'name' SILENT, nothing to say`.

Example: set `tail_every = 1` and `tail_min_interval = 300`. A tail message then plays
at the end of a hang if 5 minutes have passed since the last tail message started.

---

## 9. Macros and schedule

### 9.1 Function

A macro is a named set of changes. It changes the operation of the repeater until a
later change or a restart. A macro does not change the configuration file.

A macro executes from the schedule or from a control operator command. There are two
types of schedule entry:

| Type | Function | Use it for |
| --- | --- | --- |
| One-shot | Executes a macro one time | A change with no end, or a change that must not go back to the value from the configuration file |
| Window | Executes a macro when it opens, and reverts the macro when it closes | A change with a start and an end, or a producer field |

To revert a macro is to load the values of the items that it changed from the
configuration file.

The last change has priority. `usrp-rc` does not keep a record of earlier changes.

#### Select the type of entry

- If nothing else changes the same items during the window, use a window. One line does
  the change and the revert.
- If other macros change the same items in that time, use two one-shots and two macros.
  The first macro makes the change. The second macro sets the values that you want after
  it.
- For a producer field, use a window.

One net, as a window:

```ini
[macros]
net = link=off timeout=600

[schedule]
net = tue 19:30-20:30 net
```

The same net, as two one-shots. In this example, the configuration file has
`start_on = true` and `timeout = 180`:

```ini
[macros]
net_on  = link=off timeout=600
net_off = link=on timeout=180

[schedule]
net_start = once tue 19:30 net_on
net_end   = once tue 20:30 net_off
```

#### Windows that overlap

Do not let two windows that change the same item overlap. `usrp-rc` permits it, but the
result can be different from what you expect.

With one-shots, only macros change an item. To find its value, find the last macro that
changed it. With windows, values also come from the configuration file: each close acts as
a one-shot that loads them. The close does not go back to the value before the window
opened, and it does not examine other open windows.

In this example, the configuration file has `timeout = 180`. Window A has `timeout=300`
and window B has `timeout=600`:

| Time | Cause | `timeout` |
| --- | --- | --- |
| 19:00 | Window A opens | 300 |
| 19:30 | Window B opens | 600 |
| 20:00 | Window A closes | 180, from the configuration file. Window B is open, but its value does not apply. |
| 21:00 | Window B closes | 180, no change |

Windows that change different items can overlap. Windows that use `+=` and `-=` with
different names can also overlap. See [9.4](#94-list-operators).

### 9.2 Macros

```text
name = [id=NN] [announce=message] [link=on|off] [stats=reset] [setting=value ...]
```

| Part | Execute | Revert |
| --- | --- | --- |
| `setting=value` | Sets the value. See [9.3](#93-settings). | Loads the value from the configuration file |
| `list=a,b` | Sets the list. See [9.4](#94-list-operators). | Loads the list from the configuration file |
| `list+=a` | Adds `a` | Removes `a`, if the list in the configuration file does not contain it |
| `list-=a` | Removes `a` | Adds `a`, if the list in the configuration file contains it |
| `link=on`, `link=off` | Turns the link on or off | Turns the link on or off, as `link.start_on` in the configuration file |
| `stats=reset` | Sets the usage count to zero. See [12.2](#122-reset). | Nothing |
| `announce=message` | Plays the message, only if a command executes the macro | Nothing |
| `id=NN` | Two digits, `00` to `99`, for the command. Each macro has a different id. | |

- A change to a value that already applies does nothing. The announcement and
  `stats=reset` occur each time that the macro executes.
- If two settings in one macro change the same item, the last one has priority. The
  sequence of the other parts has no effect.
- The announcement plays the usage from before the reset.
- The sequence of the lines in `[macros]` has no effect.
- If nothing can execute a macro, `--check` shows a warning.

#### Link on and off

- `72`, `73` and auto-off operate as usual at all times. The last change has priority.
- A revert puts the link in the state of `link.start_on`. If the link is already in that
  state, nothing happens.
- The auto-off timer starts again when a macro executes with `link=on`, also if the link is
  already on, and when a revert turns the link on. See [10.1](#101-link-state).
- If `link.enabled = false`, `link=` does nothing. `--check` shows a warning.
- The log shows `link: turned OFF by macro 'net'`.

### 9.3 Settings

A macro can change each setting in these sections:

- `[timers]`
- `[audio]`, but not `ste_delay_ms` or `lead_trim_ms`
- `[dtmf]`, but not `enabled`, `min_tone_ms`, `cover_message` or the `regen_` settings
- `[events]`, but not `startup_message`

The other settings take effect only at startup. `--check` rejects them in a macro.

- Write a setting by its name, for example `hang=1`. The name `section.name` is also
  correct, for example `timers.hang=1`.
- Each value has the same range as in its own section.
- An empty value disables an event or a code: `tail_messages=`.
- Lists use commas with no spaces: `mandatory_ids=id1,id2`.
- `--check` examines each macro together with the settings in the file. It applies the
  same rules as to the file. For example, a macro cannot set `time_code` to a code
  that another command uses. A macro that sets `timeout=0` causes a warning.
- `--check` also examines the length of each message with each macro that changes
  `[audio]` settings. A message must be 3 minutes or shorter with each macro.
- `--check` does not examine two macros together.

A new value has effect the next time that it is used. A timer that runs when the macro
executes or reverts keeps its value. The new value applies when the timer starts again.

### 9.4 List operators

These operators apply to `initial_ids`, `mandatory_ids` and `tail_messages`:

| Item | Result |
| --- | --- |
| `tail_messages=a,b` | Replaces the list |
| `tail_messages+=a` | Adds the name to the list, if the list does not contain it |
| `tail_messages-=a` | Removes the name from the list, if the list contains it |

`+=` and `-=` change only the names that they give, when they execute and when they
revert. Use them for windows that overlap. Then the windows do not cancel each other:

```ini
[messages]
net_tonight  = voice: NET TONIGHT AT SEVEN THIRTY
club_meeting = voice: CLUB MEETING TONIGHT
ident_cw     = cw: {call}/R
ident_voice  = voice: THISIS {call} REPEATER

[timers]
tail_every = 5

[events]
mandatory_ids = ident_cw,ident_voice

[macros]
weekly   = tail_messages+=net_tonight
meeting  = tail_messages+=club_meeting
voice_id = mandatory_ids-=ident_cw

[schedule]
weekly   = wed 07:00-19:25 weekly
meeting  = 2nd-wed 07:00-19:25 meeting
voice_id = weekends 00:00-23:59 voice_id
```

On the 2nd Wednesday, the tail messages rotate through both messages. On other Wednesdays,
only `net_tonight` plays.

A name that a revert adds goes to the end of the list.

#### Rules for mandatory IDs

- `-=` does not remove the last mandatory ID. One ID stays in the list. `--check` shows a
  warning. If a revert removes the last ID, the list in the configuration file applies.
- `mandatory_ids=` with an empty value leaves only the [ID protection](#id-protection).
  `--check` shows a warning.
- A macro can change `impolite_id`. A macro cannot set `impolite_id` to empty.

### 9.5 Execute and revert by command

A control operator can execute and revert a macro that has an `id=`. Enter the control
operator prefix, `19` and the id. See [11.7](#117-control-operator-commands).

| Macro has | Entry after the prefix | Result |
| --- | --- | --- |
| A setting or `link=` | `19` NN `1` | The macro executes. |
| A setting or `link=` | `19` NN `0` | The macro reverts. |
| No setting and no `link=` | `19` NN | The macro executes. It has nothing to revert. |

```ini
[messages]
wx_net_on = voice: SEVERE WEATHER NET

[macros]
wx_net     = id=07 link=off timeout=0 announce=wx_net_on
stats_zero = id=08 stats=reset
```

| Entry (default prefix) | Result |
| --- | --- |
| `123` `19` `07` `1` | `wx_net` executes. |
| `123` `19` `07` `0` | `wx_net` reverts. |
| `123` `19` `08` | `stats_zero` executes. |

A window and a command can use the same macro:

- If a control operator executes the macro before the window opens, the macro executes
  again when the window opens.
- If a control operator enters `0` to end a net early, the values load from the
  configuration file. When the window closes, they load again, and nothing changes unless
  another change occurred after the `0`.

An entry that does not agree with the macro is rejected: `1` or `0` for a macro with
nothing to revert, or no `1` or `0` for a macro that can revert. See [11.6](#116-log).

The log shows `macro: 'wx_net' EXECUTED by command`.

### 9.6 Schedule entries

```text
window   = DAYS HH:MM-HH:MM [{producer.field}] [macro] [announce=message]
window   = {producer.field} [macro] [announce=message]
one-shot = once DAYS HH:MM [macro] [announce=message]
```

An entry has a macro, an `announce=`, or both. It has no more than one macro.

| Part | Rule |
| --- | --- |
| Name | Any name. The log uses this name. |
| `once` | The entry is a one-shot. `--check` rejects one time without `once`, and a start and an end with `once`. |
| Days | See [9.7](#97-days). Commas separate days, with no spaces: `mon,wed,fri` or `1st-tue,3rd-tue`. |
| Times | 24-hour format. A window includes its start minute. It does not include its end minute. |
| Midnight | If the end time is before the start time, the window continues past midnight. The window belongs to its start day: `fri 22:00-02:00` is open at 01:00 on Saturday. |
| `{producer.field}` | Windows only. See [9.9](#99-producer-windows). |
| `announce=message` | The message plays when the window opens or when the one-shot is due. See [9.8](#98-announcements). |

### 9.7 Days

| Item | Matches |
| --- | --- |
| `sun` to `sat` | That day each week |
| `daily` | Each day |
| `weekdays` | Monday to Friday |
| `weekends` | Saturday and Sunday |
| `2nd-tue` | The 2nd Tuesday of each month. `1st` to `5th` operate with each day of the week. |
| `15th` | The 15th day of each month |
| `last-day` | The last day of each month |
| `dec-8` | December 8 of each year |

- A day that does not occur in a month does not match. `5th-tue` does not match in a
  month with four Tuesdays. `31st` does not match in a shorter month. `feb-29` matches in
  leap years.
- `--check` rejects a day that cannot exist, for example `6th-tue` or `feb-30`.
- A date such as `dec-8` occurs on a different day of the week each year. For a meeting
  on a weekday, update the date each year, or use a rule such as `2nd-tue`.

### 9.8 Announcements

`announce=` plays only for the line that contains it:

| Line | The message plays when |
| --- | --- |
| Macro | A command executes the macro |
| Window | The window opens |
| One-shot | The one-shot is due |

To play the same message for a command and for the schedule, put `announce=` on both lines.

If the repeater is idle, the transmitter keys for the message. An ID is then necessary,
as after any transmission. No courtesy tone and no hang follow. If a station
transmits, the message plays after the station unkeys, before the courtesy tone.

### 9.9 Producer windows

A window can open on a producer field in place of days and times, or with them. The
window is open while the field has current words. For producers, see
[7.7](#77-producer-variables).

```ini
[messages]
site_alarm = voice: {site.alarm} | dtmf: 123#
wx_alert   = voice: {nws.alert}

[macros]
alert_tail = tail_messages+=wx_alert

[schedule]
alarm = {site.alarm} announce=site_alarm
nws   = daily 07:00-22:00 {nws.alert} alert_tail announce=wx_alert
```

- `alarm` keys the repeater when the alarm starts. The message includes DTMF tones, for
  example to page a radio.
- `nws` announces an alert one time, between 07:00 and 22:00. While the alert continues,
  the alert is also a tail message.
- The schedule examines the field at the start of each minute. Thus an announcement can
  start up to 1 minute after the field changes.

### 9.10 Timing

- Windows open and close, and one-shots are due, at the start of each minute.
- In the same minute, windows close first. Then the other entries execute in the sequence
  of the lines in `[schedule]`.
- The schedule uses the system clock and time zone. Keep the clock and time zone of the
  computer correct.
- If `usrp-rc` does not operate at the time of a one-shot, the one-shot does not execute
  until its next time.
- When the clock goes forward for daylight saving time, a one-shot in the skipped hour does
  not execute. When the clock goes back, a one-shot in the repeated hour executes two
  times.

After a restart, the configuration file applies. Then each open window executes its macro
and plays its announcement again, without `stats=reset`. One-shots and commands do not
execute again.

### 9.11 Limits

| Item | Limit |
| --- | --- |
| Macros | 32 |
| Settings in one macro | 16 |
| Schedule entries | 32 |
| Calendar days in one schedule entry | 8 |
| Names in a list | 8. `--check` shows a warning if `+=` can add more. Names after the eighth are not added. |
| Length of one window | 24 hours |

### 9.12 Test a schedule entry

1. Add a window that opens 2 minutes after the current time.
2. Apply the change. See [3.3](#33-apply-a-change).
3. Monitor the log. At `log.level = info`, the log shows these lines:

```text
schedule: 'net' opened
macro: 'net' EXECUTED by schedule 'net'
link: turned OFF by macro 'net'
schedule: 'net' closed
macro: 'net' REVERTED by schedule 'net'
link: turned ON by macro 'net' revert
```

This is the window in [9.1](#91-function). For a one-shot, the first line is
`schedule: 'net_start' due`.

### 9.13 Functions not available

- A macro cannot change `[link]` settings. To turn the link on or off, use `link=`.
- A one-shot cannot revert a macro. Use a second macro that sets the values.
- "Last Friday" and one-time dates are not available.

---

## 10. Link

### 10.1 Link state

| Setting | Effect |
| --- | --- |
| `enabled = false` | The repeater has no link. `70`, `72` and `73` reply with `link_none_message`: "No link service". |
| `start_on = false` | The link is off at start. `72` turns it on. |

A macro can also turn the link on or off. See [Link on and off](#link-on-and-off).

- When the link is off, `usrp-rc` sends nothing to the link. It ignores all audio from
  the link.
- `usrp-rc` does not keep the link state after a restart. At each start, the link state
  is the value of `start_on`, unless an open window changes it.
- To hear the link state without a change, use the link-status command, `70`.
- To show the link state with each courtesy tone, set different messages in
  `ct_link_on_message` and `ct_link_off_message`. See [8.2](#82-courtesy-tones).
- Each station can use `72` and `73`. A control operator command to lock out the link
  commands is planned.
- At this time, `codec = opus` operates only with other tools from the same author.
- `usrp-rc` plays link audio in PCM or Opus, with any Opus frame size. `codec` and
  `opus_frame_ms` set only what it sends.
- An Opus transmission is all Opus: 20 ms of encoded silence keys it, and a packet with no
  audio unkeys it. A PCM-only peer, for example ASL, ignores it.
- The log line `link: RX ended` shows the codec of each received transmission, for
  example `codec=opus`.

#### Opus frame size

The only valid values of `opus_frame_ms` are 20, 40 and 60. Each repeater sets its own,
and each repeater receives all three.

Measured at `opus_bitrate = 8000`, with the USRP and IP/UDP headers:

| Frame | Bandwidth | Packets/s | Added delay | One lost packet |
| --- | --- | --- | --- | --- |
| 20 ms | 31.2 kbps | 50 | none | 20 ms gap |
| 40 ms | 19.0 kbps | 25 | +20 ms | 40 ms gap |
| 60 ms | 14.7 kbps | 16.7 | +40 ms | 60 ms gap |
| PCM | 152 kbps | 50 | none | 20 ms gap |

- Use 20 ms on most links, for example cable, fiber or cellular with spare capacity. It
  has the least delay and the shortest gap for a lost packet.
- Use 60 ms where the number of packets is the limit, for example an RF mesh such as
  AREDN, or satellite. It sends one third of the packets of PCM or 20 ms.
- 40 ms is between the two.
- The Opus codec itself does not get more efficient with longer frames. A longer frame
  only sends fewer headers.

#### Auto-off

The auto-off timer turns the link off after a time. Use it if the link must not stay
on all day. The timer is off by default.

```ini
[link]
auto_off_min  = 120
auto_off_mode = idle
```

| `auto_off_mode` | The link turns off |
| --- | --- |
| `idle` | `auto_off_min` minutes after the last link traffic, in either direction. The timer starts again with each transmission, so it cannot expire during one. |
| `absolute` | `auto_off_min` minutes after the link turns on, also during traffic. Use this mode for a link with no carrier detect, for example an HF radio with no COS, where the link is never idle. |

- The timer starts again each time the link turns on: at startup, with `72` or a macro
  with `link=on`, also when the link is already on, and when a revert turns it on.
- When the timer expires, the repeater plays `link_off_message`, as for `73`. The log
  shows `link: turned OFF by auto-off`.

### 10.2 Traffic priority

Local traffic has priority over link traffic.

| Condition | Result |
| --- | --- |
| A local station transmits during link traffic | The repeater repeats the local station. The link audio stops. |
| Link traffic arrives during a local transmission | The repeater does not transmit the link audio. |
| The local station unkeys and link traffic continues | The repeater transmits the link audio again. |

- During a local transmission, `usrp-rc` sends the local audio to the link, also when link
  traffic arrives at the same time.
- The repeater stays in one transmission while either source is active. The tail starts
  when both sources have stopped.
- The courtesy tone is for the source that was active last.
- Each source has its own time-out timer. A local station that keys up during link
  traffic starts with a full timer. See [8.3](#83-time-out).
- `usrp-rc` operates the link as full duplex. It sends local audio to the link and
  receives link audio at the same time. The system at the other end of the link is the
  arbiter of simultaneous traffic. Its behavior is not controlled by `usrp-rc`.

---

## 11. DTMF control

### 11.1 Function

`usrp-rc` decodes DTMF from the repeater receiver only. It does not decode tones from the
link. For command entry, see [section 2](#2-over-the-air-operation). The control terminal
is a second receiver, on the computer that runs `usrp-rc`. See
[11.9](#119-control-terminal).

```ini
[dtmf]
enabled      = true
time_code    = 39
link_on_code = 1*72
stats_code   =
```

### 11.2 Codes

- A code can contain `0` to `9`, `*`, `A`, `B` and `C`.
- The length of a code is 2 to 7 keys. The pad test prefix and the read prefix can also be
  1 key, for the `5` and `4` defaults.
- `#` and `D` are not available in codes. They cancel and execute.
- An empty code disables its command. In the example above, `stats_code` is empty.
- The pad test prefix and the regen code take each key after them, to the unkey. Thus,
  no other code can start with one of them. With the defaults, no code can start with
  `5` or `31`. `--check` shows each code that does.
- The read prefix takes the two digits after it. No other code can start with it.
- No code can start with the control operator prefix. See
  [11.7](#117-control-operator-commands).

> **Note:** DTMF gives no security. A station that monitors the repeater can hear a code
> and use it. Select the enabled commands with this risk in mind.

### 11.3 Command levels

The commands follow the ACC model: user commands, control operator commands and
programming commands.

| Level | Codes | Section |
| --- | --- | --- |
| User | Each code is a setting. Each station can use them. | [2.1](#21-dtmf-commands) |
| Control operator | Fixed codes behind a prefix that the operator sets | [11.7](#117-control-operator-commands) |
| Programming | None. The configuration file replaces DTMF programming. The level stays in the design for possible future use. | |

### 11.4 Muting

At the first valid tone, the repeater mutes the repeated audio and the audio to the link.
On the repeater, `cover_message` replaces the audio. It plays from the start of the mute,
one time after the other, and stops where the mute stops. The default is `dtmf_cover`
from the tone catalog: a beep at 440 Hz, 100 ms on and 900 ms off. An empty
`cover_message` is silence. The message is prepared at startup: a macro does not change
its level.

The link gets silence: a cover tone from this repeater must not sound like one from the
repeater at the other end. At the second tone of one entry, the link unkeys, and the
rest of the transmission stays local. One entry is the tones that the repeater keeps as
one command: each pause is at most `interdigit_ms`. A digit that no code starts with is
discarded at once, so a single false digit does not unkey the link.

| Tones in the transmission | Repeater | Link |
| --- | --- | --- |
| One valid tone, no second tone of the same entry | `cover_message`, then the audio again | Silence, then the audio again |
| Two or more tones of one entry, `#` and `D` included | `cover_message`, then the audio again | Silence, then unkeyed to the end of the transmission |

The log shows `link: DTMF entry, this transmission stays local` when the link unkeys.

The mute stops `mute_hang_ms` after the last tone. A new tone starts the mute again.

Every valid tone starts the mute, also a tone that cannot be part of a command. Thus no
DTMF goes out on the repeater or the link. Digits that no code starts with are discarded
at once, but the mute continues to `mute_hang_ms` after the tone.

If `audio.ste_delay_ms` is 0, the start of the first tone goes out before the mute
starts. To prevent this blip, set `audio.ste_delay_ms` longer than `min_tone_ms`.

### 11.5 Adjustment

| Condition | Action |
| --- | --- |
| Voice causes false digits | Increase `min_tone_ms`. A false digit that no code starts with mutes for `mute_hang_ms`, but does not enter a command. |
| The repeater does not detect short tones from some radios | Decrease `min_tone_ms`. The minimum is 30. |
| The first tone goes out as a blip | Set `audio.ste_delay_ms` longer than `min_tone_ms`, for example 60. This delays all repeated audio and link audio by the same time. |
| The cover tone continues too long | Decrease `mute_hang_ms`. Keep it longer than `ste_delay_ms` and shorter than `interdigit_ms`. |
| The system at the other end of the link misses the first regen tone | Increase `regen_lead_ms`. |
| The system at the other end of the link misses regen tones | Increase `regen_tone_ms` and `regen_gap_ms`, or change `regen_level`. |

### 11.6 Log

At `log.level = info`, the log shows the start and the result of each entry:

```text
dtmf: sequence started with '3'
dtmf: '38': ACCEPTED command = usage
```

| Result | Meaning | Example |
| --- | --- | --- |
| `ACCEPTED` | The command executed. | `'5123': ACCEPTED command = DTMF test + 123` |
| | | `'31*3': ACCEPTED command = regen *3` |
| `ERROR` | The entry is complete, but no command can execute. | `'99': ERROR no command matched` |
| | A link command on a repeater with no link. The reply is "No link service". | `'70': ERROR command = link status, no link service` |
| | A read number with no message. No reply plays. | `'417': ERROR no message 17` |
| | A forced ID of a type that is not set. No ID plays. | `'123330': ERROR no initial ID 0` |
| | An id that no macro has. Nothing executes. | `'12319991': ERROR no macro for 991` |
| | A macro that needs `1` or `0`. Nothing executes. | `'1231907': ERROR not execute 1 or revert 0: 07` |
| | A macro with nothing to revert. Nothing executes. | `'12319081': ERROR nothing to revert, takes no 1 or 0: 081` |
| `ABANDONED` | The entry stopped before it was complete. | `'12#': ABANDONED user terminated` |

An `ABANDONED` line also names the timer that expired, if a timer expired. At
`log.level = debug`, the log also shows each digit and each tone that was too short.

### 11.7 Control operator commands

Control operator commands are not for general use. Each command is the control operator
prefix, then a fixed 2-digit code, then the parameters, if the command has them. The
codes are fixed and published in this manual. Only the prefix protects them.

The prefix is `control_op_prefix`. The default is `123`, the factory prefix of ACC
controllers. Thus, the commands operate on a new installation without more setup.

> **CAUTION:** Each station that reads this manual knows the default prefix. Change
> `control_op_prefix` before the repeater goes on the air. An empty prefix disables all
> control operator commands.

| Entry (default prefix) | Command | Reply |
| --- | --- | --- |
| `123` `00` | Repeater up | "Repeater up" |
| `123` `01` | Repeater down | "Repeater down", then an ID |
| `123` `33` `0` | Send the initial ID | The ID |
| `123` `33` `1` | Send the impolite ID | The ID |
| `123` `33` `2` | Send the anxious ID | The ID |
| `123` `33` `3` | Send the mandatory ID | The ID |
| `123` `19` NN `1` | Execute the macro with `id=NN` | The macro's `announce=`, if set |
| `123` `19` NN `0` | Revert the macro with `id=NN` | None |
| `123` `19` NN | Execute the macro with `id=NN`, if it has nothing to revert | The macro's `announce=`, if set |

The codes `00`, `01` and `33` are ACC codes. Where ACC has a code for the same function,
`usrp-rc` uses that code. ACC has no code to execute a macro in this way. `19` is an ACC
autopatch code, a function that `usrp-rc` does not have. For macros, see
[9.5](#95-execute-and-revert-by-command).

- After the prefix, a code can use the same digits as a user code. No user code can start
  with the prefix. `--check` shows each user code that does.
- Control operator commands operate when the repeater is down, and during a local
  time-out. Down stops the repeated audio, not the controller: the replies and the IDs
  key the transmitter.

#### Send an ID

The ID plays after the unkey, as a command reply. It is a usual ID:

- An ID from a list (`initial_ids`, `mandatory_ids`) is the next ID in the list. The
  rotation moves to the ID after it.
- The ID satisfies the ID requirement and starts the ID timer again. See
  [8.1](#81-identification).
- The impolite ID plays at `audio.impolite_morse_level`. It plays in the tail, not
  mixed with a conversation.
- If `initial_ids` or `anxious_id` is empty, that command does nothing. If
  `mandatory_ids` is empty, the impolite ID plays in its place.
- The ID does not go to the link.

#### Repeater down and up

When the repeater is down:

- No audio goes through the repeater: no local repeat, no local audio to the link, and
  no link audio to the transmitter.
- The repeater continues to decode DTMF from the receiver, but accepts only control
  operator commands.
- No courtesy tones, tail messages, automatic IDs or time-outs occur.
- The down state stays after a restart. It is kept in `[state] file`. The startup message
  does not play.

The reply "Repeater down" is a transmission. Thus, the repeater sends a mandatory ID
immediately after it. No other ID is then necessary while the repeater is down.

If a station enters repeater up with `D` and stays keyed, the repeater repeats that
station immediately. The reply plays in its tail.

### 11.8 DTMF regen

`regen_code` is `31` by default. For use, see [2.6](#26-dtmf-regen). To turn the
command off, set it empty:

```ini
[dtmf]
enabled    = true
regen_code =
```

> **CAUTION:** Each station that hears the code can send DTMF to the system at the other
> end of the link. If this risk is not acceptable, set the code empty.

| Setting | Default | Function |
| --- | --- | --- |
| `regen_tone_ms` | `100` | Length of each tone |
| `regen_gap_ms` | `100` | Silence between tones. On the link, silence of 2 × this time also follows the last tone, before the unkey. |
| `regen_lead_ms` | `200` | Silence on the link before the first tone. Some decoders do not detect a tone that starts at the key-up. |
| `regen_level` | `0.5` | Level of the tones. The two frequencies of each tone have the same level. |

- These settings take effect only at startup. A macro cannot change them.
- `audio.master_gain` applies to the tones on the repeater transmitter. It does not
  apply to the tones on the link.
- The tones on the link do not wait for the tones on the transmitter. They start
  immediately after the unkey.
- The log shows `link: KEY -> peer (DTMF)` at the start and `link: DTMF sent` at the
  end. Link off, repeater down or a stop of `usrp-rc` stops the tones. The log then shows
  `link: DTMF cut short`.

### 11.9 Control terminal

The control terminal, `usrp-crx`, is a control receiver on the computer that runs
`usrp-rc`. An operator who is logged in enters DTMF keys, and the repeater operates as if
the keys came from a receiver. The terminal also shows the log as it occurs, and the state
of the repeater. Thus, the operator can follow the repeater without a radio.

```text
14:06:02 crx (cort): '12301': ACCEPTED command = repeater down
14:06:02 port: repeater DOWN
14:06:02 ptt: ON   reason=controller
──────────────────────────────────────────────────────────────────────────────
 W0XYZ  DOWN   link OFF   TX ON   RX —   no ID pending
──────────────────────────────────────────────────────────────────────────────
crx> 123 00
```

#### Entries

- Each line is one entry, as one transmission. Enter is the unkey.
- The keys and the codes are the same as on the air. All commands operate: user
  commands and control operator commands. The control operator prefix is necessary.
- `#` cancels and `D` executes, as on the air.
- Spaces are permitted for clarity, for example `123 33 1`. Lowercase `a` to `d` are
  the same as `A` to `D`.
- The terminal has no time limits between keys. The timers for DTMF from a receiver do
  not apply.
- The same rules apply as for a receiver. For example, when the repeater is down, only
  control operator commands operate.

| Key | Function |
| --- | --- |
| `0`-`9`, `*`, `#`, `A`-`D`, space | Entry. Other keys sound the bell. |
| Enter | Sends the entry |
| Backspace | Deletes the last key |
| Up, Down | Earlier entries. They are kept in `~/.usrp-crx_history`. |
| Ctrl+U | Clears the entry |
| Ctrl+L | Draws the screen again |
| Ctrl+C, Ctrl+D | Exit |

#### Display

- The log area shows the log at the `info` level, with the time. At connection, it
  shows the last 25 lines first. `debug` lines do not go to the terminal.
- The lines of an entry at the terminal start with `crx (user):`. Lines from the
  receiver start with `dtmf:`.
- The status line shows the callsign, the repeater state (`UP`, `DOWN` or `TIMED OUT`),
  the link state, the transmitter, the active receiver and the ID timer. `DOWN` and
  `TIMED OUT` show in reverse video. The link state does not show if no link is set.
- `ID pending 6:58` shows that an ID is necessary, and the time to the ID timer expiry.
  `no ID pending` shows that no ID is necessary.

#### One entry from a script

```bash
usrp-crx 123 01
```

The program sends the entry, shows the log lines that the entry caused, and stops.

| Exit status | Meaning |
| --- | --- |
| 0 | A command operated. |
| 1 | No command operated: an error, or the command was dropped. |
| 2 | No connection to `usrp-rc` |

Put `#` and `*` in quotes, for example `usrp-crx '5#'`. The shell gives a special
meaning to them.

#### Access

- Members of the group `usrp-rc` can use the terminal. `make install` creates the group
  and adds the user `mmdvm`, if it exists. To add a different user:

  ```bash
  sudo usermod -aG usrp-rc <user>
  ```

  The change applies at the next login. Without the group, only `root` can use the
  terminal.
- The terminal is available only on the computer that runs `usrp-rc`. For remote
  access, log in with SSH.
- Two connections are permitted: for example, a session and one entry from a script. A
  third connection closes the oldest. That terminal shows `taken over`. Push Enter there
  to connect again. Thus, a session that a bad network connection left open cannot lock
  out the operator.
- If `usrp-rc` stops, the terminal connects again every 2 seconds.
- If the terminal cannot be made, `usrp-rc` operates without it and logs a warning.

---

## 12. Usage statistics

### 12.1 Function

`usrp-rc` counts key-ups and minutes of traffic. Local traffic and link traffic both
count, separately and as a total. The count starts at the last reset. Kerchunks and
time-outs do not count.

The usage command (`38`) and the `{keyups}` and `{minutes}` variables speak these values.
See [7.5](#75-variables).

If local and link traffic overlap, all of the time counts for the source that stops last.

`usrp-rc` keeps no history. For usage by hour, day or month, use a producer. See
[Appendix C](#appendix-c-producer-interface).

### 12.2 Reset

A macro with `stats=reset` resets the count. Without such a macro, the count is never
reset.

```ini
[macros]
stats_zero = id=08 stats=reset

[schedule]
daily_reset = once daily 00:00 stats_zero
```

- With `id=`, a control operator can also reset the count by command. See
  [9.5](#95-execute-and-revert-by-command).
- An `announce=` speaks the values from before the reset.
- The largest value that a message can speak is 99,999.
- The log shows `stats: RESET by macro 'stats_zero'`.

### 12.3 Statistics file

The default file is `/var/local/usrp-rc/stats`. It contains one line for each
source:

```text
# usrp-rc usage since the last reset: source keyups seconds
local 42 1310.5
link 17 655.0
```

| Item | Behavior |
| --- | --- |
| Save | Each 15 minutes if the values changed, at each reset, and at each normal stop. A power failure loses a maximum of 15 minutes. |
| Damage | `usrp-rc` keeps the lines that it can read. |
| Write failure | The count continues until the next restart. The log shows a warning. |
| Other location | Set `[stats] file`. An empty value keeps the values in memory only. |

> **Note:** The service can write only to `/var/local/usrp-rc`. A file in a different
> location also needs a `ReadWritePaths` line in the service file.

---

## 13. Settings reference

The default applies when a setting is not in the file. A value out of range is a
configuration error. A macro can change the settings in `[timers]`, `[audio]`,
`[dtmf]` and `[events]`, with some exceptions. See [9.3](#93-settings).

### 13.1 Top level

These settings go before the first section.

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `callsign` | None | Letters and digits | Used by `{call}`. Add `/R` or `REPEATER` in the message. |

### 13.2 `[log]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `level` | `info` | `error`, `warn`, `info`, `debug` | Quantity of log data |

### 13.3 `[radio]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `interface` | `mmdvm` | `mmdvm`, `rb-nano` | The connection to the radio. See [1.1](#11-scope). |

### 13.4 `[mmdvm]`

Applies when `[radio] interface = mmdvm`. See [section 4](#4-mmdvm-interface). The
connection to MMDVM-Host on the same computer.

| Setting | Default | Function |
| --- | --- | --- |
| `local_address` | `127.0.0.1` | Address on which `usrp-rc` receives. Equal to `GatewayAddress` in MMDVM-Host. |
| `local_port` | `4810` | Port on which `usrp-rc` receives. Equal to `GatewayPort` in MMDVM-Host. |
| `rpt_address` | `127.0.0.1` | Address of MMDVM-Host. Equal to `LocalAddress` in MMDVM-Host. |
| `rpt_port` | `3810` | Port of MMDVM-Host. Equal to `LocalPort` in MMDVM-Host. |

These settings have the same names and functions as `[Network]` in `FMGateway.ini`. Set
the ports to agree with `MMDVM-Host.ini`. For the procedure, see
[README.md](README.md#mmdvm-host-integration).

### 13.5 `[rb-nano]`

Applies when `[radio] interface = rb-nano`. See [section 5](#5-rb-nano-interface). The
board sets the pins and the codec device: they have no settings.

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `rx_audio` | None | `flat`, `processed` | Necessary. See [5.3](#53-receiver-connection). |
| `rx_access` | `cos` | `cos`, `ctcss`, `or`, `and` | What makes the receiver active. See [5.3](#53-receiver-connection). |
| `rx_carrier` | `cos` | `cos`, `noise` | The COS source. Used when `rx_access` is `cos`, `or` or `and`. |
| `rx_tone` | None | `input`, `decode` | The CTCSS source. Necessary when `rx_access` is `ctcss`, `or` or `and`. |
| `rx_tone_hz` | None | EIA CTCSS tones | Necessary when `rx_tone = decode` |
| `rx_noise_ref` | Not set | -120 to 0 | Noise with no signal, dBFS. Necessary when `rx_carrier = noise`. See [Receive level](#receive-level). |
| `rx_noise_open` | `5` | 0-60 | Quieting that opens the noise squelch, dB |
| `rx_noise_close` | `-3` | -60 to 0 | Advanced. Close point, dB relative to `rx_noise_open` |
| `rx_noise_strong` | `3` | 0-60 | Advanced. Strong signal, dB relative to `rx_noise_open` |
| `rx_noise_tail_ms` | `250` | 0-2000 | Advanced. Tail after a weak signal, ms |
| `rx_tone_tail_ms` | `200` | 0-2000 | Advanced. Tail after the decoded tone is lost, ms. See [5.5](#55-ctcss-decode). |
| `rx_boost_db` | `0` | 0 to 6 | Analog boost before the ADC, dB, 1.5 dB a step. See [Receive level](#receive-level). |
| `rx_gain` | `1.0` | 0-10 | Digital multiplier after the ADC and the receive filters. See [5.8](#58-levels-and-timing). |
| `tx_tone` | `none` | `none`, `main`, `aux` | See [5.6](#56-transmitter-connection) |
| `tx_tone_hz` | None | EIA CTCSS tones | Necessary when `tx_tone` is not `none` |
| `tx_tone_level` | `0.1` | 0.03-0.3 | Fraction of full scale. See [Transmit level](#transmit-level). |
| `tx_ste` | `none` | `none`, `chicken`, `reverse` | See [5.7](#57-squelch-tail-elimination) |
| `tx_audio` | None | `flat`, `processed` | Necessary. Must be `flat` when `tx_tone = main`. See [5.6](#56-transmitter-connection). |
| `tx_limit` | The highest value | 0, or -30 to the highest value | Clip level, dBFS. The highest value is -2, less the share of a CTCSS tone on MAIN. 0 = off, with a warning. |
| `tx_level_db` | `0` | -30 to 0 | Analog attenuator after the DAC, dB |

`rx_audio` and `tx_audio` have no defaults. The radio wiring decides them, and a wrong
default gives audio that operates but is incorrect.

> **Note:** `[audio] ste_delay_ms` is a different function. It delays received audio to
> remove the squelch tail of the repeater receiver. `tx_ste` removes the squelch tail in
> the receivers of the users.

### 13.6 `[link]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `enabled` | `true` | `true`, `false` | The repeater has a link |
| `start_on` | `true` | `true`, `false` | The link is on at start, and after a macro with `link=` reverts |
| `auto_off_min` | `0` | 0-10080 | Turns the link off after this number of minutes. 0 is off. See [10.1](#101-link-state). |
| `auto_off_mode` | `idle` | `idle`, `absolute` | `idle`: minutes with no link traffic. `absolute`: minutes after the link turns on. |
| `remote_host` | None | | IPv4 address of the USRP peer, for example `127.0.0.1`. Host names are not accepted. Necessary when `enabled` is true. |
| `remote_port` | `34001` | | Port of the peer |
| `local_port` | `34002` | | Port on which `usrp-rc` receives |
| `bind_address` | `0.0.0.0` | | IPv4 address on which `usrp-rc` receives |
| `codec` | `pcm` | `pcm`, `opus` | Audio format that `usrp-rc` sends to the link. It receives both. |
| `opus_bitrate` | `8000` | 4000-64000 | Applies when `codec = opus`. One frame must be 256 bytes or less: `opus_bitrate` × `opus_frame_ms` / 8000. |
| `opus_frame_ms` | `60` | 20, 40, 60 | Applies when `codec = opus`. Received audio can use any of these. See [Opus frame size](#opus-frame-size). |

### 13.7 `[timers]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `kerchunk` | `0.5` | 0-60 | The repeater ignores a carrier shorter than this time. |
| `ct_delay` | `0.5` | 0-60 | Time from carrier stop to the courtesy tone |
| `hang` | `2.5` | 0-600 | Time that the transmitter stays on after the courtesy tone |
| `timeout` | `180` | 0-3600 | Local time-out timer. It resets at the courtesy tone (the end of `ct_delay`), also with no tone set. 0 is off. |
| `link_timeout` | `180` | 0-3600 | Link time-out timer. It resets each time the link unkeys. 0 is off. |
| `timeout_warning` | `20` | 0-3600 | Time before either time-out when `events.timeout_warning_message` starts. 0 is off. See [8.3.1](#831-time-out-warning). |
| `id_interval` | `600` | 1-86400 | ID timer, from the start of an ID. A value above 600 (the US limit of 10 minutes) causes a warning. See [8.1](#81-identification). |
| `id_anxious` | `60` | 0-3600 | Anxious ID period before the ID timer expires. Must be less than `id_interval`. |
| `tail_every` | `0` | 0-1000 | Tails between tail messages. 0 disables tail messages. |
| `tail_min_interval` | `0` | 0-86400 | Minimum seconds between tail messages. 0 is no limit. |

### 13.8 `[audio]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `master_gain` | `1.0` | 0-10 | Last multiplier on all controller audio. Set it for the transmitter deviation. |
| `morse_wpm` | `20` | 5-60 | CW speed, in words per minute. Above 20 with a CW ID causes a warning. See [8.1](#81-identification). |
| `morse_pitch` | `700` | 100-3400 | CW frequency, in Hz |
| `morse_level` | `0.9` | 0-2 | CW level |
| `impolite_morse_level` | `0.3` | 0-2 | CW level for an impolite ID |
| `voice_level` | `0.9` | 0-2 | Voice clip level |
| `tone_level` | `0.5` | 0-2 | Level of tones without `@LEVEL`. `dtmf.cover_message` uses the value at startup. |
| `voice_gap_ms` | `150` | 0-10000 | Length of a `_` pause |
| `ste_delay_ms` | `0` | 0-2000 | Delay of repeated audio and link audio, for squelch tail elimination. 0 is off. |
| `lead_trim_ms` | `0` | 0-2000 | Mute at the start of each transmission. 0 is off. |
| `keyup_delay_ms` | `0` | 0-10000 | Silence after the controller keys the transmitter for its own audio, before that audio. Not used when the transmitter is already on. |
| `message_gap_ms` | `0` | 0-10000 | Silence between two messages, between repeated audio and a message that follows it, and after the last message before the transmitter drops. `ct_delay` and the hang are silences of their own, so no gap is added to them. |

Levels above 1.0 are permitted, but they can cause clipping.

### 13.9 `[dtmf]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `enabled` | `false` | `true`, `false` | Enables DTMF commands |
| `pad_test_prefix` | `5` | 1-7 keys | Pad test prefix. Empty is off. |
| `time_code` | `39` | 2-7 keys | Time command. Empty is off. |
| `stats_code` | `38` | 2-7 keys | Usage command. Empty is off. |
| `echo_code` | `30` | 2-7 keys | Echo test. Empty is off. See [2.7](#27-echo-test). |
| `link_on_code` | `72` | 2-7 keys | Link-on command. Empty is off. |
| `link_off_code` | `73` | 2-7 keys | Link-off command. Empty is off. |
| `link_status_code` | `70` | 2-7 keys | Link-status command. Empty is off. |
| `control_op_prefix` | `123` | 1-7 keys | Control operator prefix. Empty disables all control operator commands. See [11.7](#117-control-operator-commands). |
| `read_prefix` | `4` | 1-7 keys | Read prefix: prefix + 2 digits. Empty is off. See [2.9](#29-read-a-message). |
| `read_00` to `read_99` | Empty | Message name | The message for read number 00 to 99 |
| `regen_code` | `31` | 2-7 keys | DTMF regen: code + keys to send. Empty is off. See [11.8](#118-dtmf-regen). |
| `regen_tone_ms` | `100` | 40-1000 | Regen tone length |
| `regen_gap_ms` | `100` | 40-1000 | Silence between regen tones |
| `regen_lead_ms` | `200` | 0-2000 | Silence on the link before the first regen tone |
| `regen_level` | `0.5` | 0-1 | Regen tone level |
| `min_tone_ms` | `40` | 30-1000 | Minimum tone length for a digit |
| `max_tone_ms` | `3000` | 100-60000 | A longer tone discards the entry. |
| `interdigit_ms` | `2000` | 100-60000 | A longer pause discards the digits before it. |
| `end_of_tx_ms` | `4000` | 100-600000 | A longer time from the last digit to the unkey discards the entry. |
| `mute_hang_ms` | `1500` | 0-60000 | Mute time after the last tone. Must be less than `interdigit_ms`. |
| `cover_message` | `dtmf_cover` | A message name, or empty | Plays on the repeater during the mute, one time after the other. Empty is silence. The link gets silence. See [11.4](#114-muting). |

### 13.10 `[stats]`

| Setting | Default | Function |
| --- | --- | --- |
| `file` | `/var/local/usrp-rc/stats` | Statistics file. Empty keeps the values in memory only. |

### 13.11 `[state]`

| Setting | Default | Function |
| --- | --- | --- |
| `file` | `/var/local/usrp-rc/state` | Keeps the repeater down state after a restart. Empty does not keep it. |

### 13.12 `[crx]`

| Setting | Default | Function |
| --- | --- | --- |
| `socket` | `/run/usrp-rc/crx.sock` | Socket of the control terminal. Empty disables the terminal. See [11.9](#119-control-terminal). |

### 13.13 `[events]`

All `[events]` settings are message names. Empty plays nothing. No event uses another
event's message in its place.

| Setting | Default | Lists | Section |
| --- | --- | --- | --- |
| `startup_message` | Empty | No | [8.5](#85-startup-message) |
| `initial_ids` | Empty | Yes | [8.1](#81-identification) |
| `mandatory_ids` | Empty | Yes | [8.1](#81-identification) |
| `anxious_id` | Empty | No | [8.1](#81-identification) |
| `impolite_id` | None. Necessary. | No | [8.1](#81-identification) |
| `ct_link_off_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `ct_link_on_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `ct_link_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `timeout_message` | Empty | No | [8.3](#83-time-out) |
| `timeout_cancel_message` | Empty | No | [8.3](#83-time-out) |
| `timeout_warning_message` | `timeout_beeps` | No | [8.3.1](#831-time-out-warning) |
| `tail_messages` | Empty | Yes | [8.6](#86-tail-messages) |
| `time_message` | `time_readback` | No | [8.4](#84-command-replies) |
| `stats_message` | `stats_readback` | No | [8.4](#84-command-replies) |
| `echo_message` | `echo_reply` | No | [8.4](#84-command-replies) |
| `echo_cancel_message` | `echo_cancel_reply` | No | [8.4](#84-command-replies) |
| `link_on_message` | `link_on_reply` | No | [8.4](#84-command-replies) |
| `link_off_message` | `link_off_reply` | No | [8.4](#84-command-replies) |
| `link_none_message` | `link_none_reply` | No | [8.4](#84-command-replies) |
| `repeater_up_message` | `repeater_up_reply` | No | [8.4](#84-command-replies) |
| `repeater_down_message` | `repeater_down_reply` | No | [8.4](#84-command-replies) |

A list holds a maximum of 8 names.

### 13.14 `[external]`

| Setting | Default | Function |
| --- | --- | --- |
| `dir` | `/run/usrp-rc/ext` | Directory of the producer files. An absolute path. |
| *name* | None | One line for each producer: `name = lifetime [fallback]`. The lifetime is 1 to 604800 seconds. The fallback is a message name and is optional. A maximum of 16 producers. |

A producer name has letters, digits and `_`. A fallback message cannot contain `{msg:}`
or producer variables. See [7.7](#77-producer-variables) and
[Appendix C](#appendix-c-producer-interface).

### 13.15 `[messages]`, `[macros]` and `[schedule]`

See [section 7](#7-messages) and [section 9](#9-macros-and-schedule).

---

## 14. Configuration examples

Add each example to the configuration. The message names are examples.

### 14.1 Rotate voice and CW IDs

```ini
[events]
mandatory_ids = id_cw,id_voice

[messages]
id_cw    = cw: {call}/R
id_voice = voice: THISIS {call} REPEATER
```

### 14.2 Show the link state with the courtesy tone

```ini
[events]
ct_link_off_message = comet
ct_link_on_message  = yellow_jacket
ct_link_message     = bumble_bee
```

### 14.3 Announce the time in the tail on weekends

```ini
[messages]
weekend_time = voice: F_GOOD {greeting} _ F_THE F_TIME F_IS {time} {ampm}

[macros]
time_tail = tail_messages=weekend_time tail_every=5

[schedule]
weekend_tail = weekends 08:00-20:00 time_tail
```

### 14.4 Speak the local usage only with command `38`

```ini
[messages]
stats_readback = voice: {keyups_local} KEY UP _S _ {minutes_local} MINUTES
```

### 14.5 Disable tail messages at night

```ini
[timers]
tail_every = 10

[events]
tail_messages = my_tail

[messages]
my_tail = voice: WELCOME TO {call}

[macros]
no_tail = tail_messages=

[schedule]
quiet_nights = daily 22:00-06:00 no_tail
```

### 14.6 Change the timers, the courtesy tone and the ID during a net

```ini
[messages]
net_ct = cw: N
net_id = voice: THISIS {call} NET

[macros]
net = timeout=600 hang=1 ct_link_on_message=net_ct ct_link_off_message=net_ct mandatory_ids=net_id

[schedule]
net = wed 19:30-20:30 net
```

### 14.7 Turn on the link only by command

```ini
[link]
remote_host = 127.0.0.1
start_on    = false
```

### 14.8 No courtesy tone, short tail

Some repeaters use no courtesy tone and a total tail of 1 to 2 seconds. Use `ct_delay`
as the tail, and set `hang` to 0. The transmitter stays on for `ct_delay`, then stops.
The local time-out timer resets at the end of `ct_delay`:

```ini
[timers]
ct_delay = 1.5
hang     = 0

[events]
ct_link_off_message =
ct_link_on_message  =
ct_link_message     =
```

A long hang with no tone is also correct. The time-out timer then resets at the end of
`ct_delay`, and the transmitter stays on for `hang` after that.

For no tail at all, see [6.1](#61-no-tail).

### 14.9 Delay the courtesy tone by 640 ms

Some courtesy tone specifications have a delay of 640 ms from squelch closure to the
first tone:

```ini
[timers]
ct_delay = 0.64
```

### 14.10 Read the weather with code `417`

The sample METAR producer ([C.5](#c5-sample-producers)) writes the fields of `wx`. A report is hourly, so
a lifetime of 90 minutes includes one late report.

```ini
[external]
wx = 5400

[dtmf]
read_17 = weather

[messages]
weather = voice: WEATHER {wx.source} _ {wx.time} _ {wx.wind} _ {wx.visibility} _ {wx.sky} {wx.weather} _ {wx.temp} _ {wx.dewpoint} _ {wx.pressure}
```

- `{wx.weather}` is empty if there is nothing to report, so it has no pause before it.
- This example has no fallback. A fallback plays once for each variable with no current
  data, here nine times.

---

## 15. Log and troubleshooting

### 15.1 Log

```bash
journalctl -u usrp-rc -f
```

At `log.level = info`, the log shows state changes, IDs, tail messages, macros, the
schedule and DTMF entries. The log names each message that plays. Use the log first to
find the cause of a problem.

### 15.2 Troubleshooting

| Symptom | Probable cause | Action |
| --- | --- | --- |
| No response to DTMF | `[dtmf] enabled = true` is not set. The default is off. | Set `enabled = true`. |
| No DTMF lines in the log | The decoder does not detect the tones. | At `log.level = info`, look for `dtmf: sequence started`. If it is not there, decrease `min_tone_ms`. At `log.level = debug`, look for short tones. |
| An entry starts, but no reply plays | The command did not execute, or its reply is empty. | Read the `dtmf:` line at the end of the entry. If a command executed, make sure that its reply setting in `[events]` is not empty. |
| `70`, `72` or `73` replies "No link service" | `link.enabled = false` | If the repeater has a link, set `[link] enabled = true` and `remote_host`. |
| `usrp-rc` does not start | Configuration error | Do `--check`. Correct the errors from the first error down. |
| `events.impolite_id is required` | `impolite_id` is not set. | Set `impolite_id` in `[events]`. |
| `events.ct_message: renamed` | Old setting name | Change it to `ct_link_on_message`. |
| `needs commas between names` | Spaces separate list names. | Change `id1 id2` to `id1,id2`. |
| `a variable needs the voice clip` | A stock clip is missing. | Do `sudo make install`. It replaces all stock clips. |
| No courtesy tone in one link state | The `ct_` setting for that state is empty. An empty setting plays no tone. | Set all three `ct_` settings. See [8.2](#82-courtesy-tones). |
| A tail message does not play | `tail_every` is 0, or the conditions are not true. | Look for the `tail_every` warning. On a quiet repeater, the `tail_every` count can be not yet reached. `tail_min_interval` can also prevent the message. |
| A read number plays nothing | The number has no message, or the producer data is not current and there is no fallback. | Look for `ERROR no message` or `external:` lines in the log. |
| A producer variable plays nothing or the fallback | The file is empty, stale, missing or dropped. | Read the `external:` line for that variable. See [Appendix C](#appendix-c-producer-interface). |
| `names no producer in [external]` | A variable names a producer that `[external]` does not declare. | Add the producer to `[external]`, or correct the name. |
| A window opens at the wrong time | The clock or the time zone is wrong. | Examine the clock and time zone with `timedatectl`. |
| A one-shot did not execute | `usrp-rc` did not operate at that minute, or the clock is wrong. | Look for `schedule: 'name' due` in the log. |
| A setting does not have the value in the configuration file, or in an open window | A macro changed it, or a window closed. | Look for the last `EXECUTED` or `REVERTED` in the log that changed it. See [Windows that overlap](#windows-that-overlap). |
| The usage count does not reset | No macro with `stats=reset` executes. | Add a one-shot. See [12.2](#122-reset). |
| Usage statistics go to an earlier value at restart | `usrp-rc` cannot write the file. | Look for `stats: can't save` in the log. Make sure that `/var/local/usrp-rc` exists and the service file is current. Then do `sudo systemctl daemon-reload`. |
| No audio from the link | The link is off. | Look for `link: turned OFF` in the log, or for `start_on = false`. |
| `rb-nano.rx_noise_ref is required` | The noise squelch has no reference. | Measure the reference. See [Receive level](#receive-level). |
| `pcm: ... Device or resource busy` at start | Another program uses the codec. | Stop the other program, for example a test with `arecord`. |
| `pcm: ... Invalid argument` at start | The codec cannot operate at 24000 Hz. | Examine `aplay -l`. The `analog-codec` overlay must be on. |
| `gpio: ... Permission denied` | `usrp-rc` does not run as root. | Use the installed service. It runs as root. |
| `gpio: ctcss GPIO 'PG6' ...` at start | The `uart1` overlay uses `PG6`. | Remove `uart1` from `overlays=`. See [README.md](README.md#rb-nano-setup). |
| `ptt: OFF ... DAC CLIPPED` | The transmit audio was louder than the DAC full scale. Each clipped sample is distortion. | Decrease `rx_gain` or the `[audio]` levels. Make sure that `tx_limit` is not 0 (off). |
| `rb-nano: capture OVERRUN` or `playback UNDERRUN` | The computer did not read or write the codec in time. Each one is a click. | Look for other programs that use much CPU or disk. |
| `rb-nano: no capture audio` | The codec stopped. | Restart the service. Examine `dmesg`. |
| The squelch does not open with a signal | No discriminator audio, or the level is too low. | Look at the quieting in `rb-nano: RX started`. Examine the level control on the interface board. |
| The transmitter stays on with no signal | The ~COS or ~CTCSS input is low: active. | Examine the receiver connection. An open input is inactive. |
| The repeater does not repeat anything | The repeater is down. | Look for `repeater DOWN` in the log. Enter the control operator prefix + `00`. To clear it without DTMF, stop the service, change `repeater = down` to `up` in `/var/local/usrp-rc/state`, and start the service. |

---

## Appendix A: Tone catalog

Use these tones by name, for example `ct_link_on_message = yellow_jacket`. The tones are in
`tones.conf`. An upgrade replaces this file.

> **Note:** Do not edit `tones.conf`. To change a tone, define a message with the same
> name in the configuration.

### One note or chord

| Name | Notes | Sound |
| --- | --- | --- |
| `honk` | `500+700:100` | Short, low two-note horn |
| `beep` | `880:100` | Plain high beep |
| `boop` | `440:100` | Plain low beep |
| `bloop` | `840+500:100` | Short two-note blend |
| `piano_chord` | `660+880:100` | Short, bright chord |
| `rolm` | `525+660:150` | Longer, soft chord |
| `quindar_on` | `2525:250` | Apollo-style high tone, start of a transmission |
| `quindar_off` | `2475:250` | Apollo-style high tone, end of a transmission |

### Rising

| Name | Notes | Sound |
| --- | --- | --- |
| `yellow_jacket` | `330:50 495:50 660:50` | Three fast rising notes |
| `bumble_bee` | `330:100 495:100 660:100` | The notes of `yellow_jacket`, at half speed |
| `ascending` | `500:50 750:50 1000:50` | Three fast rising notes, higher |
| `comet` | `500:100 500:100 750:100` | Two low notes, then a higher note |
| `stardust` | `750:125 880:80 880+1200:80` | Rising, with a bright chord at the end |

### Falling

| Name | Notes | Sound |
| --- | --- | --- |
| `descending` | `1000:50 750:50 500:50` | Three fast falling notes |
| `hornet` | `660:50 500:50 385:50` | Three fast falling notes, lower |
| `wasp` | `660:100 500:100 385:100` | The notes of `hornet`, at half speed |
| `tumbleweed` | `1000:20 800:20 600:20` | Very fast falling chirp |
| `shooting_star` | `800:100 800:100 540:100` | Two notes, then a lower note |
| `doorbell` | `800:75 400:50` | Ding-dong |
| `doorbell_chord` | `1450+725:75 725+360:50` | Ding-dong in octave chords |

### Up and down

| Name | Notes | Sound |
| --- | --- | --- |
| `fire_fly` | `1000+1200:120 1200+1400:80 600+800:100` | A chord rises, then drops low |
| `moonbounce` | `1000+800:50 800:50 600:50 1500:50` | Falls, then jumps high |
| `chirp_chomp` | `1500:20 1250:20 1000:20 750:20 500:20 2550:20` | Very fast fall, then a high blip |
| `dunce_cap` | `440+500:200 440+350:200` | Two long, low chords, falling |

### Repeated, with gaps

| Name | Notes | Sound |
| --- | --- | --- |
| `nextel_beep` | `1760:30 _30 1760:30 _30 1760:30` | Three fast high chirps |
| `function_complete` | `480+1200:40 _40 480+1200:40` | Two fast two-note chirps |
| `function_complete_2` | `900:60 _60 900:60` | Two fast beeps |

### Warnings

| Name | Notes | Sound |
| --- | --- | --- |
| `timeout_warn` | `1200:60@0.9 _20 1000:60@0.9 _20 800:60@0.9` | Loud, three falling notes |

### Repeating

One cycle each. The repeater plays them one time after the other.

| Name | Notes | Sound |
| --- | --- | --- |
| `dtmf_cover` | `440:100 _900` | One beep each second. The default `dtmf.cover_message`. |
| `timeout_beeps` | `880:50 _100 880:50 _800` | A double beep each second. The default `events.timeout_warning_message`. |

---

## Appendix B: Voice clips

`usrp-rc` includes 928 clips in `/usr/local/share/usrp-rc/vocab_8k/`. Clip names are not
case-sensitive: `repeater`, `Repeater` and `REPEATER` are the same clip. The lists below
use lowercase. A bold letter is the clip for that letter, for example `C` in
`voice: W ONE C`.

| Clip type | Function |
| --- | --- |
| `F_` clips | Female voice. The time variables use these clips. |
| Clips that start with `_` | Word endings, for example `_S` and `_TEEN`. They are clips, not pauses. A pause is `_` with only digits after it. |

### Standard voice

<table>
<tr><td><b>A</b></td><td><b>D</b></td><td><b>G</b></td><td><b>M</b></td><td><b>Q</b></td><td><b>T</b></td></tr>
<tr><td>a_m</td><td>d_</td><td>game</td><td>machine</td><td>quarter</td><td>take</td></tr>
<tr><td>abort</td><td>danger</td><td>gate</td><td>made</td><td>quebec</td><td>tango</td></tr>
<tr><td>about</td><td>date</td><td>gauge</td><td>main</td><td>question</td><td>target</td></tr>
<tr><td>above</td><td>day</td><td>gear</td><td>maintain</td><td>quiet</td><td>telephone</td></tr>
<tr><td>accept</td><td>days</td><td>get</td><td>make</td><td></td><td>temperature</td></tr>
<tr><td>accepted</td><td>dayton</td><td>give</td><td>male</td><td><b>R</b></td><td>ten</td></tr>
<tr><td>access</td><td>december</td><td>given</td><td>manager</td><td>radar</td><td>terminal</td></tr>
<tr><td>accessing</td><td>decrease</td><td>glide</td><td>manual</td><td>radial</td><td>test</td></tr>
<tr><td>acknowledge</td><td>decreasing</td><td>go</td><td>manually</td><td>radio</td><td>testing</td></tr>
<tr><td>action</td><td>degree</td><td>gold</td><td>march</td><td>radios</td><td>text</td></tr>
<tr><td>add</td><td>degrees</td><td>golf</td><td>mark</td><td>rain</td><td>than</td></tr>
<tr><td>adjust</td><td>delta</td><td>good</td><td>marker</td><td>range</td><td>thank</td></tr>
<tr><td>advanced</td><td>demonstration</td><td>good_bye</td><td>master</td><td>rate</td><td>thankyou</td></tr>
<tr><td>affirmative</td><td>denied</td><td>gray</td><td>match</td><td>re</td><td>that</td></tr>
<tr><td>after</td><td>deny</td><td>great</td><td>matched</td><td>reach</td><td>the_a</td></tr>
<tr><td>afternoon</td><td>departure</td><td>green</td><td>may</td><td>reached</td><td>the_b</td></tr>
<tr><td>again</td><td>detail</td><td>ground</td><td>mayday</td><td>read</td><td>thee</td></tr>
<tr><td>air</td><td>details</td><td>group</td><td>me</td><td>ready</td><td>thee1</td></tr>
<tr><td>alarm</td><td>device</td><td>gun_shot</td><td>mean</td><td>rear</td><td>their</td></tr>
<tr><td>alert</td><td>devices</td><td>gust</td><td>measure</td><td>receive</td><td>then</td></tr>
<tr><td>all</td><td>dial</td><td>gusting</td><td>measured</td><td>recognize</td><td>thin</td></tr>
<tr><td>aloft</td><td>digit</td><td>gusting_to</td><td>meet</td><td>record</td><td>thir_</td></tr>
<tr><td>alpha</td><td>digital</td><td></td><td>meeting</td><td>recorded</td><td>third</td></tr>
<tr><td>alternate</td><td>digits</td><td><b>H</b></td><td>mega</td><td>red</td><td>thirt</td></tr>
<tr><td>altimeter</td><td>dinner</td><td>hail</td><td>memory</td><td>redial</td><td>thirteen</td></tr>
<tr><td>altitude</td><td>direction</td><td>half</td><td>message</td><td>reject</td><td>thirty</td></tr>
<tr><td>amateur</td><td>directory</td><td>ham</td><td>messages</td><td>relay</td><td>this</td></tr>
<tr><td>american</td><td>dish</td><td>hamfest</td><td>meter</td><td>release</td><td>thisis</td></tr>
<tr><td>amp</td><td>disk</td><td>hamvention</td><td>micro</td><td>remain</td><td>thousand</td></tr>
<tr><td>amps</td><td>display</td><td>hang</td><td>middle</td><td>remark</td><td>three</td></tr>
<tr><td>an</td><td>distance</td><td>has</td><td>mike</td><td>remote</td><td>thunderstorm</td></tr>
<tr><td>and_a</td><td>distribution</td><td>have</td><td>miles</td><td>repair</td><td>thursday</td></tr>
<tr><td>and_b</td><td>divide</td><td>hazard</td><td>mill</td><td>repeat</td><td>tic</td></tr>
<tr><td>announce</td><td>divided</td><td>hazardous</td><td>milli</td><td>repeat_er</td><td>time</td></tr>
<tr><td>answer</td><td>do</td><td>haze</td><td>million</td><td>repeater</td><td>timer</td></tr>
<tr><td>applications</td><td>document</td><td>heading</td><td>minus</td><td>report</td><td>times</td></tr>
<tr><td>approach</td><td>does</td><td>heat</td><td>minute</td><td>reported</td><td>to</td></tr>
<tr><td>approve</td><td>door</td><td>heavy</td><td>minutes</td><td>reporting</td><td>toc</td></tr>
<tr><td>approved</td><td>doors</td><td>hello</td><td>mis</td><td>request</td><td>today</td></tr>
<tr><td>april</td><td>double</td><td>help</td><td>mismatched</td><td>response</td><td>tomorrow</td></tr>
<tr><td>area</td><td>down</td><td>henry</td><td>mist</td><td>reverse</td><td>tone</td></tr>
<tr><td>arrival</td><td>downwind</td><td>here</td><td>mix</td><td>rich</td><td>tone_beep</td></tr>
<tr><td>as</td><td>drain</td><td>hertz</td><td>mobile</td><td>rig</td><td>tone_beep1</td></tr>
<tr><td>ask</td><td>draw</td><td>high</td><td>modem</td><td>right</td><td>tone_beep3</td></tr>
<tr><td>associate</td><td>drawing</td><td>hit</td><td>moderate</td><td>road</td><td>tonight</td></tr>
<tr><td>associated</td><td>drizzle</td><td>hold</td><td>module</td><td>roger</td><td>too</td></tr>
<tr><td>asterisk</td><td>drop</td><td>home</td><td>monday</td><td>romeo</td><td>too_low</td></tr>
<tr><td>at</td><td>duplicate</td><td>hook</td><td>month</td><td>room</td><td>tool</td></tr>
<tr><td>attention</td><td>dust</td><td>hot</td><td>more</td><td>route</td><td>top</td></tr>
<tr><td>august</td><td></td><td>hotel</td><td>more_than</td><td>run</td><td>tornado</td></tr>
<tr><td>authorization</td><td><b>E</b></td><td>hour</td><td>morning</td><td></td><td>total</td></tr>
<tr><td>auto</td><td>each</td><td>hours</td><td>motor</td><td><b>S</b></td><td>tower</td></tr>
<tr><td>automatic</td><td>early</td><td>how</td><td>move</td><td>safe</td><td>toy_game_tone</td></tr>
<tr><td>auxilliary</td><td>east</td><td>hundred</td><td>moving</td><td>safety</td><td>traffic</td></tr>
<tr><td>available</td><td>echo</td><td></td><td>much</td><td>same</td><td>train_horn</td></tr>
<tr><td></td><td>edit</td><td><b>I</b></td><td></td><td>sample</td><td>transaction</td></tr>
<tr><td><b>B</b></td><td>editing</td><td>ice</td><td><b>N</b></td><td>sand</td><td>transmit</td></tr>
<tr><td>back</td><td>eight</td><td>icing</td><td>name</td><td>saturday</td><td>trim</td></tr>
<tr><td>bad</td><td>eighteen</td><td>id</td><td>nano</td><td>save</td><td>triple</td></tr>
<tr><td>ball_being_caught</td><td>eighth</td><td>identification</td><td>national</td><td>say</td><td>trouble</td></tr>
<tr><td>band</td><td>eighty</td><td>identify</td><td>near</td><td>scatter</td><td>true</td></tr>
<tr><td>bank</td><td>elevation</td><td>identity</td><td>negative</td><td>scattered</td><td>try</td></tr>
<tr><td>base</td><td>eleven</td><td>idle</td><td>net</td><td>schedule</td><td>tuesday</td></tr>
<tr><td>bat_hitting_ball</td><td>emergency</td><td>if</td><td>network</td><td>second</td><td>turbulence</td></tr>
<tr><td>battery</td><td>empty</td><td>im</td><td>new</td><td>seconds</td><td>turn</td></tr>
<tr><td>been</td><td>end</td><td>immediate</td><td>news</td><td>secret</td><td>twelve</td></tr>
<tr><td>before</td><td>enter</td><td>immediately</td><td>next</td><td>sector</td><td>twenty</td></tr>
<tr><td>begin</td><td>equal</td><td>implemented</td><td>night</td><td>secure</td><td>twice</td></tr>
<tr><td>behind</td><td>equals</td><td>in</td><td>nine</td><td>security</td><td>two</td></tr>
<tr><td>bell</td><td>equipment</td><td>inbound</td><td>niner</td><td>select</td><td>type</td></tr>
<tr><td>below</td><td>error</td><td>inch</td><td>nineteen</td><td>send</td><td></td></tr>
<tr><td>between</td><td>establish</td><td>increase</td><td>ninety</td><td>sense</td><td><b>U</b></td></tr>
<tr><td>big</td><td>established</td><td>increasing</td><td>ninth</td><td>sent</td><td>unchanged</td></tr>
<tr><td>birth</td><td>evacuate</td><td>india</td><td>no</td><td>september</td><td>under</td></tr>
<tr><td>black</td><td>evacuation</td><td>indicate</td><td>noisy</td><td>sequence</td><td>uniform</td></tr>
<tr><td>block</td><td>evening</td><td>indicated</td><td>noon</td><td>service</td><td>unit</td></tr>
<tr><td>blocked</td><td>example</td><td>information</td><td>normal</td><td>set</td><td>unix</td></tr>
<tr><td>blow</td><td>exceed</td><td>inspect</td><td>north</td><td>seven</td><td>unknown</td></tr>
<tr><td>blowing</td><td>exceeds</td><td>inspector</td><td>northeast</td><td>seventeen</td><td>unlimited</td></tr>
<tr><td>blue</td><td>excellent</td><td>instruments</td><td>northwest</td><td>seventh</td><td>until</td></tr>
<tr><td>board</td><td>exit</td><td>insufficient</td><td>not</td><td>seventy</td><td>up</td></tr>
<tr><td>bonus</td><td>expect</td><td>intruder</td><td>note</td><td>severe</td><td>up_to</td></tr>
<tr><td>book</td><td>explosion</td><td>invalid</td><td>notify</td><td>short</td><td>use_s</td></tr>
<tr><td>boost</td><td></td><td>is</td><td>november</td><td>shot</td><td>use_z</td></tr>
<tr><td>both</td><td><b>F</b></td><td>it</td><td>now</td><td>should</td><td>user</td></tr>
<tr><td>bottom</td><td>face</td><td>item</td><td>number</td><td>show</td><td></td></tr>
<tr><td>bravo</td><td>fail</td><td>its</td><td></td><td>showers</td><td><b>V</b></td></tr>
<tr><td>break</td><td>failed</td><td></td><td><b>O</b></td><td>showing</td><td>vacuum</td></tr>
<tr><td>breaking</td><td>failure</td><td><b>J</b></td><td>obscured</td><td>shut</td><td>valid</td></tr>
<tr><td>broke</td><td>false</td><td>january</td><td>oclock</td><td>side</td><td>value</td></tr>
<tr><td>broken</td><td>fan</td><td>juliet</td><td>october</td><td>sierra</td><td>variable</td></tr>
<tr><td>brown</td><td>farenheit</td><td>july</td><td>of</td><td>sight</td><td>vary</td></tr>
<tr><td>buffer</td><td>fast</td><td>june</td><td>off</td><td>signal</td><td>verify</td></tr>
<tr><td>build</td><td>feature</td><td></td><td>ohio</td><td>signaling</td><td>victor</td></tr>
<tr><td>bus</td><td>february</td><td><b>K</b></td><td>ohm</td><td>silver</td><td>violet</td></tr>
<tr><td>busy</td><td>feet</td><td>keep</td><td>ohms</td><td>single</td><td>visibility</td></tr>
<tr><td>button</td><td>female</td><td>key</td><td>oil</td><td>six</td><td>voice</td></tr>
<tr><td>by</td><td>field</td><td>kilo</td><td>ok</td><td>sixteen</td><td>volt</td></tr>
<tr><td></td><td>fif_</td><td>knots</td><td>old</td><td>sixth</td><td>voltage</td></tr>
<tr><td><b>C</b></td><td>fifteen</td><td>known</td><td>on</td><td>sixty</td><td>volts</td></tr>
<tr><td>calendar</td><td>fifth</td><td></td><td>one</td><td>sleet</td><td>volume</td></tr>
<tr><td>calibrate</td><td>fifty</td><td><b>L</b></td><td>only</td><td>slope</td><td></td></tr>
<tr><td>call</td><td>final</td><td>label</td><td>open</td><td>slot</td><td><b>W</b></td></tr>
<tr><td>calling</td><td>find</td><td>large</td><td>operate</td><td>slow</td><td>wait</td></tr>
<tr><td>calm</td><td>fire</td><td>laser</td><td>operation</td><td>small</td><td>wake</td></tr>
<tr><td>can</td><td>fires</td><td>last</td><td>operator</td><td>smoke</td><td>wake_up</td></tr>
<tr><td>cancel</td><td>first</td><td>late</td><td>or</td><td>snow</td><td>warn</td></tr>
<tr><td>cancelled</td><td>five</td><td>later</td><td>orange</td><td>some</td><td>warning</td></tr>
<tr><td>cannot</td><td>flame</td><td>launch</td><td>order</td><td>soon</td><td>warning1</td></tr>
<tr><td>caution</td><td>flap</td><td>leader</td><td>organization</td><td>sorry</td><td>warning_tone</td></tr>
<tr><td>ceiling</td><td>floor</td><td>left</td><td>original</td><td>sound</td><td>watch</td></tr>
<tr><td>celsius</td><td>flow</td><td>leg</td><td>oscar</td><td>sound2</td><td>water</td></tr>
<tr><td>center</td><td>flush</td><td>less</td><td>other</td><td>sound4</td><td>watt</td></tr>
<tr><td>centi</td><td>fog</td><td>less_than</td><td>out</td><td>sound5</td><td>watts</td></tr>
<tr><td>change</td><td>foot</td><td>level</td><td>outer</td><td>south</td><td>way</td></tr>
<tr><td>changed</td><td>for</td><td>license</td><td>output</td><td>southeast</td><td>weather</td></tr>
<tr><td>charlie</td><td>form</td><td>light</td><td>over</td><td>southwest</td><td>wednesday</td></tr>
<tr><td>check</td><td>forty</td><td>lights</td><td>overcast</td><td>speech</td><td>weight</td></tr>
<tr><td>chime</td><td>forward</td><td>like</td><td></td><td>speed</td><td>welcome</td></tr>
<tr><td>chime1</td><td>four</td><td>lima</td><td><b>P</b></td><td>spray</td><td>west</td></tr>
<tr><td>choice</td><td>fourteen</td><td>limit</td><td>p_m</td><td>squawk</td><td>when</td></tr>
<tr><td>circuit</td><td>fourth</td><td>limited</td><td>papa</td><td>stabilize</td><td>where</td></tr>
<tr><td>clear</td><td>foxtrot</td><td>line</td><td>part</td><td>stable</td><td>which</td></tr>
<tr><td>clearance</td><td>free</td><td>lines</td><td>partial</td><td>stall</td><td>while</td></tr>
<tr><td>climb</td><td>freedom</td><td>link</td><td>partially</td><td>star</td><td>whiskey</td></tr>
<tr><td>clock</td><td>freezing</td><td>list</td><td>party</td><td>start</td><td>whistle</td></tr>
<tr><td>close</td><td>frequency</td><td>load</td><td>pass</td><td>state</td><td>white</td></tr>
<tr><td>closed</td><td>friday</td><td>local</td><td>past</td><td>stop</td><td>will</td></tr>
<tr><td>club</td><td>from</td><td>location</td><td>patch</td><td>stopped</td><td>wind</td></tr>
<tr><td>code</td><td>front</td><td>lock</td><td>path</td><td>storm</td><td>window</td></tr>
<tr><td>cold</td><td>fuel</td><td>locked</td><td>pause_</td><td>straight</td><td>windows</td></tr>
<tr><td>come</td><td>full</td><td>long</td><td>pellets</td><td>stray</td><td>wing</td></tr>
<tr><td>command</td><td>function</td><td>look</td><td>penalty</td><td>success</td><td>with</td></tr>
<tr><td>communication</td><td></td><td>loop</td><td>per</td><td>successful</td><td>word</td></tr>
<tr><td>communications</td><td></td><td>lose</td><td>percent</td><td>sunday</td><td>work</td></tr>
<tr><td>complete</td><td></td><td>loss</td><td>period</td><td>supervisor</td><td>world</td></tr>
<tr><td>compute</td><td></td><td>lost</td><td>permit</td><td>supply</td><td>wrong</td></tr>
<tr><td>computer</td><td></td><td>low</td><td>permitted</td><td>suspect</td><td></td></tr>
<tr><td>condition</td><td></td><td>lower</td><td>phaser</td><td>switch</td><td><b>X</b></td></tr>
<tr><td>conference</td><td></td><td>lunch</td><td>phone</td><td>synthesis</td><td>xray</td></tr>
<tr><td>congratulations</td><td></td><td></td><td>pick</td><td>system</td><td></td></tr>
<tr><td>connect</td><td></td><td></td><td>pico</td><td>systems</td><td><b>Y</b></td></tr>
<tr><td>contact</td><td></td><td></td><td>place</td><td></td><td>yankee</td></tr>
<tr><td>continue</td><td></td><td></td><td>plan</td><td></td><td>year</td></tr>
<tr><td>control</td><td></td><td></td><td>play</td><td></td><td>yellow</td></tr>
<tr><td>copy</td><td></td><td></td><td>player</td><td></td><td>yes</td></tr>
<tr><td>correct</td><td></td><td></td><td>pleasant_tone</td><td></td><td>yesterday</td></tr>
<tr><td>count</td><td></td><td></td><td>please</td><td></td><td>you</td></tr>
<tr><td>course</td><td></td><td></td><td>plus</td><td></td><td>your</td></tr>
<tr><td>court</td><td></td><td></td><td>point</td><td></td><td>youve</td></tr>
<tr><td>cross</td><td></td><td></td><td>police</td><td></td><td></td></tr>
<tr><td>crowd_noise</td><td></td><td></td><td>position</td><td></td><td><b>Z</b></td></tr>
<tr><td>crystals</td><td></td><td></td><td>possible</td><td></td><td>zed</td></tr>
<tr><td>current</td><td></td><td></td><td>pound</td><td></td><td>zero</td></tr>
<tr><td>custom</td><td></td><td></td><td>power</td><td></td><td>zone</td></tr>
<tr><td>cycle</td><td></td><td></td><td>practice</td><td></td><td>zulu</td></tr>
<tr><td></td><td></td><td></td><td>press</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>pressure</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>private</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>probe</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>proceed</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>proceeding</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>process</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>processed</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>professor</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>program</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>programming</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>progress</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>pull</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>purple</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>push</td><td></td><td></td></tr>
<tr><td></td><td></td><td></td><td>put</td><td></td><td></td></tr>
</table>

### Female voice

<table>
<tr><td>f_a_m</td><td>f_fifteen</td><td>f_good</td><td>f_oh</td><td>f_sixteen</td><td>f_time</td></tr>
<tr><td>f_afternoon</td><td>f_fifty</td><td>f_is</td><td>f_one</td><td>f_ten</td><td>f_twelve</td></tr>
<tr><td>f_eight</td><td>f_five</td><td>f_morning</td><td>f_p_m</td><td>f_the</td><td>f_twenty</td></tr>
<tr><td>f_eighteen</td><td>f_forty</td><td>f_nine</td><td>f_seven</td><td>f_thirteen</td><td>f_two</td></tr>
<tr><td>f_eleven</td><td>f_four</td><td>f_nineteen</td><td>f_seventeen</td><td>f_thirty</td><td></td></tr>
<tr><td>f_evening</td><td>f_fourteen</td><td>f_oclock</td><td>f_six</td><td>f_three</td><td></td></tr>
</table>

### Word endings

Add an ending after a word: `voice: KEY UP _S`.

<table>
<tr><td>_ed</td><td>_ing</td><td>_s</td><td>_teen</td><td>_ty</td><td></td></tr>
<tr><td>_er</td><td>_ment</td><td>_ss</td><td>_th</td><td></td><td></td></tr>
</table>

---

## Appendix C: Producer interface

A producer is a separate program that writes words for messages, for example a weather
report. This appendix gives the rules for a producer, and how to write messages for one.
`usrp-rc` reads the files of a producer when a message plays. It does not run the
producer and does not wait for it.

Producers are third-party extensions. `usrp-rc` supplies the interface in this appendix.
The author of each producer is responsible for that producer: its data source, its
words, its installation and its support. Each word must be a clip in the `usrp-rc`
vocabulary, or a clip that the producer supplies for `user_8k/` ([7.8](#78-site-voice-clips)). Any person can write a producer, in any
language, without changes to `usrp-rc`.

### C.1 Files

- One file for each field, at `<dir>/<producer>/<field>`. The default `dir` is
  `/run/usrp-rc/ext`. The producer name is its name in `[external]`.
- The `usrp-rc` user must be able to read the directories and the files.
- The modification time of the file is the time of the data, not the time of the write.
- Write a temporary file in the same directory, then rename it. Then `usrp-rc` never reads
  a part of a file.
- A file holds a maximum of 1024 bytes and 32 words. A number counts as the words that
  it speaks.
- A window can open on a field ([9.9](#99-producer-windows)). The schedule
  examines the field one time each minute. Keep the words in such a field for 1 minute
  or more, or the schedule can miss them.
- How the producer runs is not part of the interface: a timer, a service or a cron job.

### C.2 Contents

A file holds words separated by spaces or line breaks:

| Word | Result |
| --- | --- |
| A clip name | That clip. Use only clips installed in `/usr/local/share/usrp-rc/user_8k/` and `vocab_8k/`. |
| `_` or `_NNN` | A pause, as in a message |
| A number | The number, spoken. `1230` is "one thousand two hundred thirty", `-5` is "minus five" and `29.92` is "twenty nine point nine two". The maximum is 99999. |

Variables such as `{time}` in a file are not expanded.

### C.3 Results

When a message plays, each producer variable gets one of these results:

| File | Result |
| --- | --- |
| Current, with words | The words play. A file is current if it is younger than the lifetime. |
| Current and empty | Nothing plays. The producer has nothing to report. |
| Stale or missing | The fallback plays. |
| A word that is not a clip or a number, or a file over the limits | The fallback plays. `usrp-rc` drops the whole variable, because one missing word can change the meaning. |

The fallback plays in place of each such variable, each time. With no fallback, nothing
plays for the variable.

`--check` does not read the files, because they change. When a message plays, the log
shows each change of state of a variable, one time:

```text
external: {wx.temp} FRESH
external: {wx.temp} STALE, 10800 s old, lifetime 5400 s
external: {wx.sky} DROPPED, no clip 'CLOUDY'
external: {wx.wind} MISSING, No such file or directory
```

### C.4 Messages for a producer

The producer selects the words in each field. The operator must know them, and write the
messages to agree with them. For example:

| The producer writes | The message |
| --- | --- |
| `TEMPERATURE TWENTY NINE DEGREES` | `temp = voice: {wx.temp}` |
| `29` | `temp = voice: TEMPERATURE {wx.temp} DEGREES` |

- The words of the message always play. If the variable has no current data, the
  fallback or nothing plays between them.
- If a variable plays nothing, the pauses on the two sides of it play one after the
  other.
- A producer can write its own words for data that it knows is missing, for example
  `NOT AVAILABLE`.

### C.5 Sample producers

The source tree includes producers that operate on the K0USY and WA0EDA repeaters, in
`producers/`. They are samples. They show what a producer can do, and they are a start
point for other producers. They are not part of `usrp-rc` and are not necessary to
operate it.

Each sample has a README that gives its fields and its installation.

| Producer | Function |
| --- | --- |
| `producers/metar/` | The latest METAR weather report for one station, from the NOAA Aviation Weather Center |
| `producers/nws/` | The active National Weather Service watches and warnings for a list of counties, to open a window |
