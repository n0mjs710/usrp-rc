# usrp-rc

> [!WARNING]
> **Development branch `codec-radio`: NOT ready for use.** This branch adds the codec
> radio interface (`[radio] interface = codec`, NanoPi NEO). It has not been tested with
> a radio, and its settings and documentation will change. For a repeater in service,
> use `main`.

**A repeater controller for analog FM repeaters, entirely in software.**

usrp-rc does what a classic hardware controller does: IDs, courtesy tones, hang time,
time-out timers, tail messages, voice and CW announcements, and DTMF commands. It behaves
the way hams, new and old, expect a repeater to behave.

It connects to repeater hardware through MMDVM, with USRP radio interfaces on the way,
and to upstream networks over USRP. It runs on any Linux host: on the same board as
MMDVM-Host, or on a separate machine. With MMDVM-Host, it replaces FMGateway and the
controller functions of MMDVM-Host.

## Why usrp-rc

AllStarLink, SvxLink and similar projects are networks, and they do networking well.
usrp-rc is about the local repeater: local control, and only what a fast, great-sounding
repeater needs.

It is a single-threaded C program with one library dependency (Opus). Each received audio
frame is repeated the moment it arrives, with no buffering of its own beyond an optional
squelch-tail delay. So it adds very little latency, and it leaves the host free for
MMDVM-Host and anything else running there. When you want a network, link usrp-rc to one.

*The name: USRP is the protocol it speaks, and RC means repeater controller.* By Cort
Buffington, N0MJS.

For operation and the settings reference, see [MANUAL.md](MANUAL.md).

Version: 1.2. To update from 1.1 or an earlier `main`, see [UPGRADE.md](UPGRADE.md).

> [!NOTE]
> **FM audio quality.** MMDVM firmware and MMDVM-Host from before 13 November 2026 have
> defects that decrease the audio quality of FM mode: crackles, distortion and an
> incorrect frequency response (EQ). The fixes are merged upstream. For the full audio
> quality, both must include them:
>
> | Program | Fix | First commit with the fix |
> | --- | --- | --- |
> | MMDVM firmware | [g4klx/MMDVM#365](https://github.com/g4klx/MMDVM/pull/365) | `1a3b2ec`, 14 November 2026 |
> | MMDVM-Host | [g4klx/MMDVM-Host#902](https://github.com/g4klx/MMDVM-Host/pull/902) | `10a6c78`, 13 November 2026 |

## Contents

- [Why usrp-rc](#why-usrp-rc)
- [Description](#description)
- [Functional overview](#functional-overview)
- [Requirements](#requirements)
- [Installation](#installation)
- [MMDVM-Host integration](#mmdvm-host-integration)
- [Codec interface setup](#codec-interface-setup)
- [Configuration](#configuration)
- [Operation](#operation)
- [Voice clips](#voice-clips)
- [Limits and exclusions](#limits-and-exclusions)
- [Related documents](#related-documents)

## Description

`usrp-rc` is one compiled C program. It operates in one thread. It has two ports:

| Port | Protocol | Connects to |
| --- | --- | --- |
| mmdvm | MMDVM-Host FM Network protocol | MMDVM-Host, usually on the same computer |
| link | USRP, with PCM or Opus audio | A USRP reflector or hub, or an AllStarLink (ASL) node in USRP mode |

> **Note:** At this time, Opus audio operates only with other tools from the same author.

The controller functions are:

- Station identification: initial, mandatory, anxious and impolite IDs
- Courtesy tones, with different tones for local traffic, link traffic and link off
- Hang timer, kerchunk filter and time-out timer
- Squelch tail elimination
- CW, voice, tone and DTMF messages, and tail messages
- Macros that change settings, by command or by a clock and calendar schedule
- Schedule windows that a producer opens, for example a site alarm that
  keys the repeater with an announcement
- DTMF commands, DTMF regen to send commands over the link, and an echo test
- Messages with words from separate programs (producers), for example a weather report
  read by DTMF. Producers are third-party extensions. A sample METAR weather producer is
  in `producers/metar/`.
- Usage statistics

All controller functions operate locally. They do not need a network connection or a
remote ASL server.

> **Note:** Earlier versions connected to MMDVM-Host with USRP. In 2026, MMDVM-Host
> removed its USRP support. FM moved to its own protocol and a separate gateway program.
> `usrp-rc` uses that protocol directly. The audio format did not change: 8 kHz, 20 ms
> frames. The link port continues to use USRP.

## Functional overview

```text
MMDVM-Host (loopback)          usrp-rc                         Network

 FM Network ─► [mmdvm RX] ─┬─────────────────────────► [link TX] USRP
                           │                           STE-delayed uplink
                           │   repeater controller
                           │
 FM Network ◄─ [mmdvm TX] ◄┴─────┬───────────────────── [link RX] USRP
                                 │                     jitter-buffered
             controller audio (IDs, CT, time-out, hang)
```

| Audio | Source | Destination |
| --- | --- | --- |
| Local receive audio | mmdvm RX | mmdvm TX (repeat) and link TX (uplink) |
| Link receive audio | link RX, through a jitter buffer | mmdvm TX |
| Controller audio | `usrp-rc` | mmdvm TX |

### Carrier detection

MMDVM-Host sends a start marker and an end marker for each received transmission.
`usrp-rc` uses these markers as COR. MMDVM-Host controls all radio hardware. MMDVM-Host
also does CTCSS encode and decode.

### Access

A key-up on either port gives access to the repeater. A link station opens the repeater
the same as a local station. Link traffic gets its own courtesy tone, `ct_link_message`.
Thus, listeners can hear the source of the traffic.

Local traffic has priority over link traffic. During a local transmission, the repeater
does not transmit link audio. For details, see [MANUAL.md](MANUAL.md#82-traffic-priority),
section 8.2.

### Squelch tail elimination

`audio.ste_delay_ms` delays local receive audio. The delay applies to the repeat path and
to the link uplink. At the end of a transmission, `usrp-rc` discards the delayed audio.
Thus, the squelch tail and DTMF blips do not go out.

The delay applies to audio only. Key-up and unkey are not delayed. At the start of a
transmission, silence fills the gap until the delayed audio arrives.

### Leading-edge trim

`audio.lead_trim_ms` mutes the start of local receive audio in each transmission. The
trim applies to the repeat path and to the link uplink. It removes noise that MMDVM-Host
can send before the carrier audio is stable.

The muted part goes out as silence. Thus, the trim adds no delay and does not change the
frame timing.

## Requirements

| Item | Requirement |
| --- | --- |
| Computer | The Linux computer that operates MMDVM-Host. For the codec interface: a NanoPi NEO, see [Codec interface setup](#codec-interface-setup). |
| Operating system | Linux with systemd |
| MMDVM-Host | Not used with the codec interface. A version with the FM Network protocol (2026 or later). For the full FM audio quality, commit `10a6c78` or later. |
| MMDVM firmware | For the full FM audio quality, commit `1a3b2ec` or later |
| Packages | `build-essential`, `pkg-config`, `libopus-dev` |

## Installation

### Install the program

1. Install the packages:

   ```bash
   sudo apt-get install -y build-essential pkg-config libopus-dev
   ```

2. Build the program:

   ```bash
   make
   ```

3. Install the program, the data files and the service:

   ```bash
   sudo make install
   sudo systemctl daemon-reload
   ```

4. `make install` creates the group `usrp-rc`, whose members can use the control
   terminal, `usrp-crx`. If the user `mmdvm` exists, `make install` adds it to the group.
   For each other control operator:

   ```bash
   sudo usermod -aG usrp-rc <user>
   ```

   A group change applies at the next login.

### Installed files

| Path | Contents |
| --- | --- |
| `/usr/local/bin/usrp-rc` | Program |
| `/usr/local/bin/usrp-crx` | Control terminal. See [MANUAL.md](MANUAL.md#99-control-terminal) 9.9. |
| `/etc/usrp-rc/usrp-rc.conf` | Configuration |
| `/etc/usrp-rc/usrp-rc.conf.sample` | Sample configuration, with all settings and their defaults |
| `/usr/local/share/usrp-rc/tones.conf` | Tone catalog |
| `/usr/local/share/usrp-rc/vocab_8k/` | Stock voice clips |
| `/usr/local/share/usrp-rc/user_8k/` | Site voice clips |
| `/usr/local/lib/systemd/system/usrp-rc.service` | systemd service |
| `/var/local/usrp-rc/` | Usage statistics and the repeater down state |
| `/run/usrp-rc/crx.sock` | Socket of the control terminal, while `usrp-rc` operates |

> **Note:** `make install` does not replace a configuration file that exists. If no
> configuration exists, it copies the sample to `usrp-rc.conf`.

> **Note:** `make install` replaces all stock voice clips in `vocab_8k/`. It removes
> stock clips that are no longer in the repository. Put site clips in `user_8k/` only.
> `make install` does not change `user_8k/`.

### Remove the program

```bash
sudo make uninstall
```

This command removes the program, the service, the stock voice clips and the tone
catalog. It keeps the configuration, the usage statistics and the site voice
clips.

## MMDVM-Host integration

### Port settings

`usrp-rc` takes the place of FMGateway. The `[mmdvm]` settings in `usrp-rc` have the same
names and functions as the `[Network]` settings in `FMGateway.ini`. The names in
`MMDVM-Host.ini` are opposite.

| `usrp-rc` `[mmdvm]` | `FMGateway.ini` `[Network]` | `MMDVM-Host.ini` `[FM Network]` | Function |
| --- | --- | --- | --- |
| `local_address` | `LocalAddress` | `GatewayAddress` | Address on which `usrp-rc` receives |
| `local_port` | `LocalPort` | `GatewayPort` | Port on which `usrp-rc` receives |
| `rpt_address` | `RptAddress` | `LocalAddress` | Address of MMDVM-Host |
| `rpt_port` | `RptPort` | `LocalPort` | Port of MMDVM-Host |

The `usrp-rc` defaults are `127.0.0.1`, `local_port = 4810` and `rpt_port = 3810`. If
`MMDVM-Host.ini` uses the same values, the `[mmdvm]` section is not necessary. If not, set
the ports to agree with `MMDVM-Host.ini`.

### Procedure

1. In `MMDVM-Host.ini`, set `LinkMode=1` in the `[FM]` section.

   This setting removes almost all controller functions from MMDVM-Host and the modem:
   kerchunk, hang, courtesy tone, ID and other functions. `usrp-rc` then controls the
   repeater.

   > **CAUTION:** If `LinkMode` is not 1, two controllers operate the same repeater.

2. In `MMDVM-Host.ini`, make sure that `[FM Network]` has `Enable=1`. Record the address
   and port values. Example, from a site that uses other ports:

   ```ini
   [FM Network]
   Enable=1
   LocalAddress=127.0.0.1
   LocalPort=20012
   GatewayAddress=127.0.0.1
   GatewayPort=20013
   ```

3. In `/etc/usrp-rc/usrp-rc.conf`, set `[mmdvm]` to agree. For the example in step 2:

   ```ini
   [mmdvm]
   local_port = 20013
   rpt_port   = 20012
   ```

   If FMGateway operated before, copy `LocalPort` and `RptPort` from `[Network]` in
   `FMGateway.ini`.

4. Stop FMGateway, and make sure that it does not start again at boot. `usrp-rc` uses its
   port.

   > **CAUTION:** Do not operate FMGateway and `usrp-rc` at the same time.

5. Restart MMDVM-Host.

### Audio levels

1. Set `audio.master_gain` for the deviation of the transmitter. This setting changes the
   level of all controller audio: tones, CW and voice.
2. Start with `master_gain` well below 1.0. A steady tone gives more deviation than
   speech at the same digital peak level.
3. Set `morse_level`, `voice_level` and `tone_level` to balance the sounds against each
   other.
4. Measure the deviation with a deviation meter, or adjust by ear.

> **Note:** In `MMDVM-Host.ini`, `[FM Network]` `TXAudioGain` also changes the level of
> controller audio. `PreEmphasis=1` increases high frequencies to the transmitter.

## Codec interface setup

With `[radio] interface = codec`, `usrp-rc` connects to the radio through the audio
codec and GPIO lines of a NanoPi NEO, with no MMDVM. For the functions and the settings,
see [MANUAL.md](MANUAL.md#14-radio-interface) section 14.

| Item | Requirement |
| --- | --- |
| Computer | NanoPi NEO, Armbian (Debian), with the `analog-codec` overlay |
| Interface board | Radio audio to the codec input, codec output to the radio, COS and PTT to GPIO |

### Procedure

1. Enable the codec and reboot, if `overlays=` does not already include `analog-codec`:

   ```bash
   grep -q '^overlays=.*analog-codec' /boot/armbianEnv.txt || \
     sudo sed -i '/^overlays=/ s/$/ analog-codec/' /boot/armbianEnv.txt
   sudo reboot
   ```

2. Make sure that the codec is present. `aplay -l` shows `H3 Audio Codec`.
3. Install the program. See [Installation](#installation).
4. Set the codec input and output, and keep the settings. The input is MIC1. Set
   `Mic1 Boost` and `ADC Gain` for the receive level, and `DAC` and `Line Out` for the
   transmit level, on the bench:

   ```bash
   amixer -c0 sset 'Mic1' cap
   amixer -c0 sset 'Mixer' nocap
   amixer -c0 sset 'Line Out' on
   amixer -c0 sset 'DAC' on
   sudo alsactl store
   ```

5. Set the interface, the wiring and the PTT pin. Replace the values with those of the
   radio:

   ```bash
   sudo tee -a /etc/usrp-rc/usrp-rc.conf <<'CONF'

   [radio]
   interface = codec

   [codec]
   rx_audio   = discriminator
   rx_carrier = noise
   tx_audio   = flat
   ptt_gpio   = PA6
   CONF
   usrp-rc --check /etc/usrp-rc/usrp-rc.conf
   ```

6. With `rx_carrier = noise`, measure the noise reference. See
   [MANUAL.md](MANUAL.md#144-noise-squelch) 14.4.
7. Start the service:

   ```bash
   sudo systemctl enable --now usrp-rc
   ```

> **Note:** The GPIO lines need root. The installed service runs as root.

### Loop test

`codec-loop` sends a 1 kHz tone and a 100 Hz CTCSS tone through the transmit
processing and the codec, and reads them back through the receive processing. It shows
the CTCSS decode, the level of the 1 kHz tone, the phase step of a reverse burst and the
codec overruns. Use it to examine the codec without a radio. Stop `usrp-rc` first.

```bash
sudo systemctl stop usrp-rc
make codec-loop
amixer -c0 sset 'Mic1' nocap && amixer -c0 sset 'Mixer' cap   # codec output to its input
build/tests/codec_loop
sudo alsactl restore                                          # back to the stored settings
```

## Configuration

The configuration file is `/etc/usrp-rc/usrp-rc.conf`. It contains `key = value` lines
under `[section]` headers. `#` starts a comment. A setting that is not in the file has its
default value.

This configuration is complete for a linked repeater:

```ini
callsign = W1XYZ

[link]
remote_host = 127.0.0.1
remote_port = 41001

[events]
initial_ids          = my_voice
mandatory_ids        = my_cw,my_voice
impolite_id          = my_cw
ct_link_off_message  = yellow_jacket
ct_link_on_message   = yellow_jacket
ct_link_message      = bumble_bee
timeout_message      = timeout_warn

[messages]
my_voice = voice: THISIS {call} REPEATER
my_cw    = cw: {call}/R
```

For the file format, all settings, DTMF commands, messages, events, macros and the schedule, see
[MANUAL.md](MANUAL.md).

### Apply a change

To apply a change and to read configuration errors, see
[MANUAL.md](MANUAL.md#33-apply-a-change), section 3.3. `usrp-rc` does not start if the
configuration has errors.

## Operation

| Task | Command |
| --- | --- |
| Start the service, and start it at each boot | `sudo systemctl enable --now usrp-rc` |
| Stop the service | `sudo systemctl stop usrp-rc` |
| Restart the service | `sudo systemctl restart usrp-rc` |
| Monitor the log | `journalctl -u usrp-rc -f` |
| Control terminal: DTMF entries, the log and the repeater state | `usrp-crx` (group `usrp-rc`) |
| One DTMF entry, for example repeater down | `usrp-crx 123 01` |

At startup, the log shows the number of messages defined and the number in use.

### Test from the source directory

```bash
./build/usrp-rc usrp-rc.conf.sample
```

The program operates in the foreground. It uses `tones.conf` and `vocab_8k/` from the
source directory. To stop it, push Ctrl+C.

> **CAUTION:** Stop the service before this test. The service and the test use the same
> ports.

## Voice clips

| Directory | Contents |
| --- | --- |
| `vocab_8k/` | Stock voice clips. They are in the repository. No other tools are necessary. |
| `user_8k/` | Site voice clips. A clip in this directory replaces a stock clip with the same name. |

Clip requirements:

- WAV file, 8 kHz, mono, 16-bit
- 3 minutes maximum
- The file name without `.wav` is the clip name.

For the preparation of recordings, see [user_8k/README.md](user_8k/README.md). For the use
of clips in messages, see [MANUAL.md](MANUAL.md).

### Origin of the stock vocabulary

The stock voice is the Texas Instruments LPC speech vocabulary. For decades, this voice
has been familiar on amateur repeaters through ACC controllers and others that used TI
speech chips.

The clips in `vocab_8k/` are not recordings of a controller. Each word was rendered
directly from its LPC data by an emulation of the TMS5220 speech synthesizer, from the
[TI LPC Speech Tools](https://github.com/n0mjs710/lpc) project:

- The synthesis core is a port of the MAME `tms5220` core. Its ROM tables were verified
  against decapped TMS5220 and TMS5220C dies. It reproduces the behavior of the chip at
  the sample level, to the 8-bit DAC output.
- The vocabulary was assembled from the LPCSpeech AVR, FF-800 and Talkie vocabularies.
  Where more than one recording of a word existed, the best one was selected by
  listening. Misnamed words were corrected.
- The set is curated for repeater use. Words are added when a use for them is found.
  A word can also serve for another word that sounds the same: `DO` is also "dew".

In a side-by-side comparison with an ACC controller, the two voices cannot be told apart.

## Limits and exclusions

This version does not include:

- CM119, ALSA or hidraw radio interfaces
- A Unix socket interface for monitoring
- CTCSS encode, or CTCSS decode in software
- IAX2
- More than two ports, or linking of more than one network port

## Related documents

| Document | Contents |
| --- | --- |
| [MANUAL.md](MANUAL.md) | Operation and settings reference: DTMF commands, messages, events, macros, schedule and all settings |
| [UPGRADE.md](UPGRADE.md) | Changes between versions |
| [DEVELOPMENT.md](DEVELOPMENT.md) | Program internals, project origin and the rebuild of the stock vocabulary |
| [user_8k/README.md](user_8k/README.md) | Preparation of voice clips |
| [usrp-rc.conf.sample](usrp-rc.conf.sample) | All settings, with their defaults |
