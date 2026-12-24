# Development notes

Context for anyone working on `usrp-rc` itself, as opposed to running it.
End-user setup and configuration are in [README.md](README.md).

## Design

`usrp-rc` is an epoll daemon with one main loop. `src/port.c` is the repeater state
machine. `src/main.c` feeds it: the timers, the commands, the schedule, and what goes
to the link and when. The link is behind `src/link.h`: the socket, the USRP packets
(PCM or Opus), keying, receive, the jitter buffer and registration, reporting to main.c
through callbacks as the radio does, and tested on its own (`tests/link_test.c`). The
radio is behind `src/radio.h`, two interfaces with one set of
operations: `radio_mmdvm.c` (MMDVM-Host's FM Network protocol over UDP) and
`radio_rbnano.c` (the rb-nano board: the H3 codec through `pcm.c` and `mixer.c`, GPIO
through `gpio.c`, the audio processing in `fm_dsp.c`). The board's pins, and the setup
the interface shares with the level tools in `rbnano_level.c`, are in `rbnano.h`.
`main.c` does not know which interface it has.

Controller audio (tones, CW, voice clips) is a playlist (`src/playlist.{c,h}`): a list of
silences, clips, stock words and tones. `message_render()` builds the list when the state machine
decides to play a message, so its variables are read then. The samples are made as they
are taken, 20 ms / 160 samples at a time, in the main loop. Two jobs have
a thread of their own, so that they can't stall the audio: the usage statistics writer
(`src/stats.c`), for the SD card's `fsync`, and the check of a configuration at a
[reload](#reload-and-trial).

Nothing in `port.c` keys or drops PTT directly. `update_ptt()` works it out after
each event: the transmitter is up while a source is repeated, controller audio plays
or has a continuation waiting, an ID plays in the mix, or the tail runs. A timed-out
or downed source isn't repeated, so those rules need nothing of their own. New
controller audio queues through the buffer and gets PTT from the same rule.

The link uplink follows the same pattern in `main.c`: `update_link_tx()` keys the link
while regen plays or the local station is sent to it. Link off, repeater down, an
echo recording and a time-out just leave nothing to send.

## Protocols

A protocol on each side — see [README.md](README.md) for the operator-facing view.

- **mmdvm side** (`[radio] interface = mmdvm`) — MMDVM-Host's native FM Network protocol
  (`src/fm_protocol.{c,h}`): three-byte ASCII tags, `FMS` (start, carries
  the callsign), `FMD` (audio, S16LE), `FME` (end), `FMP` (5 s keepalive).
  Implemented against **MMDVM-Host's own `FMNetwork.cpp` / `FMControl.cpp`
  as the definitive reference**, not FMGateway's copy — FMGateway's
  receive paths scale S16LE→float by `/65536` where MMDVM-Host uses
  `/32767`, i.e. 6 dB low.

  Two asymmetries worth knowing before touching this code:

  1. **MMDVM-Host accepts only `FMD` from a gateway** — it discards `FMS`
     and `FME` on that direction. There is no key/unkey marker toward the
     modem; PTT is implicit in whether audio is arriving. Stopping the
     `FMD` flow *is* the unkey, which is why a delivery stall and a
     deliberate unkey look identical to the modem. In the other direction
     MMDVM-Host does send `FMS`/`FME`, so receive-side keying is explicit.
  2. **`FMD` payloads are variable-length**, any even count from 2 to 160
     samples — MMDVM-Host forwards whatever the modem handed it that pass.
     Everything downstream here assumes exactly 160, so `src/fm_reframe.h`
     puts the stream back on that grid. It is not a jitter buffer and adds
     no latency of its own.

- **link side** — USRP (`src/usrp_protocol.{c,h}`), PCM or Opus. With
  `link.name` set, the link also sends a registration PING every 15 s (not
  while keyed) and logs the reflector's reply; see [Reflector packets](#reflector-packets).
  The reflector names the talker in a TEXT packet (`SRC name`) with each key and
  unkey. `usrp_source()` reads it; the port keeps the name until the next courtesy
  tone, which `[link_ct]` picks by it.

The controller's audio is 8 kHz, 160-sample frames, on both interfaces. The rb-nano
codec runs at 24 kHz; `fm_dsp.c` converts at the interface. With MMDVM, the ceiling
is set by the modem, not by either protocol: the MMDVM-Host↔modem serial link is 12-bit (packed two
samples per three bytes) and band-limited to 300–2700 Hz, so there is no
audio-quality headroom to be won on the mmdvm side by changing framing.

## usrp-reflector

`reflector/` is its own program with its own `Makefile`, not built by the top
level. It compiles usrp-rc's `usrp_protocol.c`, `opus_codec.c`, `ini.c`, `log.c`
and `net.c` in place: one copy of the protocol, codec, config reader, log and
sockets for both programs. `src/ini.c` is the config file reader that
`src/config.c` also uses. `make check` in `reflector/` runs the binary against
UDP sockets on localhost (`reflector/tests/reflector_test.py`).

A change to any of those shared files affects both programs. The top-level
`make check` also runs the reflector's tests and the sample producers' tests.

### Reflector packets

Registration uses the USRP PING packet (type 3): the 32-byte USRP header with all fields
0 except `type`, then NUL-terminated ASCII strings.

| Direction | Strings |
| --- | --- |
| Repeater to reflector | The name, then the passphrase |
| Reflector to repeater | `REGISTERED` or `REJECTED` |

The reflector takes PING, TEXT, DTMF and all other packets that are not audio before the
floor. They are never relayed, and a PING from the talker does not end its transmission.
A PING with no strings is a keepalive: it keeps a binding, but does not make one.

The reflector names the talker in a USRP TEXT packet (type 2): the 32-byte USRP header
with all fields 0 except `type`, then `SRC name` and a NUL. The name is the name of the
talker in the reflector: its `link.name`, or its line in `[repeaters]`. The reflector sends
this packet immediately before the first audio packet of each transmission, and
immediately before each unkey. This includes the unkey that the reflector sends when the
floor times out. Only registered repeaters get the packet. A static repeater does not.

## DTMF control

The reference controllers are the ACC RC-96 (command structure and behavior) and
the Arcom RC-210 (mute timer, tail message triggers). Their macro sets, patches,
and multi-port routing are deliberately not the model here.

`src/dtmf.c` finds tones and `src/command.c` turns them into commands and
mutes. Neither has a clock of its own: both count the 20 ms audio frames they
are fed, so `tests/dtmf_test.c` runs them on synthesized audio with no sockets.
That test also feeds each stock word through the decoder as a
false-detection check on real speech.

The detector taps received audio ahead of the STE delay in `radio_rx_frame()`.
Replies go through `port_queue_reply()` and play from the courtesy tone delay,
the same slot the anxious ID uses.

Every code is a row in `CONFIG_DTMF_CODES` in `src/config.c`: its setting, its kind
(`CODE_WHOLE`, `CODE_CAPTURE`, or `CODE_KEYS`: the code + a fixed number of keys 0-9)
and its command. `--check` validates from that
list and `command.c` matches against it, so a new command is a new row. Whether a
command may run right now is one rule, `command_allowed()` in `main.c`.

The capture codes (pad test, regen) switch `command.c` into capturing: every key after
them, `#` and `D` included, goes into the entry until the unkey, which is why
`check_consistency()` won't let another code start with one. The read prefix is a
code + keys, held to the same rule: its two digits pick a `read_NN` message, and an
empty slot is an `ERROR` with no reply. Otherwise an entry
that no code starts with is dropped at the digit that kills it. The mute doesn't
care: any valid tone mutes both paths, so no DTMF leaks. Regen's link copy
is the only controller audio that goes to the link. `main.c` keys the link and paces
it on its own 20 ms deadline (`regen_tick()`), independent of the port's tail, and a
local transmission that starts meanwhile isn't sent to the link.

The echo test is split the same way. `port.c` owns the arming, because only the port
knows when the tail ends (`on_hang()` plays the cancel). `main.c` claims the next local
keyup with `port_take_echo()`, records what it repeats, keeps that transmission off
the link, drops any command in it, and queues the recording as the reply at the unkey.

### Decoder limits

The energy share (0.65) and group dominance (10 dB) limits were set from on-air
measurements on lecompton in November 2026, where voice at `min_tone_ms` 80 still
made false digits. Each tone is the strongest of its nominal bin and bins 1% either
side, so the standard's +-1.5% passes; +-3.5% doesn't. The instrumented decoder is
kept at tag `dtmf-metrics-2026-11`: it logs one `dtmf-metrics:` line per run of a key
that passes loose limits (0.40, 6 dB), with how many windows also pass the real ones.
To measure again, build that tag, or merge main into a branch from it.

| | Energy share | Dominance | Twist (low over high) | Low 2nd harmonic |
| --- | --- | --- | --- | --- |
| Real keys, narrow bins | 0.84 and up | 14.5 dB and up | +2 to +7.5 dB | |
| Real keys, side bins | 0.77 and up | 14 dB and up | +3.3 to +7.2 dB | -23.8 dB or lower |
| Voice (about 110 runs) | mostly 0.40-0.60, at most 0.74 | | | up to +0.2 dB |
| Voice windows passing both limits, side bins | none of about 60 runs | | | |

With narrow bins, one 3-window voice run passed both limits. The others that came
close were probably overdeviated users. Margins to watch if keys stop decoding:
twist reached +7.5 dB against the 8 dB limit, and half balance 0.53 against 0.5. A
2nd-harmonic limit would reject more voice, but keys 6 and B read about -13.6 dB
there, as 1477 Hz leaks into the 2 x 770 Hz bin.

## State and timers

Every timer is an absolute deadline (0 = off). `main.c` fires its own from the
`TIMERS` table in a fixed order; the port's five (`ct_delay`, hang, the two time-outs,
ID) are one row of it, and port.c fires them from a `TIMERS` table of its own. A new
timer is a new row in one of the two.

The stateful pieces, and where their state lives:

| What | State | Driven by |
| --- | --- | --- |
| Port | `state`: IDLE, ACTIVE, TAIL, TIMEOUT | Keyup edges, port timers, drain continuations |
| Controller audio | `ctrl` buffer, its one continuation `on_drain`, the ID in it, `last_audio` for the gaps | The pacing tick |
| ID under repeat audio | `mix_*` | Each frame sent |
| PTT | Derived: `update_ptt()` | Every port event |
| ID owed | `id_owed`, `id_deadline`; `rot[]`, each `[events]` list's place in its rotation (`CONFIG_LISTS`) | PTT rising, repeated keyups, IDs starting |
| Time-outs | Per source: the flag, the deadline; local `tot_used`/`start` | Keyups, the courtesy tone |
| Tail messages | `tails_since_message`, `tail_last_ms`, `rot[LIST_TAIL_MESSAGES]` | Each hang's end |
| Reply | `reply`, one deep | Commands and `announce=`; played at `ct_delay`, or at once when idle |
| Echo test | Port `echo_armed`, then `main.c` `echo_recording` | Command, next local keyup, unkey or hang's end |
| Repeater down | `down`, and the state file | Repeater command |
| Link mode | `link_mode`: off, rx or tx (the port's copy picks the courtesy tone) | Link commands, macros, auto-off |
| Link uplink | Derived: `update_link_tx()`; `local_to_link` per transmission | Keyups, regen, link and down commands |
| Receive, both sides | Radio: `rx_keyed`, and in the interface its key state and watchdog. Link: in link.c, its receive state, watchdog and jitter buffer | Packets or capture blocks, watchdog timers |
| Regen | `regen` buffer, position, deadline | Its own 20 ms row in `TIMERS` |
| DTMF | Decoder debounce; entry digits, capture, mute | Received frames |
| STE | Delay line, lead trim | Received frames |
| Macros | None but `cfg` itself, against `base` | Commands, schedule |
| Schedule | `window_open[]` | Minute timer |
| Producer variables | None in memory: the files are the state. `s_ext_seen[]` only remembers each variable's last state, to log a change once | Each render |
| Usage | Key-ups and seconds, local and link | Usage callback, `stats=reset`, save timer |

## Settings

Every scalar setting is one row of `FIELDS` in `src/config.c`: its section and key,
where it lands in `config_t`, its type and range, and its default as the file writes it.
Reading, range checks, unknown-key hints, macro settings and the defaults all come from
that row; `config_defaults()` reads each default as a line of the file would be. `make
check` holds `usrp-rc.conf.full` and MANUAL.md section 13 to the table
(`tests/settings_check.py`), so a new setting is a new row, a line in each document,
and nothing else.

`tests/docs_check.py` holds the documents to their headings: each link finds its
heading, and a section number in a link agrees with it. Two parts of MANUAL.md are
generated: the Contents, from the numbered headings, and the Appendix B tables, from
`src/words.inc`. After a heading or a word changes, `python3 -I tests/docs_check.py --fix`
writes them.

## Reload and trial

Every module points at `app.cfg`, so a reload changes the contents at the same address. A
thread reads and checks the new file, because a check takes longer than an audio frame. The
main loop then applies it between frames (`reload_apply()` in `main.c`).
`config_keep_startup()` keeps the running values of the settings that need a restart.
`needs_restart()` in `config.c` is the one list of these.

A trial does not touch the file. The daemon writes the text to `<crx.socket>.trial`, and
reads the file again when the time ends. If the trial needs a restart, `usrp-rc` stops
cleanly and executes itself with `USRP_RC_TRIAL` in the environment. Only that restart has
the variable, so after a crash or a power failure the file operates.

## Configuration editor

| File | Contents |
| --- | --- |
| `confedit.c` | The menus, the edits, the checks and Tab. No files, no screen and no clock: all of it goes through `ce_io_t`. It can thus operate on a serial port with the text in flash. |
| `confstore.c` | The configuration file and `versions/` |
| `crx_client.c` | The terminal |

- The working copy is the text as read and a list of edits, each to one item. `changes`,
  `undo` and a file that something else changed all come from that.
- The checks are the daemon's own `config_parse()` and `message_validate()`. An error on the
  line of the edited item refuses the value. All other errors are notes until `commit`.
- The menus come from the settings table in `config.c`. A new setting needs no work here.

## Macros and schedule

The model is an old controller's EEPROM and RAM. `app_t.base` is the config as loaded and
never changes; `app_t.cfg`, which every module points at, is the running copy. Executing
a macro writes its values to `cfg`; reverting it copies the values for what it names back
from `base`. Nothing records which macros have executed, so there is no priority and no
stack: the last write wins. `macro_execute()` and `macro_revert()` are the only ways in,
for commands and for the schedule alike.

Anything read from `cfg` at the time it's used follows the macros. Anything cached at
startup (sockets, the codec, the DTMF decoder, the STE buffer, the DTMF cover tone) must
be listed in `not_in_macro()` in `src/config.c`.

`schedule_tick()` runs once a minute. Windows are state, compared against
`window_open[]`, so one can't be missed. Closes go before opens, so back-to-back windows
work. One-shots are events: they run only from the
tick, never at startup, and one whose minute is missed is gone. A window can also depend
on a producer field, read with `message_field_current()`. Announcements go through the
DTMF reply path, `port_queue_reply()`. The windows open at startup announce after
`port_start()`.

## External producers

A producer is a separate program that writes clip words to files; `{producer.field}`
in a voice part speaks the file `<external.dir>/<producer>/<field>`. The contract is in
MANUAL Appendix C. `producers/metar/`, `producers/nws/` and `producers/mmdvm/`
are samples.

`usrp-rc` reads the file when the message renders, in the main loop. That is safe
because the read is bounded (1024 bytes, 32 words) and the default directory is on
tmpfs: nothing here waits on the network or on the producer. A producer that's slow,
dead or never installed just leaves its files stale.

- Freshness is the file's mtime against the producer's lifetime, judged per variable.
  The producer sets the mtime to the time of the data.
- A word is a clip, a `_` gap or a number (`ext_number()`, said like the stats
  variables). A file with any other word is dropped whole (`ext_read()`): skipping a
  word could change what the report means.
- One rule everywhere: a stale, missing or dropped variable plays the fallback, if
  there is one, each time it appears. A fresh empty file is silent. There is no
  separate DTMF-read path; usrp-rc sets no policy beyond this.
- A fallback can't contain `{msg:}` or a producer variable (`validate()`), so it can't
  recurse. `{msg:name}` is one level only, for the same reason.
- The fallback is a message name, not words: only `[messages]` hold clips, so it gets
  the same validation, and `config_prune_messages()` keeps it, like a `read_NN` message.
- Validation at load checks that each variable names a declared producer, that each
  fallback and `{msg:}` target exists, and the two rules above. File contents can't be
  checked at load.

## Usage statistics

`src/stats.c` keeps key-ups and seconds since the last reset, for local and for link
traffic. Anything with history belongs to a producer or the log. With the repeater
state file (written only by the repeater up and down commands), it is the only thing that
writes to disk during normal running. It saves on a timer rather than per key-up to
go easy on SD cards, plus once at a reset so a power failure can't bring the old figures
back, and uses a temp file and rename so a power failure can't corrupt it.

## rb-nano bench tests

Methods, analysis tools and results for the noise squelch and CTCSS decode, and the
checklist for the reference receiver: [tests/bench/README.md](tests/bench/README.md).

## Target platform

Developed on a Raspberry Pi 3B+ (similar architecture/OS to the production
target, a NanoPi NEO, which can't run a remote VS Code session). Code is
pushed to GitHub from this dev box and pulled/built on the NanoPi NEO —
there's nothing Pi-specific in the source; it's plain C11 against
`libopus`. The rb-nano interface is specific to the NanoPi NEO's Allwinner H3 (its
GPIO bank names and its codec).

The NanoPi NEO stays the target on purpose: it has fewer resources than a typical
Raspberry Pi, so a controller that runs well there also runs on older and simpler
SBCs.

## The stock vocabulary

The stock voice is the Texas Instruments LPC speech vocabulary. For decades, this voice
has been familiar on amateur repeaters through ACC controllers and others that used TI
speech chips.

The voice is not a recording of a controller. `src/lpc.c` makes each word from its LPC
data, as it plays, by an emulation of the TMS5220 speech synthesizer, from the
[TI LPC Speech Tools](https://github.com/n0mjs710/lpc) project:

- The synthesis core is a port of the MAME `tms5220` core. Its ROM tables were verified
  against decapped TMS5220 and TMS5220C dies. It reproduces the behavior of the chip at
  the sample level, to the 8-bit DAC output.
- One filter takes the DAC steps to 8 kHz audio: a 250 Hz high-pass, which keeps the voice
  out of the PL range, and a 4 kHz, 4-pole low-pass. Its coefficients are worked out at
  startup. At a `synth_clock` other than 8000 it interpolates between them.
- The vocabulary was assembled from the LPCSpeech AVR, FF-800 and Talkie vocabularies.
  Where more than one recording of a word existed, the best one was selected by
  listening. Misnamed words were corrected.
- The set is curated for repeater use. Words are added when a use for them is found.
  A word can also serve for another word that sounds the same: `DO` is also "dew".

In a side-by-side comparison with an ACC controller, the two voices cannot be told apart.

## Adding stock words

`src/words.inc` holds the LPC data of each word, from a Talkie-format vocabulary of
[TI LPC Speech Tools](https://github.com/n0mjs710/lpc). To add or replace words:

```bash
tools/words.py Vocab_Master.cpp WORD [WORD ...]
python3 -I tests/docs_check.py --fix     # MANUAL Appendix B
```

The tool also works out the peak of each word, so that all words play at the same peak
level. The peak is that of the wave between the samples, so it holds at each
`synth_clock`. `tests/words_test.c` checks the table and the engine.
