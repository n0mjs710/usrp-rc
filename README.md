# usrp-rc

**A repeater controller for analog FM repeaters, entirely in software.**

usrp-rc does what a classic hardware controller does: IDs, courtesy tones, hang time,
time-out timers, tail messages, voice and CW announcements, and DTMF commands. It behaves
the way hams, new and old, expect a repeater to behave.

It connects to the repeater radio through one of these interfaces:

- **MMDVM:** integrated with MMDVM-Host. `usrp-rc` replaces FMGateway and the controller
  functions of MMDVM-Host.
- **rb-nano:** standalone on a NanoPi NEO with the Repeater-Builder NanoPi NEO interface
  board. No MMDVM.

It connects to upstream networks over USRP.

## Why usrp-rc

AllStarLink, SvxLink and similar projects are networks, and they do networking well.
usrp-rc is about the local repeater: local control, and only what a fast, great-sounding
repeater needs.

It is a C program with one library dependency (Opus), and all audio and control run in one thread. Each received audio
frame is repeated the moment it arrives, with no buffering of its own beyond an optional
squelch-tail delay. So it adds very little latency, and it leaves the host free for
MMDVM-Host and anything else running there. When you want a network, link usrp-rc to one.

*The name: USRP is the protocol it speaks, and RC means repeater controller.* By Cort
Buffington, N0MJS.

For operation and the settings reference, see [MANUAL.md](MANUAL.md).

Version: 2.0. To update from 1.2 or an earlier version, see [UPGRADE.md](UPGRADE.md).

## Contents

- [Why usrp-rc](#why-usrp-rc)
- [Description](#description)
- [Functional overview](#functional-overview)
- [Requirements](#requirements)
- [Installation](#installation)
- [MMDVM-Host integration](#mmdvm-host-integration)
- [rb-nano setup](#rb-nano-setup)
- [Configuration](#configuration)
- [Operation](#operation)
- [Voice clips](#voice-clips)
- [Limits and exclusions](#limits-and-exclusions)
- [Related documents](#related-documents)

## Description

`usrp-rc` is one compiled C program. Audio and control run in one thread; only the statistics file is written from a second one. It has two ports:

| Port | Protocol | Connects to |
| --- | --- | --- |
| radio | MMDVM-Host FM Network protocol, or the codec and GPIO lines of the rb-nano interface board | MMDVM-Host, usually on the same computer, or the radio through the interface board |
| link | USRP, with PCM or Opus audio (Opus works only with other tools from the same author, for now) | A USRP reflector or hub, or an AllStarLink (ASL) node in USRP mode |

`reflector/` holds `usrp-reflector`, a USRP conference bridge for usrp-rc repeaters. A
repeater registers with it by name and passphrase, so the reflector needs no repeater
address and NAT needs no port forwarding. It is built and installed separately: see
[reflector/README.md](reflector/README.md).

The controller functions are:

- Station identification: initial, mandatory, anxious and impolite IDs
- Courtesy tones, with different tones for local traffic, link traffic and link off
- Hang timer, kerchunk filter and time-out timer
- Squelch tail elimination, on receive and on transmit (rb-nano)
- rb-nano: noise squelch, CTCSS decode and encode, and audio processing, with no MMDVM
- CW, voice, tone and DTMF messages, and tail messages
- Macros that change settings, by command or by a clock and calendar schedule
- Schedule windows that a producer opens, for example a site alarm that
  keys the repeater with an announcement
- DTMF commands, DTMF regen to send commands over the link, and an echo test
- Messages with words from separate programs (producers), for example a weather report
  read by DTMF. Producers are third-party extensions. Sample producers are in
  `producers/`: METAR weather (`metar/`) and NWS alerts (`nws/`).
- Usage statistics

All controller functions operate locally. They do not need a network connection or a
remote ASL server.

> **Note:** MMDVM interface: earlier versions connected to MMDVM-Host with USRP. In 2026,
> MMDVM-Host removed its USRP support. FM moved to its own protocol and a separate
> gateway program. `usrp-rc` uses that protocol directly. The audio format did not change:
> 8 kHz, 20 ms frames. The link port continues to use USRP.

## Functional overview

```text
Radio interface               usrp-rc                         Network
(MMDVM-Host or rb-nano)

 receiver ───► [radio RX] ─┬─────────────────────────► [link TX] USRP
                           │                           STE-delayed uplink
                           │   repeater controller
                           │
 transmitter ◄ [radio TX] ◄┴─────┬───────────────────── [link RX] USRP
                                 │                     jitter-buffered
             controller audio (IDs, CT, time-out, hang)
```

| Audio | Source | Destination |
| --- | --- | --- |
| Local receive audio | radio RX | radio TX (repeat) and link TX (uplink) |
| Link receive audio | link RX, through a jitter buffer | radio TX |
| Controller audio | `usrp-rc` | radio TX |

A key-up on either port opens the repeater, and link traffic gets its own courtesy tone.
Local traffic has priority over link traffic ([MANUAL.md](MANUAL.md#102-traffic-priority)
10.2).

### Receive squelch tail delay

`audio.ste_delay_ms` delays local receive audio, to the repeat path and to the link. At
the end of a transmission, the delayed audio is thrown away, so the squelch tail and DTMF
blips never go out. Key-up and unkey are not delayed: silence fills the start of the
transmission until the delayed audio arrives. For transmit squelch tail elimination on
rb-nano (`tx_ste`), see [MANUAL.md](MANUAL.md#57-transmit-squelch-tail-elimination) 5.7.

### Leading-edge trim

`audio.lead_trim_ms` mutes the start of local receive audio in each transmission, to the
repeat path and to the link, for example noise before the receiver audio is stable. The
muted audio goes out as silence, so the trim adds no delay.

## Requirements

| Item | Requirement |
| --- | --- |
| Computer | MMDVM: the Linux computer that operates MMDVM-Host. rb-nano: a NanoPi NEO with the Repeater-Builder NanoPi NEO interface board, see [rb-nano setup](#rb-nano-setup). |
| Operating system | Linux with systemd |
| MMDVM-Host | MMDVM interface only. Commit `10a6c78` (13 November 2026) or later. Earlier versions have FM audio defects: crackles, distortion and incorrect EQ ([g4klx/MMDVM-Host#902](https://github.com/g4klx/MMDVM-Host/pull/902)). |
| MMDVM firmware | MMDVM interface only. Commit `1a3b2ec` (14 November 2026) or later, for the same reason ([g4klx/MMDVM#365](https://github.com/g4klx/MMDVM/pull/365)). |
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
| `/usr/local/bin/usrp-crx` | Control terminal. See [MANUAL.md](MANUAL.md#119-control-terminal) 11.9. |
| `/etc/usrp-rc/usrp-rc.conf` | Configuration |
| `/etc/usrp-rc/usrp-rc.conf.sample` | Basic configuration for a typical repeater |
| `/etc/usrp-rc/usrp-rc.conf.full` | Every setting, at its default |
| `/usr/local/share/usrp-rc/tones.conf` | Tone catalog |
| `/usr/local/share/usrp-rc/vocab_8k/` | Stock voice clips |
| `/usr/local/share/usrp-rc/user_8k/` | Site voice clips |
| `/usr/local/lib/systemd/system/usrp-rc.service` | systemd service |
| `/var/local/usrp-rc/` | Usage statistics and the repeater down state |
| `/run/usrp-rc/crx.sock` | Socket of the control terminal, while `usrp-rc` operates |

> **Note:** `make install` does not replace a configuration file that exists. If no
> configuration exists, it copies the basic sample to `usrp-rc.conf`.

> **Note:** `make install` replaces all stock voice clips in `vocab_8k/`. It removes
> stock clips that are no longer in the repository. Put site clips in `user_8k/` only.
> `make install` does not change site clips in `user_8k/`. It installs the example clips
> `chime_high` and `chime_low` only if they are not there.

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

1. Set `audio.controller_gain` for the deviation of the transmitter. This setting changes the
   level of all controller audio: tones, CW and voice.
2. Start with `controller_gain` well below 1.0. A steady tone gives more deviation than
   speech at the same digital peak level.
3. Set `morse_level`, `voice_level` and `tone_level` to balance the sounds against each
   other.
4. Measure the deviation with a deviation meter, or adjust by ear.

> **Note:** In `MMDVM-Host.ini`, `[FM Network]` `TXAudioGain` also changes the level of
> controller audio. `PreEmphasis=1` increases high frequencies to the transmitter.

## rb-nano setup

With `[radio] interface = rb-nano`, `usrp-rc` connects to the radio through the
Repeater-Builder NanoPi NEO interface board (rb-nano), with no MMDVM. For the functions
and the settings, see [MANUAL.md](MANUAL.md#5-rb-nano-interface) section 5.

| Item | Requirement |
| --- | --- |
| Computer | NanoPi NEO, Armbian (Debian) |
| Interface board | Repeater-Builder NanoPi NEO interface board (rb-nano) |

### Procedure

1. Enable the codec, disable `uart1` (it uses `PG6` and `PG7`, the ~CTCSS input and the RX active LED), and reboot:

   ```bash
   grep -q '^overlays=' /boot/armbianEnv.txt || echo 'overlays=' | sudo tee -a /boot/armbianEnv.txt
   sudo sed -i '/^overlays=/ { s/\buart1\b//; /analog-codec/! s/$/ analog-codec/; s/  */ /g; s/= /=/; s/ $// }' /boot/armbianEnv.txt
   grep '^overlays=' /boot/armbianEnv.txt
   sudo reboot
   ```

2. Make sure that the codec is present. `aplay -l` shows `H3 Audio Codec`.
3. Install the program. See [Installation](#installation).
4. Set the receive level, and with a noise squelch, read `rx_noise_ref`. See
   [MANUAL.md](MANUAL.md#receive-level), Receive level.
5. Set the interface and the radio wiring. Replace the values with those of the radio:

   ```bash
   sudo tee -a /etc/usrp-rc/usrp-rc.conf <<'CONF'

   [radio]
   interface = rb-nano

   [rb-nano]
   rx_audio     = flat
   rx_carrier   = noise
   rx_noise_ref = -32.5
   tx_audio     = flat
   tx_tone      = main
   tx_tone_hz   = 100.0
   tx_ste       = reverse
   CONF
   usrp-rc --check /etc/usrp-rc/usrp-rc.conf
   ```

6. Set the transmit levels and the repeat level. See
   [MANUAL.md](MANUAL.md#transmit-level), Transmit level.
7. Start the service, and start it at boot:

   ```bash
   sudo systemctl enable --now usrp-rc
   ```

`usrp-rc` sets the codec controls at start. Do not set them with `amixer`.

> **Note:** The GPIO lines need root. The installed service runs as root.

### Loop test

`rbnano-loop` sends a 1 kHz tone and a 100 Hz CTCSS tone through the transmit
processing and the codec, and reads them back through the receive processing. It shows
the CTCSS decode, the level of the 1 kHz tone, the phase step of a reverse burst and the
codec overruns. It connects the codec output to its input inside the codec, so no radio
or cable is necessary. At the end, it sets the input back to MIC1.

```bash
sudo systemctl stop usrp-rc
make rbnano-loop
sudo build/tests/rbnano_loop
sudo systemctl start usrp-rc
```

## Configuration

The configuration file is `/etc/usrp-rc/usrp-rc.conf`. `usrp-rc.conf.sample` is a basic
configuration for a typical repeater. `usrp-rc.conf.full` lists every setting at its
default. For a complete basic example, the format, and how to check and apply a change, see
[MANUAL.md](MANUAL.md#3-configuration-file) section 3. `usrp-rc` does not start if the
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

To add a site clip, see [MANUAL.md](MANUAL.md#78-site-voice-clips) 7.8.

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

- USB sound card (CM119) radio interfaces
- IAX2
- More than two ports, or linking of more than one network port

## Related documents

| Document | Contents |
| --- | --- |
| [MANUAL.md](MANUAL.md) | Operation and settings reference: DTMF commands, messages, events, macros, schedule and all settings |
| [UPGRADE.md](UPGRADE.md) | Changes between versions |
| [DEVELOPMENT.md](DEVELOPMENT.md) | Program internals and the rebuild of the stock vocabulary |
| [user_8k/README.md](user_8k/README.md) | Preparation of voice clips |
| [usrp-rc.conf.sample](usrp-rc.conf.sample) | Basic configuration for a typical repeater |
| [usrp-rc.conf.full](usrp-rc.conf.full) | Every setting, at its default |
