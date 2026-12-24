# MMDVM signal strength producer

`usrp-rc-mmdvm` gets the strength of the received FM signal from MMDVM-Host, over MQTT,
and writes it as voice-clip words for usrp-rc. It does for the MMDVM interface what the S
meter command does for rb-nano, with RSSI that is calibrated in dBm.

This is a sample producer, not part of usrp-rc. For the producer interface, see MANUAL.md
Appendix C.

## Requirements

| Item | Requirement |
| --- | --- |
| Modem | The RSSI output of the receiver goes to the RSSI input of the modem |
| MMDVM firmware | It must send RSSI in FM link mode, which `usrp-rc` uses. As of December 2026, the released firmware does this only in repeater mode: it needs a change to `CFM::linkSamples()`. |
| MMDVM-Host | `RSSIMappingFile` in `[Modem]`, with the calibration of the receiver. Without it, MMDVM-Host does not publish FM RSSI. |
| MQTT | The broker that MMDVM-Host uses, and the package `mosquitto-clients` |

## Output

The producer writes one file for each field to `<dir>/<name>/`. The default is
`/run/usrp-rc/ext/rssi/`. A message uses a field as `{rssi.<field>}`.

| Field | Example |
| --- | --- |
| `smeter` | S SEVEN, or S NINE PLUS TWENTY |
| `dbm` | `-87`, which usrp-rc speaks as "minus eighty seven" |

- `smeter` uses the VHF standard: S9 is −93 dBm, an S unit is 6 dB, and the steps above S9
  are 10 dB, to S9 plus 60. The rb-nano scale has smaller S units (MANUAL.md Appendix D), so
  the two do not agree below S9.
- The modem sends the average of each second of a signal. The producer writes each one, so
  a file has the last full second. A signal of less than one second gives no reading.
- The producer does not delete a file. The lifetime in `[external]` drops an old reading.

## Options

| Option | Purpose |
| --- | --- |
| `--ini FILE` | The configuration of MMDVM-Host. The producer uses its `[MQTT]` section. The default is `/etc/MMDVM-Host.ini`. |
| `--dir`, `--name` | Output directory and producer name |
| `--print` | Print each reading. Write no files. |

## Installation

### 1. Make sure that readings arrive

```sh
sudo apt-get install -y mosquitto-clients
./usrp-rc-mmdvm --print
```

Transmit to the repeater for some seconds. Each second shows a line, for example
`-87 dBm  S NINE`. If no line shows, examine the requirements above. Stop with Ctrl+C.

### 2. Install the producer

It runs as a service, all the time. From this directory:

```sh
sudo install -m 755 usrp-rc-mmdvm /usr/local/bin/
sudo install -m 644 usrp-rc-mmdvm.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now usrp-rc-mmdvm
```

If the MMDVM-Host configuration is not `/etc/MMDVM-Host.ini`, add `--ini FILE` to
`ExecStart` in the service file. The service must be able to read the file: it runs as root,
but with no right to files that other users cannot read.

### 3. Add the message to usrp-rc

Add these lines to `/etc/usrp-rc/usrp-rc.conf`. If the file already has a `[dtmf]` or
`[messages]` section, put the lines in it. DTMF commands also need `[dtmf] enabled = true`.

```ini
[external]
rssi = 5 no_reading

[dtmf]
read_37 = signal

[messages]
signal     = voice: {rssi.smeter}
no_reading = voice: SIGNAL NOT AVAILABLE
```

`5` is the lifetime in seconds. It must be short: the reading must be from the signal that
carries the command.

Then examine the configuration and reload it:

```sh
usrp-rc --check /etc/usrp-rc/usrp-rc.conf && sudo systemctl reload usrp-rc
```

Enter `437` on the air, and stay keyed for 1 second or more. The reply is the S meter
reading of your signal.

## Tests

```sh
python3 -m unittest test_mmdvm
```
