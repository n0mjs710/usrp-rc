# Upgrading usrp-rc

This document lists the configuration changes necessary for each new version. After
each change, examine the configuration with `usrp-rc --check <file>`. `--check` shows
each out-of-date setting by line number.

## Next version (not released)

These changes apply when you update from 2.0.

### Necessary changes

1. In `[events]`, `anxious_id` is now `anxious_ids`, a list that rotates like
   `initial_ids`. `--check` shows each old name, also in `[macros]`. Change the name. One
   message is a list of one.
2. If you use `usrp-reflector` from rusrp: it is now part of usrp-rc, in `reflector/`
   (`reflector/README.md`). Its configuration is now `/etc/usrp-rc/usrp-reflector.conf`.
   The reflector has one port, `[reflector] port`, and each `[repeaters]` line changes:

   | Before | Now |
   | --- | --- |
   | `name = listen_port address:port [codec]` | `name = address:port [codec]` |

   The reflector does not start with an old line, and shows how to write it. Stop and
   disable the rusrp `usrp-reflector` service before you install the new one.
3. `link.opus_frame_ms` must be 20, 40 or 60 also with `codec = pcm`. Before, `--check`
   accepted any value from 20 to 60 with PCM.
4. In the reflector configuration, a `log_level` that is not `error`, `warn`, `info` or
   `debug` is an error. Before, the reflector used `info` and started.

### New functions

| Function | Setting | MANUAL.md |
| --- | --- | --- |
| Kerchunk ID: an ID in place of the initial ID after a local kerchunk | `events.kerchunk_ids` | 6.2 |
| Kerchunk message: a message after each other local kerchunk | `events.kerchunk_messages` | 6.2 |
| A list of anxious IDs | `events.anxious_ids` | 8.1 |
| Send the kerchunk ID: prefix + `33` + `4`. Play the next tail or kerchunk message: prefix + `34` + `0` or `1` | None | 11.7 |
| Reflector registration: the reflector needs no repeater address or port, and NAT needs no port forwarding | `link.name`, `link.passphrase` | 10.3 |
| `usrp-reflector`, the USRP conference bridge, with passphrase groups | `reflector/` | `reflector/README.md` |

### Other changes

- A transmission shorter than `timers.kerchunk` that starts with the transmitter on (in
  the tail, or a weak signal that drops out for a moment) is not a kerchunk: it gets the
  courtesy tone and the tail. Before, the transmitter dropped at once (MANUAL.md 6.2).
- The startup lines (messages defined, the radio and link, `ready`) and `stopping` go
  to the log at `info`, as all other lines. Before, they went to standard output, which
  the journal shows only at a clean stop.

## 2.0 (December 2026)

These changes apply when you update from 1.2.

### Necessary changes

1. Usage statistics now count from the last reset. The rolling periods and their
   variables are removed. `--check` shows each old variable as an unknown placeholder.
   Replace them in `[messages]`:

   | Remove | Use |
   | --- | --- |
   | `{keyups_day}`, `{keyups_week}` | `{keyups}` |
   | `{minutes_day}`, `{minutes_week}` | `{minutes}` |

   The count starts at zero after the update. The old statistics are not kept.

2. The settings in `[schedule]` move to the new `[macros]` section. A schedule entry now
   gives only the time and the name of a macro. `--check` shows each old line with
   `goes in [macros]`. For each line, do these steps:

   1. Move `id=`, `link=` and each `setting=value` to a line in `[macros]`.
   2. In `[schedule]`, keep the days, the times and the producer field. Add the name of
      the macro.
   3. Keep `announce=` in `[schedule]` to play it when the window opens. Put it in
      `[macros]` to play it for a command. Put it on both lines for both.
   4. Delete the `[schedule]` line if it had no days, times or field.

   Before:

   ```ini
   [schedule]
   local_net = tue 19:30-20:30 id=02 link=off timeout=600 announce=net_on
   wx_net    = id=07 link=off timeout=0 announce=wx_net_on
   ```

   After:

   ```ini
   [macros]
   local_net = id=02 link=off timeout=600 announce=net_on
   wx_net    = id=07 link=off timeout=0 announce=wx_net_on

   [schedule]
   tue_net = tue 19:30-20:30 local_net announce=net_on
   ```

   Examine windows that overlap and change the same setting. The close of each window now
   loads the value from the configuration file, also if another window is open. See
   MANUAL.md 9.1.

3. To reset the usage count each day, add this. Without a reset, the count is never reset.

   ```ini
   [macros]
   stats_zero = stats=reset

   [schedule]
   stats_reset = once daily 00:00 stats_zero
   ```

4. In `[dtmf]`, `cover_message` replaces `cover_tone_hz`, `cover_tone_on_ms`,
   `cover_tone_off_ms`, `local_cover_tone` and `link_cover_tone`. `--check` shows each old
   setting, and `usrp-rc` does not start until you remove it.

   | Old | New |
   | --- | --- |
   | No cover settings | Nothing to do. The default is `dtmf_cover`, the same beep. |
   | Other cover tone values | Define a tone message, for example `my_cover = tone: 600:100 _900`, and set `cover_message = my_cover`. |
   | `local_cover_tone = false` | `cover_message =` (empty) |
   | `link_cover_tone` | Remove it. The link now always gets silence. |

5. `link.start_on` is now `link.start_mode`, for the three link modes. `--check` shows
   `start_on`, and `usrp-rc` does not start until you change it.

   | Old | New |
   | --- | --- |
   | `start_on = true` | `start_mode = tx` |
   | `start_on = false` | `start_mode = off` |

   In `[macros]`, `link=on` still works and is `link=tx`.

6. `audio.master_gain` is now `audio.controller_gain`, with the same value. `--check`
   shows `master_gain`, and `usrp-rc` does not start until you change it.

7. The new link receive-only command is `71` by default. If another `[dtmf]` code is `71`,
   change that code, or set `link_rx_code` to a different code or to empty. `--check`
   shows the conflict.

8. No `[dtmf]` code or prefix can start with `*`, which is now the unmute key. `--check`
   shows each code that does.

### New functions

| Function | Setting | MANUAL.md |
| --- | --- | --- |
| Macros: named sets of changes, for the schedule and for commands | `[macros]` | 9.2 |
| One-shot schedule entries | `once` in a `[schedule]` line | 9.6 |
| Many schedule entries for one macro | `[schedule]` | 9.6 |
| Reset the usage count by the schedule or by command | `stats=reset` in a `[macros]` line | 12.2 |
| Separate usage for local and link traffic | `{keyups_local}`, `{minutes_local}`, `{keyups_link}`, `{minutes_link}` | 7.5 |
| Radio direct through the Repeater-Builder NanoPi NEO interface board (rb-nano), with no MMDVM. Existing configurations are not changed: the default is `mmdvm`. | `[radio] interface = rb-nano`, `[rb-nano]` | 5 |
| Time-out warning: a message again and again before a time-out, 20 s by default | `timers.timeout_warning`, `events.timeout_warning_message` | 8.3.1 |
| Any message as the DTMF cover | `dtmf.cover_message` | 11.4 |
| Three link modes: off, receive only and transmit. Codes `70` status, `71` receive only, `72` transmit, `73` off | `link.start_mode`, `dtmf.link_rx_code`, `events.ct_link_rx_message`, `events.link_rx_message`, `link=rx` in `[macros]` | 10.1 |
| Link audio levels, each way | `link.send_gain`, `link.receive_gain` | 10.1 |
| Link jitter buffer prefill (advanced) | `link.jitter_prefill_ms` | 10.1 |
| User commands on and off: prefix + `11` and `12` | `dtmf.user_commands` | 11.7 |
| A leading `*` passes the DTMF after it, unmuted, to the end of the transmission | `dtmf.star_unmute` | 11.4 |
| Test tone: prefix + `80` + Hz + dB + seconds | None | 11.7 |
| rb-nano: chicken burst length, and the 180° reverse burst | `rb-nano.tx_chicken_ms`, `tx_ste = reverse_180` | 5.7 |
| rb-nano: RX active LED on `PG7` | None | 5.2 |

### Changes in operation

- The usage command (`38`) says the usage since the last reset.
- The last change has priority. Before, the last line of the open windows in `[schedule]`
  had priority.
- The opening of a window executes its macro, also if a command executed it before.
- A macro with no settings and no `link=` executes with prefix + `19` + id, without `1`
  or `0`.
- The log shows `opened` and `closed` for windows, and `EXECUTED` and `REVERTED` for
  macros.
- The link receives PCM and Opus, with any Opus frame size, whatever `codec` is set to.
- With `codec = opus`, the key and unkey packets are Opus too. A 1.2 receiver with
  `codec = pcm` keys on Opus but cannot decode it: update every repeater that can hear an
  Opus repeater.
- `link: RX ended` shows `codec=pcm` or `codec=opus`.
- The time-out warning is on by default: a double beep, one time each second, in the
  last 20 s before a time-out. To turn it off, set `timers.timeout_warning = 0`.
- During a DTMF mute, the link gets silence, not the cover tone. At the second tone of one
  entry, the link unkeys for the rest of the transmission. Before, the link stayed keyed.
- The sample configuration says "time out" and "time out end" for `timeout_message` and
  `timeout_cancel_message`. A configuration that sets them keeps its own messages.
- New DTMF defaults, shorter: `max_tone_ms` 3000 (was 5000), `interdigit_ms` 2000 (was
  4000), `end_of_tx_ms` 4000 (was 8000), `mute_hang_ms` 1500 (was 2000). A configuration
  that sets `mute_hang_ms` to 2000 or more and not `interdigit_ms` does not load:
  `mute_hang_ms` must be less than `interdigit_ms`.
- The link on reply (`link_on_reply`) says "Link transmit". Before, it said "Link on".
  A configuration that sets `link_on_message` keeps its own message.
- The link log lines say `turned ON (TX)`, `turned RX ONLY` and `turned OFF`. The
  control terminal shows `link TX`, `link RX` or `link OFF`.
- The test tone and `controller_gain`: the test tone does not use `controller_gain`, so
  its level is in dBFS.
- Two sample configurations: `usrp-rc.conf.sample` is a basic configuration for a typical
  repeater, and `usrp-rc.conf.full` has every setting at its default. `make install`
  installs both in `/etc/usrp-rc/`. A new installation starts from the basic one.

## 1.2 (November 2026)

These changes apply when you update from 1.1. No configuration change is necessary.

### New functions

| Function | Setting | MANUAL.md |
| --- | --- | --- |
| Link auto-off: turn the link off after a time with no traffic, or after a time on | `[link]` `auto_off_min`, `auto_off_mode` | 8.1 |
| A schedule window turns the link on or off | `link=on`, `link=off` in a `[schedule]` line | 7.2 |
| Start and stop a window by command: prefix + `19` + id + `1` or `0` | `id=NN` in a `[schedule]` line | 7.5 |
| A window that opens only by command, for example a severe weather net | `id=NN` and no days, times or field | 7.5 |

### Changes in operation

- The log line for a link change shows the state in capitals and the reason, for example
  `link: turned OFF by command`.

## 1.1 (November 2026)

These changes apply when you update from 1.0.

### Necessary changes

1. The stock voice clips in `vocab_8k/` are a new curated set. New words with more use
   on a repeater were added, and many words with little use on a repeater controller,
   most of them aviation words, were removed. `make install` removes the old clips. Thus,
   before you install, examine each `voice:` message for clips that are no longer in
   [MANUAL.md](MANUAL.md#appendix-b-voice-clips) Appendix B. After the installation,
   `--check` shows each missing clip as `no voice clip named`.

   To keep a removed clip, copy it into `user_8k/` from the 1.0 source. For example,
   for `ENGINE`:

   ```bash
   git show v1.0:vocab_8k/ENGINE.wav | sudo tee /usr/local/share/usrp-rc/user_8k/ENGINE.wav >/dev/null
   ```

2. The repeater command is now a control operator command, and `repeater_code` is
   removed. `--check` shows `repeater_code` as an unknown setting. Remove it from
   `[dtmf]`. Repeater down is now the control operator prefix + `01`, and repeater up
   is the prefix + `00`. These are ACC's codes.

3. The new control operator prefix, `control_op_prefix`, is `123` by default. Each
   station that reads the manual knows this prefix. Set a different prefix before you
   start 1.1 on the air. No other `[dtmf]` code can start with the prefix. `--check`
   shows the conflict.

4. The service file changed: it now makes `/run/usrp-rc` for the control terminal. After
   `sudo make install`, do `sudo systemctl daemon-reload`, then restart the service.
   `make install` creates the group `usrp-rc` and adds the user `mmdvm` to it. For each
   other control operator, do `sudo usermod -aG usrp-rc <user>`.

5. The new read command has the prefix `4` by default. No other `[dtmf]` code can
   start with `4`. If a code starts with `4`, change that code, or set `read_prefix` to
   a different prefix or to empty. `--check` shows the conflict.

### New functions

| Function | Setting | MANUAL.md |
| --- | --- | --- |
| Read a message by DTMF: `4` + two digits | `[dtmf]` `read_prefix`, `read_00` to `read_99` | 2.9 |
| Control operator commands behind a prefix | `[dtmf]` `control_op_prefix` | 9.7 |
| Send an ID of each type by DTMF: prefix + `33` + type | `[dtmf]` `control_op_prefix` | 9.7 |
| A message inside a message | `{msg:name}` in a `voice:` part | 5.6 |
| Words from a producer, a separate program, for example a weather report | `[external]`, `{producer.field}` | 5.7, Appendix C |
| DTMF keys in a message, for example to page a radio | `dtmf:` parts | 5.4 |
| A schedule window that a producer field opens | `{producer.field}` in a `[schedule]` line | 7.9 |
| A message that keys the repeater when a window opens | `announce=` in a `[schedule]` line | 7.8 |
| Control terminal: DTMF entries, the live log and the repeater state, on the host | `usrp-crx`; `[crx]` `socket` | 9.9 |

A sample METAR weather producer is in `producers/metar/`. Its README gives the
installation.

### Changes in operation

- When the repeater is down or timed out, it accepts all control operator commands.
  Before, it accepted only the repeater command.
- The pad test says `STAR` and `POUND` for `*` and `#`. Before, it said `SIERRA` and
  `P`.
- A tail message with nothing to say uses its turn in the rotation. Before, the next
  tail tried the same message again.

## 1.0 (November 2026)

These changes apply when you update from 1.0b.

### Necessary changes

1. Remove `access_mode` from the top of the configuration file, if it is there. This
   setting had no effect and no longer exists. It causes an error.
2. If `[link]` `remote_host` or `bind_address`, or an address in `[mmdvm]`, is a host
   name, change it to an IPv4 address. `usrp-rc` accepts only IPv4 addresses. `--check`
   now shows this error.
3. If `[link]` `codec = opus`, one frame must be 256 bytes or less:
   `opus_bitrate` × `opus_frame_ms` / 8000. `--check` shows a setting that is too high.
4. In `[dtmf]`, rename `beep_hz`, `beep_on_ms` and `beep_off_ms` to `cover_tone_hz`,
   `cover_tone_on_ms` and `cover_tone_off_ms`, if they are there. The old names cause
   an error.
5. The new echo test has the code `30` by default. If another `[dtmf]` code is `30`,
   change that code, or set `echo_code` to a different code or to empty. `--check`
   shows the conflict.
6. DTMF regen now has the code `31` by default, if `regen_code` is not set. If another
   `[dtmf]` code is `31` or starts with `31`, change that code, or set `regen_code` to
   a different code or to empty. `--check` shows the conflict. A site that does not
   want regen must now set `regen_code` empty.
7. In `[audio]`, rename `pre_message_ms` to `keyup_delay_ms` and `post_message_ms` to
   `message_gap_ms`, if they are there. The old names cause an error. `message_gap_ms`
   now also goes between messages: see Changes in operation.

`libsystemd-dev` is no longer necessary to build `usrp-rc`.

### New functions

- Echo test: enter `30`, then key up and talk. The repeater plays back the first 10
  seconds of that transmission. It does not go to the link, and DTMF commands in it
  are ignored. See MANUAL.md 2.7. The new
  `[events]` `echo_message` and `echo_cancel_message` are its prompt and the reply when
  no station keys up.

### Changes in operation

- When the repeater is timed out or down, it accepts only the repeater command. Other
  commands are ignored, also with `D`.
- The ID timer starts when an ID starts, not when it ends. The time between the
  starts of two IDs is now `id_interval`.
- `keyup_delay_ms` (was `pre_message_ms`) goes before controller audio each time the
  controller keys the transmitter for it. `message_gap_ms` (was `post_message_ms`)
  goes wherever one item ends and the next begins: between two messages, between
  repeat audio and a message that follows it, and after the last message before the
  transmitter drops. `ct_delay` and the hang are silences of their own, so no gap is
  added to them.
- "Repeater up" when the repeater is already up is an ordinary command reply. It no
  longer restarts the time-out timer.
- DTMF entry no longer takes the link down for the rest of the transmission. The link
  stays keyed and gets the cover tone (the beep) during the mute, the same as the
  repeater. The new `[dtmf]` settings `local_cover_tone` and `link_cover_tone` replace
  the cover tone with silence on either path.
- The DTMF decoder is stricter about what is a tone, so voice causes far fewer false
  digits. If you increased `[dtmf]` `min_tone_ms` to stop false digits, try the
  default again.
- Digits that cannot be the start of a command are discarded at once. They still
  mute for `mute_hang_ms`, but a false digit in speech no longer holds an entry open
  until the unkey.

## 1.0b (November 2026)

Version 1.0b is the first numbered version. It adds DTMF control, the schedule and new
configuration rules. These changes apply when you update from a `main` before 1.0b. To
see the installed version, enter `usrp-rc --version`.

### Necessary changes

1. Install the service file again, and reload systemd. The usage statistics need a
   state directory with write access.

   ```bash
   sudo make install
   sudo systemctl daemon-reload
   ```

2. In `[events]`, change this setting name. `usrp-rc` does not start with the old name.

   | Old | New |
   | --- | --- |
   | `ct_message` | `ct_link_on_message` |

3. In `[events]`, set `impolite_id`. This setting is now necessary. It is the last ID
   that the repeater uses if `mandatory_ids` is empty.
4. In `[audio]`, remove `voice_filter`, if it is in the file. This setting no longer
   exists. It causes an error.
5. In `initial_ids` and `mandatory_ids`, use commas between names:
   `mandatory_ids = id1,id2`. Spaces between names cause an error.
6. In `[events]`, set each courtesy tone that the repeater must play. An empty
   courtesy tone now plays no tone. It does not use `ct_link_on_message`. A repeater
   with `[link]` `enabled = false` now uses `ct_link_off_message`. To keep one tone
   for all traffic, set the same message in all three:

   ```ini
   ct_link_off_message = yellow_jacket
   ct_link_on_message  = yellow_jacket
   ct_link_message     = yellow_jacket
   ```

7. If the repeater plays tail messages, set `[timers]` `tail_every`. The default is now
   0, which disables tail messages. The old default was 10.
8. If DTMF commands are enabled, examine the codes. Each code must now be 2 to 7 keys.
   Only `pad_test_prefix` can be 1 key. No code can start with `pad_test_prefix` or
   `regen_code`, because these two take each key after them, also `#` and `D`, until
   the unkey. With the default prefix `5`, change each code that starts with `5`.
   `--check` shows each code to change.

### New functions

These functions are off, or operate as before, until they are set. For each function,
see [MANUAL.md](MANUAL.md).

| Function | Setting |
| --- | --- |
| DTMF commands | `[dtmf]` `enabled = true` |
| DTMF regen: send DTMF over the air and over the link | `[dtmf]` `regen_code` |
| Link off at start | `[link]` `start_on = false` |
| Different courtesy tone when the link is off | `[events]` `ct_link_off_message` |
| Reply to link commands when the repeater has no link | `[events]` `link_none_message` |
| Tail messages, which rotate through a list | `[events]` `tail_messages` |
| Minimum time between tail messages | `[timers]` `tail_min_interval` |
| Separate time-out for link traffic | `[timers]` `link_timeout` |
| Repeater down and up by DTMF (no code by default) | `[dtmf]` `repeater_code` |
| Settings that change by time and day | `[schedule]` section |
| No courtesy tone, or no tail at all | `[events]` `ct_*_message` empty; for no tail, also `[timers]` `ct_delay = 0`, `hang = 0` |
| Different location for usage statistics, or memory only | `[stats]` `file` |

When DTMF is enabled, these commands operate by default. An empty code disables its
command.

| Code | Command | Setting |
| --- | --- | --- |
| `5` + digits | Says the digits | `pad_test_prefix` |
| `39` | Says the time | `time_code` |
| `38` | Says the usage for the last 24 hours | `stats_code` |
| `72` | Turns the link on | `link_on_code` |
| `73` | Turns the link off | `link_off_code` |
| `70` | Says the link state, without a change | `link_status_code` |
| Not set | Repeater down (code + 0) and up (code + 1) | `repeater_code` |

### Changes in operation

- A schedule window can now change any setting, except the settings that only take
  effect at startup. Before, a window could change `[events]` settings only.
  `usrp-rc --check` examines each window with the settings that it changes.
- With no courtesy tone set, the local time-out timer still resets at the end of
  `ct_delay`, the same point as a tone. For a short tail with no tone, set `ct_delay` to
  the tail length and `hang = 0`.
- If `initial_ids` is empty, the first key-up plays no ID, as before. But when the ID timer
  expires, the repeater now sends an ID, also if no other transmission occurred.
- The 64-message limit is removed. `usrp-rc` examines all messages. It then removes from
  memory the messages that no event or schedule window uses.
- The maximum length of a message or a clip is 3 minutes. A longer message prevents the
  start. `usrp-rc` does not load a longer clip, and records this in the log. This prevents
  the start only if a message uses the clip.
- `make install` now replaces all stock voice clips in `vocab_8k/`, and removes stock
  clips that are no longer in the repository. Before, it did not replace clips that
  existed. Move any changed stock clips to `user_8k/` before the installation.
- Local and link traffic have separate time-out timers. `timeout` now applies to local
  traffic only. `link_timeout` (default 180) applies to link traffic and resets each time
  the link unkeys. Both accept 0 for off.
- A time-out stops only the source that timed out. A stuck link no longer locks out local
  stations. During a local time-out, link traffic is repeated, and commands that end with
  `D` are accepted.
- The courtesy tone is for the source that was active last. Before, it was for the source
  that keyed up last.
- The courtesy tone after an impolite ID now follows the same rules as other tails.
  Before, it was always the local tone, also after link traffic.
