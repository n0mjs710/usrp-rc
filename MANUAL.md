# usrp-rc Operation and Reference Manual

This manual applies to `usrp-rc` version 2.0. To see the installed version, enter
`usrp-rc --version`. For installation and the setup of each radio interface, see
[README.md](README.md).

## Common tasks

| Task | Section |
| --- | --- |
| Apply a configuration change | [3.3](#33-apply-a-change) |
| Find the default or the range of a setting | [13](#13-settings-reference) |
| Find a DTMF code | [2.1](#21-default-user-dtmf-commands), [11.7](#117-control-operator-commands) |
| Change the ID, or how often it plays | [8.1](#81-identification) |
| Change a courtesy tone | [8.2](#82-courtesy-tones), [Appendix A](#appendix-a-tone-catalog) |
| Make a tone | [7.4](#74-tone-segments) |
| Add a site voice clip | [7.10](#710-site-voice-clips) |
| Play a message in the tail | [8.6](#86-tail-messages) |
| Change the time-out timer or its warning | [8.3](#83-time-out) |
| Change settings on a schedule, for example for a net | [9.1](#91-function), [14.6](#146-change-the-timers-the-courtesy-tone-and-the-id-during-a-net) |
| Turn the link on or off | [10.1](#101-link-modes) |
| Turn the link off after a time | [10.3](#103-auto-off) |
| Connect to a reflector | [10.7](#107-reflector-registration) |
| Take the repeater down | [11.7](#117-control-operator-commands) |
| Use the control terminal | [11.9](#119-control-terminal) |
| Read the weather | [14.10](#1410-read-the-weather-with-code-417), [Appendix C](#appendix-c-producer-interface) |
| Set the controller audio levels | [7.6](#76-levels) |
| Set the receive level (rb-nano) | [5.8](#58-receive-level) |
| Set the transmit level (rb-nano) | [5.9](#59-transmit-level) |
| Remove the squelch tail | [5.7](#57-transmit-squelch-tail-elimination), [6.3](#63-delays-and-gaps) |
| Stop false DTMF digits | [11.5](#115-dtmf-decoder-tuning) |
| Reset the usage statistics | [12.2](#122-reset) |
| Find the cause of a fault | [15.2](#152-troubleshooting) |

## Contents

- [1. Introduction](#1-introduction)
  - [1.1 Scope](#11-scope)
  - [1.2 Terms](#12-terms)
  - [1.3 Units](#13-units)
- [2. Over-the-air operation](#2-over-the-air-operation): for radio users, to print separately
  - [2.1 Default user DTMF commands](#21-default-user-dtmf-commands)
  - [2.2 Special keys](#22-special-keys)
  - [2.3 Command entry](#23-command-entry)
  - [2.4 Discarded entries](#24-discarded-entries)
  - [2.5 DTMF pad test](#25-dtmf-pad-test)
  - [2.6 DTMF regen](#26-dtmf-regen)
  - [2.7 Echo test](#27-echo-test)
  - [2.8 Read a message](#28-read-a-message)
- [3. Configuration file](#3-configuration-file)
  - [3.1 Location](#31-location)
  - [3.2 Format](#32-format)
  - [3.3 Apply a change](#33-apply-a-change)
  - [3.4 Configuration errors](#34-configuration-errors)
  - [3.5 Command line](#35-command-line)
- [4. MMDVM interface](#4-mmdvm-interface): read 4 or 5, for the interface in use
  - [4.1 Function](#41-function)
  - [4.2 Versions](#42-versions)
  - [4.3 Setup](#43-setup)
- [5. rb-nano interface](#5-rb-nano-interface)
  - [5.1 Function](#51-function)
  - [5.2 rb-nano hardware](#52-rb-nano-hardware)
  - [5.3 Receiver connection](#53-receiver-connection)
  - [5.4 Noise squelch](#54-noise-squelch)
  - [5.5 CTCSS decode](#55-ctcss-decode)
  - [5.6 Transmitter connection](#56-transmitter-connection)
  - [5.7 Transmit Squelch tail elimination](#57-transmit-squelch-tail-elimination)
  - [5.8 Receive level](#58-receive-level)
  - [5.9 Transmit level](#59-transmit-level)
  - [5.10 Timing](#510-timing)
- [6. Transmission cycle](#6-transmission-cycle)
  - [6.1 No tail](#61-no-tail)
  - [6.2 Kerchunk](#62-kerchunk)
  - [6.3 Delays and gaps](#63-delays-and-gaps)
- [7. Messages](#7-messages)
  - [7.1 Definition](#71-definition)
  - [7.2 Voice segments](#72-voice-segments)
  - [7.3 CW segments](#73-cw-segments)
  - [7.4 Tone segments](#74-tone-segments)
  - [7.5 DTMF segments](#75-dtmf-segments)
  - [7.6 Levels](#76-levels)
  - [7.7 Variables](#77-variables)
  - [7.8 Message references](#78-message-references)
  - [7.9 Producer variables](#79-producer-variables)
  - [7.10 Site voice clips](#710-site-voice-clips)
  - [7.11 Limits](#711-limits)
  - [7.12 Validation](#712-validation)
  - [7.13 Unused messages](#713-unused-messages)
- [8. Events](#8-events)
  - [8.1 Identification](#81-identification)
  - [8.2 Courtesy tones](#82-courtesy-tones)
  - [8.3 Time-out](#83-time-out)
  - [8.4 Command replies](#84-command-replies)
  - [8.5 Startup message](#85-startup-message)
  - [8.6 Tail messages](#86-tail-messages)
  - [8.7 Kerchunk messages](#87-kerchunk-messages)
- [9. Macros and schedule](#9-macros-and-schedule)
  - [9.1 Function](#91-function)
  - [9.2 Macros](#92-macros)
  - [9.3 Settings](#93-settings)
  - [9.4 List operators](#94-list-operators)
  - [9.5 Execute and revert by command](#95-execute-and-revert-by-command)
  - [9.6 Schedule entries](#96-schedule-entries)
  - [9.7 Days](#97-days)
  - [9.8 Announcements](#98-announcements)
  - [9.9 Producer windows](#99-producer-windows)
  - [9.10 Timing](#910-timing)
  - [9.11 Limits](#911-limits)
  - [9.12 Test a schedule entry](#912-test-a-schedule-entry)
  - [9.13 Functions not available](#913-functions-not-available)
- [10. Link](#10-link)
  - [10.1 Link modes](#101-link-modes)
  - [10.2 Codec](#102-codec)
  - [10.3 Auto-off](#103-auto-off)
  - [10.4 Link audio level](#104-link-audio-level)
  - [10.5 Jitter buffer](#105-jitter-buffer)
  - [10.6 Traffic priority](#106-traffic-priority)
  - [10.7 Reflector registration](#107-reflector-registration)
- [11. DTMF control](#11-dtmf-control)
  - [11.1 Function](#111-function)
  - [11.2 Codes](#112-codes)
  - [11.3 Command levels](#113-command-levels)
  - [11.4 Muting](#114-muting)
  - [11.5 DTMF decoder tuning](#115-dtmf-decoder-tuning)
  - [11.6 Log](#116-log)
  - [11.7 Control operator commands](#117-control-operator-commands)
  - [11.8 DTMF regen](#118-dtmf-regen)
  - [11.9 Control terminal](#119-control-terminal)
- [12. Usage statistics](#12-usage-statistics)
  - [12.1 Function](#121-function)
  - [12.2 Reset](#122-reset)
  - [12.3 Statistics file](#123-statistics-file)
- [13. Settings reference](#13-settings-reference)
  - [13.1 Top level](#131-top-level)
  - [13.2 `[log]`](#132-log)
  - [13.3 `[radio]`](#133-radio)
  - [13.4 `[mmdvm]`](#134-mmdvm)
  - [13.5 `[rb-nano]`](#135-rb-nano)
  - [13.6 `[link]`](#136-link)
  - [13.7 `[timers]`](#137-timers)
  - [13.8 `[audio]`](#138-audio)
  - [13.9 `[dtmf]`](#139-dtmf)
  - [13.10 `[stats]`](#1310-stats)
  - [13.11 `[state]`](#1311-state)
  - [13.12 `[crx]`](#1312-crx)
  - [13.13 `[events]`](#1313-events)
  - [13.14 `[external]`](#1314-external)
  - [13.15 `[messages]`, `[macros]` and `[schedule]`](#1315-messages-macros-and-schedule)
- [14. Configuration examples](#14-configuration-examples)
  - [14.1 Rotate voice and CW IDs](#141-rotate-voice-and-cw-ids)
  - [14.2 Show the link state with the courtesy tone](#142-show-the-link-state-with-the-courtesy-tone)
  - [14.3 Announce the time in the tail on weekends](#143-announce-the-time-in-the-tail-on-weekends)
  - [14.4 Speak the local usage only with command `38`](#144-speak-the-local-usage-only-with-command-38)
  - [14.5 Disable tail messages at night](#145-disable-tail-messages-at-night)
  - [14.6 Change the timers, the courtesy tone and the ID during a net](#146-change-the-timers-the-courtesy-tone-and-the-id-during-a-net)
  - [14.7 Turn on the link only by command](#147-turn-on-the-link-only-by-command)
  - [14.8 No courtesy tone, short tail](#148-no-courtesy-tone-short-tail)
  - [14.9 Delay the courtesy tone by 640 ms](#149-delay-the-courtesy-tone-by-640-ms)
  - [14.10 Read the weather with code `417`](#1410-read-the-weather-with-code-417)
- [15. Log and troubleshooting](#15-log-and-troubleshooting)
  - [15.1 Log](#151-log)
  - [15.2 Troubleshooting](#152-troubleshooting)
- [Appendix A: Tone catalog](#appendix-a-tone-catalog)
- [Appendix B: Voice clips](#appendix-b-voice-clips)
- [Appendix C: Producer interface](#appendix-c-producer-interface)
  - [C.1 Files](#c1-files)
  - [C.2 Contents](#c2-contents)
  - [C.3 Results](#c3-results)
  - [C.4 Messages for a producer](#c4-messages-for-a-producer)
  - [C.5 Sample producers](#c5-sample-producers)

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

### 1.2 Terms

| Term | Meaning |
| --- | --- |
| ACC | Advanced Computer Controls, maker of the RC-85 and RC-96 controllers. `usrp-rc` follows its command model. |
| Configuration file | The file that `usrp-rc` reads at startup, and that a macro does not change |
| Control operator | A station that knows `control_op_prefix`. See [11.7](#117-control-operator-commands). |
| COS | Carrier operated switch. The signal that a station transmits. `usrp-rc` gets it from the radio interface and from the link. |
| Courtesy tone | The sound after a transmission. It shows that the next station can transmit. |
| Event | A setting that names the message for one occasion |
| Hang | The time that the transmitter stays on after the courtesy tone |
| ID types | Initial, mandatory, kerchunk, anxious and impolite. See [8.1](#81-identification). |
| Kerchunk | A short key-up with the transmitter off. See [6.2](#62-kerchunk). |
| Key-up | The start of a transmission into the repeater |
| Macro | A named set of changes to the operation of the repeater. See [section 9](#9-macros-and-schedule). |
| Message | A named sequence of voice, CW and tone audio |
| One-shot | A schedule entry with one time. It executes a macro one time. |
| Producer | A separate program that writes words for messages, for example a weather report. See [Appendix C](#appendix-c-producer-interface). |
| Reflector | A server that connects many links, for example `usrp-reflector`. See [10.7](#107-reflector-registration). |
| STE | Squelch tail elimination. Transmit: [5.7](#57-transmit-squelch-tail-elimination). Receive: [6.3](#63-delays-and-gaps). |
| Tail | The period from the end of a transmission to the end of the hang |
| USRP | The UDP audio protocol of the link. See [section 10](#10-link). |
| Window | A schedule entry with a start and an end. It executes a macro, then reverts it. |

### 1.3 Units

- Settings in `[timers]` are in seconds unless otherwise specified.
- Settings with names that end in `_ms` are in milliseconds.
- Levels use four units:

  | Unit | Meaning | Settings |
  | --- | --- | --- |
  | Fraction of full scale | Level of audio that `usrp-rc` generates. 1.0 is full scale. | `morse_level`, `impolite_morse_level`, `tone_level`, `tx_tone_level`, `regen_level`, `@LEVEL` |
  | Multiplier | Gain on audio that exists. 1.0 is no change. | `rx_gain`, `controller_gain`, `voice_level`, `send_gain`, `receive_gain` |
  | dB | Change of level. Names end in `_db`, or the setting is a quieting. | `rx_boost_db`, `tx_level_db`, `rx_noise_open`, `rx_noise_close`, `rx_noise_strong` |
  | dBFS | Level relative to codec full scale | `rx_noise_ref`, `tx_limit` |

---

## 2. Over-the-air operation

The codes, times and limits in this section are the defaults. The repeater operator can
change them, so the numbers on a given repeater can be different. The procedures and the
functions do not change. Ask the repeater operator for the values on that repeater.

### 2.1 Default user DTMF commands

These are the default codes. The repeater operator can change or disable each code. DTMF
commands operate only if the operator sets `[dtmf] enabled = true`. Macros can define additional
commands that are not listed here. Control operator commands are listed separately.

| Code | Command | Reply |
| --- | --- | --- |
| `39` | Time | "Good morning, the time is seven thirty A M" |
| `38` | Usage | "*n* key ups, *n* minutes": key-ups and minutes of traffic since the last reset |
| `30` | Echo test | "Echo test ready". Then your next transmission plays back. See [2.7](#27-echo-test). |
| `72` | Link on: transmit and receive | "Link transmit" |
| `71` | Link receive only: link audio is repeated, nothing is sent to the link | "Link receive" |
| `73` | Link off | "Link off" |
| `70` | Link status | "Link transmit", "Link receive" or "Link off". The link state does not change. |
| `4` + 2 digits | Read | The message for that number, for example a weather report. See [2.8](#28-read-a-message). |
| `5` + keys | DTMF Pad test | The keys. Use this command to test the DTMF tones of a radio. |
| `31` + keys | DTMF regen | The keys, as new DTMF tones. See [2.6](#26-dtmf-regen). |

### 2.2 Special keys

| Key | Function |
| --- | --- |
| `#` | Cancels the digits entered. A new command can then be entered. |
| `D` | Executes the command immediately. The repeater does not wait for the unkey. Use this key if a carrier does not drop. |
| `*` | As the first key of a transmission, and if the operator enables it: the DTMF after it is not muted, and is not a command, to the end of the transmission. It goes out on the repeater and to the link. |

During a DTMF pad test prefix or the regen code, `#` and `D` hold no special meaning. 
Only the unkey ends the entry. To stop the entry, pause for longer than the limit between
two digits (see [2.4](#24-discarded-entries)). The repeater discards the keys before 
the pause, and a new command can then be entered. Or stay keyed for longer than the 
limit after the last digit, then unkey.

### 2.3 Command entry

Enter one command per transmission.

1. Key the radio.
2. Enter the DTMF digits.
3. Unkey the radio.

Responses are after unkey, before the courtesy tone. A key-up stops the reply.

During digit entry:

- The repeater transmits a cover tone in place of the DTMF tones: a beep approximately
  one time each second (operators replaceable, including with silence).
- The link gets silence. At the second digit, the link unkeys for the rest of the
  transmission. A single false decode (talk-off) does not unkey the link.
- The start of the first digit can go out as a short blip unless STE delay is configured.
- The cover tone stops a short time after the last digit. Then repeat audio is restored.
- All DTMF tones are muted. To send DTMF to the system at the other end of the link,
  use DTMF regen ([2.6](#26-dtmf-regen)) or a leading `*` ([2.2](#22-special-keys)).
- Invalid digits/strings are discarded immediately. The next digit starts a new entry.

### 2.4 Discarded entries

The repeater discards an entry for these conditions:

| Condition | Default limit |
| --- | --- |
| One tone is too long | 3 seconds |
| The pause between two digits is too long | 2 seconds. Only the digits before the pause are discarded. |
| The transmission continues too long after the last digit | 4 seconds |
| The entry has too many digits | 32 |
| Digits entered can't form a command | None. The repeater discards them at once. |

Invalid entries are ignored, there is no response for an invalid DTMF string.

When the repeater has timed out a local transmission, or is down, it accepts only control
operator commands. Timed out, the command must end with `D` because time out implies the receiver is active.
See [8.3](#83-time-out) and [11.7](#117-control-operator-commands).

### 2.5 DTMF pad test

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

Use this command to send DTMF commands to the system at the other end of the link or a
device listening to the repeater output, for example an AllStarLink node. The repeater 
regenerates DTMF to eliminate cumulative distortion/twist and send clean tones.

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
  link. The prompt and the playback also do not go to the link.
- Playback is what the repeater transmitted. A DTMF tone entered during the echo test
  plays back as the cover tone.
- A key-up stops the playback.
- The repeater ignores DTMF commands in the recorded transmission, including repeater
  up and down. DTMF is muted.

### 2.8 Read a message

Enter `4` and a number of two digits, then unkey. The repeater plays the message that the
operator assigns to that number. For example, `417` will play the message set in `[dtmf] read_17`.

- The number always has two digits. For number 1, enter `401`.
- If the number has no message, nothing plays.

---

## 3. Configuration file

### 3.1 Location

| File | Function |
| --- | --- |
| `/etc/usrp-rc/usrp-rc.conf` | Configuration |
| `/etc/usrp-rc/usrp-rc.conf.sample` | Basic configuration for a typical repeater |
| `/etc/usrp-rc/usrp-rc.conf.full` | Every setting, at its default |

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
   usrp-rc --check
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

### 3.4 Configuration errors

`usrp-rc` does not start if the configuration has errors. `--check` shows all errors
together, with line numbers. For many typing errors, it also shows the probable correct
value:

```text
config: line 12: timers.hnag: unknown setting (did you mean timers.hang?)
config: line 20: events.impolite_id: no message named 'idd' (did you mean 'id'?)
config: line 31: messages.my_voice: no voice clip named 'THSIS'
```

### 3.5 Command line

```text
usrp-rc [option] [file]
```

Without a file, `usrp-rc` reads `/etc/usrp-rc/usrp-rc.conf`. The service starts it with no option.

| Option | Function |
| --- | --- |
| `--check` | Examine the configuration and the messages, then stop. See [3.4](#34-configuration-errors). |
| `--version` | Show the version, then stop |
| `--rx-level` | rb-nano: show the receive level. See [5.8](#58-receive-level). |
| `--tx-level` | rb-nano: transmit test signals to set the transmit level. See [5.9](#59-transmit-level). |
| `--ptt-off` | rb-nano: set PTT off, then stop. The service does this after each stop. |

`usrp-rc` reads `tones.conf`, `user_8k/` and `vocab_8k/` from the current directory first,
then from `/usr/local/share/usrp-rc`. In the source directory, it uses the files there.

---

## 4. MMDVM interface

**This section is for the MMDVM interface. It applies only when `usrp-rc` is integrated
with MMDVM-Host (`[radio] interface = mmdvm`).**

### 4.1 Function

MMDVM-Host and the MMDVM modem interface with the radio. `usrp-rc` takes the place of FMGateway.
It connects to MMDVM-Host, preferably on the same computer, with the FM Network protocol.

| Function | Done by |
| --- | --- |
| Receiver and transmitter audio processing | MMDVM and MMDVM-Host |
| COS | MMDVM-Host sends a start marker and an end marker for each received transmission. `usrp-rc` uses these markers as COS. |
| CTCSS encode and decode | MMDVM and MMDVM-Host |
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
standalone on the Repeater-Builder NanoPi NEO interface board or an equivalent (home-brew friendly!)
(`[radio] interface = rb-nano`).**

### 5.1 Function

`usrp-rc` controls the radio directly. It also handles all receiver and transmitter audio processing
that the MMDVM modem does with the MMDVM interface, including noise squelch, CTCSS, STE, etc.

The rb-nano interface supports one radio port.

### 5.2 rb-nano hardware

| Item | Requirement |
| --- | --- |
| Computer | NanoPi NEO (Allwinner H3) with Armbian. `analog-codec` overlay on, `uart1` overlay off. For the setup, see [README.md](README.md#rb-nano-setup). |
| Codec | The H3 internal codec at 24000 Hz. `usrp-rc` sets this rate on the hardware device. It does not resample. |
| Interface board | rb-nano or similar (home-brew friendly!) |

The interface board connection assignment on the NanoPi NEO are as follows:

| Signal | Codec or GPIO | Direction | Active |
| --- | --- | --- | --- |
| Receive audio | MIC1, single-ended, through the level control on the interface board | Input | |
| MAIN TX audio | Line Out, left | Output | |
| AUX TX audio | Line Out, right, through the CTCSS low-pass filter on the interface board | Output | |
| PTT | `PA6` | Output | High |
| ~COS | `PG11` | Input | Low |
| ~CTCSS (tone detect) | `PG6` | Input | Low |
| RX active LED | `PG7` | Output | High, while the receiver is active (`rx_access` met) |

Inputs are debounced and must be stable for 20 ms before a change is accepted. Inputs are
internally pulled up in the NanoPi NEO. PTT and the LED are inactive at start and at stop. The service script 
also sets PTT inactive after `usrp-rc` stops for any reason, a crash using systemd to send 
`usrp-rc --ptt-off` as the service's `ExecStopPost`. If not using systemd, finding a way to add
this is strongly recommended.

The codec's capture clock paces the receiver and the transmitter. If no capture audio
arrives for 1 s, `usrp-rc` sets PTT inactive at once, logs `no capture audio`, and starts
the codec again each second until the audio comes back. Recurring loss of capture audio
not normal!

The `uart1` overlay uses `PG6` and `PG7`. With `uart1` on, `usrp-rc` cannot bind the
~CTCSS input or the RX active LED and does not start.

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

Internal Noise squelch and CTCSS decode need `flat` audio. Processed audio does not contain the
noise or the CTCSS tone.

| `rx_audio` | `rx_carrier` | `rx_tone` | Result |
| --- | --- | --- | --- |
| `processed` | `cos` | `input` | Valid. This also applies to a radio with one COS line that includes the CTCSS: use `rx_access = cos`. |
| `processed` | any | `decode` | **Error** |
| `processed` | `noise` | any | **Error** |
| `flat` | `cos`, `noise` | `input`, `decode` | Valid |

`usrp-rc --check` shows an error if the configured combination is invalid, and `usrp-rc` 
does not start.

#### Receive audio processing

| Step | `flat` | `processed` |
| --- | --- | --- |
| Boost, `rx_boost_db` (analog, before the ADC) | Yes | Yes |
| Noise squelch, from the audio before the filters | When `rx_carrier = noise` | No |
| CTCSS decode, from the audio before the filters | When `rx_tone = decode` | No |
| CTCSS high-pass filter, 300 Hz | Yes | No |
| De-emphasis, 6 dB per octave (750 µs), 0 dB at 300 Hz | Yes | No |
| Low-pass filter 3000 Hz, and conversion to 8000 Hz | Yes | Yes |
| `rx_gain` (digital): the level to the rest of `usrp-rc` | Yes | Yes |

### 5.4 Noise squelch

The noise squelch measures the noise from 4 to 5 kHz in the discriminator audio. A
signal decreases this noise ("quieting"). The settings are in dB of quieting, relative to
the noise with no signal, `rx_noise_ref`.

The squelch is generated by DSP, but works like an analog circuit, employing the same
dual-time closure architecture as the Motorola MICOR. Strong signals close the squelch
gate immediately on loss of signal, weaker signals hold the gate open to avoid clipping
of weak and fluttering signals. There is no noise crash on strong signals.

`rx_noise_open` is the squelch setting. The close point and the strong point are
relative to it. Usually, do not change the advanced settings.

Normal settings:

| Setting | Default | Function |
| --- | --- | --- |
| `rx_noise_ref` | Not set | Noise level with no signal, in dBFS. Necessary. |
| `rx_noise_open` | 5 | Quieting that opens the squelch, dB |

Advanced users only – recommended to accept the defaults and not change these!

| Setting | Default | Function |
| --- | --- | --- |
| `rx_noise_close` | -3 | The close point, dB relative to `rx_noise_open`. The default gives 2 dB of quieting. The difference is the hysteresis. |
| `rx_noise_strong` | 3 | The strong point, dB relative to `rx_noise_open`. The default gives 8 dB of quieting. |
| `rx_noise_tail_ms` | 250 | The tail after a weak signal, ms |

Measure `rx_noise_ref` with the receive level procedure, after the level is set. See
[Receive level](#58-receive-level). The log line `rb-nano: RX started  quieting=N dB` shows
the quieting of each signal.

### 5.5 CTCSS decode

The internal CTCSS decoder is performed in software. It mixes the audio down with a
quadrature oscillator at `rx_tone_hz` and measures the frequency from the phase change.
This rejects adjacent tones, even 150.0 and 151.4 Hz, much faster than a filter can.

| Setting | Default | Function |
| --- | --- | --- |
| `rx_tone_hz` | None | One of the 50 EIA CTCSS tones, or 150.0, for example `100.0` |

Advanced users only – recommended to accept the defaults and not change this!

| Setting | Default | Function |
| --- | --- | --- |
| `rx_tone_tail_ms` | 200 | Advanced. The decode holds for this time after the CTCSS tone is lost. If the CTCSS tone comes back in this time, the decode continues. 0 = no tail. |

### 5.6 Transmitter connection

The MAIN output carries the voice or voice+CTCSS. The AUX may be configured to carry CTCSS.

| Setting | Value | Meaning |
| --- | --- | --- |
| `tx_tone` | `none` | `usrp-rc` sends no CTCSS tone. The radio can have a CTCSS encoder that is always on. |
| | `main` | `usrp-rc` adds the CTCSS tone to the voice on MAIN. MAIN must go to a modulator input. |
| | `aux` | `usrp-rc` sends the CTCSS tone on AUX. Connect AUX to the tone input of the radio. |
| `tx_audio` | `flat` | MAIN goes to a modulator input. `usrp-rc` applies pre-emphasis. |
| | `processed` | MAIN goes to a microphone or line input. The radio applies its own pre-emphasis. |
| `tx_ste` | `none`, `chicken`, `reverse`, `reverse_180` | Squelch tail elimination. See [5.7](#57-transmit-squelch-tail-elimination). |

CTCSS tone on MAIN requires `tx_audio = flat` and a flat modulator input, and usrp-rc must provide pre-emphasis

| `tx_tone` | `tx_audio` | `tx_ste` | Result |
| --- | --- | --- | --- |
| `none` | `flat`, `processed` | `none` | Valid |
| `none` | any | not `none` | **Error**. There is no CTCSS tone to change. |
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

The voice high-pass filter keeps voice out of the CTCSS band. CTCSS is added after
the clipper, so the clipper does not change the CTCSS level.

If you use a modulator input that does not provide an IDC (instantaneous deviation control)
it is strongly recommended that you enable usrp-rc clipper/filter. The clipper clips at 
`tx_limit`, in dBFS. The low-pass filter after it removes the harmonics of the clipping, 
so no squared-off audio goes to the transmitter. The filter needs 2 dB of headroom, 
and a CTCSS tone on MAIN also uses a portion of available deviation. Thus the highest 
`tx_limit` is −2 dBFS, less the share of the CTCSS tone when `tx_tone = main`, for example
−2.63 dBFS with `tx_tone_level = 0.07`. This highest value is the default: there, the
clipper only protects the transmit path from audio that clips the DAC.

A lower `tx_limit` is a deviation limiter: set it with the transmit level procedure.
See [Transmit level](#59-transmit-level).

`tx_limit = 0` turns the clipper off. `usrp-rc --check` will show a warning when the clipper
is disabled. This is safe to ignore if you have ensured that the transmitter will not otherwise
over deviate.

Loud, low-pitched audio can pass the clipper with more than 2 dB of overshoot. If the DAC
clips, the `ptt: OFF` line in the log shows `DAC CLIPPED` and the number of samples. Each
clipped sample is distortion that goes to the transmitter. An occasional `DAC CLIPPED` is of
no concern. Regular DAC clipping indicates audio chain calibration is needed.

### 5.7 Transmit Squelch tail elimination

Transmit Squelch tail elimination (STE) closes the squelch of receivers that use CTCSS before the
carrier stops. Users then do not hear a noise burst when the repeater's transmitter drops. Receive STE
is available by way of the onboard dual-time constant squelch, or the built-in adjustable audio delay.

| `tx_ste` | After the controller releases the transmitter | Added time |
| --- | --- | --- |
| `none` | The transmitter stops. | 0 ms |
| `chicken` | The CTCSS tone stops. The transmitter stays on with no CTCSS tone, then stops. | `tx_chicken_ms`, 200 ms by default |
| `reverse` | The phase of the CTCSS tone shifts −120°, the Motorola standard. The transmitter stays on, then stops. | 180 ms |
| `reverse_180` | The phase of the CTCSS tone shifts 180°, the other common standard. The transmitter stays on, then stops. | 160 ms |

`tx_chicken_ms` sets the chicken burst in 20 ms steps, 20 to 1000 ms. The reverse bursts
are fixed: a receiver mutes only on a burst of the length it expects, and a burst that is
too long or too short lets the audio through. Most non-Motorola radios honor the Motorola
burst. The 180° standard is 150 ms; it is sent as 160 ms, because the transmitter drops on
a 20 ms boundary and a short burst may not mute.

The controller releases the transmitter at the end of the hang. See
[6](#6-transmission-cycle). The burst starts when the last audio has left the codec, 
thus, the STE comes after the end of the configured hang time. During the burst, 
the transmitter sends no audio.

### 5.8 Receive level

Set the receive level with the level control on the interface board. `usrp-rc --rx-level` shows
the level at the codec input.

Procedure:

1. Stop the service. The repeater is off the air until step 8.

   ```bash
   sudo systemctl stop usrp-rc
   ```

2. If the receive audio is squelch-gated, open the squelch of the receiver.
3. Start the measurement:

   ```bash
   sudo usrp-rc --rx-level
   ```

   Output updates every second:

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

   If the receiver cannot supply this level that's fine, a lower level down to about -15dBFS will
   still work great, and the codec's noise will stay well below the noise of a good receiver at full
   quieting. If you can't reach about -15dBFS, keep reading for another way to get there.

5. If the peak stays below −15 dBFS with the level control at maximum, push `+` to
   increase `rx_boost_db` until the peak is −15 dBFS or more. `-` decreases it. Each step
   is 1.5 dB, to a maximum of 6 dB.

6. Make note of the setting for `rx_boost_db` if not 0. If `rx_carrier = noise`, make note of
   `rx_noise_ref` shown. These numbers will be needed in a moment.

7. Stop the measurement with Ctrl-C.

8. Edit `/etc/usrp-rc/usrp-rc.conf` and enter the values you just recorded in the `[rb-nano]`
   configuration stanza and save the config. Then start the service with:

   ```bash
   sudo systemctl start usrp-rc
   ```

`--rx-level` does not read the configuration file and does not operate PTT. It only provides the values 
that you must add to the configuration. Repeat audio level from the receiver is adjusted in the
transmit level section. This is the baseline to optimize received audio level.

### 5.9 Transmit level

Set the transmit levels in this order. The CTCSS tone is first because all other modulation adds
to the base level of the CTCSS encoder.

| Step | Sets | Signal |
| --- | --- | --- |
| 1. CTCSS | `tx_tone_level`, and `tx_level_db` if necessary | `--tx-level`, CTCSS only |
| 2. Maximum deviation | `tx_limit` (clipper on), or `tx_level_db` (clipper off) | `--tx-level`, loud or clean 1 kHz |
| 3. Repeat level | `rx_gain` | A test tone into the receiver |
| 4. Controller audio | `[audio]` levels ([7.6](#76-levels)) | IDs and courtesy tones |

`usrp-rc --tx-level` keys the transmitter and sends one of three test signals, each with
the CTCSS tone. It uses the settings of the configuration file. Keys change the signal
and the levels, and each change shows a line with the values:

```text
CTCSS only   tx_level_db = 0.0   tx_tone_level = 0.070   tx_limit = -2.63
```

| Key | Function |
| --- | --- |
| `c` | switches modulation to CTCSS only, if a tone frequency is configured|
| `s` | Clean 1 kHz: a sine at the highest voice level the CODEC can safely produce along with the CTCSS tone if applicable (no clipper). |
| `l` | Loud 1 kHz: a 1 kHz tone at full scale into the clipper, with the CTCSS tone. Only when the clipper is on (waveform will appear slightly distorted). |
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
3. Maximum deviation, for example +/-5 kHz, CTCSS included:

   | Clipper | Push | Then |
   | --- | --- | --- |
   | On (`tx_limit` is not 0) | `l` | Push `-` until the deviation is the maximum. If the transmitter does not reach the maximum, keep `tx_limit` at its highest value. If using the clipper only to keep the audio inside the DAC's range, skip this step. |
   | Off (`tx_limit = 0`) | `s` | Push `<` until the deviation is the maximum, or for a radio that limits its own input, until it just starts to limit. Then repeat step 2, because `tx_level_db` is a post-DAC attenuator that also lowers the CTCSS level. |
4. Stop with Ctrl-C. Set `tx_level_db`, `tx_tone_level` and `tx_limit` in `[rb-nano]` to
   the values in the last line. If `tx_limit` is at its highest value, leave it out: it
   then follows `tx_tone_level`. Use `usrp-rc --check` to make sure your values are within range.
5. Repeat level. Use a signal generator and set a 1 kHz tone at +/-3 kHz deviation (wideband) into the
   receiver. Adjust `rx_gain` until the transmitter deviation is also 3 kHz + the deviation level of CTCSS
   from previous steps. This ensures that the level received is the level that is sent by the transmitter.
   Without a signal generator: measure the deviation of a portable radio with DTMF `3`
   held, less its CTCSS deviation. To do this, Set `[dtmf] enabled = false`, because the DTMF mute
   stops a DTMF test tone. Start the service (so that it will repeat). Then transmit DTMF `3`
   through the repeater, and adjust `rx_gain` until the repeater deviation, less its CTCSS deviation,
   is the same.
6. Controller audio: see [7.6](#76-levels). Then set `[dtmf] enabled` back if necessary.

At `tx_level_db = 0`, full scale on MAIN is approximately 3.2 V p-p (measured). If the
transmitter cannot reach its maximum deviation with `tx_level_db = 0` and `tx_limit` at
its highest value, the transmitter needs more audio than the codec supplies: use an
external amplifier.

| Setting | Default | Function |
| --- | --- | --- |
| `tx_level_db` | 0 | Analog attenuator after the DAC, −30 to 0 dB in steps of 1.5 dB. Both outputs. |
| `tx_tone_level` | 0.1 | Level of the CTCSS tone, 0.03 to 0.3 of full scale |
| `tx_limit` | The highest value | Clip level of the clipper, dBFS. 0 = off. |

### 5.10 Timing

| Timing | Value |
| --- | --- |
| Audio block | 20 ms |
| PTT on | At once. The transmitter is on approximately 40 ms before its first audio. |
| PTT off | When the last audio has left the codec, plus the burst |
| Receiver to transmitter, repeated audio | Approximately 60 ms |
| CTCSS decode | Approximately 120 ms; longer with a weak CTCSS tone |

usrp-rc provides very low latency both for repeat audio, and for decoding CTCSS. CTCSS is typically
faster than hardware decoders, and repeat audio latency is generally undetectable on the air.

---

## 6. Transmission cycle

Most timers and events start at one point in this cycle:

```text
 Carrier starts
   |  The repeater repeats the audio.
   |  Shorter than timers.kerchunk: kerchunk (see 6.2).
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

A local key-up during the CT delay or the hang time starts cycle again. The local time-out
timer then continues from its last value unless the CT delay has ended. A link key-up 
always starts the link time-out timer from zero.

With no courtesy tone, the local time-out timer still resets at the end of `ct_delay`.
For a short tail with no tone, use `ct_delay` as the hang: set `ct_delay` to the tail
length and `hang` to 0. The transmitter stays on for `ct_delay`, then stops. This requires
the transmitter to drop before the timeout timer is reset – a behavior common prior to the
advent of courtesy tones. See [14.8](#148-no-courtesy-tone-short-tail).

| Timer | Default | Function |
| --- | --- | --- |
| `kerchunk` | 0.5 s | Minimum carrier time for a full transmission. 0 is no kerchunk. |
| `ct_delay` | 0.5 s | Time from carrier stop to the courtesy tone. 0 is no delay. |
| `hang` | 2.5 s | Time from the end of the courtesy tone to transmitter stop. 0 is no hang. |
| `timeout` | 180 s | Maximum local transmission time |
| `link_timeout` | 180 s | Maximum link transmission time |
| `timeout_warning` | 20 s | Time before either time-out when the warning starts |

> **Note:** The log value `ptt: OFF ... duration` includes the carrier time, `ct_delay`,
> the courtesy tone and `hang`.

### 6.1 No tail

For no tail ("true zero hang time"):

```ini
[timers]
ct_delay = 0
hang     = 0

[events]
ct_link_off_message =
ct_link_rx_message  =
ct_link_on_message  =
ct_link_message     =
```

The transmitter stops in the next 20 ms audio frame after the carrier stops. An ID or a
command reply that is due still plays before the transmitter stops. You can't hear 20ms.

### 6.2 Kerchunk

A kerchunk is a transmission shorter than `timers.kerchunk` that starts with the
transmitter off. A short transmission that starts with the transmitter on (in the tail, or
a weak signal that drops out for a moment) is not a kerchunk: it gets the courtesy tone
and the tail.

A local kerchunk follows one of these rules. The first rule that applies is used:

| Condition | Result |
| --- | --- |
| The ID timer is not running and `kerchunk_ids` is set | A kerchunk ID plays in place of the initial ID. The courtesy tone and the tail follow. |
| `kerchunk_messages` is set | A kerchunk message plays. The courtesy tone and the tail follow. |
| `kerchunk_ids` is set | The courtesy tone and the tail, as for a full transmission. |
| Neither | No courtesy tone, no tail. |

When a kerchunk gets a tail, the transmission cycle is the same as for a full
transmission: an anxious ID or a tail message plays if it is due. The kerchunk does not
count in the usage statistics.

A link kerchunk and a kerchunk that stops a test tone always have no courtesy tone and no
tail. A keyup that stops a test tone can be a kerchunk, although the transmitter is on.

If a message every kerchunk is too frequent, messages that are only a pause may be added
to the `kerchunk_messages` list:

```ini
[messages]
quiet = tone: _1

[events]
kerchunk_messages = id_reminder, quiet, quiet
```

### 6.3 Delays and gaps

These `[audio]` settings are 0, off, by default.

| Setting | Function |
| --- | --- |
| `ste_delay_ms` | Delays local receive audio, to the repeat path and to the link. At the end of a transmission, the delayed audio is discarded, so the squelch tail and DTMF blips do not go out. Key-up and unkey are not delayed: silence fills the start of the transmission. |
| `lead_trim_ms` | Mutes the start of local receive audio in each transmission, to the repeat path and to the link, for example noise before the receiver audio is stable. It adds no delay. |
| `keyup_delay_ms` | Silence after the controller keys the transmitter for its own audio, before that audio. Not used when the transmitter is already on. |
| `message_gap_ms` | Silence between two messages, between repeated audio and a message that follows it, and after the last message before the transmitter stops. `ct_delay` and the hang are silences of their own: no gap is added to them. |

For transmit squelch tail elimination on rb-nano, see [5.7](#57-transmit-squelch-tail-elimination).

---

## 7. Messages

### 7.1 Definition

A message is a named sequence of audio in `[messages]`. It contains `voice:`, `cw:`,
`tone:` and `dtmf:` segments. `|` joins the segments:

```ini
[messages]
my_voice = voice: THISIS {call} REPEATER
my_cw    = cw: {call}/R
my_tone  = tone: 330:50 495:50 660:50
my_page  = dtmf: 123#
my_mix   = voice: THISIS {call} | tone: 880:100 | cw: {call}/R
```

### 7.2 Voice segments

A voice segment is a list of clip names. The clips play in sequence. For the stock clips, see
[Appendix B](#appendix-b-voice-clips).

| Item | Result |
| --- | --- |
| `REPEATER` | The clip `REPEATER` |
| `_` | A pause of `audio.voice_gap_ms` (150 ms by default) |
| `_400` | A pause of 400 ms |
| `{call}` | The callsign, spelled: `W1XYZ` plays `W ONE X Y Z` |
| `{time}` and other variables | See [7.7](#77-variables) |
| `{msg:name}` | The message `name`. See [7.8](#78-message-references). |

### 7.3 CW segments

A CW segment is the text to send. A space is a Morse word gap. `{call}` sends the callsign.
Add other text in the message, for example `{call}/R`.

`--check` shows each character that has no Morse code. The speed, pitch and level are in
`[audio]`.

### 7.4 Tone segments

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

For the tone catalog, see [Appendix A](#appendix-a-tone-catalog).

### 7.5 DTMF segments

A `dtmf:` segment sends DTMF keys, for example to page a radio. The groups play from left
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

### 7.6 Levels

`[audio]` sets one level for each segment type: `voice_level`, `morse_level`, `tone_level`
(tone and DTMF segments without `@LEVEL`), and `impolite_morse_level` for CW in an
impolite ID. `controller_gain` then multiplies all controller audio. A level above 1.0 can
clip.

1. Set `controller_gain` for the transmitter deviation. Start well below 1.0: a steady tone
   gives more deviation than speech at the same peak level.
2. Set `voice_level`, `morse_level` and `tone_level` to balance the sounds, usually a
   little below the repeat level. Voice and tones sound louder than an oscilloscope shows:
   set them by ear, then make sure that they do not reach a clipper.
3. Measure the deviation with a deviation meter.

On rb-nano, set the transmit level first ([5.9](#59-transmit-level)). On MMDVM,
`[FM Network] TXAudioGain` in `MMDVM-Host.ini` also changes the level of controller audio,
and `PreEmphasis=1` increases the high frequencies to the transmitter.

### 7.7 Variables

`usrp-rc` calculates each variable when the message plays. Each variable must be a
separate word in a `voice:` segment.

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
- `{call}` is the only variable that also operates in `cw:` segments.
- For words from a producer, for example `{wx.temp}`, see [7.9](#79-producer-variables).
- The time and date come from the system clock and time zone of the computer. If the
  computer uses UTC, the repeater also uses UTC.

### 7.8 Message references

`{msg:name}` in a `voice:` segment plays the message `name` in that location. The message
can contain any segments.

```ini
[messages]
temp = voice: {wx.temp}
id   = voice: {call} REPEATER _ {msg:temp}
```

- A reference has one level only. A message that another message references cannot
  contain `{msg:}`. Thus a message cannot reference itself.
- If the referenced message plays nothing, the rest of the message plays.

### 7.9 Producer variables

Declare each producer ([Appendix C](#appendix-c-producer-interface)) in `[external]`. Then
use its fields in `voice:` segments as `{producer.field}`:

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
- The producer chooses the words in each field, so write the messages around them. See
  [C.4](#c4-messages-for-a-producer).

### 7.10 Site voice clips

To add a clip, or to replace a stock clip:

1. Prepare an 8 kHz, mono, 16-bit WAV file, 3 minutes or shorter. See
   [user_8k/README.md](user_8k/README.md).
2. Put it in `/usr/local/share/usrp-rc/user_8k/`. The file name without `.wav` is the clip
   name, not case-sensitive. A site clip replaces a stock clip with the same name.
3. Restart the service.

`usrp-rc` does not equalize clips. It only scales them, by `audio.voice_level` and
`audio.controller_gain`.

> **Note:** Do not normalize clips to full scale: they will be louder than repeat audio,
> and pre-emphasis adds to the highs. Start with peaks near −10 dBFS, then adjust by ear or
> with a deviation meter.

### 7.11 Limits

| Item | Limit |
| --- | --- |
| Length of one message or one clip | 3 minutes |
| Elements in one message | 32. Each note, each DTMF key group and each pause is one element. Each `voice:` or `cw:` segment is one element. |
| Words and pauses in one `voice:` segment | 32 |
| Message names and clip names | 31 characters |
| Number of messages | No limit |

### 7.12 Validation

At each start and at each `--check`, `usrp-rc` makes sure that each clip for each message
exists. This includes the built-in replies.

- For a variable, `usrp-rc` examines all values that the variable can speak. Thus,
  `{keyups}` needs the clip `THOUSAND`, also at 12 key-ups.
- A missing clip is an error. `usrp-rc` shows the clip name and does not start.
- A message longer than 3 minutes is an error.
- A clip longer than 3 minutes is not loaded, and the log says so. That is an error only
  if a message uses the clip.
- Messages that nothing uses are checked too, and an error in one stops the start.

Validation cannot hear the audio. Listen to each new message on the air.

### 7.13 Unused messages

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
nothing. No event falls back to another event's message.

### 8.1 Identification

| Setting | Plays | Lists |
| --- | --- | --- |
| `initial_ids` | At the end of the first transmission when no ID timer is running | Yes |
| `mandatory_ids` | When the ID timer (`timers.id_interval`) expires and no station transmits. The courtesy tone and the end of the hang wait for it. | Yes |
| `kerchunk_ids` | In place of an initial ID, after a local kerchunk. See [6.2](#62-kerchunk). | Yes |
| `anxious_ids` | In a tail during the last `timers.id_anxious` seconds before the ID timer expires | Yes |
| `impolite_id` | When the ID timer expires during a transmission, mixed with the conversation. CW plays at `audio.impolite_morse_level`. **Required.** | No |

A setting with a list rotates: each ID is the next name in the list. A control operator
can also send each type of ID by DTMF ([11.7](#117-control-operator-commands)).

#### ID rules

1. A transmission makes an ID necessary. An ID of any type satisfies it.
2. When the ID timer expires, an ID plays only if one is necessary. A single key-up with
   an initial ID needs no other ID.
3. The ID timer starts when an ID starts.

Without an initial ID, the ID that follows activity is, in order of priority: the anxious
ID if a tail falls in the anxious period, then the mandatory ID, then the impolite ID.

`usrp-rc` does not start without `impolite_id`. If `mandatory_ids` is empty when an ID is
due, `impolite_id` plays in its place, and keys the transmitter if it has to. `--check`
warns about an empty `mandatory_ids`. This is a safety net for configuration mistakes,
not an ID configuration: always set `mandatory_ids`.

#### Key-up during an ID

| ID type | Result of a key-up |
| --- | --- |
| Voice | The ID stops. The impolite ID plays in its place. |
| CW | The ID continues under the repeated audio. |

Either way, the ID counts as sent.

#### US rules

`--check` warns about each of these. It does not stop the start, because other countries
have other rules.

| FCC §97.119 | Warning |
| --- | --- |
| An ID at least every 10 minutes | `id_interval` is more than 600 |
| A CW ID at 20 WPM or less | `morse_wpm` is more than 20 and an ID uses CW |
| The ID must be heard | An ID level is 0: `controller_gain`, `morse_level`, `voice_level` or `impolite_morse_level` |

`--check` cannot tell whether an ID contains the call sign: use `{call}` or a site clip
that speaks it. When an ID keys the transmitter, `keyup_delay_ms` adds to the time between
IDs. For an ID closer to the end of each conversation, set `initial_ids` and `anxious_ids`.

### 8.2 Courtesy tones

| Setting | Plays after |
| --- | --- |
| `ct_link_off_message` | Local traffic with the link off, or with no link |
| `ct_link_rx_message` | Local traffic with the link receive only |
| `ct_link_on_message` | Local traffic with the link on |
| `ct_link_message` | Link traffic |

A courtesy tone can be any message, voice included: a tone from the catalog
([Appendix A](#appendix-a-tone-catalog)), or a tone segment of its own
([7.4](#74-tone-segments)). For one tone for all traffic, set the same message in all four. An empty setting plays no tone; it does not borrow one of the
others.

#### Courtesy tone by link source

`[link_ct]` sets the courtesy tone by link source. Each line names a repeater on the
reflector and the message that plays as its courtesy tone: `name = message`.

```ini
[link_ct]
k0usy-lawrence = bumble_bee
k0usy-topeka   = yellow_jacket
```

- The reflector names the repeater that keys the link
  ([10.7](#107-reflector-registration)). When that transmission ends, the message for
  that name plays.
- If no name arrives, or the name has no line, `ct_link_message` plays.
- An empty `ct_link_message` does not override the tones set in `[link_ct]`.
- Names match exactly. Upper and lower case are different.
- With `link.ct_by_name = false`, `ct_link_message` plays for all link traffic. A macro
  can change `ct_by_name`, for example for a net.
- The section is optional.

### 8.3 Time-out

Local and link traffic have separate time-out timers. 0 disables a timer.

| Timer | Setting | Resets |
| --- | --- | --- |
| Local | `timers.timeout` | At the end of `ct_delay`, with or without a courtesy tone. Also when a local station keys up during or just after link traffic. |
| Link | `timers.link_timeout` | Each time the link unkeys. Link stations cannot hear the courtesy tone. |

A local station that keys up before the end of `ct_delay` does not reset its timer, so
local stations must wait for the courtesy tone.

When a timer expires, the repeater stops repeating that source until it unkeys. A timed-out
local station does not go to the link; the link is still repeated, and the other way round.
If neither source is repeated, `timeout_message` plays and the transmitter drops. When the
timed-out source unkeys, `timeout_cancel_message` plays and the repeater is back in
service.

During a local time-out, the repeater still decodes DTMF from the receiver, but accepts
only control operator commands ([11.7](#117-control-operator-commands)). End the command
with `D`: the carrier of a timed-out station does not drop, so an unkey cannot enter it.
The reply keys the transmitter without repeating the receiver.

> **CAUTION:** With `link_timeout = 0`, a link that stays keyed holds the transmitter on
> with no limit. Use 0 only for a link with a continuous stream, for example a remote
> base. `--check` warns about each timer set to 0.

| Setting | Plays |
| --- | --- |
| `timeout_warning_message` | Near a time-out, again and again. See [8.3.1](#831-time-out-warning). |
| `timeout_message` | When a time-out stops the transmission |
| `timeout_cancel_message` | When the timed-out source unkeys |

#### 8.3.1 Time-out warning

`timers.timeout_warning` seconds before a time-out, `timeout_warning_message` plays back to
back, mixed with the repeated audio of the source that is about to time out. The default is
`timeout_beeps`, a double beep each second. Link stations do not hear it. With both
sources near a time-out, it plays once, not twice.

- It stops at the unkey, at the time-out, and when the timer resets.
- An ID mixed with the repeated audio has priority. The warning continues after it.
- 0 turns the warning off. A value not shorter than `timeout` gets a `--check` warning:
  the warning would play from the key-up.
- The log shows `timeout: WARNING  source=local` or `source=link`.

### 8.4 Command replies

| Setting | Plays | Default |
| --- | --- | --- |
| `time_message` | Reply to the time command | `time_readback` |
| `stats_message` | Reply to the usage command | `stats_readback` |
| `echo_message` | Prompt for the echo test | `echo_reply`: "Echo test ready" |
| `echo_cancel_message` | Echo test with no key-up before the tail ends | `echo_cancel_reply`: "Echo test cancel" |
| `link_on_message` | Reply to link on, and to link status with the link on | `link_on_reply`: "Link transmit" |
| `link_off_message` | Reply to link off, to link status with the link off, and at auto-off | `link_off_reply`: "Link off" |
| `link_rx_message` | Reply to link receive only, and to link status in that mode | `link_rx_reply`: "Link receive" |
| `link_none_message` | Reply to a link command when the repeater has no link | `link_none_reply` |
| `repeater_up_message` | Reply to repeater up | `repeater_up_reply` |
| `user_commands_on_message` | Reply to user commands on | `user_commands_on_reply`: "User commands on" |
| `user_commands_off_message` | Reply to user commands off | `user_commands_off_reply`: "User commands off" |
| `repeater_down_message` | Reply to repeater down. An ID follows it. | `repeater_down_reply` |

An empty reply setting leaves the command working, with no reply. To change the words of a
reply, define a message with the default's name:

```ini
[messages]
stats_readback = voice: {keyups_local} KEY UP _S _ {minutes_local} MINUTES
```

### 8.5 Startup message

`startup_message` plays once when `usrp-rc` starts.

### 8.6 Tail messages

`tail_messages` is a list that rotates. A tail message plays at the end of a hang, just
before the transmitter drops, when both conditions are true:

| Setting | Condition |
| --- | --- |
| `timers.tail_every` | At least this many tails since the last tail message. `1` is every tail. `0` (the default) turns tail messages off. |
| `timers.tail_min_interval` | At least this many seconds since the last tail message started. `0` (the default) is no limit. |

For example, `tail_every = 1` and `tail_min_interval = 300` play a tail message at the end
of the first hang after 5 minutes have passed.

- A tail message never keys the transmitter, and never waits for a later tail.
- A tail message that a key-up interrupts counts as played. So does one with nothing to
  say, for example a producer variable with no current data and no fallback. The log then
  shows `tail: 'name' SILENT, nothing to say`.
- With `tail_messages` set and `tail_every = 0`, `--check` warns.

### 8.7 Kerchunk messages

| Setting | Plays | Lists |
| --- | --- | --- |
| `kerchunk_messages` | After a local kerchunk that has no kerchunk ID. See [6.2](#62-kerchunk). | Yes |

---

## 9. Macros and schedule

### 9.1 Function

A macro is a named set of changes to the operation of the repeater. The changes last
until a later change or a restart. A macro never changes the configuration file.

A macro runs from the schedule or from a control operator command. The schedule has two
types of entry:

| Type | Function |
| --- | --- |
| One-shot | Executes a macro once |
| Window | Executes a macro when it opens, and reverts it when it closes |

To revert a macro is to reload, from the configuration file, the items that it changed.
The last change wins: `usrp-rc` keeps no history of earlier changes.

#### Select the type of entry

- A change with a start and an end, where nothing else changes the same items in between:
  use a window. One line does the change and the revert.
- Other macros change the same items in that time: use two one-shots and two macros, one
  to make the change and one to set the values you want after it.
- A producer field: use a window.

One net, as a window:

```ini
[macros]
net = link=off timeout=600

[schedule]
net = tue 19:30-20:30 net
```

The same net, as two one-shots. In this example, the configuration file has
`start_mode = tx` and `timeout = 180`:

```ini
[macros]
net_on  = link=off timeout=600
net_off = link=tx timeout=180

[schedule]
net_start = once tue 19:30 net_on
net_end   = once tue 20:30 net_off
```

#### Windows that overlap

Do not let two windows that change the same item overlap. `usrp-rc` allows it, but the
result may not be what you expect: a window's close reloads the configuration file value.
It does not go back to the value before the window opened, and it ignores other open
windows.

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
name = [id=NN] [announce=message] [link=off|rx|tx] [stats=reset] [setting=value ...]
```

| Part | Execute | Revert |
| --- | --- | --- |
| `setting=value` | Sets the value. See [9.3](#93-settings). | Loads the value from the configuration file |
| `list=a,b` | Sets the list. See [9.4](#94-list-operators). | Loads the list from the configuration file |
| `list+=a` | Adds `a` | Removes `a`, if the list in the configuration file does not contain it |
| `list-=a` | Removes `a` | Adds `a`, if the list in the configuration file contains it |
| `link=tx`, `link=rx`, `link=off` | Sets the link mode ([10.1](#101-link-modes)). `link=on` is the same as `link=tx`. | Sets the link mode of `link.start_mode` in the configuration file |
| `stats=reset` | Sets the usage count to zero. See [12.2](#122-reset). | Nothing |
| `announce=message` | Plays the message, only if a command executes the macro | Nothing |
| `id=NN` | Two digits, `00` to `99`, for the command. Each macro has a different id. | |

- Setting a value that already applies does nothing. The announcement and `stats=reset`
  happen each time the macro executes.
- If one macro changes the same item twice, the last one wins. Otherwise order does not
  matter, within a macro or between the lines of `[macros]`.
- If nothing can execute a macro, `--check` warns.

#### Link on and off

- `71`, `72`, `73` and auto-off work as usual at all times. The last change wins.
- A revert puts the link back to `link.start_mode`.
- `link=tx` and `link=rx` restart the auto-off timer ([10.1](#101-link-modes)).
- If `link.enabled = false`, `link=` does nothing, and `--check` warns.
- The log shows `link: turned OFF by macro 'net'`.

### 9.3 Settings

A macro can change each setting in these sections:

- `[timers]`
- `[link]`: only `ct_by_name`
- `[audio]`, but not `ste_delay_ms` or `lead_trim_ms`
- `[dtmf]`, but not `enabled`, `min_tone_ms`, `cover_message` or the `regen_` settings
- `[events]`, but not `startup_message`

The other settings take effect only at startup. `--check` rejects them in a macro.

- Write a setting by its name, for example `hang=1`, or as `timers.hang=1`.
- Each value has the same range as in its own section.
- An empty value disables an event or a code: `tail_messages=`.
- Lists use commas with no spaces: `mandatory_ids=id1,id2`.
- `--check` checks each macro against the rest of the file, by the same rules. For
  example, a macro cannot give `time_code` a code that another command uses, and
  `timeout=0` gets a warning. It also checks that each message stays within 3 minutes
  with each macro's `[audio]` changes. It does not check two macros together.

A new value takes effect the next time it is used. A timer that is running keeps its old
value until it starts again.

### 9.4 List operators

These operators apply to each list setting: the `_ids` settings, `tail_messages` and
`kerchunk_messages`.

| Item | Result |
| --- | --- |
| `tail_messages=a,b` | Replaces the list |
| `tail_messages+=a` | Adds the name to the list, if the list does not contain it |
| `tail_messages-=a` | Removes the name from the list, if the list contains it |

`+=` and `-=` touch only the names they give, on execute and on revert, so windows that
overlap do not cancel each other:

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
- `mandatory_ids=` with an empty value leaves only the impolite ID in its place ([8.1](#81-identification)).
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

- Executed by command before the window opens, the macro executes again when it opens.
- Reverted by command (`0`) to end a net early, the values reload from the configuration
  file. The window's close reloads them again, which changes nothing unless something
  else changed them in between.

A `1` or `0` on a macro with nothing to revert, or none on a macro that can revert, is
rejected ([11.6](#116-log)).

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

On an idle repeater, the transmitter keys for the message, with no courtesy tone or hang
after it, and an ID becomes due as after any transmission. If a station is transmitting,
the message plays after the unkey, before the courtesy tone.

### 9.9 Producer windows

A window can open on a producer field in place of days and times, or with them. The
window is open while the field has current words. For producers, see
[7.9](#79-producer-variables).

```ini
[messages]
site_alarm = voice: {site.alarm} | dtmf: 123#
wx_alert   = voice: {nws.alerts}

[macros]
alert_tail = tail_messages+=wx_alert

[schedule]
alarm = {site.alarm} announce=site_alarm
nws   = daily 07:00-22:00 {nws.alerts} alert_tail announce=wx_alert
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
- The schedule uses the system clock and time zone. Keep them correct.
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
link: turned ON (TX) by macro 'net' revert
```

This is the window in [9.1](#91-function). For a one-shot, the first line is
`schedule: 'net_start' due`.

### 9.13 Functions not available

- A macro cannot change `[link]` settings other than `ct_by_name`. To change the link mode, use `link=`.
- A one-shot cannot revert a macro. Use a second macro that sets the values.
- "Last Friday" and one-time dates are not available.

---

## 10. Link

### 10.1 Link modes

The link has three modes:

| Mode | Code | Link audio | Local audio to the link | Courtesy tone |
| --- | --- | --- | --- | --- |
| On (tx) | `72` | Repeated | Sent | `ct_link_on_message` |
| Receive only (rx) | `71` | Repeated | Not sent. Nothing is sent: no key-up, no DTMF regen. | `ct_link_rx_message` |
| Off | `73` | Ignored | Not sent | `ct_link_off_message` |

- `start_mode` sets the mode at start: `tx` (the default), `rx` or `off`. The mode is not
  kept across a restart, but an open window that sets `link=` applies again.
- `71`, `72`, `73`, a macro ([Link on and off](#link-on-and-off)) and auto-off all change
  the mode. Any station can use the codes. For a link with only on and off,
  set `link_rx_code` empty.
- With `enabled = false`, the repeater has no link, and `70` to `73` reply with
  `link_none_message`: "No link service".

### 10.2 Codec

- `usrp-rc` receives PCM and Opus at any Opus frame size. `codec` and `opus_frame_ms` set
  only what it sends. Opus peers: `usrp-reflector` and rusrp.
- An Opus transmission is all Opus: 20 ms of encoded silence keys it, and a packet with no
  audio unkeys it. A PCM-only peer such as ASL ignores it.
- The log line `link: RX ended` shows the codec of each received transmission.

`opus_frame_ms` is 20, 40 or 60. Each repeater sets its own and receives all three.
Measured at `opus_bitrate = 8000`, headers included:

| Frame | Bandwidth | Packets/s | Added delay | One lost packet |
| --- | --- | --- | --- | --- |
| 20 ms | 31.2 kbps | 50 | none | 20 ms gap |
| 40 ms | 19.0 kbps | 25 | +20 ms | 40 ms gap |
| 60 ms | 14.7 kbps | 16.7 | +40 ms | 60 ms gap |
| PCM | 152 kbps | 50 | none | 20 ms gap |

Use 20 ms on most links. Use 60 ms where the packet rate is the limit, for example an RF
mesh such as AREDN, or satellite. Longer frames only save headers: Opus itself is no more
efficient.

### 10.3 Auto-off

The auto-off timer turns the link off after a time, for a link that must not stay on all
day. It is off by default.

```ini
[link]
auto_off_min  = 120
auto_off_mode = idle
```

| `auto_off_mode` | The link turns off |
| --- | --- |
| `idle` | `auto_off_min` minutes after the last link traffic in either direction. It cannot expire during a transmission. |
| `absolute` | `auto_off_min` minutes after the link turns on, even during traffic. For a link that is never idle, for example an HF radio with no COS. |

- The timer runs in receive only and on. It restarts each time either mode is set: at
  startup, by `71` or `72`, or by a macro or a revert, even when the mode does not change.
- At expiry, `link_off_message` plays, as for `73`. The log shows
  `link: turned OFF by auto-off`.

### 10.4 Link audio level

`send_gain` scales the local audio that goes to the link. `receive_gain` scales the audio
that comes from the link, before it is repeated. Both are multipliers, 1.0 by default. At
1.0 the audio is untouched. Use them when a peer, for example an ASL node, is hot or quiet
compared with the local repeater. Regen tones to the link are set by `dtmf.regen_level`,
not by `send_gain`.

### 10.5 Jitter buffer

Advanced users only – recommended to accept the default and not change this!

| Setting | Default | Function |
| --- | --- | --- |
| `jitter_prefill_ms` | 40 | Link audio held at each link key-up before it plays, in 20 ms steps from 0 to 300. 0 plays at once. |

At each link unkey, the log line `link: RX ended ... silence=N` shows the frames of silence
played since start when the buffer ran empty. If N grows and link audio has gaps, increase
`jitter_prefill_ms` one step at a time. Each step adds 20 ms of delay to link audio.

### 10.6 Traffic priority

Local traffic has priority over link traffic. While a local station transmits, link audio
is not repeated. When the local station unkeys, link audio that is still arriving is
repeated again.

- Local audio goes to the link even while link traffic arrives. The link is full duplex:
  the system at the other end decides what to do with simultaneous traffic.
- The repeater stays in one transmission while either source is active. The tail starts
  when both stop, and the courtesy tone is for the source that was active last.
- Each source has its own time-out timer ([8.3](#83-time-out)).

### 10.7 Reflector registration

With `name` set, the link registers with `usrp-reflector` ([reflector/README.md](reflector/README.md)). The
reflector then does not need the address or port of the repeater, and the repeater can
be behind NAT with no port forwarding.

```ini
[link]
remote_host = 203.0.113.10     # the reflector
remote_port = 34001
name        = k0usy-lawrence
passphrase  = sunflower        # the passphrase of a group on the reflector
```

- Each repeater on the reflector has its own `name`: 1 to 16 letters, digits, `-`, `_`
  or `/`. Repeaters with the same call sign need different names.
- The link sends a registration every 15 s, but not while it sends audio. Audio and
  registrations keep the NAT mapping open.
- The log shows each change:

  | Log | Meaning |
  | --- | --- |
  | `link: REGISTERED as name` | The reflector accepted the registration |
  | `link: REJECTED as name` | Wrong passphrase, or the name is not available. The link continues to try. |
  | `link: reflector NOT RESPONDING` | No reply for 45 s |

- With `name` empty, the link sends no registration. Use this for ASL and all other USRP
  peers.
- The reflector names the repeater that keys the link. `[link_ct]` can use the name to
  select the courtesy tone ([8.2](#courtesy-tone-by-link-source)), and the log line
  `link: RX ended from name` shows it.

---

## 11. DTMF control

### 11.1 Function

`usrp-rc` decodes DTMF from the repeater receiver only, never from the link. The control
terminal ([11.9](#119-control-terminal)) is a second receiver on the computer. For command
entry, see [section 2](#2-over-the-air-operation).

```ini
[dtmf]
enabled      = true
time_code    = 39
link_on_code = 1*72
stats_code   =
```

### 11.2 Codes

- A code has 2 to 7 keys from `0` to `9`, `*`, `A`, `B` and `C`. The pad test prefix and
  the read prefix can also be 1 key, as the defaults `5` and `4` are.
- `#` and `D` cannot be in a code: they cancel and execute.
- An empty code disables its command, as `stats_code` in the example above.
- No code and no prefix can start with `*`: a leading `*` is the unmute key
  ([11.4](#114-muting)).
- No other code can start with the pad test prefix, the regen code, the read prefix or
  the control operator prefix, because these take the keys after them. `--check` reports
  each code that does.

> **Note:** DTMF gives no security. Anyone who monitors the repeater can hear a code and
> use it. Enable commands with that in mind.

### 11.3 Command levels

The commands follow the ACC model. User commands each have a code setting ([2.1](#21-default-user-dtmf-commands)).
Control operator commands are fixed codes behind a prefix ([11.7](#117-control-operator-commands)).
There are no programming commands: the configuration file replaces DTMF programming.

### 11.4 Muting

Every valid DTMF tone mutes the repeated audio and the audio to the link, even a tone that
cannot be part of a command, so no DTMF goes out. The mute ends `mute_hang_ms` after the
last tone.

| Tones in the transmission | Repeater | Link |
| --- | --- | --- |
| One tone | `cover_message`, then the audio again | Silence, then the audio again |
| Two or more tones of one entry, `#` and `D` included | `cover_message`, then the audio again | Silence, then unkeyed to the end of the transmission |
| `*` as the first tone, with `star_unmute = true` | `cover_message` for the `*` only, then the audio and DTMF | Silence for the `*` only, then the audio and DTMF |

- `cover_message` plays back to back for the length of the mute. The default is
  `dtmf_cover`, a 440 Hz beep each second. Empty is silence. It is rendered at startup, so
  a macro does not change its level.
- The link gets silence, not the cover tone, so that it is not mistaken for the cover tone
  of the repeater at the other end. The log shows
  `link: DTMF entry, this transmission stays local` when the link unkeys.
- One entry is the tones the repeater keeps as one command, with no pause longer than
  `interdigit_ms`. A digit that no code starts with is discarded at once, so a single
  talk-off digit mutes briefly but does not unkey the link.
- After a leading `*`, the tones are not commands until the next transmission. The mute
  ends with the `*`, not after `mute_hang_ms`. The log shows
  `dtmf: '*': UNMUTED, DTMF passes to the end of this transmission`. With user commands
  off ([User commands on and off](#user-commands-on-and-off)), a leading `*` mutes as any
  other tone.
- With `audio.ste_delay_ms = 0`, the start of the first tone goes out before the mute.
  Set `ste_delay_ms` longer than `min_tone_ms` to hide it.

### 11.5 DTMF decoder tuning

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
| | A message list that is not set. No message plays. | `'123340': ERROR no tail messages 0` |
| | An id that no macro has. Nothing executes. | `'12319991': ERROR no macro for 991` |
| | A macro that needs `1` or `0`. Nothing executes. | `'1231907': ERROR not execute 1 or revert 0: 07` |
| | A macro with nothing to revert. Nothing executes. | `'12319081': ERROR nothing to revert, takes no 1 or 0: 081` |
| `ABANDONED` | The entry stopped before it was complete. | `'12#': ABANDONED user terminated` |

An `ABANDONED` line also names the timer that expired, if a timer expired. At
`log.level = debug`, the log also shows each digit and each tone that was too short.

### 11.7 Control operator commands

Control operator commands are not for general use. Each is the control operator prefix,
a fixed 2-digit code, and parameters if the command has any. The codes are published here,
so only the prefix protects them.

The prefix is `control_op_prefix`. The default, `123`, is the factory prefix of ACC
controllers, so the commands work on a new installation with no setup.

> **CAUTION:** Anyone who reads this manual knows the default prefix. Change
> `control_op_prefix` before the repeater goes on the air. An empty prefix disables all
> control operator commands.

| Entry (default prefix) | Command | Reply |
| --- | --- | --- |
| `123` `00` | Repeater up | "Repeater up" |
| `123` `01` | Repeater down | "Repeater down", then an ID |
| `123` `11` | User commands on | "User commands on" |
| `123` `12` | User commands off | "User commands off" |
| `123` `33` `0` | Send the initial ID | The ID |
| `123` `33` `1` | Send the impolite ID | The ID |
| `123` `33` `2` | Send the anxious ID | The ID |
| `123` `33` `3` | Send the mandatory ID | The ID |
| `123` `33` `4` | Send the kerchunk ID | The ID |
| `123` `34` `0` | Play the next tail message | The message |
| `123` `34` `1` | Play the next kerchunk message | The message |
| `123` `19` NN `1` | Execute the macro with `id=NN` | Its `announce=`, if set |
| `123` `19` NN `0` | Revert the macro with `id=NN` | None |
| `123` `19` NN | Execute the macro with `id=NN` that has nothing to revert | Its `announce=`, if set |
| `123` `80` FFFF DD S | Test tone: FFFF Hz, DD dB below full scale, for S seconds | The tone |

`00`, `01`, `11`, `12` and `33` are the ACC codes for the same functions. `19` is an ACC autopatch
code, a function `usrp-rc` does not have. For macros, see
[9.5](#95-execute-and-revert-by-command).

- After the prefix, a code can reuse the digits of a user code.
- The `8x` codes are for test and diagnostics.
- An ID or message from a list (`33`, `34`) is the next one in the rotation. The next event
  plays the one after it. A tail message by command does not change `tail_every` or
  `tail_min_interval`.
- Control operator commands work when the repeater is down and during a local time-out.
  Down stops the repeated audio, not the controller: replies and IDs still key the
  transmitter.

#### User commands on and off

`12` stops all user commands from the receiver, for example while the repeater is
abused: the time, usage, echo, link, read, pad test and regen commands, and the `*`
unmute. DTMF is still muted. Control operator commands and the control terminal are not
affected. `11` turns user commands on again.

The state starts from `[dtmf] user_commands` at each restart. A macro can also set
`user_commands`, for example from the schedule at night. A user command entered while
they are off is dropped, and the log shows `dtmf: command dropped, user commands off`.

#### Send an ID

The ID plays after the unkey, as a command reply, and does not go to the link. It counts
as a normal ID: it takes the next name in a list, satisfies the ID requirement and
restarts the ID timer ([8.1](#81-identification)).

- The impolite ID plays in the tail at `audio.impolite_morse_level`, not mixed with a
  conversation.
- If `initial_ids`, `anxious_ids` or `kerchunk_ids` is empty, that command does nothing. If
  `mandatory_ids` is empty, the impolite ID plays in its place.

#### Test tone

`123 80 1000 06 60` sends 1000 Hz at −6 dBFS for 60 seconds, for example to set or
measure deviation.

| Field | Keys | Range |
| --- | --- | --- |
| FFFF, frequency in Hz | 4 | `0030` to `3000` |
| DD, dB below full scale | 2 | `00` to `99` |
| S, time in seconds | 1 to 4 | `0` is the longest: `timers.timeout`, or 3600 with no time-out. A longer time is the longest. |

- The tone plays after the unkey, as a command reply. A key-up stops it, so with `0` a
  kerchunk ends the test.
- No ID plays during the tone. An ID that comes due plays after it.
- The tone goes through the transmit pre-emphasis and clipper ([5.6](#56-transmitter-connection)),
  but not `controller_gain`. It does not go to the link.
- On rb-nano, the voice high-pass filter removes a tone below 300 Hz when `tx_tone` is
  `main` or `aux`.
- The log shows `test: tone 1000 Hz, -6 dBFS, 60 s`, then `test: tone DONE` or
  `test: tone STOPPED` with the time it played.

#### Repeater down and up

When the repeater is down:

- Nothing is repeated: no local repeat, no local audio to the link, no link audio to the
  transmitter.
- DTMF from the receiver is still decoded, but only control operator commands are
  accepted.
- No courtesy tones, tail messages, automatic IDs or time-outs.
- The down state survives a restart (it is kept in `[state] file`), and the startup
  message does not play.

The "Repeater down" reply is a transmission, so a mandatory ID follows it right away. No
other ID is then needed while the repeater stays down.

A station that enters repeater up with `D` and stays keyed is repeated at once. The reply
plays in its tail.

### 11.8 DTMF regen

For use, see [2.6](#26-dtmf-regen). To turn the command off, set `regen_code` empty.

> **CAUTION:** Anyone who hears the regen code can send DTMF to the system at the other end
> of the link. If that is not acceptable, set the code empty.

| Setting | Default | Function |
| --- | --- | --- |
| `regen_tone_ms` | `100` | Length of each tone |
| `regen_gap_ms` | `100` | Silence between tones. On the link, 2 × this time also follows the last tone, before the unkey. |
| `regen_lead_ms` | `200` | Silence on the link before the first tone, for decoders that miss a tone right at the key-up |
| `regen_level` | `0.5` | Tone level. Both frequencies of each tone are at the same level. |

- These settings apply only at startup. A macro cannot change them.
- `audio.controller_gain` applies to the tones on the transmitter, not on the link.
- The tones on the link start right after the unkey. They do not wait for the tones on
  the transmitter.
- The log shows `link: KEY -> peer (DTMF)` at the start and `link: DTMF sent` at the end.
  Link off, repeater down or a stop of `usrp-rc` cuts the tones short, with
  `link: DTMF cut short`.

### 11.9 Control terminal

The control terminal, `usrp-crx`, is a control receiver on the computer that runs
`usrp-rc`. A logged-in operator enters DTMF keys as if from a radio, and sees the log and
the repeater state live, with no radio needed.

```text
14:06:02 crx (cort): '12301': ACCEPTED command = repeater down
14:06:02 port: repeater DOWN
14:06:02 ptt: ON   reason=controller
──────────────────────────────────────────────────────────────────────────────
 W1XYZ  DOWN   link OFF   TX ON   RX —   no ID pending
──────────────────────────────────────────────────────────────────────────────
crx> 123 00
```

#### Entries

Each line is one entry, as one transmission: Enter is the unkey. The keys, the codes and
the rules are the same as on the air (the control operator prefix included), except that
there are no time limits between keys. Spaces are allowed, for example `123 33 1`, and
`a` to `d` are the same as `A` to `D`.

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

- The log area shows the `info` level log with the time, starting with the last 25 lines.
  `debug` lines do not go to the terminal.
- Entries from the terminal show as `crx (user):`, entries from the receiver as `dtmf:`.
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

Quote `#` and `*` for the shell, for example `usrp-crx '5#'`.

#### Access

- `root` and members of the group `usrp-rc` can use the terminal. `make install` creates
  the group and adds the user `mmdvm` if it exists. To add another user, see
  [README.md](README.md#install-the-program).
- The terminal runs only on the computer that runs `usrp-rc`. For remote use, log in with
  SSH.
- Two connections are allowed, for example a session and a script. A third closes the
  oldest, which shows `taken over`: push Enter there to reconnect. A session left open by
  a dropped network connection cannot lock the operator out.
- If `usrp-rc` stops, the terminal reconnects every 2 seconds.
- If the terminal socket cannot be created, `usrp-rc` runs without it and logs a warning.

---

## 12. Usage statistics

### 12.1 Function

`usrp-rc` counts key-ups and minutes of traffic since the last reset, for local and link
traffic separately and as a total. Kerchunks and time-outs do not count. When local and
link traffic overlap, the whole time counts for the source that stops last.

The usage command (`38`) and the `{keyups}` and `{minutes}` variables
([7.7](#77-variables)) speak these values. `usrp-rc` keeps no history: for usage by hour,
day or month, use a producer ([Appendix C](#appendix-c-producer-interface)).

### 12.2 Reset

Only a macro with `stats=reset` resets the count. Without one, the count never resets.

```ini
[macros]
stats_zero = id=08 stats=reset

[schedule]
daily_reset = once daily 00:00 stats_zero
```

- With `id=`, a control operator can also reset by command
  ([9.5](#95-execute-and-revert-by-command)).
- An `announce=` on the macro speaks the values from before the reset.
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
| `rx_noise_ref` | Not set | -120 to 0 | Noise with no signal, dBFS. Necessary when `rx_carrier = noise`. See [Receive level](#58-receive-level). |
| `rx_noise_open` | `5` | 0-60 | Quieting that opens the noise squelch, dB |
| `rx_noise_close` | `-3` | -60 to 0 | Advanced. Close point, dB relative to `rx_noise_open` |
| `rx_noise_strong` | `3` | 0-60 | Advanced. Strong signal, dB relative to `rx_noise_open` |
| `rx_noise_tail_ms` | `250` | 0-2000 | Advanced. Tail after a weak signal, ms |
| `rx_tone_tail_ms` | `200` | 0-2000 | Advanced. Tail after the decoded tone is lost, ms. See [5.5](#55-ctcss-decode). |
| `rx_boost_db` | `0` | 0 to 6 | Analog boost before the ADC, dB, 1.5 dB a step. See [Receive level](#58-receive-level). |
| `rx_gain` | `1.0` | 0-10 | Digital multiplier after the ADC and the receive filters. See [5.8](#58-receive-level). |
| `tx_tone` | `none` | `none`, `main`, `aux` | See [5.6](#56-transmitter-connection) |
| `tx_tone_hz` | None | EIA CTCSS tones | Necessary when `tx_tone` is not `none` |
| `tx_tone_level` | `0.1` | 0.03-0.3 | Fraction of full scale. See [Transmit level](#59-transmit-level). |
| `tx_ste` | `none` | `none`, `chicken`, `reverse`, `reverse_180` | See [5.7](#57-transmit-squelch-tail-elimination) |
| `tx_chicken_ms` | `200` | 20-1000, a multiple of 20 | Length of the chicken burst, ms |
| `tx_audio` | None | `flat`, `processed` | Necessary. Must be `flat` when `tx_tone = main`. See [5.6](#56-transmitter-connection). |
| `tx_limit` | The highest value | 0, or -30 to the highest value | Clip level, dBFS. The highest value is -2, less the share of a CTCSS tone on MAIN. 0 = off, with a warning. |
| `tx_level_db` | `0` | -30 to 0 | Analog attenuator after the DAC, dB |

`rx_audio` and `tx_audio` have no defaults. The radio wiring decides them, and a wrong
default gives audio that operates but is incorrect.

### 13.6 `[link]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `enabled` | `true` | `true`, `false` | The repeater has a link |
| `start_mode` | `tx` | `off`, `rx`, `tx` | The link mode at start, and after a macro with `link=` reverts. Was `start_on`: `true` is `tx`, `false` is `off`. |
| `auto_off_min` | `0` | 0-10080 | Turns the link off after this number of minutes. 0 is off. See [10.1](#101-link-modes). |
| `auto_off_mode` | `idle` | `idle`, `absolute` | `idle`: minutes with no link traffic. `absolute`: minutes after the link turns on. |
| `send_gain` | `1.0` | 0-10 | Multiplier on local audio to the link. See [Link audio level](#104-link-audio-level). |
| `receive_gain` | `1.0` | 0-10 | Multiplier on audio from the link |
| `jitter_prefill_ms` | `40` | 0-300 | Advanced. Link audio held at each link key-up, in 20 ms steps. See [Jitter buffer](#105-jitter-buffer). |
| `remote_host` | None | | IPv4 address of the USRP peer, for example `127.0.0.1`. Host names are not accepted. Necessary when `enabled` is true. |
| `remote_port` | `34001` | | Port of the peer |
| `local_port` | `34002` | | Port on which `usrp-rc` receives |
| `name` | Empty | 1-16 characters | Registers with `usrp-reflector` under this name. Empty is no registration. See [10.7](#107-reflector-registration). |
| `passphrase` | Empty | 1-32 characters, no spaces | The passphrase of the reflector group. Necessary with `name`. |
| `ct_by_name` | `true` | `true`, `false` | `[link_ct]` selects the courtesy tone for link traffic. A macro can change it. See [8.2](#courtesy-tone-by-link-source). |
| `bind_address` | `0.0.0.0` | | IPv4 address on which `usrp-rc` receives |
| `codec` | `pcm` | `pcm`, `opus` | Audio format that `usrp-rc` sends to the link. It receives both. |
| `opus_bitrate` | `8000` | 4000-64000 | Applies when `codec = opus`. One frame must be 256 bytes or less: `opus_bitrate` × `opus_frame_ms` / 8000. |
| `opus_frame_ms` | `60` | 20, 40, 60 | Applies when `codec = opus`. Received audio can use any of these. See [Opus frame size](#102-codec). |

#### `[link_ct]`

| Setting | Default | Function |
| --- | --- | --- |
| *name* | None | One line for each repeater on the reflector: `name = message`. A maximum of 64 lines. |

A name has 1 to 16 letters, digits, `-`, `_` or `/`, as `link.name`. See
[8.2](#courtesy-tone-by-link-source).

### 13.7 `[timers]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `kerchunk` | `0.5` | 0-60 | A carrier shorter than this time is a kerchunk. 0 is no kerchunk. See [6.2](#62-kerchunk). |
| `ct_delay` | `0.5` | 0-60 | Time from carrier stop to the courtesy tone |
| `hang` | `2.5` | 0-600 | Time that the transmitter stays on after the courtesy tone |
| `timeout` | `180` | 0-3600 | Local time-out timer. 0 is off. See [8.3](#83-time-out). |
| `link_timeout` | `180` | 0-3600 | Link time-out timer. 0 is off. |
| `timeout_warning` | `20` | 0-3600 | Time before either time-out when `events.timeout_warning_message` starts. 0 is off. See [8.3.1](#831-time-out-warning). |
| `id_interval` | `600` | 1-86400 | ID timer, from the start of an ID. A value above 600 (the US limit of 10 minutes) causes a warning. See [8.1](#81-identification). |
| `id_anxious` | `60` | 0-3600 | Anxious ID period before the ID timer expires. Must be less than `id_interval`. |
| `tail_every` | `0` | 0-1000 | Tails between tail messages. 0 disables tail messages. |
| `tail_min_interval` | `0` | 0-86400 | Minimum seconds between tail messages. 0 is no limit. |

### 13.8 `[audio]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `controller_gain` | `1.0` | 0-10 | Last multiplier on all controller audio. See [7.6](#76-levels). |
| `morse_wpm` | `20` | 5-60 | CW speed, in words per minute. Above 20 with a CW ID causes a warning. See [8.1](#81-identification). |
| `morse_pitch` | `700` | 100-3400 | CW frequency, in Hz |
| `morse_level` | `0.9` | 0-2 | CW level |
| `impolite_morse_level` | `0.3` | 0-2 | CW level for an impolite ID |
| `voice_level` | `0.9` | 0-2 | Voice clip level |
| `tone_level` | `0.5` | 0-2 | Level of tones without `@LEVEL`. `dtmf.cover_message` uses the value at startup. |
| `voice_gap_ms` | `150` | 0-10000 | Length of a `_` pause |
| `ste_delay_ms` | `0` | 0-2000 | Delay of local receive audio, for squelch tail elimination. See [6.3](#63-delays-and-gaps). |
| `lead_trim_ms` | `0` | 0-2000 | Mute at the start of each transmission. See [6.3](#63-delays-and-gaps). |
| `keyup_delay_ms` | `0` | 0-10000 | Silence before controller audio that keys the transmitter. See [6.3](#63-delays-and-gaps). |
| `message_gap_ms` | `0` | 0-10000 | Silence between messages. See [6.3](#63-delays-and-gaps). |

### 13.9 `[dtmf]`

| Setting | Default | Range | Function |
| --- | --- | --- | --- |
| `enabled` | `false` | `true`, `false` | Enables DTMF commands |
| `user_commands` | `true` | `true`, `false` | User commands from the receiver run. Control operator `11` and `12` change it. See [User commands on and off](#user-commands-on-and-off). |
| `star_unmute` | `false` | `true`, `false` | A leading `*` passes the DTMF after it unmuted, to the end of the transmission. See [11.4](#114-muting). |
| `pad_test_prefix` | `5` | 1-7 keys | DTMF pad test prefix. Empty is off. |
| `time_code` | `39` | 2-7 keys | Time command. Empty is off. |
| `stats_code` | `38` | 2-7 keys | Usage command. Empty is off. |
| `echo_code` | `30` | 2-7 keys | Echo test. Empty is off. See [2.7](#27-echo-test). |
| `link_on_code` | `72` | 2-7 keys | Link-on command. Empty is off. |
| `link_off_code` | `73` | 2-7 keys | Link-off command. Empty is off. |
| `link_rx_code` | `71` | 2-7 keys | Link receive only command. Empty is off. |
| `link_status_code` | `70` | 2-7 keys | Link-status command. Empty is off. |
| `control_op_prefix` | `123` | 1-7 keys | Control operator prefix. Empty disables all control operator commands. See [11.7](#117-control-operator-commands). |
| `read_prefix` | `4` | 1-7 keys | Read prefix: prefix + 2 digits. Empty is off. See [2.8](#28-read-a-message). |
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
| `kerchunk_ids` | Empty | Yes | [8.1](#81-identification) |
| `anxious_ids` | Empty | Yes | [8.1](#81-identification) |
| `impolite_id` | None. Necessary. | No | [8.1](#81-identification) |
| `ct_link_off_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `ct_link_rx_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `ct_link_on_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `ct_link_message` | Empty | No | [8.2](#82-courtesy-tones) |
| `timeout_message` | Empty | No | [8.3](#83-time-out) |
| `timeout_cancel_message` | Empty | No | [8.3](#83-time-out) |
| `timeout_warning_message` | `timeout_beeps` | No | [8.3.1](#831-time-out-warning) |
| `tail_messages` | Empty | Yes | [8.6](#86-tail-messages) |
| `kerchunk_messages` | Empty | Yes | [8.7](#87-kerchunk-messages) |
| `time_message` | `time_readback` | No | [8.4](#84-command-replies) |
| `stats_message` | `stats_readback` | No | [8.4](#84-command-replies) |
| `echo_message` | `echo_reply` | No | [8.4](#84-command-replies) |
| `echo_cancel_message` | `echo_cancel_reply` | No | [8.4](#84-command-replies) |
| `link_on_message` | `link_on_reply` | No | [8.4](#84-command-replies) |
| `link_off_message` | `link_off_reply` | No | [8.4](#84-command-replies) |
| `link_rx_message` | `link_rx_reply` | No | [8.4](#84-command-replies) |
| `link_none_message` | `link_none_reply` | No | [8.4](#84-command-replies) |
| `repeater_up_message` | `repeater_up_reply` | No | [8.4](#84-command-replies) |
| `user_commands_on_message` | `user_commands_on_reply` | No | [8.4](#84-command-replies) |
| `user_commands_off_message` | `user_commands_off_reply` | No | [8.4](#84-command-replies) |
| `repeater_down_message` | `repeater_down_reply` | No | [8.4](#84-command-replies) |

A list holds a maximum of 8 names.

### 13.14 `[external]`

| Setting | Default | Function |
| --- | --- | --- |
| `dir` | `/run/usrp-rc/ext` | Directory of the producer files. An absolute path. |
| *name* | None | One line for each producer: `name = lifetime [fallback]`. The lifetime is 1 to 604800 seconds. The fallback is a message name and is optional. A maximum of 16 producers. |

A producer name has letters, digits and `_`. A fallback message cannot contain `{msg:}`
or producer variables. See [7.9](#79-producer-variables) and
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
ct_link_rx_message  = comet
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
start_mode  = off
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
ct_link_rx_message  =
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
| `70` to `73` reply "No link service" | `link.enabled = false` | If the repeater has a link, set `[link] enabled = true` and `remote_host`. |
| `usrp-rc` does not start | Configuration error | Do `--check`. Correct the errors from the first error down. |
| `events.impolite_id is required` | `impolite_id` is not set. | Set `impolite_id` in `[events]`. |
| `events.ct_message: renamed` | Old setting name | Change it to `ct_link_on_message`. |
| `needs commas between names` | Spaces separate list names. | Change `id1 id2` to `id1,id2`. |
| `a variable needs the voice clip` | A stock clip is missing. | Do `sudo make install`. It replaces all stock clips. |
| No courtesy tone in one link state | The `ct_` setting for that state is empty. An empty setting plays no tone. | Set all four `ct_` settings. See [8.2](#82-courtesy-tones). |
| A tail message does not play | `tail_every` is 0, or the conditions are not true. | Look for the `tail_every` warning. On a quiet repeater, the `tail_every` count can be not yet reached. `tail_min_interval` can also prevent the message. |
| A read number plays nothing | The number has no message, or the producer data is not current and there is no fallback. | Look for `ERROR no message` or `external:` lines in the log. |
| A producer variable plays nothing or the fallback | The file is empty, stale, missing or dropped. | Read the `external:` line for that variable. See [Appendix C](#appendix-c-producer-interface). |
| `names no producer in [external]` | A variable names a producer that `[external]` does not declare. | Add the producer to `[external]`, or correct the name. |
| A window opens at the wrong time | The clock or the time zone is wrong. | Examine the clock and time zone with `timedatectl`. |
| A one-shot did not execute | `usrp-rc` did not operate at that minute, or the clock is wrong. | Look for `schedule: 'name' due` in the log. |
| A setting does not have the value in the configuration file, or in an open window | A macro changed it, or a window closed. | Look for the last `EXECUTED` or `REVERTED` in the log that changed it. See [Windows that overlap](#windows-that-overlap). |
| The usage count does not reset | No macro with `stats=reset` executes. | Add a one-shot. See [12.2](#122-reset). |
| Usage statistics go to an earlier value at restart | `usrp-rc` cannot write the file. | Look for `stats: can't save` in the log. Make sure that `/var/local/usrp-rc` exists and the service file is current. Then do `sudo systemctl daemon-reload`. |
| No audio from the link | The link is off. | Look for `link: turned OFF` in the log, or for `start_mode = off`. |
| The link gets nothing from this repeater | The link is receive only. | Look for `link: turned RX ONLY` in the log, or for `start_mode = rx`. |
| `link.start_on: renamed` | Old setting name | Change `start_on = true` to `start_mode = tx`, `false` to `off`. |
| `rb-nano.rx_noise_ref is required` | The noise squelch has no reference. | Measure the reference. See [Receive level](#58-receive-level). |
| `pcm: ... Device or resource busy` at start | Another program uses the codec. | Stop the other program, for example a test with `arecord`. |
| `pcm: ... Invalid argument` at start | The codec cannot operate at 24000 Hz. | Examine `aplay -l`. The `analog-codec` overlay must be on. |
| `gpio: ... Permission denied` | `usrp-rc` does not run as root. | Use the installed service. It runs as root. |
| `gpio: ctcss GPIO 'PG6' ...` or `gpio: rx led GPIO 'PG7' ...` at start | The `uart1` overlay uses `PG6` and `PG7`. | Remove `uart1` from `overlays=`. See [README.md](README.md#rb-nano-setup). |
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
report. `usrp-rc` reads its files when a message plays. It does not run the producer or
wait for it. Anyone can write a producer, in any language, with no change to `usrp-rc`.

Producers are third-party extensions. Each author is responsible for their producer: its
data source, its words, its installation and its support. Each word must be a stock clip
or a clip that the producer supplies for `user_8k/` ([7.10](#710-site-voice-clips)).

### C.1 Files

- One file for each field, at `<dir>/<producer>/<field>`. The default `dir` is
  `/run/usrp-rc/ext`. The producer name is its name in `[external]`.
- The user that runs `usrp-rc` (root, with the installed service) must be able to read the
  directories and the files.
- The modification time of the file is the time of the data, not the time of the write.
- Write a temporary file in the same directory, then rename it, so `usrp-rc` never reads a
  half-written file.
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
